#include "systemsampler.h"
#include <winsock2.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <algorithm>

namespace
{
struct Bytes
{
    quint64 in, out;
};

quint64 ticks(FILETIME value)
{
    return (quint64(value.dwHighDateTime) << 32) | value.dwLowDateTime;
}
} // namespace

struct SystemSampler::Data
{
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER engines = nullptr, allProcessors = nullptr;
    QByteArray buffer;
    quint64 previousIdle = 0, previousTotal = 0;
    QHash<quint64, Bytes> interfaces;
    QElapsedTimer elapsed;
    bool first = true;

    Data()
    {
        if (PdhOpenQueryW(nullptr, 0, &query) == ERROR_SUCCESS)
        {
            if (GetActiveProcessorGroupCount() > 1)
                PdhAddEnglishCounterW(query, L"\\Processor Information(_Total)\\% Processor Time", 0, &allProcessors);
            PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &engines);
        }
    }
    ~Data()
    {
        if (query)
            PdhCloseQuery(query);
    }

    double gpuUsage()
    {
        if (!engines || first)
            return -1;
        DWORD bytes = DWORD(buffer.size()), count = 0;
        auto items = [&] { return reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data()); };
        auto collect = [&] {
            return PdhGetFormattedCounterArrayW(engines, PDH_FMT_DOUBLE, &bytes, &count,
                                                buffer.isEmpty() ? nullptr : items());
        };
        auto status = collect();
        if (status == PDH_MORE_DATA)
        {
            buffer.resize(bytes);
            status = collect();
        }
        if (status != ERROR_SUCCESS)
            return -1;
        // Instances are per process. Combine processes on each physical engine before taking the busiest.
        QHash<QString, double> totals;
        double busiest = -1;
        for (DWORD i = 0; i < count; ++i)
        {
            const auto &item = items()[i];
            if (item.FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && item.FmtValue.CStatus != PDH_CSTATUS_NEW_DATA)
                continue;
            const QString name = QString::fromWCharArray(item.szName);
            const auto luid = name.indexOf("_luid_"), type = name.indexOf("_engtype_");
            if (luid < 0 || type <= luid)
                continue;
            auto &engine = totals[name.mid(luid, type - luid)];
            engine += item.FmtValue.doubleValue;
            busiest = std::max(busiest, engine);
        }
        return std::min(100.0, busiest);
    }

    void network(SystemSample &s)
    {
        MIB_IF_TABLE2 *table = nullptr;
        // Standard counters include the filter stack. A Wi-Fi miniport's raw
        // hardware row can stay at zero even while its interface is carrying traffic.
        if (GetIfTable2(&table) != NO_ERROR)
        {
            interfaces.clear();
            elapsed.invalidate();
            s.networkDetail = "无法读取网卡计数器";
            return;
        }
        const auto ms = elapsed.isValid() ? elapsed.elapsed() : 0;
        elapsed.start();
        QHash<quint64, Bytes> next;
        quint64 received = 0, sent = 0;
        bool comparable = false;
        for (ULONG i = 0; i < table->NumEntries; ++i)
        {
            const auto &row = table->Table[i];
            if (row.OperStatus != IfOperStatusUp || !row.InterfaceAndOperStatusFlags.HardwareInterface ||
                row.InterfaceAndOperStatusFlags.FilterInterface)
                continue;
            const auto id = row.InterfaceLuid.Value;
            next.insert(id, {row.InOctets, row.OutOctets});
            const auto old = interfaces.constFind(id);
            if (old == interfaces.cend() || row.InOctets < old->in || row.OutOctets < old->out)
                continue;
            received += row.InOctets - old->in;
            sent += row.OutOctets - old->out;
            comparable = true;
        }
        FreeMibTable(table);
        interfaces.swap(next);
        if (ms > 0 && comparable)
        {
            s.download = received * 1000.0 / ms;
            s.upload = sent * 1000.0 / ms;
        }
        s.networkDetail = interfaces.isEmpty() ? "无活动物理网卡" : "活动物理网卡合计";
    }
};

SystemSampler::SystemSampler() : d(std::make_unique<Data>())
{
}
SystemSampler::~SystemSampler() = default;

SystemSample SystemSampler::read()
{
    SystemSample sample;
    sample.warmingUp = d->first;
    FILETIME idle, kernel, user;
    const bool collected = d->query && PdhCollectQueryData(d->query) == ERROR_SUCCESS;
    if (GetActiveProcessorGroupCount() > 1)
    {
        PDH_FMT_COUNTERVALUE usage{};
        if (!d->first && collected && d->allProcessors &&
            PdhGetFormattedCounterValue(d->allProcessors, PDH_FMT_DOUBLE, nullptr, &usage) == ERROR_SUCCESS &&
            (usage.CStatus == PDH_CSTATUS_NEW_DATA || usage.CStatus == PDH_CSTATUS_VALID_DATA))
            sample.cpu = std::clamp(usage.doubleValue, 0.0, 100.0);
    }
    else if (GetSystemTimes(&idle, &kernel, &user))
    {
        const auto total = ticks(kernel) + ticks(user), idleTicks = ticks(idle);
        if (d->previousTotal && total > d->previousTotal && idleTicks >= d->previousIdle)
            sample.cpu = std::clamp(100.0 * (1.0 - double(idleTicks - d->previousIdle) / (total - d->previousTotal)),
                                    0.0, 100.0);
        d->previousTotal = total;
        d->previousIdle = idleTicks;
    }
    MEMORYSTATUSEX mem{sizeof(mem)};
    if (GlobalMemoryStatusEx(&mem) && mem.ullTotalPhys)
    {
        sample.totalBytes = mem.ullTotalPhys;
        sample.usedBytes = mem.ullTotalPhys - mem.ullAvailPhys;
        sample.memory = 100.0 * sample.usedBytes / sample.totalBytes;
    }
    d->network(sample);
    if (collected)
        sample.gpu = d->gpuUsage();
    d->first = false;
    return sample;
}

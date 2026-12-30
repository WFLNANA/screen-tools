#include "systemsampler.h"
#include <winsock2.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <dxgi.h>
#include <winternl.h>
#include <d3dkmthk.h>
#include <QSet>
#include <QDir>
#include <QSettings>
#include <QStorageInfo>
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

// Optional telemetry for the first NVIDIA adapter. Only load the system driver,
// and pair each successful init with shutdown on the sampling thread.
class NvidiaSensors
{
    using Device = void *;
    using Simple = int (*)(Device, unsigned *);
    using Indexed = int (*)(Device, unsigned, unsigned *);
    HMODULE library = nullptr;
    Device device = nullptr;
    QString name;
    int (*shutdownDriver)() = nullptr;
    Indexed temperature = nullptr, clock = nullptr;
    Simple power = nullptr, fan = nullptr;

    template <class T> T resolve(const char *name) const { return reinterpret_cast<T>(GetProcAddress(library, name)); }

  public:
    NvidiaSensors(const NvidiaSensors &) = delete;
    NvidiaSensors &operator=(const NvidiaSensors &) = delete;

    NvidiaSensors()
    {
        library = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library)
            return;
        auto init = resolve<int (*)()>("nvmlInit_v2");
        auto stop = resolve<int (*)()>("nvmlShutdown");
        auto get = resolve<int (*)(unsigned, Device *)>("nvmlDeviceGetHandleByIndex_v2");
        if (!init || !stop || !get || init() != 0)
            return;
        shutdownDriver = stop;
        if (get(0, &device) != 0)
            return;
        auto getName = resolve<int (*)(Device, char *, unsigned)>("nvmlDeviceGetName");
        char model[128]{};
        name = getName && getName(device, model, sizeof(model)) == 0 ? QString::fromUtf8(model)
                                                                     : QStringLiteral("NVIDIA GPU 0");
        temperature = resolve<Indexed>("nvmlDeviceGetTemperature");
        clock = resolve<Indexed>("nvmlDeviceGetClockInfo");
        fan = resolve<Simple>("nvmlDeviceGetFanSpeed");
        power = resolve<Simple>("nvmlDeviceGetPowerUsage");
    }
    ~NvidiaSensors()
    {
        if (shutdownDriver)
            shutdownDriver();
        if (library)
            FreeLibrary(library);
    }
    void read(SystemSample &s) const
    {
        s.gpuSensorsRequested = true;
        s.sensorName = name;
        unsigned value = 0;
        if (temperature && temperature(device, 0, &value) == 0)
            s.temperature = value;
        if (clock && clock(device, 0, &value) == 0)
            s.gpuMHz = value;
        if (fan && fan(device, &value) == 0)
            s.fan = value;
        if (power && power(device, &value) == 0)
            s.watts = value / 1000.;
    }
};

// Indirect-display drivers can mirror the rendering GPU's name and VRAM.
bool displayOnly(LUID id)
{
    D3DKMT_OPENADAPTERFROMLUID adapter{};
    adapter.AdapterLuid = id;
    if (D3DKMTOpenAdapterFromLuid(&adapter) < 0)
        return false;
    D3DKMT_ADAPTERTYPE type{};
    D3DKMT_QUERYADAPTERINFO query{};
    query.hAdapter = adapter.hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    const bool valid = D3DKMTQueryAdapterInfo(&query) >= 0;
    D3DKMT_CLOSEADAPTER close{adapter.hAdapter};
    D3DKMTCloseAdapter(&close);
    return valid && (type.IndirectDisplayDevice || !type.RenderSupported || type.SoftwareDevice);
}

SystemSample machine()
{
    SystemSample h;
    QSettings processor(R"(HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System\CentralProcessor\0)",
                        QSettings::NativeFormat);
    h.cpuName = processor.value("ProcessorNameString").toString().simplified();
    h.threads = int(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
    QByteArray data(size, Qt::Uninitialized);
    auto entry = [&](DWORD i) { return reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(data.data() + i); };
    if (size && GetLogicalProcessorInformationEx(RelationProcessorCore, entry(0), &size))
        for (DWORD i = 0; i < size && entry(i)->Size; i += entry(i)->Size)
            ++h.cores;
    IDXGIFactory1 *factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    {
        QStringList names;
        QSet<quint64> seen;
        IDXGIAdapter1 *card = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &card) == S_OK; ++i)
        {
            DXGI_ADAPTER_DESC1 info{};
            if (SUCCEEDED(card->GetDesc1(&info)) && !(info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
            {
                const auto id = info.AdapterLuid;
                const auto key = (quint64(DWORD(id.HighPart)) << 32) | id.LowPart;
                if (!seen.contains(key) && !displayOnly(id))
                {
                    seen.insert(key);
                    names << QString::fromWCharArray(info.Description);
                    h.dedicatedCapacity += info.DedicatedVideoMemory;
                }
            }
            card->Release();
        }
        factory->Release();
        h.gpuName = names.join("  /  ");
    }
    h.drive = QDir::toNativeSeparators(QStorageInfo::root().rootPath());
    return h;
}

double counterValue(PDH_HCOUNTER counter)
{
    PDH_FMT_COUNTERVALUE v{};
    if (counter &&
        PdhGetFormattedCounterValue(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) == ERROR_SUCCESS &&
        (v.CStatus == PDH_CSTATUS_NEW_DATA || v.CStatus == PDH_CSTATUS_VALID_DATA))
        return v.doubleValue;
    return -1;
}

} // namespace

struct SystemSampler::Data
{
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER engines = nullptr, allProcessors = nullptr;
    PDH_HCOUNTER cpuClock = nullptr, diskRead = nullptr, diskWrite = nullptr, diskIdle = nullptr;
    PDH_HCOUNTER dedicated = nullptr, shared = nullptr;
    SystemSample hardware;
    bool detailsActive = false, hardwareLoaded = false;
    std::unique_ptr<NvidiaSensors> sensors;
    QByteArray buffer;
    quint64 previousIdle = 0, previousTotal = 0;
    QHash<quint64, Bytes> interfaces;
    QElapsedTimer elapsed;
    const bool multipleGroups = GetActiveProcessorGroupCount() > 1;
    bool first = true, graphicsActive = false, queryAttempted = false;

    void setGraphics(bool enabled)
    {
        // The GPU wildcard enumerates engines for every process. Quick mode and
        // the default taskbar only need GetSystemTimes, memory and network data.
        if (!queryAttempted && (enabled || multipleGroups))
        {
            queryAttempted = true;
            if (PdhOpenQueryW(nullptr, 0, &query) == ERROR_SUCCESS && multipleGroups)
                PdhAddEnglishCounterW(query, L"\\Processor Information(_Total)\\% Processor Time", 0, &allProcessors);
        }
        if (enabled == graphicsActive)
            return;
        graphicsActive = enabled;
        if (enabled && query)
            PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &engines);
        else if (engines)
        {
            PdhRemoveCounter(engines);
            engines = nullptr;
            buffer = {};
        }
    }

    void setDetails(bool enabled)
    {
        if (detailsActive == enabled)
            return;
        detailsActive = enabled;
        if (enabled && !hardwareLoaded)
        {
            hardware = machine();
            hardwareLoaded = true;
        }
        if (!query)
            return;
        if (enabled)
        {
            PdhAddEnglishCounterW(query, L"\\Processor Information(_Total)\\Processor Frequency", 0, &cpuClock);
            PdhAddEnglishCounterW(query, L"\\PhysicalDisk(_Total)\\Disk Read Bytes/sec", 0, &diskRead);
            PdhAddEnglishCounterW(query, L"\\PhysicalDisk(_Total)\\Disk Write Bytes/sec", 0, &diskWrite);
            PdhAddEnglishCounterW(query, L"\\PhysicalDisk(_Total)\\% Idle Time", 0, &diskIdle);
            PdhAddEnglishCounterW(query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &dedicated);
            PdhAddEnglishCounterW(query, L"\\GPU Adapter Memory(*)\\Shared Usage", 0, &shared);
        }
        else
        {
            for (auto *slot : {&cpuClock, &diskRead, &diskWrite, &diskIdle, &dedicated, &shared})
                if (*slot)
                {
                    PdhRemoveCounter(*slot);
                    *slot = nullptr;
                }
        }
    }
    ~Data()
    {
        if (query)
            PdhCloseQuery(query);
    }

    template <class Visitor> void counters(PDH_HCOUNTER counter, Visitor visit)
    {
        if (!counter)
            return;
        DWORD bytes = DWORD(buffer.size()), count = 0;
        auto items = [&] { return reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data()); };
        auto collect = [&] {
            return PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count,
                                                buffer.isEmpty() ? nullptr : items());
        };
        auto status = collect();
        if (status == PDH_MORE_DATA)
        {
            buffer.resize(bytes);
            status = collect();
        }
        if (status != ERROR_SUCCESS)
            return;
        for (DWORD i = 0; i < count; ++i)
        {
            const auto &item = items()[i];
            if (item.FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && item.FmtValue.CStatus != PDH_CSTATUS_NEW_DATA)
                continue;
            visit(QStringView(item.szName), item.FmtValue.doubleValue);
        }
    }

    double adapterTotal(PDH_HCOUNTER counter)
    {
        double sum = -1;
        counters(counter, [&](QStringView name, double bytes) {
            if (name.startsWith(u"luid_", Qt::CaseInsensitive))
                sum = std::max(0., sum) + bytes;
        });
        return sum;
    }

    void gpuUsage(SystemSample &s)
    {
        // Combine processes per physical engine before taking each maximum.
        // All views refer to this call's PDH buffer and expire before its next use.
        QHash<QStringView, double> totals;
        counters(engines, [&](QStringView name, double value) {
            const auto luid = name.indexOf(u"_luid_"), type = name.indexOf(u"_engtype_");
            if (luid < 0 || type <= luid)
                return;
            auto &engine = totals[name.mid(luid, type - luid)];
            engine = std::min(100., engine + value);
            s.gpu = std::max(s.gpu, engine);
            const auto kind = name.mid(type + 9);
            if (kind.startsWith(u"3D"))
                s.gpu3d = std::max(s.gpu3d, engine);
            if (kind.startsWith(u"VideoEncode"))
                s.gpuEncode = std::max(s.gpuEncode, engine);
            if (kind.startsWith(u"VideoDecode"))
                s.gpuDecode = std::max(s.gpuDecode, engine);
        });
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
        QStringList adapters;
        for (ULONG i = 0; i < table->NumEntries; ++i)
        {
            const auto &row = table->Table[i];
            if (row.OperStatus != IfOperStatusUp || !row.InterfaceAndOperStatusFlags.HardwareInterface ||
                row.InterfaceAndOperStatusFlags.FilterInterface)
                continue;
            if (detailsActive)
                adapters << QString::fromWCharArray(row.Description);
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
        s.adapters = adapters.join("  /  ");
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

SystemSample SystemSampler::read(Mode mode)
{
    const bool details = mode >= Mode::Desktop;
    const bool graphicsPrimed = d->graphicsActive;
    d->setGraphics(mode >= Mode::Graphics);
    const bool primed = d->detailsActive;
    d->setDetails(details);
    SystemSample sample = details ? d->hardware : SystemSample{};
    sample.warmingUp = d->first;
    sample.gpuPending = !graphicsPrimed || !d->graphicsActive;
    FILETIME idle, kernel, user;
    const bool collected = d->query && PdhCollectQueryData(d->query) == ERROR_SUCCESS;
    if (d->multipleGroups)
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
    if (collected && !sample.gpuPending)
        d->gpuUsage(sample);
    if (collected && details)
    {
        sample.cpuMHz = counterValue(d->cpuClock);
        sample.gpuDedicated = d->adapterTotal(d->dedicated);
        sample.gpuShared = d->adapterTotal(d->shared);
        if (primed)
        {
            sample.diskRead = counterValue(d->diskRead);
            sample.diskWrite = counterValue(d->diskWrite);
            const double idleTime = counterValue(d->diskIdle);
            if (idleTime >= 0)
                sample.diskBusy = std::clamp(100. - idleTime, 0., 100.);
        }
    }
    // GPU utilization and memory come from PDH. Only the optional hardware readings need NVML.
    if (mode == Mode::Sensors)
    {
        if (!d->sensors)
            d->sensors = std::make_unique<NvidiaSensors>();
        d->sensors->read(sample);
    }
    else
        d->sensors.reset();
    d->first = false;
    if (!details)
        return sample;
    sample.uptime = GetTickCount64() / 1000.;
    SYSTEM_POWER_STATUS power{};
    if (GetSystemPowerStatus(&power))
    {
        if (power.BatteryLifePercent <= 100 && !(power.BatteryFlag & 128))
            sample.battery = power.BatteryLifePercent;
        if (power.ACLineStatus != 255)
            sample.power = power.ACLineStatus ? "外接电源" : "电池供电";
    }
    ULARGE_INTEGER free{}, total{};
    if (!sample.drive.isEmpty() &&
        GetDiskFreeSpaceExW(reinterpret_cast<LPCWSTR>(sample.drive.utf16()), nullptr, &total, &free))
    {
        sample.driveTotal = double(total.QuadPart);
        sample.driveFree = double(free.QuadPart);
    }
    return sample;
}

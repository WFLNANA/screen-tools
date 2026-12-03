#include "audio.h"
#include <algorithm>
#include <audioclient.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <windows.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
qint64 clock100ns()
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (t.QuadPart / f.QuadPart) * 10000000 + (t.QuadPart % f.QuadPart) * 10000000 / f.QuadPart;
}
static void check(HRESULT hr, const char *context)
{
    if (FAILED(hr))
        throw QString("%1 (0x%2)").arg(QString::fromUtf8(context)).arg(quint32(hr), 8, 16, QChar('0'));
}
static AudioFormat describe(const WAVEFORMATEX *w)
{
    bool pcm = w->wFormatTag == WAVE_FORMAT_PCM, flt = w->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
    if (w->wFormatTag == WAVE_FORMAT_EXTENSIBLE && w->cbSize >= 22)
    {
        auto *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(w);
        pcm = ext->SubFormat == KSDATAFORMAT_SUBTYPE_PCM;
        flt = ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    }
    QString fmt;
    if (flt && w->wBitsPerSample == 32)
        fmt = "f32le";
    if (pcm)
    {
        switch (w->wBitsPerSample)
        {
        case 16:
            fmt = "s16le";
            break;
        case 24:
            fmt = "s24le";
            break;
        case 32:
            fmt = "s32le";
            break;
        }
    }
    if (fmt.isEmpty() || !w->nChannels || !w->nSamplesPerSec)
        throw QString("不支持此设备的采样格式");
    return {fmt, {}, int(w->nSamplesPerSec), w->nChannels};
}
AudioFormat AudioTrack::start(bool loopback, QString path, qint64 origin)
{
    playback = loopback;
    std::promise<AudioFormat> ready;
    auto result = ready.get_future();
    worker = std::thread([this, loopback, path, origin, ready = std::move(ready)]() mutable {
        HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool announced = false;
        try
        {
            check(init, "音频线程初始化失败");
            ComPtr<IMMDeviceEnumerator> enumerator;
            ComPtr<IMMDevice> device;
            ComPtr<IAudioClient> client;
            ComPtr<IAudioCaptureClient> capture;
            check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)),
                  "无法枚举音频设备");
            check(enumerator->GetDefaultAudioEndpoint(loopback ? eRender : eCapture, eConsole, &device),
                  "没有可用的默认设备");
            check(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client), "音频设备不可用");
            WAVEFORMATEX *raw = nullptr;
            check(client->GetMixFormat(&raw), "无法读取采样格式");
            std::unique_ptr<WAVEFORMATEX, decltype(&CoTaskMemFree)> w(raw, CoTaskMemFree);
            auto fmt = describe(raw);
            check(client->Initialize(AUDCLNT_SHAREMODE_SHARED, loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0, 300000, 0,
                                     raw, nullptr),
                  "无法打开声源");
            check(client->GetService(IID_PPV_ARGS(&capture)), "无法采集声音");
            QFile out(path);
            if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                throw out.errorString();
            check(client->Start(), "无法启动音频");
            ready.set_value(fmt);
            announced = true;
            const int stride = raw->nBlockAlign;
            const QByteArray zeros(65536, 0);
            qint64 frames = 0;
            auto silence = [&](qint64 count) {
                while (count > 0)
                {
                    qint64 n = qMin(count, qint64(zeros.size() / stride));
                    if (out.write(zeros.constData(), n * stride) != n * stride)
                        throw out.errorString();
                    frames += n;
                    count -= n;
                }
            };
            while (!stopRequested)
            {
                UINT32 count = 0;
                check(capture->GetNextPacketSize(&count), "音频设备已断开");
                if (!count)
                {
                    Sleep(5);
                    continue;
                }
                BYTE *data = nullptr;
                DWORD flags = 0;
                UINT64 deviceTime = 0, qpc = 0;
                check(capture->GetBuffer(&data, &count, &flags, &deviceTime, &qpc), "读取音频失败");
                qint64 next = flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR
                                  ? frames
                                  : qMax<qint64>(0, (qint64(qpc) - origin) * fmt.rate / 10000000);
                // Device clocks jitter by a few samples. Keep continuity below 2 ms.
                qint64 gap = next - frames;
                if (std::abs(gap) <= fmt.rate / 500)
                    gap = 0;
                if (gap > 0)
                    silence(gap);
                UINT32 skip = UINT32(qMin<qint64>(count, qMax<qint64>(0, -gap)));
                qint64 n = count - skip;
                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) || muted.load())
                    silence(n);
                else if (n)
                {
                    if (out.write(reinterpret_cast<char *>(data) + skip * stride, n * stride) != n * stride)
                        throw out.errorString();
                    frames += n;
                }
                check(capture->ReleaseBuffer(count), "释放音频缓冲失败");
            }
            client->Stop();
            silence(qMax<qint64>(1, (clock100ns() - origin) * fmt.rate / 10000000) - frames);
            if (!out.flush())
                throw out.errorString();
        }
        catch (const QString &e)
        {
            issue = e;
            failed.store(true);
            if (!announced)
                ready.set_value({{}, e});
        }
        if (SUCCEEDED(init))
            CoUninitialize();
    });
    return result.get();
}
QString AudioTrack::stop()
{
    stopRequested = true;
    if (worker.joinable())
        worker.join();
    return issue;
}

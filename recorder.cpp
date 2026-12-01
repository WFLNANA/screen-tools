#include "recorder.h"
#include <stdexcept>
#include <windows.h>

static double unixNow()
{
    FILETIME t;
    GetSystemTimePreciseAsFileTime(&t);
    ULARGE_INTEGER v;
    v.LowPart = t.dwLowDateTime;
    v.HighPart = t.dwHighDateTime;
    return (v.QuadPart - 116444736000000000ULL) / 10000000.;
}
Recorder::Recorder(QObject *p) : QObject(p), ffmpeg(QCoreApplication::applicationDirPath() + "/ffmpeg.exe")
{
    auto *health = new QTimer(this);
    connect(health, &QTimer::timeout, this, [this] {
        if (!capturing())
            return;
        for (auto &t : tracks)
        {
            QString e = t->error();
            if (!e.isEmpty() && !warnings.contains(e))
            {
                warnings << e;
                if (status)
                    status("录制中 · 声源中断：" + e);
            }
        }
    });
    health->start(500);
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, this, [this] {
        if (proc.state() != QProcess::NotRunning)
        {
            warnings << "录制进程超时，已保留恢复文件";
            proc.kill();
        }
    });
    connect(&proc, &QProcess::readyReadStandardError, this, &Recorder::readLog);
    connect(&proc, &QProcess::finished, this, &Recorder::finished);
    connect(&proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            end({}, "无法启动 FFmpeg：" + proc.errorString());
    });
    job = CreateJobObjectW(nullptr, nullptr);
    if (job)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION i{};
        i.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &i, sizeof i);
    }
    connect(&proc, &QProcess::started, this, [this] {
        if (job)
        {
            HANDLE h = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(proc.processId()));
            if (h)
            {
                AssignProcessToJobObject(job, h);
                CloseHandle(h);
            }
        }
    });
}
Recorder::~Recorder()
{
    disconnect(&proc, nullptr, this, nullptr);
    if (proc.state() != QProcess::NotRunning)
    {
        proc.kill();
        proc.waitForFinished(3000);
    }
    for (auto &t : tracks)
        t->stop();
    if (job)
        CloseHandle(job);
}
void Recorder::save()
{
    QSaveFile f(dir + "/session.json");
    auto data = QJsonDocument(info).toJson();
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        throw std::runtime_error("录制恢复信息写入失败。");
}
void Recorder::launch(QStringList args)
{
    lines.clear();
    tail.clear();
    proc.setProgram(ffmpeg);
    proc.setArguments(args);
    proc.setWorkingDirectory(dir);
    proc.start();
}
void Recorder::start(QRect r, bool speaker, bool mic, const QString &output)
{
    if (live)
        return;
    if (!QFileInfo::exists(ffmpeg))
        throw std::runtime_error("缺少随工具分发的 FFmpeg。");
    if (r.width() < 2 || r.height() < 2)
        throw std::runtime_error("选区过小。");
    QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + "_" +
                    QUuid::createUuid().toString(QUuid::Id128).left(6);
    dir = QDir(output).absoluteFilePath(".desk-recordings/" + stamp);
    if (!QDir().mkpath(dir))
        throw std::runtime_error("无法创建录像目录，请选择可写位置。");
    warnings.clear();
    tracks.clear();
    firstFrame = false;
    stopping = finishing = false;
    qint64 origin = clock100ns();
    double utc = unixNow();
    info = {{"version", 1}, {"origin", utc}, {"videoOffset", 0}, {"output", "录屏_" + stamp + ".mp4"}};
    QJsonArray audio;
    for (int i = 0; i < 2; i++)
    {
        if ((i == 0 && !speaker) || (i == 1 && !mic))
            continue;
        QString file = i ? "mic.pcm" : "speaker.pcm";
        auto t = std::make_unique<AudioTrack>();
        AudioFormat f = t->start(!i, dir + "/" + file, origin);
        if (!f.error.isEmpty())
        {
            warnings << (i ? "麦克风：" : "系统声音：") + f.error;
            continue;
        }
        audio.append(QJsonObject{{"file", file}, {"format", f.format}, {"rate", f.rate}, {"channels", f.channels}});
        tracks.push_back(std::move(t));
    }
    info["audio"] = audio;
    info["videoOffset"] = unixNow() - utc;
    try
    {
        save();
    }
    catch (...)
    {
        tracks.clear();
        throw;
    }
    live = true;
    // Keep the first input wall-clock timestamp in the log to align WASAPI tracks.
    QString filters =
        "[0:v]split=2[main][clock];[clock]select='eq(n,0)',showinfo,nullsink;[main]setpts=PTS-STARTPTS,scale=w='min("
        "1920,iw)':h='min(1080,ih)':force_original_aspect_ratio=decrease,pad=ceil(iw/2)*2:ceil(ih/2)*2,setsar=1[v]";
    QStringList a = {"-hide_banner",
                     "-loglevel",
                     "info",
                     "-nostats",
                     "-copyts",
                     "-f",
                     "gdigrab",
                     "-framerate",
                     "30",
                     "-offset_x",
                     QString::number(r.x()),
                     "-offset_y",
                     QString::number(r.y()),
                     "-video_size",
                     QString("%1x%2").arg(r.width()).arg(r.height()),
                     "-i",
                     "desktop",
                     "-filter_complex",
                     filters,
                     "-map",
                     "[v]",
                     "-an",
                     "-c:v",
                     "libx264",
                     "-preset",
                     "ultrafast",
                     "-tune",
                     "zerolatency",
                     "-crf",
                     "22",
                     "-pix_fmt",
                     "yuv420p",
                     "-fps_mode",
                     "vfr",
                     "-cluster_time_limit",
                     "1000",
                     "-flush_packets",
                     "1",
                     "-f",
                     "matroska",
                     "-n",
                     "video.mkv"};
    launch(a);
    deadline.start(15000);
    if (status)
        status(warnings.isEmpty() ? "正在准备录屏…" : warnings.join("；"));
}
void Recorder::readLog()
{
    QByteArray chunk = proc.readAllStandardError();
    tail = (tail + chunk).right(1800);
    lines += chunk;
    while (lines.contains('\n'))
    {
        auto i = lines.indexOf('\n');
        QByteArray line = lines.left(i);
        lines.remove(0, i + 1);
        if (firstFrame || finishing || !line.contains("showinfo") || !line.contains("pts_time:"))
            continue;
        static const QRegularExpression re(R"(\bpts:\s*([0-9]+))");
        auto match = re.match(QString::fromUtf8(line));
        if (!match.hasMatch())
            continue;
        // gdigrab time base is 1/1000000. Use integer PTS, as pts_time is rounded.
        double delta = match.captured(1).toLongLong() / 1000000. - info["origin"].toDouble();
        if (delta >= 0 && delta < 60)
            info["videoOffset"] = delta;
        try
        {
            save();
        }
        catch (const std::exception &)
        {
            warnings << "无法更新首帧时间";
        }
        firstFrame = true;
        if (!stopping)
            deadline.stop();
        if (status)
            status("录制中" + (warnings.isEmpty() ? QString() : " · " + warnings.join("；")));
    }
    if (lines.size() > 10000)
        lines = lines.right(5000);
}
void Recorder::stop()
{
    if (!capturing())
        return;
    stopping = true;
    if (status)
        status("正在保存录屏…");
    proc.write("q\n");
    deadline.start(10000);
}
void Recorder::finished(int code, QProcess::ExitStatus how)
{
    deadline.stop();
    readLog();
    if (!live)
        return;
    if (finishing)
    {
        QString out = QFileInfo(dir).dir().absolutePath() + "/../" + info["output"].toString();
        QString tmp = dir + "/export.mp4";
        if (code || how != QProcess::NormalExit || !QFileInfo(tmp).size() || !QFile::rename(tmp, out))
        {
            end({}, "导出失败，已保留恢复文件。\n" + QString::fromUtf8(tail));
            return;
        }
        QString final = QFileInfo(out).absoluteFilePath();
        // Delete only known session files after publication.
        for (QString n : QStringList{"session.json", "mic.pcm", "speaker.pcm", "video.mkv"})
            QFile::remove(dir + "/" + n);
        QDir().rmdir(dir);
        end(final, warnings.join("；"));
        return;
    }
    for (auto &t : tracks)
    {
        QString e = t->stop();
        if (!e.isEmpty())
            warnings << e;
    }
    tracks.clear();
    if (code || how != QProcess::NormalExit || !firstFrame || !QFileInfo(dir + "/video.mkv").size())
    {
        end({}, "录屏中断，已有数据保存在 " + dir + "\n" + QString::fromUtf8(tail));
        return;
    }
    mux();
}
void Recorder::recover(QString session)
{
    if (live)
        return;
    QFile f(session + "/session.json");
    if (!f.open(QIODevice::ReadOnly))
        throw std::runtime_error("找不到恢复记录。");
    info = QJsonDocument::fromJson(f.readAll()).object();
    QString name = info["output"].toString();
    if (info["version"] != 1 || name != QFileInfo(name).fileName() || !name.endsWith(".mp4") ||
        !QFileInfo(session + "/video.mkv").size())
        throw std::runtime_error("录制数据不完整。");
    dir = session;
    live = true;
    warnings.clear();
    mux();
}
void Recorder::mux()
{
    finishing = true;
    if (status)
        status("正在生成 MP4…");
    // Read the video packet timestamps, including from unfinalized MKV clusters.
    QProcess probe;
    probe.setWorkingDirectory(dir);
    probe.start(ffmpeg, {"-hide_banner", "-loglevel", "error", "-i", "video.mkv", "-map", "0:v:0", "-c", "copy",
                         "-progress", "pipe:1", "-f", "null", "-"});
    if (!probe.waitForFinished(120000) || probe.exitCode() != 0)
    {
        end({}, "无法读取视频时间轴，已保留恢复文件。");
        return;
    }
    qint64 lastUs = 0;
    for (auto line : probe.readAllStandardOutput().split('\n'))
        if (line.startsWith("out_time_us="))
            lastUs = qMax(lastUs, line.mid(12).trimmed().toLongLong());
    double seconds = qMax<qint64>(1, lastUs) / 1000000. + 1.0 / 30;
    QStringList a = {"-hide_banner", "-loglevel", "error", "-y", "-i", "video.mkv"};
    int inputs = 0;
    for (auto value : info["audio"].toArray())
    {
        auto e = value.toObject();
        QString file = e["file"].toString();
        if ((file != "mic.pcm" && file != "speaker.pcm") || !QFileInfo(dir + "/" + file).size())
            continue;
        a << "-f" << e["format"].toString() << "-ar" << QString::number(e["rate"].toInt()) << "-ac"
          << QString::number(e["channels"].toInt()) << "-ss" << QString::number(info["videoOffset"].toDouble(), 'f', 6)
          << "-i" << file;
        inputs++;
    }
    if (inputs)
    {
        QString filter;
        for (int i = 1; i <= inputs; i++)
            filter += QString("[%1:a]aformat=sample_rates=48000:channel_layouts=stereo[a%1];").arg(i);
        filter += inputs == 2 ? "[a1][a2]amix=inputs=2:duration=longest," : "[a1]";
        const auto duration = QString::number(seconds, 'f', 6);
        filter += "apad=whole_dur=" + duration + ",atrim=duration=" + duration + "[a]";
        a << "-filter_complex" << filter << "-map" << "0:v:0" << "-map" << "[a]" << "-c:a" << "aac" << "-b:a" << "160k";
    }
    else
        a << "-map" << "0:v:0" << "-an";
    a << "-c:v" << "copy" << "-movflags" << "+faststart" << "export.mp4";
    launch(a);
}
void Recorder::end(QString path, QString msg)
{
    deadline.stop();
    for (auto &t : tracks)
        t->stop();
    tracks.clear();
    live = firstFrame = finishing = stopping = false;
    if (done)
        done(path, msg);
}

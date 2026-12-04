#include "recorder.h"
#include "recordresolution.h"
#include <limits>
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
    durationTimer.setSingleShot(true);
    durationTimer.setTimerType(Qt::PreciseTimer);
    connect(&durationTimer, &QTimer::timeout, this, &Recorder::checkRecordingLimit);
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
void Recorder::start(QRect r, bool speaker, bool mic, const QString &output, const QString &resolution,
                     qint64 durationMs, const QList<QRect> &masks)
{
    if (live)
        return;
    if (!QFileInfo::exists(ffmpeg))
        throw std::runtime_error("缺少随工具分发的 FFmpeg。");
    if (r.width() < 2 || r.height() < 2)
        throw std::runtime_error("选区过小。");
    QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + "_" +
                    QUuid::createUuid().toString(QUuid::Id128).left(6);
    sessionRoot = QDir(output).absoluteFilePath(".desk-recordings/" + stamp);
    outputName = "录屏_" + stamp + ".mp4";
    region = r;
    videoFilter.clear();
    if (!masks.isEmpty())
    {
        // Mask pixels at their original coordinates, before scaling or chroma subsampling.
        videoFilter = QStringLiteral("format=bgra,");
        for (const auto &mask : masks)
            videoFilter += QStringLiteral("drawbox=x=%1:y=%2:w=%3:h=%4:color=black:t=fill,")
                .arg(mask.x()).arg(mask.y()).arg(mask.width()).arg(mask.height());
    }
    videoFilter += recordResolution(resolution).encoderFilter(r.size());
    useSpeaker = speaker;
    useMic = mic;
    speakerMuted = micMuted = includeAudio = false;
    warnings.clear();
    segments.clear();
    recordingLimitMs = qMax(qint64(0), durationMs);
    recordedMs = 0;
    stoppedAtLimit = false;
    pauseRequested = resumePending = recovering = joining = stopping = false;
    startSegment();
}
void Recorder::startSegment()
{
    segmentIndex = segments.size();
    dir = segmentIndex == 0 ? sessionRoot : sessionRoot + QString("/take-%1").arg(segmentIndex, 6, 10, QChar('0'));
    if (!QDir().mkpath(dir))
        throw std::runtime_error("无法创建录像目录，请选择可写位置。");
    segments.append(dir);
    const QRect r = region;
    tracks.clear();
    firstFrame = false;
    closingSegment = finishing = false;
    segmentOrigin100ns = clock100ns();
    double utc = unixNow();
    info = {{"version", 1}, {"origin", utc}, {"videoOffset", 0}, {"output", outputName}};
    QJsonArray audio;
    for (int i = 0; i < 2; i++)
    {
        if ((i == 0 && !useSpeaker) || (i == 1 && !useMic))
            continue;
        QString file = i ? "mic.pcm" : "speaker.pcm";
        auto t = std::make_unique<AudioTrack>();
        t->setMuted(i ? micMuted : speakerMuted);
        AudioFormat f = t->start(!i, dir + "/" + file, segmentOrigin100ns);
        if (!f.error.isEmpty())
        {
            warnings << (i ? "麦克风：" : "系统声音：") + f.error;
            continue;
        }
        audio.append(QJsonObject{{"file", file}, {"format", f.format}, {"rate", f.rate}, {"channels", f.channels}});
        tracks.push_back(std::move(t));
    }
    info["audio"] = audio;
    if (segmentIndex == 0)
    {
        includeAudio = !audio.isEmpty();
        if (!includeAudio)
            useSpeaker = useMic = false;
    }
    info["includeAudio"] = includeAudio;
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
    const QString filters = QStringLiteral(
        "[0:v]split=2[main][clock];[clock]select='eq(n,0)',showinfo,nullsink;[main]setpts=PTS-STARTPTS,"
        "%1[v]").arg(videoFilter);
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
        const bool validOffset = delta >= 0 && delta < 60;
        if (validOffset)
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
        if (!closingSegment)
        {
            deadline.stop();
            // FFmpeg can buffer early frames before reporting the first one.
            if (validOffset)
                recordedMs += qMax(qint64(0), (clock100ns() - segmentOrigin100ns) / 10000 - qRound64(delta * 1000));
            activeTime.start();
            checkRecordingLimit();
            if (status && !stopping)
                status("录制中" + (warnings.isEmpty() ? QString() : " · " + warnings.join("；")));
        }
    }
    if (lines.size() > 10000)
        lines = lines.right(5000);
}
void Recorder::checkRecordingLimit()
{
    if (!recordingLimitMs || !activeTime.isValid() || !capturing())
        return;
    const auto remaining = recordingLimitMs - elapsedMs();
    if (remaining > 0)
    {
        durationTimer.start(int(qMin(remaining, qint64(std::numeric_limits<int>::max()))));
        return;
    }
    stoppedAtLimit = true;
    stop();
}
void Recorder::stopRecordingClock()
{
    recordedMs = elapsedMs();
    activeTime.invalidate();
    durationTimer.stop();
}
void Recorder::stop()
{
    if (!capturing())
        return;
    stopping = true;
    stopRecordingClock();
    resumePending = false;
    if (status)
        status("正在保存录屏…");
    if (!closingSegment)
        closeSegment();
    else if (!finishing && proc.state() == QProcess::NotRunning)
        joinSegments();
}
void Recorder::closeSegment()
{
    closingSegment = true;
    proc.write("q\n");
    deadline.start(10000);
}
void Recorder::setPaused(bool pause)
{
    if (!capturing())
        return;
    if (pause && ready())
    {
        checkRecordingLimit();
        if (!capturing())
            return;
        stopRecordingClock();
        pauseRequested = true;
        closeSegment();
        if (status)
            status("已暂停");
    }
    else if (!pause && pauseRequested && !resumePending)
    {
        if (finishing || proc.state() != QProcess::NotRunning)
        {
            resumePending = true;
            if (status)
                status("正在继续…");
        }
        else
        {
            pauseRequested = false;
            startSegment();
        }
    }
}
void Recorder::setSources(bool speaker, bool microphone)
{
    speakerMuted = !speaker;
    micMuted = !microphone;
    for (const auto &track : tracks)
        track->setMuted(track->systemAudio() ? speakerMuted : micMuted);
}
void Recorder::finished(int code, QProcess::ExitStatus how)
{
    deadline.stop();
    readLog();
    if (!live)
        return;
    if (joining)
    {
        if (code || how != QProcess::NormalExit)
            end({}, "合并录像失败，已保留恢复文件。\n" + QString::fromUtf8(tail));
        else
            publish(sessionRoot + "/joined.mp4");
        return;
    }
    if (finishing)
    {
        if (code || how != QProcess::NormalExit || !QFileInfo(dir + "/export.mp4").size() ||
            !QFile::rename(dir + "/export.mp4", dir + "/clip.mp4"))
            end({}, "导出失败，已保留恢复文件。\n" + QString::fromUtf8(tail));
        else
            completeSegment();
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
    sessionRoot = QDir(session).absolutePath();
    outputName = name;
    segments = {sessionRoot};
    for (const QString &sub : QDir(sessionRoot).entryList({"take-*"}, QDir::Dirs | QDir::NoSymLinks, QDir::Name))
        if (QRegularExpression("^take-[0-9]{6}$").match(sub).hasMatch())
            segments.append(sessionRoot + "/" + sub);
    segmentIndex = 0;
    joining = finishing = stopping = pauseRequested = resumePending = false;
    recordingLimitMs = recordedMs = 0;
    stoppedAtLimit = false;
    recovering = true;
    live = true;
    warnings.clear();
    recoverNext();
}
void Recorder::recoverNext()
{
    while (segmentIndex < segments.size())
    {
        dir = segments[segmentIndex];
        if (QFileInfo(dir + "/clip.mp4").size() > 0)
        {
            ++segmentIndex;
            continue;
        }
        if (QFileInfo(dir + "/video.mkv").size() == 0 && segmentIndex == segments.size() - 1 && segmentIndex > 0)
        {
            // A crash immediately after Resume can leave an empty final take.
            segments.removeLast();
            break;
        }
        QFile meta(dir + "/session.json");
        if (!meta.open(QIODevice::ReadOnly))
        {
            end({}, "分段恢复信息不可读。");
            return;
        }
        info = QJsonDocument::fromJson(meta.readAll()).object();
        if (info["version"] != 1 || info["output"].toString() != outputName)
        {
            end({}, "分段恢复信息不匹配。");
            return;
        }
        mux();
        return;
    }
    joinSegments();
}
void Recorder::completeSegment()
{
    finishing = false;
    if (recovering)
    {
        ++segmentIndex;
        recoverNext();
        return;
    }
    if (stopping || !pauseRequested)
    {
        joinSegments();
        return;
    }
    if (resumePending)
    {
        resumePending = pauseRequested = false;
        try
        {
            startSegment();
        }
        catch (const std::exception &e)
        {
            end({}, QString::fromUtf8(e.what()) + "，可从面板恢复录像。");
        }
    }
    else if (status)
        status("已暂停");
}
void Recorder::joinSegments()
{
    joining = true;
    if (status)
        status("正在保存录屏…");
    if (segments.size() == 1)
    {
        publish(sessionRoot + "/clip.mp4");
        return;
    }
    dir = sessionRoot;
    QSaveFile manifest(sessionRoot + "/clips.txt");
    QByteArray list;
    for (const auto &part : segments)
        list += "file '" + QDir(sessionRoot).relativeFilePath(part + "/clip.mp4").toUtf8() + "'\n";
    if (!manifest.open(QIODevice::WriteOnly) || manifest.write(list) != list.size() || !manifest.commit())
    {
        end({}, "无法写入合并列表，可从面板恢复录像。");
        return;
    }
    QStringList args = {"-hide_banner", "-loglevel", "error", "-y", "-f", "concat", "-safe", "1", "-i", "clips.txt",
                        "-c", "copy", "-movflags", "+faststart"};
    if (stoppedAtLimit)
        args << "-t" << QString::number(recordingLimitMs / 1000.0, 'f', 3);
    args << "joined.mp4";
    launch(args);
}
void Recorder::publish(QString file)
{
    const QString output = QDir(sessionRoot + "/../..").absoluteFilePath(outputName);
    if (!QFileInfo(file).size() || !QFile::rename(file, output))
    {
        end({}, "无法发布 MP4，分段仍可恢复。");
        return;
    }
    for (auto i = segments.crbegin(); i != segments.crend(); ++i)
    {
        for (auto n : {"session.json", "mic.pcm", "speaker.pcm", "video.mkv", "clip.mp4", "clips.txt"})
            QFile::remove(*i + "/" + n);
        QDir().rmdir(*i);
    }
    end(QDir::cleanPath(output), warnings.join("；"));
}
void Recorder::mux()
{
    finishing = true;
    if (status && !pauseRequested)
        status("正在生成 MP4…");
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
    const bool preserveAudio = info["includeAudio"].toBool();
    QString duration;
    if (inputs || preserveAudio || recovering)
    {
        // Audio needs the end of the last video packet. Recovery also checks that
        // the packet stream is readable, including from unfinalized MKV clusters.
        QProcess probe;
        probe.setWorkingDirectory(dir);
        probe.start(ffmpeg, {"-hide_banner", "-loglevel", "error", "-i", "video.mkv", "-map", "0:v:0", "-c", "copy",
                             "-progress", "pipe:1", "-f", "null", "-"});
        if (!probe.waitForFinished(120000) || probe.exitStatus() != QProcess::NormalExit || probe.exitCode() != 0)
        {
            end({}, "无法读取视频时间轴，已保留恢复文件。");
            return;
        }
        qint64 lastUs = 0;
        for (const auto &line : probe.readAllStandardOutput().split('\n'))
            if (line.startsWith("out_time_us="))
                lastUs = qMax(lastUs, line.mid(12).trimmed().toLongLong());
        duration = QString::number(qMax<qint64>(1, lastUs) / 1000000., 'f', 6);
    }
    if (inputs)
    {
        QString filter;
        for (int i = 1; i <= inputs; i++)
            filter += QString("[%1:a]aformat=sample_rates=48000:channel_layouts=stereo[a%1];").arg(i);
        filter += inputs == 2 ? "[a1][a2]amix=inputs=2:duration=longest," : "[a1]";
        filter += "apad=whole_dur=" + duration + ",atrim=duration=" + duration + "[a]";
        a << "-filter_complex" << filter << "-map" << "0:v:0" << "-map" << "[a]" << "-c:a" << "aac" << "-b:a" << "160k";
    }
    else if (preserveAudio)
    {
        // Keep the same stream layout after a device disappears between takes.
        a << "-f" << "lavfi" << "-i" << "anullsrc=r=48000:cl=stereo" << "-t" << duration
          << "-map" << "0:v:0" << "-map" << "1:a" << "-c:a" << "aac" << "-b:a" << "160k";
    }
    else
        a << "-map" << "0:v:0" << "-an";
    if (stoppedAtLimit && segments.size() == 1)
        a << "-t" << QString::number(recordingLimitMs / 1000.0, 'f', 3);
    a << "-c:v" << "copy" << "-movflags" << "+faststart" << "export.mp4";
    launch(a);
}
void Recorder::end(QString path, QString msg)
{
    deadline.stop();
    stopRecordingClock();
    for (auto &t : tracks)
        t->stop();
    tracks.clear();
    live = firstFrame = finishing = stopping = closingSegment = pauseRequested = resumePending = joining = recovering =
        false;
    if (done)
        done(path, msg);
}

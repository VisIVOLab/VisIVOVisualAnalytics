#include "ClusterConnection.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpServer>
#include <QUrl>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace {
// The options every ssh here runs with: never prompt (BatchMode), and notice a
// dead connection within about a minute.
QStringList sshOptions()
{
    return { u"-o"_s, u"BatchMode=yes"_s, u"-o"_s, u"ConnectTimeout=20"_s,
             u"-o"_s, u"ServerAliveInterval=15"_s, u"-o"_s, u"ServerAliveCountMax=4"_s };
}

QString profileKey(const QString &name)
{
    return QString::fromLatin1(
            QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}
}  // namespace

// ── Pure helpers ──────────────────────────────────────────────────────────────

ClusterConnection::LaunchInfo ClusterConnection::parseLauncherOutput(const QString &output)
{
    LaunchInfo info;
    const auto first = [&output](const QString &pattern) {
        const auto m = QRegularExpression(pattern).match(output);
        return m.hasMatch() ? m.captured(1) : QString();
    };
    info.jobId = first(u"Job ID:\\s+([0-9]+)"_s);
    info.node = first(u"Compute node:\\s+(\\S+)"_s);
    info.port = first(u"\\bPort:\\s+([0-9]+)"_s).toInt();
    info.token = first(u"Token:\\s+(\\S+)"_s);
    return info;
}

QString ClusterConnection::remoteCommandLine(const QStringList &args)
{
    QStringList quoted;
    for (QString a : args)
        quoted << u"'"_s + a.replace(u"'"_s, u"'\\''"_s) + u"'"_s;
    return quoted.join(u' ');
}

int ClusterConnection::chooseLocalPort(int start, int avoid, const std::function<bool(int)> &isFree)
{
    for (int port = start; port < start + 64 && port < 65536; ++port)
        if (port != avoid && isFree(port))
            return port;
    return 0;
}

bool ClusterConnection::portIsFree(int port)
{
    QTcpServer probe;
    return probe.listen(QHostAddress::LocalHost, static_cast<quint16>(port));
}

QString ClusterConnection::redacted(const QString &line)
{
    static const QRegularExpression token(u"(Token:\\s+)\\S+"_s);
    static const QRegularExpression header(u"(X-Visivo-Token:\\s*)[^'\"\\s]+"_s);
    QString out = line;
    out.replace(token, u"\\1(received, not shown)"_s);
    out.replace(header, u"\\1***"_s);
    return out;
}

QString ClusterConnection::cancelCommand(const QString &jobId, const QString &jobName,
                                         bool submitting)
{
    // By the job's unique name when known: that also cancels a job whose id
    // never arrived, and succeeds when the job has already ended (scancel by id
    // fails then). The id serves records that carry no name.
    static const QRegularExpression digits(u"^[0-9]+$"_s);
    if (!jobName.isEmpty()) {
        const QString name = remoteCommandLine({ jobName });
        if (submitting)
            // sbatch may still be on its way, on the frontend, after the
            // launcher was cut off here: cancelled again until it has had
            // time to land, then none must be left. In bash, whatever the
            // login shell (tcsh has no for/do).
            return remoteCommandLine(
                    { u"bash"_s, u"-c"_s,
                      u"for i in 1 2 3 4 5 6 7 8 9 10; do scancel -u \"$USER\" --name=%1; "
                      u"sleep 3; done; test -z \"$(squeue -h -u \"$USER\" --name=%1 -o %i)\""_s
                              .arg(name) });
        return u"scancel -u \"$USER\" --name="_s + name;
    }
    if (digits.match(jobId).hasMatch())
        return u"scancel "_s + jobId;
    return {};
}

QStringList ClusterConnection::remoteArgv(const ClusterProfile &profile, const QString &jobName,
                                          const QString &clientVersion)
{
    QStringList remote;
    if (profile.usesShippedLauncher()) {
        remote = { u"bash"_s, u"-s"_s, u"--"_s };
    } else {
        // ssh starts in the home directory, so a home-relative path needs no "~/"
        // (which the quoting would keep literal).
        QString repo = profile.repoDir.trimmed();
        if (repo.startsWith(u"~/"_s))
            repo = repo.mid(2);
        if (repo.isEmpty() || repo == u"~"_s)
            repo = u"VisIVOVisualAnalytics"_s;   // the default clone, as before the client shipped the launcher
        remote = { u"bash"_s, repo + u"/scripts/launch_backend_slurm.sh"_s };
    }
    remote << profile.launcherArgs(clientVersion) << u"--job-name"_s << jobName;
    return remote;
}

QByteArray ClusterConnection::stdinPayload(const QString &script)
{
    // A heredoc ends at its tag on a line of its own: one the script does not hold.
    QString tag = u"VISIVO_LAUNCHER_END"_s;
    while (script.contains(tag))
        tag += u'_';
    // Line ends as in the repository: a checkout with CRLF (Windows) would break bash.
    QString text = script;
    text.replace(u"\r\n"_s, u"\n"_s);
    if (!text.endsWith(u'\n'))
        text += u'\n';
    // Standard input is the script, which bash reads as it goes: the copy is run
    // with its own input closed, or an ssh in it (the readiness check) would
    // swallow what is left of this one.
    // The copy is removed however the shell ends: a hang-up, a termination, an
    // interrupt or a broken pipe (ssh dropped) exits with the usual 128+signal
    // code, and the EXIT trap removes the file without changing the exit code.
    return (u"visivo_f=\"$(mktemp \"${TMPDIR:-/tmp}/visivo-launcher.XXXXXX\")\" || exit 1\n"
            u"trap 'rm -f \"$visivo_f\"' EXIT\n"
            u"trap 'exit 129' HUP; trap 'exit 143' TERM; trap 'exit 130' INT; trap 'exit 141' PIPE\n"
            u"cat > \"$visivo_f\" <<'%1'\n%2%1\n"
            u"VISIVO_LAUNCHER_STDIN=1 bash \"$visivo_f\" \"$@\" </dev/null\n"
            u"visivo_rc=$?\nrm -f \"$visivo_f\"\nexit $visivo_rc\n"_s)
            .arg(tag, text)
            .toUtf8();
}

QString ClusterConnection::launcherFailure(const ClusterProfile &profile, int exitCode,
                                           const QString &output, bool reported)
{
    const QString target = profile.sshTarget();
    // ssh prints "Host key verification failed" for a key it does not know and
    // also for one that differs from the recorded one, so the changed case is
    // tested first: "answer yes" is wrong advice for it.
    if (output.contains(u"REMOTE HOST IDENTIFICATION HAS CHANGED"_s)
        || QRegularExpression(u"host key for .+ has changed"_s, QRegularExpression::CaseInsensitiveOption).match(output).hasMatch()) {
        QString message = u"The host key of %1 differs from the one recorded in known_hosts. This "
                          u"can mean that something is intercepting the connection. Do not just "
                          u"replace it: check the new fingerprint against the ones the site "
                          u"publishes, then remove the old entry (ssh-keygen -R %2), connect once "
                          u"from a terminal (ssh %1) and compare the fingerprint ssh shows before "
                          u"answering yes."_s
                                  .arg(target, profile.frontend.trimmed());
        if (profile.effectiveSite() == u"leonardo"_s)
            message += u" On Leonardo the login name points to several login nodes, each with its "
                       u"own host keys, so every node's keys must be recorded once: connect once "
                       u"to each loginNN-ext.leonardo.cineca.it node, or ssh-keyscan them, and "
                       u"verify the fingerprints against CINECA's published ones."_s;
        return message;
    }
    if (output.contains(u"Host key verification failed"_s))
        return u"ssh does not know the host key of %1 yet. Connect once from a terminal "
               u"(ssh %1), check the host and answer yes, then connect again from here."_s
                .arg(target);
    if (exitCode == 255) {
        // The launcher talks as soon as it runs: any of its lines in the output
        // means ssh did get in, so the certificate is not the problem.
        if (output.contains(u"[visivo]"_s))
            return u"The connection to %1 dropped while the backend job was starting (the "
                   u"computer went to sleep, or the network failed). The job is cancelled when "
                   u"this window closes, or when the next window for this profile starts: "
                   u"connect again to start a new one."_s.arg(target);
        if (profile.effectiveSite() == u"leonardo"_s)
            return u"ssh could not log in to %1. On Leonardo this is usually an expired or "
                   u"missing SSH certificate: renew your CINECA SSH certificate (smallstep "
                   u"`step ssh login`, with the two-factor code), then connect again."_s
                    .arg(target);
        return u"ssh could not reach or log in to %1, or the connection dropped. It needs "
               u"key-based access (ssh-copy-id), as nothing can be typed here."_s.arg(target);
    }
    // Only a clone can be older than the client: the shipped launcher is its own copy.
    if (!profile.usesShippedLauncher() && output.contains(u"Unknown option: --"_s))
        return u"The VisIVO clone on the frontend is older than this client: update it "
               u"(git pull) and connect again."_s;
    return reported ? u"The launcher on the frontend failed (exit %1)."_s.arg(exitCode)
                    : u"The launcher did not report the job, node, port and token "
                      u"(exit %1); see the messages above."_s.arg(exitCode);
}

QString ClusterConnection::progressStatus(const QString &line)
{
    static const QRegularExpression queue(u"\\[visivo\\] Queue: (\\S+) \\((.*)\\), (\\d+) s"_s);
    static const QRegularExpression pull(u"\\[visivo\\] Pull: (\\d+) s, (\\d+) MB fetched"_s);
    static const QRegularExpression pullDone(u"\\[visivo\\] Pull: done in (\\d+) s"_s);
    static const QRegularExpression attempt(u"\\[visivo\\]\\s+attempt (\\d+)/(\\d+)"_s);
    static const QRegularExpression node(u"\\[visivo\\] Compute node: (\\S+)"_s);
    if (const auto m = queue.match(line); m.hasMatch()) {
        const QString state = m.captured(1);
        const QString reason = m.captured(2);
        const QString minutes = u"%1 min"_s.arg(m.captured(3).toInt() / 60);
        if (state == u"PENDING"_s)
            return u"Waiting in the queue: %1 (%2)"_s.arg(reason, minutes);
        return u"The job is %1 (%2)"_s.arg(state.toLower(), reason);
    }
    if (const auto m = pull.match(line); m.hasMatch())
        return u"Pulling the backend image: %1 MB fetched (%2 s)"_s.arg(m.captured(2), m.captured(1));
    if (const auto m = pullDone.match(line); m.hasMatch())
        return u"Backend image pulled (%1 s)."_s.arg(m.captured(1));
    if (line.contains(u"[visivo] Pulling "_s))
        return u"Pulling the backend image (the first time takes minutes)…"_s;
    if (const auto m = node.match(line); m.hasMatch())
        return u"The job runs on %1; starting the backend…"_s.arg(m.captured(1));
    if (const auto m = attempt.match(line); m.hasMatch())
        return u"Starting the backend on the node (check %1 of %2)…"_s.arg(m.captured(1), m.captured(2));
    return {};
}

QString ClusterConnection::profileProblem(const ClusterProfile &profile)
{
    static const QRegularExpression bad(u"^-|\\s"_s);
    if (bad.match(profile.frontend.trimmed()).hasMatch())
        return u"The frontend \"%1\" is not a host name."_s.arg(profile.frontend);
    if (bad.match(profile.user.trimmed()).hasMatch())
        return u"The user \"%1\" is not a login name."_s.arg(profile.user);
    // The window sets these: a token of its own would sit in the settings in
    // clear, and another job name would leave the job out of the cancel.
    for (const QString &arg : profile.extraArgs)
        for (const QString &owned : { u"--token"_s, u"--job-name"_s })
            if (arg == owned || arg.startsWith(owned + u'='))
                return u"The further options cannot set %1: the window sets it."_s.arg(owned);
    return {};
}

// ── The connection ────────────────────────────────────────────────────────────

ClusterConnection::ClusterConnection(const ClusterProfile &profile, int avoidLocalPort,
                                     QObject *parent)
    : QObject(parent), m_profile(profile), m_avoidPort(avoidLocalPort)
{
    m_healthTimer.setInterval(1000);
    QObject::connect(&m_healthTimer, &QTimer::timeout, this, &ClusterConnection::pollHealth);
}

ClusterConnection::~ClusterConnection()
{
    stopAndWait();
}

QString ClusterConnection::jobRecordPath() const
{
    // One record per job, so a leftover job whose cancel failed keeps its
    // record while the next window records its own.
    return QDir::home().absoluteFilePath(
            u".visivo_clusters/%1-%2.job"_s.arg(profileKey(m_profile.name), m_jobName));
}

void ClusterConnection::start()
{
    // Once only, and never after a Cancel that came before the queued start.
    if (m_started || m_stopping)
        return;
    m_started = true;
    if (const QString problem = profileProblem(m_profile); !problem.isEmpty()) {
        fail(problem);
        return;
    }
    if (const QString problem = m_profile.launcherProblem(ClusterProfile::clientImageVersion());
        !problem.isEmpty()) {
        fail(problem);
        return;
    }
    // The launcher this client carries; a clone's own is run for a profile that names one.
    if (m_profile.usesShippedLauncher()) {
        QFile script(u":/cluster/launch_backend_slurm.sh"_s);
        if (!script.open(QIODevice::ReadOnly)) {
            fail(u"This build of VisIVO does not carry the launcher; name a VisIVO clone on "
                 u"the frontend (VisIVO clone) instead."_s);
            return;
        }
        m_launcherScript = stdinPayload(QString::fromUtf8(script.readAll()));
    }
    if (m_ssh.isEmpty())
        m_ssh = QStandardPaths::findExecutable(u"ssh"_s);
    if (m_ssh.isEmpty()) {
        fail(u"No ssh client found. Install OpenSSH (on Windows: Settings ▸ Apps ▸ Optional "
             u"features ▸ OpenSSH Client)."_s);
        return;
    }
    // One window per cluster profile: the window owns the job it submitted.
    m_lock = std::make_unique<QLockFile>(
            QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                    .absoluteFilePath(u"visivo-cluster-%1.lock"_s.arg(profileKey(m_profile.name))));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(100)) {
        m_lock.reset();
        fail(u"\"%1\" is already connected in another VisIVO window."_s.arg(m_profile.name));
        return;
    }
    // Jobs recorded by earlier windows that did not get to cancel them, one
    // ssh after the other, then the submission.
    m_phase = Phase::CleaningRecords;
    const QDir dir(QDir::home().absoluteFilePath(u".visivo_clusters"_s));
    for (const QString &file :
         dir.entryList({ profileKey(m_profile.name) + u"-*.job"_s }, QDir::Files))
        m_recordQueue << dir.absoluteFilePath(file);
    cleanNextRecord();
}

QProcess *ClusterConnection::runSsh(const QStringList &args, int timeoutMs,
                                    std::function<void(bool)> done)
{
    auto *proc = new QProcess(this);
    auto reported = std::make_shared<bool>(false);
    const auto report = [proc, reported, done = std::move(done)](bool ok) {
        if (*reported)
            return;
        *reported = true;
        proc->deleteLater();
        done(ok);
    };
    QObject::connect(proc, &QProcess::finished, this,
                     [report](int exitCode, QProcess::ExitStatus status) {
                         report(status == QProcess::NormalExit && exitCode == 0);
                     });
    // A failure to start is reported from the event loop, not from inside
    // start(): the caller has not stored the process yet.
    QObject::connect(proc, &QProcess::errorOccurred, this, [this, report](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            QTimer::singleShot(0, this, [report]() { report(false); });
    });
    // An ssh that hangs (a login node that does not answer) is cut off: the
    // caller then sees a failed run and keeps its record.
    QTimer::singleShot(timeoutMs, proc, [proc]() {
        if (proc->state() != QProcess::NotRunning)
            proc->kill();
    });
    proc->start(m_ssh, sshOptions() << args);
    return proc;
}

void ClusterConnection::cleanNextRecord()
{
    while (!m_stopping && !m_recordQueue.isEmpty()) {
        const QString path = m_recordQueue.takeFirst();
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QStringList parts = QString::fromUtf8(f.readAll()).split(u' ', Qt::SkipEmptyParts);
        f.close();
        const QString job = parts.value(0).trimmed();
        const QString target = parts.value(1).trimmed();
        const QString name = parts.value(2).trimmed();
        const QString command = cancelCommand(job, name);
        ClusterProfile recorded;
        recorded.frontend = target;
        if (command.isEmpty() || target.isEmpty() || !profileProblem(recorded).isEmpty()) {
            QFile::remove(path);   // unreadable: nothing it could cancel
            continue;
        }
        emit message(u"Cancelling the job left by an earlier window (%1)…"_s.arg(
                job == u"-"_s ? name : job));
        m_cleanup = runSsh({ target, command }, m_cancelTimeoutMs, [this, path](bool ok) {
            if (ok)
                QFile::remove(path);
            // Kept when the cancel did not go through (or was cut short by a
            // Cancel here): the next window tries again.
            else if (!m_stopping)
                emit message(u"Could not cancel it now; it will be tried again next time."_s);
            cleanNextRecord();
        });
        return;
    }
    if (!m_stopping)
        submit();
}

void ClusterConnection::submit()
{
    m_phase = Phase::Running;
    m_jobName = u"visivo-%1-%2"_s.arg(profileKey(m_profile.name).left(8))
                        .arg(QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex().left(8)));
    // Recorded before anything is submitted: a job whose id never arrives (a
    // Cancel or a crash right after sbatch) is still cancelled, by its name.
    writeJobRecord();
    const QStringList remote = remoteArgv(m_profile, m_jobName, ClusterProfile::clientImageVersion());
    emit message(u"Submitting the backend job on %1…"_s.arg(m_profile.sshTarget()));
    emit progress(u"Submitting the backend job on %1…"_s.arg(m_profile.sshTarget()));

    m_launcher = new QProcess(this);
    m_launcher->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(m_launcher, &QProcess::readyRead, this, &ClusterConnection::onLauncherOutput);
    QObject::connect(m_launcher, &QProcess::finished, this, &ClusterConnection::onLauncherFinished);
    QObject::connect(m_launcher, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            fail(u"Could not start ssh (%1)."_s.arg(m_ssh));
    });
    m_launcher->start(m_ssh, sshOptions() << m_profile.sshTarget() << remoteCommandLine(remote));
    if (m_stopping || m_failed)   // ssh did not even start: nothing to write to
        return;
    if (!m_launcherScript.isEmpty()) {
        // The launcher goes in as standard input, then it is closed: `bash -s` runs it.
        m_launcher->write(m_launcherScript);
        m_launcher->closeWriteChannel();
    }
}

void ClusterConnection::onLauncherOutput()
{
    const QByteArray chunk = m_launcher->readAll();
    m_launcherOutput += chunk;
    m_pendingLine += QString::fromUtf8(chunk);
    qsizetype nl;
    while ((nl = m_pendingLine.indexOf(u'\n')) >= 0) {
        const QString line = m_pendingLine.left(nl).trimmed();
        m_pendingLine.remove(0, nl + 1);
        if (!line.isEmpty()) {
            emit message(redacted(line));
            if (const QString text = progressStatus(line); !text.isEmpty())
                emit progress(text);
        }
    }
    // Recorded as soon as it is known: a job is never left without a record.
    if (m_info.jobId.isEmpty()) {
        const LaunchInfo partial = parseLauncherOutput(QString::fromUtf8(m_launcherOutput));
        if (!partial.jobId.isEmpty()) {
            m_info.jobId = partial.jobId;
            writeJobRecord();
        }
    }
}

void ClusterConnection::onLauncherFinished(int exitCode, QProcess::ExitStatus status)
{
    if (m_stopping)
        return;
    const LaunchInfo info = parseLauncherOutput(QString::fromUtf8(m_launcherOutput));
    if (!info.jobId.isEmpty())
        m_info.jobId = info.jobId;
    if (status != QProcess::NormalExit || exitCode != 0 || !info.complete()) {
        fail(launcherFailure(m_profile, exitCode, QString::fromUtf8(m_launcherOutput),
                             info.complete()));
        return;
    }
    m_info = info;
    m_localPort = chooseLocalPort(18901, m_avoidPort, &ClusterConnection::portIsFree);
    if (m_localPort == 0) {
        fail(u"No free local port for the tunnel."_s);
        return;
    }
    m_url = u"http://127.0.0.1:%1"_s.arg(m_localPort);
    emit message(u"Job %1 runs on %2. Opening the tunnel on localhost:%3…"_s.arg(
            m_info.jobId, m_info.node).arg(m_localPort));
    emit progress(u"Opening the tunnel to %1…"_s.arg(m_info.node));
    openTunnel();
    m_healthTries = 0;
    m_healthTimer.start();
}

void ClusterConnection::openTunnel()
{
    if (m_stopping)
        return;
    m_tunnel = new QProcess(this);
    m_tunnel->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    QStringList args = sshOptions();
    args << u"-N"_s << u"-o"_s << u"ExitOnForwardFailure=yes"_s << u"-L"_s
         << u"127.0.0.1:%1:%2:%3"_s.arg(m_localPort).arg(m_info.node).arg(m_info.port)
         << m_profile.sshTarget();
    // Reopened when it ends (a network change, the laptop sleeping), as the
    // shell helper's loop does.
    QObject::connect(m_tunnel, &QProcess::finished, this, [this]() {
        if (m_tunnel)
            m_tunnel->deleteLater();
        if (m_stopping || m_failed)
            return;
        if (m_connected) {
            emit tunnelLost();
        } else {
            // Not up yet: the port may have been taken between the probe and
            // ssh's bind (another window starting): try the next free one.
            const int port = chooseLocalPort(m_localPort + 1, m_avoidPort, &ClusterConnection::portIsFree);
            if (port > 0) {
                m_localPort = port;
                m_url = u"http://127.0.0.1:%1"_s.arg(m_localPort);
            }
        }
        QTimer::singleShot(3000, this, &ClusterConnection::openTunnel);
    });
    m_tunnel->start(m_ssh, args);
}

void ClusterConnection::pollHealth()
{
    if (m_stopping || m_failed)
        return;
    if (++m_healthTries > 60) {
        m_healthTimer.stop();
        fail(u"The backend did not answer through the tunnel within a minute."_s);
        return;
    }
    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);
    QNetworkRequest req(QUrl(m_url + u"/v1/health"_s));
    req.setRawHeader("X-Visivo-Token", m_info.token.toUtf8());
    req.setTransferTimeout(3000);
    QNetworkReply *reply = m_nam->get(req);
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (m_connected || m_stopping || m_failed)
            return;
        if (reply->error() == QNetworkReply::NoError) {
            m_healthTimer.stop();
            m_connected = true;
            emit message(u"Connected to %1."_s.arg(m_profile.name));
            emit connected(m_url, m_info.token);
        }
    });
}

void ClusterConnection::fail(const QString &reason)
{
    if (m_failed)
        return;
    m_failed = true;
    m_healthTimer.stop();
    emit failed(reason);
}

void ClusterConnection::writeJobRecord()
{
    // One line: <job id or -> <ssh target> <job name>.
    QDir().mkpath(QFileInfo(jobRecordPath()).absolutePath());
    QFile f(jobRecordPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(u"%1 %2 %3\n"_s
                        .arg(m_info.jobId.isEmpty() ? u"-"_s : m_info.jobId, m_profile.sshTarget(),
                             m_jobName)
                        .toUtf8());
}

void ClusterConnection::stop()
{
    if (m_stopping)
        return;
    m_stopping = true;
    m_phase = Phase::Stopping;
    m_healthTimer.stop();
    const auto running = [](const QPointer<QProcess> &p) {
        return p && p->state() != QProcess::NotRunning;
    };
    // Cut off while it submits: the job may appear after a cancel now.
    m_cutOffWhileSubmitting = running(m_launcher) && m_info.jobId.isEmpty();
    // Each process that is still running is ended and reported through its
    // finished signal; the cancel starts when the last one is gone.
    const auto watch = [this](QProcess *p) {
        QObject::connect(p, &QProcess::finished, this, &ClusterConnection::advanceStop);
        QObject::connect(p, &QProcess::errorOccurred, this, &ClusterConnection::advanceStop);
    };
    if (running(m_cleanup)) {
        watch(m_cleanup);
        m_cleanup->kill();   // its record stays
    }
    if (running(m_launcher)) {
        watch(m_launcher);
        m_launcher->kill();
    }
    if (running(m_tunnel)) {
        watch(m_tunnel);
        m_tunnel->terminate();
        QTimer::singleShot(3000, m_tunnel, [t = m_tunnel]() {
            if (t && t->state() != QProcess::NotRunning)
                t->kill();
        });
    }
    advanceStop();
}

void ClusterConnection::advanceStop()
{
    if (m_phase != Phase::Stopping || m_cancelStarted)
        return;
    for (const QPointer<QProcess> &p : { m_cleanup, m_launcher, m_tunnel })
        if (p && p->state() != QProcess::NotRunning)
            return;
    m_cancelStarted = true;
    // By its unique name (also when the launcher was cut off before reporting
    // the id), or by id for a record without a name.
    if (m_cutOffWhileSubmitting && !m_jobName.isEmpty() && !m_ssh.isEmpty()) {
        // Half a minute of cancelling, not waited for here: the record stays,
        // and the next window for this profile cancels whatever is left.
        QProcess::startDetached(m_ssh, sshOptions() << m_profile.sshTarget()
                                                    << cancelCommand(QString(), m_jobName, true));
        finishStop();
        return;
    }
    const QString command = cancelCommand(m_info.jobId, m_jobName);
    if (command.isEmpty() || m_ssh.isEmpty()) {
        finishStop();
        return;
    }
    emit message(u"Cancelling the backend job…"_s);
    m_cancel = runSsh({ m_profile.sshTarget(), command }, m_cancelTimeoutMs, [this](bool ok) {
        // Otherwise the record stays: the next window for this profile cancels it.
        if (ok)
            QFile::remove(jobRecordPath());
        else
            emit message(u"Could not cancel the job now; it will be tried again next time."_s);
        finishStop();
    });
}

void ClusterConnection::finishStop()
{
    m_phase = Phase::Stopped;
    if (m_lock)
        m_lock->unlock();
    emit stopped();
}

void ClusterConnection::stopAndWait()
{
    stop();
    // Once is enough: the quit signal and the destructor both come here.
    if (isStopped() || m_waitedForStop)
        return;
    m_waitedForStop = true;
    // The scancel can take 20 s on a slow frontend; the tunnel's end 3 s.
    QEventLoop loop;
    QObject::connect(this, &ClusterConnection::stopped, &loop, &QEventLoop::quit);
    QTimer::singleShot(kStopWaitMs, &loop, &QEventLoop::quit);
    loop.exec();
}

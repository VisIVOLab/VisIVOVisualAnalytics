#include "TestClusterConnection.h"

#include "app/ClusterConnection.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <memory>

using namespace Qt::StringLiterals;

#ifdef Q_OS_UNIX

namespace {
// A stand-in for ssh. It logs its arguments and behaves by what it is asked:
// a tunnel (-N) and the launcher stay up until killed (the launcher first
// prints a job id when FAKE_JOBID is set); a cancel (scancel) takes
// FAKE_CANCEL_SLEEP seconds, then fails when its command names FAILME or
// FAKE_CANCEL_RC says so, or hangs when FAKE_CANCEL_HANG is set.
const char *kFakeSsh = R"(#!/bin/bash
echo "$*" >> "$FAKE_LOG"
case "$*" in
  *" -N "*) exec sleep 60 ;;
  *scancel*)
    if [ "$FAKE_CANCEL_HANG" = 1 ]; then exec sleep 60; fi
    sleep "${FAKE_CANCEL_SLEEP:-0}"
    case "$*" in *FAILME*) exit 1 ;; esac
    exit "${FAKE_CANCEL_RC:-0}" ;;
  *launch_backend_slurm*)
    if [ -n "$FAKE_JOBID" ]; then echo "[visivo] Job ID: $FAKE_JOBID"; fi
    exec sleep 60 ;;
esac
exit 0
)";

const QString kProfileName = u"FakeCluster"_s;
const char *const kFakeVars[] = { "FAKE_JOBID", "FAKE_CANCEL_SLEEP", "FAKE_CANCEL_RC",
                                  "FAKE_CANCEL_HANG", "FAKE_LOG" };

QString profileKey(const QString &name)
{
    return QString::fromLatin1(
            QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}

ClusterProfile fakeProfile()
{
    ClusterProfile p;
    p.name = kProfileName;
    p.frontend = u"login.fake.example"_s;
    p.shipLauncher = false;   // the clone's launcher: nothing to read from the resources
    p.repoDir = u"clone"_s;
    return p;
}

/// A timer that ticks every 20 ms and remembers the longest gap between two
/// ticks: a GUI thread blocked on a process shows up as a gap of that length.
class Ticker
{
public:
    Ticker()
    {
        m_clock.start();
        m_timer.setInterval(20);
        QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this]() {
            m_longest = qMax(m_longest, m_clock.restart());
            ++m_ticks;
        });
        m_timer.start();
    }
    qint64 longestGap() const { return m_longest; }
    int ticks() const { return m_ticks; }

private:
    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_longest = 0;
    int m_ticks = 0;
};

// A blocked GUI thread stalls for the cancel's whole run (0.5 s and more).
// Scheduling jitter on a busy CI runner has reached 310 ms, so the margin
// sits between the two: a real block still fails, a slow runner does not.
constexpr qint64 kMaxStall = 450;

// Everything the fake ssh and the connection read lives in one temporary directory.
struct Env
{
    QTemporaryDir dir;
    QString ssh;
    QString log;
    QString records;
    // The connection reads HOME and TMPDIR (records, lock file): put back after the test.
    const QByteArray oldHome = qgetenv("HOME");
    const QByteArray oldTmp = qgetenv("TMPDIR");
    const bool hadTmp = qEnvironmentVariableIsSet("TMPDIR");

    Env()
    {
        qputenv("HOME", dir.path().toUtf8());
        qputenv("TMPDIR", dir.path().toUtf8());
        ssh = dir.filePath(u"fake-ssh"_s);
        QFile f(ssh);
        if (f.open(QIODevice::WriteOnly))
            f.write(kFakeSsh);
        f.close();
        f.setPermissions(QFile::permissions(ssh) | QFileDevice::ExeOwner);
        log = dir.filePath(u"ssh.log"_s);
        for (const char *name : kFakeVars)
            qunsetenv(name);
        qputenv("FAKE_LOG", log.toUtf8());
        records = dir.filePath(u".visivo_clusters"_s);
        QDir().mkpath(records);
    }
    ~Env()
    {
        qputenv("HOME", oldHome);
        if (hadTmp)
            qputenv("TMPDIR", oldTmp);
        else
            qunsetenv("TMPDIR");
        for (const char *name : kFakeVars)
            qunsetenv(name);
    }

    /// A job record as an earlier window leaves it: "<job id or -> <ssh target> <job name>".
    QString addRecord(const QString &tag, const QString &jobName, const QString &jobId = u"-"_s) const
    {
        const QString path = records + u"/%1-%2.job"_s.arg(profileKey(kProfileName), tag);
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(u"%1 login.fake.example %2\n"_s.arg(jobId, jobName).toUtf8());
        return path;
    }
    /// The records of this profile that are there now, by file name.
    QStringList recordNames() const
    {
        return QDir(records).entryList({ profileKey(kProfileName) + u"-*.job"_s }, QDir::Files);
    }
    /// True when the profile has one record and it starts with @p text.
    bool recordStartsWith(const QByteArray &text) const
    {
        const QStringList names = recordNames();
        if (names.size() != 1)
            return false;
        QFile f(records + u'/' + names.first());
        return f.open(QIODevice::ReadOnly) && f.readAll().startsWith(text);
    }
    int logCount(const QString &needle) const
    {
        QFile f(log);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).count(needle) : 0;
    }
};

std::unique_ptr<Env> g_env;
}  // namespace

void TestClusterConnection::init()
{
    g_env = std::make_unique<Env>();
}

void TestClusterConnection::cleanup()
{
    g_env.reset();
}

void TestClusterConnection::recordsAreCancelledWithoutBlocking()
{
    Env &env = *g_env;
    qputenv("FAKE_CANCEL_SLEEP", "0.5");
    const QString okA = env.addRecord(u"a"_s, u"visivo-aaaa-0001"_s);
    const QString failing = env.addRecord(u"b"_s, u"visivo-FAILME-0002"_s);
    const QString okC = env.addRecord(u"c"_s, u"visivo-cccc-0003"_s, u"77"_s);
    // A record with nothing to cancel is dropped without an ssh.
    QFile junk(env.records + u"/%1-junk.job"_s.arg(profileKey(kProfileName)));
    QVERIFY(junk.open(QIODevice::WriteOnly));
    junk.write("-\n");
    junk.close();

    ClusterConnection conn(fakeProfile(), 0);
    conn.setSshProgram(env.ssh);
    QSignalSpy messages(&conn, &ClusterConnection::message);
    QSignalSpy progress(&conn, &ClusterConnection::progress);
    Ticker ticker;
    conn.start();
    // The three cancels take 1.5 s in all, behind a start() that has returned.
    QTRY_VERIFY_WITH_TIMEOUT(!progress.isEmpty(), 15000);
    QVERIFY(progress.last().at(0).toString().startsWith(u"Submitting"_s));
    QVERIFY2(ticker.longestGap() < kMaxStall, qPrintable(QString::number(ticker.longestGap())));
    QVERIFY(ticker.ticks() > 20);

    QVERIFY(!QFile::exists(okA));
    QVERIFY(!QFile::exists(okC));
    QVERIFY(!junk.exists());
    QVERIFY(QFile::exists(failing));   // its cancel failed: tried again next time
    bool saidSo = false;
    for (const auto &m : messages)
        saidSo |= m.at(0).toString().contains(u"tried again next time"_s);
    QVERIFY(saidSo);
    // The new job is recorded before it is submitted.
    QCOMPARE(env.recordNames().size(), 2);

    // Stopped while the launcher is still submitting: the detached cancel
    // does not block either, and the record stays for the next window.
    QSignalSpy stopped(&conn, &ClusterConnection::stopped);
    conn.stop();
    QTRY_COMPARE_WITH_TIMEOUT(stopped.count(), 1, 10000);
    QVERIFY(conn.isStopped());
    QVERIFY2(ticker.longestGap() < kMaxStall, qPrintable(QString::number(ticker.longestGap())));
    QCOMPARE(env.recordNames().size(), 2);
}

void TestClusterConnection::cancelAfterSubmissionDoesNotBlock()
{
    Env &env = *g_env;
    qputenv("FAKE_JOBID", "4242");
    qputenv("FAKE_CANCEL_SLEEP", "0.6");
    ClusterConnection conn(fakeProfile(), 0);
    conn.setSshProgram(env.ssh);
    QSignalSpy stopped(&conn, &ClusterConnection::stopped);
    conn.start();
    // The id is recorded as soon as the launcher says it.
    QTRY_VERIFY_WITH_TIMEOUT(env.recordStartsWith("4242 "), 10000);
    Ticker ticker;
    conn.stop();
    QVERIFY(!conn.isStopped());   // the scancel is still running behind the call
    QTRY_COMPARE_WITH_TIMEOUT(stopped.count(), 1, 10000);
    QVERIFY2(ticker.longestGap() < kMaxStall, qPrintable(QString::number(ticker.longestGap())));
    QVERIFY(ticker.ticks() > 15);
    QCOMPARE(env.logCount(u"scancel"_s), 1);
    QVERIFY(env.recordNames().isEmpty());   // answered: the record is gone
}

void TestClusterConnection::duplicateStopIsIgnored()
{
    Env &env = *g_env;
    qputenv("FAKE_JOBID", "9");
    qputenv("FAKE_CANCEL_SLEEP", "0.3");
    ClusterConnection conn(fakeProfile(), 0);
    conn.setSshProgram(env.ssh);
    QSignalSpy stopped(&conn, &ClusterConnection::stopped);
    conn.start();
    QTRY_VERIFY_WITH_TIMEOUT(env.recordStartsWith("9 "), 10000);
    conn.stop();
    conn.stop();
    QTimer::singleShot(100, &conn, &ClusterConnection::stop);
    QTRY_COMPARE_WITH_TIMEOUT(stopped.count(), 1, 10000);
    QTest::qWait(300);
    conn.stop();   // after the end: still nothing
    QCOMPARE(stopped.count(), 1);
    QCOMPARE(env.logCount(u"scancel"_s), 1);
}

void TestClusterConnection::failedCancelKeepsTheRecord()
{
    Env &env = *g_env;
    qputenv("FAKE_JOBID", "5");
    qputenv("FAKE_CANCEL_RC", "1");
    ClusterConnection conn(fakeProfile(), 0);
    conn.setSshProgram(env.ssh);
    QSignalSpy stopped(&conn, &ClusterConnection::stopped);
    QSignalSpy messages(&conn, &ClusterConnection::message);
    conn.start();
    QTRY_VERIFY_WITH_TIMEOUT(env.recordStartsWith("5 "), 10000);
    conn.stop();
    QTRY_COMPARE_WITH_TIMEOUT(stopped.count(), 1, 10000);
    QCOMPARE(env.recordNames().size(), 1);
    bool saidSo = false;
    for (const auto &m : messages)
        saidSo |= m.at(0).toString().contains(u"tried again next time"_s);
    QVERIFY(saidSo);
}

void TestClusterConnection::hangingCancelIsCutOffAndKeepsTheRecord()
{
    Env &env = *g_env;
    qputenv("FAKE_JOBID", "6");
    qputenv("FAKE_CANCEL_HANG", "1");
    ClusterConnection conn(fakeProfile(), 0);
    conn.setSshProgram(env.ssh);
    conn.setCancelTimeout(400);
    QSignalSpy stopped(&conn, &ClusterConnection::stopped);
    conn.start();
    QTRY_VERIFY_WITH_TIMEOUT(env.recordStartsWith("6 "), 10000);
    Ticker ticker;
    QElapsedTimer clock;
    clock.start();
    conn.stop();
    QTRY_COMPARE_WITH_TIMEOUT(stopped.count(), 1, 10000);
    QVERIFY2(clock.elapsed() < 5000, qPrintable(QString::number(clock.elapsed())));
    QVERIFY2(ticker.longestGap() < kMaxStall, qPrintable(QString::number(ticker.longestGap())));
    QCOMPARE(env.recordNames().size(), 1);
}

void TestClusterConnection::cancelDuringCleanUpIsPromptAndKeepsRecords()
{
    Env &env = *g_env;
    // Each record's cancel would take 5 s: a Cancel must not wait for them.
    qputenv("FAKE_CANCEL_SLEEP", "5");
    env.addRecord(u"a"_s, u"visivo-aaaa-0001"_s);
    env.addRecord(u"b"_s, u"visivo-bbbb-0002"_s);
    ClusterConnection conn(fakeProfile(), 0);
    conn.setSshProgram(env.ssh);
    QSignalSpy stopped(&conn, &ClusterConnection::stopped);
    Ticker ticker;
    conn.start();
    QTRY_VERIFY_WITH_TIMEOUT(env.logCount(u"scancel"_s) == 1, 10000);
    QElapsedTimer clock;
    clock.start();
    conn.stop();
    QTRY_COMPARE_WITH_TIMEOUT(stopped.count(), 1, 3000);
    QVERIFY2(clock.elapsed() < 2500, qPrintable(QString::number(clock.elapsed())));
    QVERIFY2(ticker.longestGap() < kMaxStall, qPrintable(QString::number(ticker.longestGap())));
    // Nothing was cancelled for sure, nothing submitted, no record dropped.
    QCOMPARE(env.recordNames().size(), 2);
    QCOMPARE(env.logCount(u"scancel"_s), 1);
    QCOMPARE(env.logCount(u"launch_backend_slurm"_s), 0);
}

void TestClusterConnection::stopBeforeStartIsFinalAndStartIsIgnored()
{
    Env &env = *g_env;
    ClusterConnection conn(fakeProfile(), 0);
    conn.setSshProgram(env.ssh);
    QSignalSpy stopped(&conn, &ClusterConnection::stopped);
    conn.stop();   // a Cancel that comes before the queued start
    QCOMPARE(stopped.count(), 1);
    conn.start();
    QTest::qWait(200);
    QCOMPARE(env.logCount(u"launch_backend_slurm"_s), 0);
    QVERIFY(env.recordNames().isEmpty());
}

#else

void TestClusterConnection::init() {}
void TestClusterConnection::cleanup() {}
void TestClusterConnection::recordsAreCancelledWithoutBlocking() { QSKIP("needs a POSIX shell"); }
void TestClusterConnection::cancelAfterSubmissionDoesNotBlock() { QSKIP("needs a POSIX shell"); }
void TestClusterConnection::duplicateStopIsIgnored() { QSKIP("needs a POSIX shell"); }
void TestClusterConnection::failedCancelKeepsTheRecord() { QSKIP("needs a POSIX shell"); }
void TestClusterConnection::hangingCancelIsCutOffAndKeepsTheRecord() { QSKIP("needs a POSIX shell"); }
void TestClusterConnection::cancelDuringCleanUpIsPromptAndKeepsRecords() { QSKIP("needs a POSIX shell"); }
void TestClusterConnection::stopBeforeStartIsFinalAndStartIsIgnored() { QSKIP("needs a POSIX shell"); }

#endif

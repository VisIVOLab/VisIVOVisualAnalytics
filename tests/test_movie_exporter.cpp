#include "TestMovieExporter.h"

#include "gui/MovieEncoder.h"
#include "gui/MovieExporter.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

using namespace Qt::Literals::StringLiterals;
using namespace visivo;

namespace {

QImage frameImage(int index, const QSize &size)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(QColor::fromHsv((index * 37) % 360, 200, 220));
    return image;
}

/// A job of `frames` frames of 64 x 48 into the folder `out`, answering at once.
MovieExporter::Job folderJob(const QString &out, int frames)
{
    MovieExporter::Job job;
    job.frames = frames;
    job.fps = 12;
    job.size = QSize(64, 48);
    job.output = out;
    job.frame = [](int index, MovieExporter::FrameDone done) { done(frameImage(index, QSize(64, 48))); };
    return job;
}

/// Waits for the end of a movie; its arguments (ok, cancelled, message).
bool waitEnd(QSignalSpy &spy, int ms = 20000)
{
    return !spy.isEmpty() || spy.wait(ms);
}
} // namespace

void TestMovieExporter::aSequenceIsWrittenFrameByFrameAndTheCallbacksRunOnce()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString out = QDir(dir.path()).filePath(u"seq"_s);
    int begins = 0, ends = 0;
    QList<int> asked;
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    QSignalSpy progressed(&exporter, &MovieExporter::progressed);
    MovieExporter::Job job = folderJob(out, 10);
    job.begin = [&](QString *) { ++begins; return true; };
    job.end = [&]() { ++ends; };
    job.frame = [&](int index, MovieExporter::FrameDone done) {
        asked.append(index);
        done(frameImage(index, QSize(64, 48)));
    };
    QString why;
    QVERIFY2(exporter.start(std::move(job), &why), qPrintable(why));
    QVERIFY(exporter.running());
    QVERIFY(waitEnd(finished));
    QCOMPARE(finished.count(), 1);
    QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(2).toString()));
    QVERIFY(!finished.first().at(1).toBool());
    QCOMPARE(begins, 1);
    QCOMPARE(ends, 1);
    QCOMPARE(asked, (QList<int>{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 }));   // in order
    for (int i = 0; i < 10; ++i) {
        const QString file = QDir(out).filePath(u"frame_%1.png"_s.arg(i, 5, 10, QLatin1Char('0')));
        QVERIFY2(QFileInfo::exists(file), qPrintable(file));
    }
    QVERIFY(!QFileInfo::exists(QDir(out).filePath(u"frame_00010.png"_s)));
    // Progress was reported, ending at one.
    QVERIFY(progressed.count() >= 10);
    QCOMPARE(progressed.last().at(0).toDouble(), 1.0);
    QVERIFY(!exporter.running());
}

void TestMovieExporter::aFrameAnsweredLaterAndASkippedFrameLeaveNoGap()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString out = QDir(dir.path()).filePath(u"seq"_s);
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    MovieExporter::Job job = folderJob(out, 6);
    job.frame = [](int index, MovieExporter::FrameDone done) {
        if (index == 2) {
            done(QImage());   // a bad channel: skipped
        } else if (index == 4) {
            // data from the backend: the answer comes later
            QTimer::singleShot(30, [index, done]() { done(frameImage(index, QSize(64, 48))); });
        } else {
            done(frameImage(index, QSize(64, 48)));
        }
    };
    QVERIFY(exporter.start(std::move(job), nullptr));
    QVERIFY(waitEnd(finished));
    QVERIFY(finished.first().at(0).toBool());
    // Five frames, numbered without a gap: ffmpeg's pattern stops at the first hole.
    for (int i = 0; i < 5; ++i)
        QVERIFY(QFileInfo::exists(QDir(out).filePath(u"frame_%1.png"_s.arg(i, 5, 10, QLatin1Char('0')))));
    QVERIFY(!QFileInfo::exists(QDir(out).filePath(u"frame_00005.png"_s)));
    QVERIFY(finished.first().at(2).toString().contains(u"5 frames"_s));
}

void TestMovieExporter::theEventLoopKeepsRunningBetweenFrames()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    int ticks = 0;
    QTimer ticker;
    ticker.setInterval(1);
    connect(&ticker, &QTimer::timeout, &ticker, [&]() { ++ticks; });
    ticker.start();
    MovieExporter::Job job = folderJob(QDir(dir.path()).filePath(u"seq"_s), 12);
    job.frame = [](int index, MovieExporter::FrameDone done) {
        QTest::qSleep(5);   // a frame takes a moment to draw
        done(frameImage(index, QSize(64, 48)));
    };
    QVERIFY(exporter.start(std::move(job), nullptr));
    QVERIFY(waitEnd(finished));
    // Timers (the user's events) were served between the frames, not after all of them.
    QVERIFY2(ticks >= 6, qPrintable(QString::number(ticks)));
}

void TestMovieExporter::aFrameOfAnotherSizeIsScaledToTheMovies()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString out = QDir(dir.path()).filePath(u"seq"_s);
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    MovieExporter::Job job = folderJob(out, 2);
    job.frame = [](int index, MovieExporter::FrameDone done) { done(frameImage(index, QSize(100, 100))); };
    QVERIFY(exporter.start(std::move(job), nullptr));
    QVERIFY(waitEnd(finished));
    QCOMPARE(QImage(QDir(out).filePath(u"frame_00000.png"_s)).size(), QSize(64, 48));
}

void TestMovieExporter::cancellingStopsTheFramesAndEndsOnce()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    int ends = 0, asked = 0;
    MovieExporter::Job job = folderJob(QDir(dir.path()).filePath(u"seq"_s), 200);
    job.end = [&]() { ++ends; };
    job.frame = [&](int index, MovieExporter::FrameDone done) {
        ++asked;
        done(frameImage(index, QSize(64, 48)));
        if (index == 5)
            exporter.cancel();   // the user pressed Cancel during frame 5
    };
    QVERIFY(exporter.start(std::move(job), nullptr));
    QVERIFY(waitEnd(finished));
    QCOMPARE(finished.count(), 1);
    QVERIFY(!finished.first().at(0).toBool());
    QVERIFY(finished.first().at(1).toBool());   // cancelled
    QCOMPARE(ends, 1);
    QTest::qWait(100);
    QCOMPARE(asked, 6);   // nothing was asked for after the cancel
    QCOMPARE(finished.count(), 1);
    QVERIFY(!exporter.running());
    exporter.cancel();   // nothing to cancel any more
    QCOMPARE(finished.count(), 1);
}

void TestMovieExporter::aLateAnswerAfterACancelIsIgnored()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    MovieExporter::FrameDone late;
    MovieExporter::Job job = folderJob(QDir(dir.path()).filePath(u"seq"_s), 5);
    job.frame = [&](int, MovieExporter::FrameDone done) { late = done; };   // never answered
    QVERIFY(exporter.start(std::move(job), nullptr));
    QTest::qWait(50);
    exporter.cancel();
    QCOMPARE(finished.count(), 1);
    QVERIFY(late);
    late(frameImage(0, QSize(64, 48)));   // the backend answers after the cancel
    QTest::qWait(100);
    QCOMPARE(finished.count(), 1);
    QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(u"seq/frame_00000.png"_s)));
}

void TestMovieExporter::aRefusedBeginStartsNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MovieExporter exporter;
    int asked = 0, ends = 0;
    MovieExporter::Job job = folderJob(QDir(dir.path()).filePath(u"seq"_s), 3);
    job.begin = [](QString *why) {
        *why = u"The 3-D view is not available."_s;
        return false;
    };
    job.frame = [&](int, MovieExporter::FrameDone) { ++asked; };
    job.end = [&]() { ++ends; };
    QString why;
    QVERIFY(!exporter.start(std::move(job), &why));
    QCOMPARE(why, u"The 3-D view is not available."_s);
    QVERIFY(!exporter.running());
    QTest::qWait(30);
    QCOMPARE(asked, 0);
    QCOMPARE(ends, 0);   // nothing was taken, nothing to put back
}

void TestMovieExporter::aMovieOfNoFrameIsRefused()
{
    MovieExporter exporter;
    QString why;
    MovieExporter::Job none = folderJob(u"/tmp/never"_s, 0);
    QVERIFY(!exporter.start(std::move(none), &why));
    QVERIFY(!why.isEmpty());
    MovieExporter::Job huge = folderJob(u"/tmp/never"_s, 3);
    huge.size = QSize(30000, 30000);
    QVERIFY(!exporter.start(std::move(huge), &why));
    QVERIFY(why.contains(u"pixels"_s) || why.contains(u"over"_s));
    MovieExporter::Job noOutput = folderJob(QString(), 3);
    QVERIFY(!exporter.start(std::move(noOutput), &why));
}

void TestMovieExporter::aMovieWithoutAnyFrameFails()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    int ends = 0;
    MovieExporter::Job job = folderJob(QDir(dir.path()).filePath(u"seq"_s), 3);
    job.frame = [](int, MovieExporter::FrameDone done) { done(QImage()); };
    job.end = [&]() { ++ends; };
    QVERIFY(exporter.start(std::move(job), nullptr));
    QVERIFY(waitEnd(finished));
    QVERIFY(!finished.first().at(0).toBool());
    QVERIFY(!finished.first().at(1).toBool());
    QCOMPARE(ends, 1);
}

void TestMovieExporter::aFileMovieEncodesAndLeavesNoFramesBehind()
{
    if (MovieEncoder::ffmpegPath().isEmpty())
        QSKIP("ffmpeg is not installed");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = QDir(dir.path()).filePath(u"movie.mp4"_s);
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    QStringList phases;
    connect(&exporter, &MovieExporter::progressed, &exporter,
            [&](double, const QString &text) { phases << text; });
    QVERIFY(exporter.start(folderJob(file, 8), nullptr));
    QVERIFY(waitEnd(finished, 60000));
    QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(2).toString()));
    QVERIFY(QFileInfo(file).size() > 0);
    // The frames were next to the movie in a folder of their own, now gone.
    const QStringList left = QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    QCOMPARE(left, QStringList{ u"movie.mp4"_s });
    bool encoding = false;
    for (const QString &p : phases)
        encoding |= p.startsWith(u"Encoding"_s);
    QVERIFY(encoding);
}

namespace {
int g_destroyedRunning = 0;
void countProcessWarnings(QtMsgType, const QMessageLogContext &, const QString &msg)
{
    if (msg.contains(u"Destroyed while process"_s))
        ++g_destroyedRunning;
}
} // namespace

void TestMovieExporter::cancellingWhileEncodingLeavesNoMovieNorFrames()
{
    if (MovieEncoder::ffmpegPath().isEmpty())
        QSKIP("ffmpeg is not installed");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = QDir(dir.path()).filePath(u"movie.mp4"_s);
    // A movie the user already has under that name is not touched by a stopped encode.
    {
        QFile old(file);
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("keep me");
    }
    // ffmpeg is reaped before its QProcess goes: Qt warns, and leaves it running, otherwise.
    g_destroyedRunning = 0;
    const QtMessageHandler before = qInstallMessageHandler(countProcessWarnings);
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    connect(&exporter, &MovieExporter::progressed, &exporter, [&](double, const QString &text) {
        if (text.startsWith(u"Encoding"_s))
            QTimer::singleShot(150, &exporter, [&]() { exporter.cancel(); });   // ffmpeg is under way
    });
    QVERIFY(exporter.start(folderJob(file, 400), nullptr));
    QVERIFY(waitEnd(finished, 60000));
    QTest::qWait(100);   // the deletions that were queued
    qInstallMessageHandler(before);
    QCOMPARE(g_destroyedRunning, 0);
    // Either the cancel came in time (no movie, no frames) or the movie was already done.
    if (finished.first().at(1).toBool()) {
        QFile kept(file);
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), QByteArray("keep me"));
        QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
                 QStringList{ u"movie.mp4"_s });   // no part file, no frames
    }
}

void TestMovieExporter::theMovieIsWrittenToAPartFileFirst()
{
    QCOMPARE(MovieExporter::partPathFor(u"/a/b/orbit.mp4"_s), u"/a/b/orbit.part.mp4"_s);
    QVERIFY(MovieEncoder::isMovieFile(MovieExporter::partPathFor(u"/a/b/orbit.MP4"_s)));
    QVERIFY(MovieExporter::partPathFor(u"/a/b/orbit.mp4"_s) != u"/a/b/orbit.mp4"_s);
}

void TestMovieExporter::theSaveDialogsOpenInTheMoviesFolderElseDocuments()
{
    const QString movies = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString folder = MovieEncoder::defaultFolder();
    QVERIFY(!folder.isEmpty());
    QCOMPARE(folder, (!movies.isEmpty() && QFileInfo(movies).isDir()) ? movies : documents);
}

void TestMovieExporter::oneMovieAtATime()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    MovieExporter::Job slow = folderJob(QDir(dir.path()).filePath(u"a"_s), 3);
    slow.frame = [](int index, MovieExporter::FrameDone done) {
        QTimer::singleShot(20, [index, done]() { done(frameImage(index, QSize(64, 48))); });
    };
    QVERIFY(exporter.start(std::move(slow), nullptr));
    QString why;
    QVERIFY(!exporter.start(folderJob(QDir(dir.path()).filePath(u"b"_s), 3), &why));
    QVERIFY(why.contains(u"already"_s));
    QVERIFY(waitEnd(finished));
    QVERIFY(!QFileInfo::exists(QDir(dir.path()).filePath(u"b"_s)));
    // The next one starts once it ended.
    QVERIFY(exporter.start(folderJob(QDir(dir.path()).filePath(u"c"_s), 2), nullptr));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 10000);
}

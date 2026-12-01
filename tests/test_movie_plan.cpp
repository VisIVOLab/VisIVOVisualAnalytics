#include "TestMoviePlan.h"

#include "gui/MovieEncoder.h"
#include "gui/MoviePlan.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace Qt::Literals::StringLiterals;
using namespace visivo::movie;

void TestMoviePlan::thePresetsAreTheUsualSizes()
{
    QList<QSize> sizes;
    for (const SizePreset &p : presets())
        sizes.append(p.size);
    QVERIFY(sizes.contains(QSize(1280, 720)));
    QVERIFY(sizes.contains(QSize(1920, 1080)));
    QVERIFY(sizes.contains(QSize(3840, 2160)));
    for (const SizePreset &p : presets())
        QVERIFY2(sizeProblem(p.size).isEmpty(), qPrintable(p.label));
}

void TestMoviePlan::evenSidesRoundUp()
{
    QCOMPARE(evenSize(QSize(1920, 1080)), QSize(1920, 1080));
    QCOMPARE(evenSize(QSize(1921, 1079)), QSize(1922, 1080));
}

void TestMoviePlan::aFrameOfTheViewsShapeIsReadBackWhole()
{
    const Fit fit = coverFit(QSize(800, 450), QSize(1920, 1080));
    QCOMPARE(fit.fieldScale, 1.0);
    QCOMPARE(fit.tiles, 3);   // 2400 >= 1920
    QCOMPARE(fit.rendered, QSize(2400, 1350));
    QCOMPARE(fit.crop, QRect(0, 0, 2400, 1350));
}

void TestMoviePlan::aWiderFrameKeepsTheHeightAndCropsTheTiles()
{
    // 1080p from a 4:3 window: the scene's height is the view's, so the field
    // widens by 16:9 over 4:3 and the 3 x 3 tiles are cropped to 16:9.
    const Fit fit = coverFit(QSize(800, 600), QSize(1920, 1080));
    QVERIFY(qAbs(fit.fieldScale - (16.0 / 9.0) / (4.0 / 3.0)) < 1e-12);
    QCOMPARE(fit.tiles, 3);
    QCOMPARE(fit.rendered, QSize(2400, 1800));
    QCOMPARE(fit.crop.width(), 2400);
    QCOMPARE(fit.crop.height(), 1350);
    QCOMPARE(fit.crop.x(), 0);
    QCOMPARE(fit.crop.y(), 225);   // centred
    // Enough pixels: the crop is never smaller than the frame.
    QVERIFY(fit.crop.width() >= 1920 && fit.crop.height() >= 1080);
}

void TestMoviePlan::aTallerFrameKeepsTheWidth()
{
    const Fit fit = coverFit(QSize(800, 600), QSize(1080, 1920));
    QVERIFY(qAbs(fit.fieldScale - (4.0 / 3.0) / (9.0 / 16.0)) < 1e-12);
    QCOMPARE(fit.tiles, 4);   // 1920 / 600 = 3.2
    QCOMPARE(fit.rendered, QSize(3200, 2400));
    QCOMPARE(fit.crop.height(), 2400);
    QCOMPARE(fit.crop.width(), 1350);
    QCOMPARE(fit.crop.x(), 925);
    QCOMPARE(fit.crop.y(), 0);
    QVERIFY(fit.crop.width() >= 1080 && fit.crop.height() >= 1920);
}

void TestMoviePlan::aSmallFrameFromABigWindowNeedsOneTile()
{
    const Fit fit = coverFit(QSize(3000, 2000), QSize(1280, 720));
    QCOMPARE(fit.tiles, 1);
    QCOMPARE(fit.rendered, QSize(3000, 2000));
    QVERIFY(fit.crop.width() == 3000);
    QVERIFY(fit.crop.height() <= 2000);
    // The crop has the frame's shape.
    QVERIFY(qAbs(double(fit.crop.width()) / fit.crop.height() - 1280.0 / 720.0) < 0.01);
}

void TestMoviePlan::aViewWithoutASizeHasNoFit()
{
    QCOMPARE(coverFit(QSize(), QSize(1920, 1080)).tiles, 0);
    QCOMPARE(coverFit(QSize(800, 600), QSize()).tiles, 0);
    QCOMPARE(coverFit(QSize(0, 600), QSize(1920, 1080)).tiles, 0);
}

void TestMoviePlan::aWidenedFieldFramesMoreOfTheScene()
{
    QVERIFY(qAbs(widenedViewAngle(30.0, 1.0) - 30.0) < 1e-9);
    // tan(30 deg) x 2 = tan(half of the new angle).
    QVERIFY(qAbs(widenedViewAngle(60.0, 2.0) - 98.213) < 1e-2);
    QVERIFY(widenedViewAngle(30.0, 1.5) > 30.0);
    QVERIFY(widenedViewAngle(170.0, 10.0) < 180.0);
}

void TestMoviePlan::frameCountFollowsLengthAndRate()
{
    QCOMPARE(frameCount(12.0, 30), 360);
    QCOMPARE(frameCount(0.0, 30), 1);
    QCOMPARE(frameCount(1.5, 0), 2);   // a rate of 0 is read as 1
}

void TestMoviePlan::frameNamesFollowTheEncodersPattern()
{
    QCOMPARE(frameName(0), u"frame_00000.png"_s);
    QCOMPARE(frameName(123), u"frame_00123.png"_s);
    QCOMPARE(framePattern(), u"frame_%05d.png"_s);
}

void TestMoviePlan::theEncoderArgumentsPadOddSidesAndEndWithTheOutput()
{
    const QStringList args = ffmpegArguments(u"/tmp/frames"_s, 24, u"/tmp/out.mp4"_s);
    QCOMPARE(args.last(), u"/tmp/out.mp4"_s);
    const int rate = args.indexOf(u"-framerate"_s);
    QVERIFY(rate >= 0);
    QCOMPARE(args.at(rate + 1), u"24"_s);
    // A slow rate reaches ffmpeg as typed (a ray-traced movie at 10 fps came out at 30).
    const QStringList slow = ffmpegArguments(u"/tmp/frames"_s, 10, u"/tmp/out.mp4"_s);
    QCOMPARE(slow.at(slow.indexOf(u"-framerate"_s) + 1), u"10"_s);
    const int input = args.indexOf(u"-i"_s);
    QCOMPARE(args.at(input + 1), u"/tmp/frames/frame_%05d.png"_s);
    QVERIFY(args.contains(u"yuv420p"_s));
    QVERIFY(args.at(args.indexOf(u"-vf"_s) + 1).contains(u"ceil(iw/2)*2"_s));
}

void TestMoviePlan::aMovieRendersThenEncodesThenEnds()
{
    Progress p;
    QCOMPARE(p.phase(), Progress::Phase::Idle);
    QVERIFY(p.begin(3));
    QVERIFY(!p.begin(3));   // one at a time
    QCOMPARE(p.phase(), Progress::Phase::Rendering);
    for (int i = 0; i < 3; ++i) {
        QCOMPARE(p.next(), i);
        QVERIFY(!p.allAsked());
        QVERIFY(!p.startEncoding());   // not yet
        p.frameRendered();
    }
    QVERIFY(p.allAsked());
    QVERIFY(p.startEncoding());
    QCOMPARE(p.phase(), Progress::Phase::Encoding);
    QVERIFY(p.active());
    p.finish();
    QCOMPARE(p.phase(), Progress::Phase::Done);
    QVERIFY(p.ended() && !p.active());
    QCOMPARE(p.written(), 3);
    QVERIFY(p.begin(2));   // a new one may start once it ended
}

void TestMoviePlan::anEndIsFinal()
{
    Progress p;
    QVERIFY(p.begin(2));
    p.cancel();
    QCOMPARE(p.phase(), Progress::Phase::Cancelled);
    p.finish();
    p.fail();
    p.frameRendered();
    QCOMPARE(p.phase(), Progress::Phase::Cancelled);
    QCOMPARE(p.written(), 0);
    QVERIFY(!p.startEncoding());
}

void TestMoviePlan::cancellingStopsAnActiveMovieOnly()
{
    Progress p;
    p.cancel();   // nothing to cancel
    QCOMPARE(p.phase(), Progress::Phase::Idle);
    QVERIFY(p.begin(1));
    p.frameRendered();
    QVERIFY(p.startEncoding());
    p.cancel();   // while encoding
    QCOMPARE(p.phase(), Progress::Phase::Cancelled);
    p.finish();
    QCOMPARE(p.phase(), Progress::Phase::Cancelled);
}

void TestMoviePlan::aMovieWithNoFrameCannotBeEncoded()
{
    Progress p;
    QVERIFY(!p.begin(0));
    QVERIFY(p.begin(2));
    p.frameSkipped();
    p.frameSkipped();
    QVERIFY(p.allAsked());
    QVERIFY(!p.startEncoding());
    QVERIFY(p.active());   // the caller says why and fails it
    p.fail();
    QCOMPARE(p.phase(), Progress::Phase::Failed);
}

void TestMoviePlan::skippedFramesAreNotCounted()
{
    Progress p;
    QVERIFY(p.begin(4));
    p.frameRendered();
    p.frameSkipped();
    p.frameRendered();
    p.frameRendered();
    QCOMPARE(p.written(), 3);
    QCOMPARE(p.skipped(), 1);
    QVERIFY(p.startEncoding());
    // Past the last frame nothing more counts.
    p.frameRendered();
    QCOMPARE(p.written(), 3);
}

void TestMoviePlan::theFractionNeverGoesBack()
{
    Progress p;
    QCOMPARE(p.fraction(), 0.0);
    QVERIFY(p.begin(4));
    double last = 0.0;
    for (int i = 0; i < 4; ++i) {
        p.frameRendered();
        QVERIFY(p.fraction() >= last);
        last = p.fraction();
    }
    QVERIFY(p.startEncoding());
    QVERIFY(p.fraction() >= last);
    QVERIFY(p.fraction() < 1.0);
    p.finish();
    QCOMPARE(p.fraction(), 1.0);
}

namespace {
/// `n` small frames in `dir`, named as the encoder reads them.
bool writeFrames(const QString &dir, int n)
{
    for (int i = 0; i < n; ++i) {
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(QColor::fromHsv((i * 40) % 360, 200, 220));
        if (!image.save(QDir(dir).filePath(frameName(i)), "PNG"))
            return false;
    }
    return true;
}
} // namespace

void TestMoviePlan::theEncoderCopiesFramesWhenTheOutputIsAFolder()
{
    QTemporaryDir frames, out;
    QVERIFY(frames.isValid() && out.isValid());
    QVERIFY(writeFrames(frames.path(), 3));
    visivo::MovieEncoder encoder;
    QSignalSpy done(&encoder, &visivo::MovieEncoder::finished);
    const QString folder = QDir(out.path()).filePath(u"sequence"_s);
    QVERIFY(encoder.start(frames.path(), 3, 24, folder));
    QVERIFY(done.wait(5000) || !done.isEmpty());
    QCOMPARE(done.count(), 1);
    QVERIFY(done.first().at(0).toBool());
    for (int i = 0; i < 3; ++i)
        QVERIFY(QFileInfo::exists(QDir(folder).filePath(frameName(i))));
    QVERIFY(!encoder.start(frames.path(), 0, 24, folder));   // no frames, no movie
}

void TestMoviePlan::theEncoderMakesAnMp4WhenFfmpegIsThere()
{
    if (visivo::MovieEncoder::ffmpegPath().isEmpty())
        QSKIP("ffmpeg is not installed: the PNG sequence is the output, tested above");
    QTemporaryDir frames, out;
    QVERIFY(frames.isValid() && out.isValid());
    QVERIFY(writeFrames(frames.path(), 6));
    visivo::MovieEncoder encoder;
    QSignalSpy done(&encoder, &visivo::MovieEncoder::finished);
    const QString file = QDir(out.path()).filePath(u"movie.mp4"_s);
    QVERIFY(encoder.start(frames.path(), 6, 12, file));
    QVERIFY(encoder.running());
    QVERIFY(done.wait(30000));
    QVERIFY2(done.first().at(0).toBool(), qPrintable(done.first().at(1).toString()));
    QVERIFY(QFileInfo(file).size() > 0);
    QVERIFY(!encoder.running());
}

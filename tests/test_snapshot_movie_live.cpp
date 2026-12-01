#include "TestSnapshotMovieLive.h"

#include "app/BackendClient.h"
#include "gui/MovieExporter.h"
#include "gui/SnapshotMovie.h"

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace Qt::Literals::StringLiterals;
using namespace visivo;

namespace {

/// Where the synthetic run's clump is in output @p k (the generator of the test
/// moves it 8 units an output through the box face, in a box of 1000).
std::array<double, 3> truth(int k)
{
    return { std::fmod(990.0 + 8.0 * k, 1000.0), 500.0 + 4.0 * k, 480.0 - 2.0 * k };
}

} // namespace

// A run of six snapshots with a SubFind catalogue for the first four (the
// generator is backend/scripts/generate_demo_data.py, driven as the test's setup
// notes say), filmed with the object followed: the output the object is picked in
// is 1, so the catalogue finds it by its most bound particle's ID going down, by
// the nearest object and the ID again going up, and the density peak of the
// particles where the catalogue ends.
void TestSnapshotMovieLive::aRunIsFilmedFollowingItsObject()
{
    const QString url = qEnvironmentVariable("VISIVO_MOVIE_E2E_URL");
    const QString token = qEnvironmentVariable("VISIVO_MOVIE_E2E_TOKEN");
    const QString dir = qEnvironmentVariable("VISIVO_MOVIE_E2E_DIR");
    if (url.isEmpty() || dir.isEmpty())
        QSKIP("no live backend (set VISIVO_MOVIE_E2E_URL, _TOKEN and _DIR: the synthetic run)");

    BackendClient client(url, token);
    const BackendCatalogueInfo snapshot = client.openCatalogue(dir + u"/snap_001"_s, u"gadget"_s);
    QVERIFY2(snapshot.valid, qPrintable(snapshot.error));
    const BackendPointSeriesResult series = client.requestPointSeries(snapshot.datasetId, true);
    QVERIFY2(series.valid, qPrintable(series.error));
    QCOMPARE(series.paths.size(), 6);
    const BackendCatalogueInfo catalogue = client.openCatalogue(
            dir + u"/cat/sub_001::gadget-type=1"_s, u"gadget"_s);
    QVERIFY2(catalogue.valid, qPrintable(catalogue.error));

    SimulationContext context;
    context.valid = true;
    context.box = 1000.0;
    context.paths = series.paths;
    context.numbers = series.numbers;
    context.index = series.index;
    context.objectIndex = 1;
    track::Object object;
    object.position = truth(1);
    object.id = 1005;
    object.radius = 4.0;
    context.object = object;
    context.objectLabel = u"subhalo 0"_s;
    context.catalogueDatasetId = catalogue.datasetId;

    SnapshotMovie::Spec spec;
    spec.backendUrl = url;
    spec.token = token;
    spec.sessionId = snapshot.sessionId;
    spec.request = QJsonObject{ { u"mode"_s, u"light"_s }, { u"neighbours"_s, 16 } };
    spec.context = context;
    spec.schedule = simmovie::schedule({ 0, 1, 2, 3, 4, 5 }, 2);
    spec.size = QSize(480, 270);
    framing::Camera start;
    start.position = { truth(1)[0], truth(1)[1], truth(1)[2] + 150.0 };
    start.focal = truth(1);
    spec.startCamera = start;
    spec.motion.kind = campath::MotionKind::Hold;
    spec.follow = true;
    struct Drawn
    {
        QJsonObject camera;
        QString date;
        double kpcPerUnit;
    };
    QList<Drawn> drawn;
    spec.annotate = [&drawn](QImage &, const QJsonObject &camera, const QString &date,
                             double kpcPerUnit) { drawn.append({ camera, date, kpcPerUnit }); };

    QTemporaryDir out;
    QVERIFY(out.isValid());
    SnapshotMovie movie(spec);
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    QString why;
    QVERIFY2(exporter.start(movie.job(out.filePath(u"frames"_s), 10), &why), qPrintable(why));
    QVERIFY(finished.wait(240000));
    QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(2).toString()));

    // Twelve frames, written as a PNG sequence.
    QCOMPARE(QDir(out.filePath(u"frames"_s)).entryList({ u"frame_*.png"_s }).size(), 12);
    QCOMPARE(drawn.size(), 12);
    for (int i = 0; i < 12; ++i) {
        const int k = i / 2;
        const double a = 0.4 + 0.1 * k;
        // Each frame is dated, and scaled, by its own output.
        QCOMPARE(drawn[i].date, stamp::dateText(1.0 / a - 1.0, a));
        QVERIFY2(std::abs(drawn[i].kpcPerUnit - a / 0.7) < 1e-6, qPrintable(QString::number(i)));
        // And the camera is on the object: the catalogue's own position while the
        // catalogue lasts, the density peak after it.
        const auto cam = framing::cameraFromJson(drawn[i].camera);
        QVERIFY(cam);
        QVERIFY2(track::distance(cam->focal, truth(k), 1000.0) < 3.0,
                 qPrintable(u"frame %1: focal (%2, %3, %4)"_s.arg(i).arg(cam->focal[0])
                                    .arg(cam->focal[1]).arg(cam->focal[2])));
        // The camera keeps its distance from the object.
        QVERIFY(std::abs(track::distance(cam->position, cam->focal, 0.0) - 150.0) < 1e-6);
    }
    const QString summary = movie.summary();
    qInfo().noquote() << summary;
    QVERIFY(summary.contains(u"2 × most bound particle ID"_s));
    QVERIFY(summary.contains(u"1 × nearest object in the catalogue"_s));
    QVERIFY(summary.contains(u"2 × density peak of the particles"_s));
}

// Cancel while a frame is being rendered: the movie ends cancelled, promptly, with
// nothing written, and the output it had open is closed on the backend.
void TestSnapshotMovieLive::aCancelledRunStopsAtOnce()
{
    const QString url = qEnvironmentVariable("VISIVO_MOVIE_E2E_URL");
    const QString token = qEnvironmentVariable("VISIVO_MOVIE_E2E_TOKEN");
    const QString dir = qEnvironmentVariable("VISIVO_MOVIE_E2E_DIR");
    if (url.isEmpty() || dir.isEmpty())
        QSKIP("no live backend (set VISIVO_MOVIE_E2E_URL, _TOKEN and _DIR: the synthetic run)");

    BackendClient client(url, token);
    const BackendCatalogueInfo snapshot = client.openCatalogue(dir + u"/snap_001"_s, u"gadget"_s);
    QVERIFY2(snapshot.valid, qPrintable(snapshot.error));
    const BackendPointSeriesResult series = client.requestPointSeries(snapshot.datasetId, true);
    QVERIFY2(series.valid, qPrintable(series.error));

    SnapshotMovie::Spec spec;
    spec.backendUrl = url;
    spec.token = token;
    spec.sessionId = snapshot.sessionId;
    spec.request = QJsonObject{ { u"mode"_s, u"light"_s }, { u"neighbours"_s, 16 } };
    spec.context.valid = true;
    spec.context.paths = series.paths;
    spec.context.numbers = series.numbers;
    spec.context.index = series.index;
    spec.schedule = simmovie::schedule({ 0, 1, 2, 3, 4, 5 }, 40);
    spec.size = QSize(1920, 1080);
    framing::Camera start;
    start.position = { 500.0, 500.0, 900.0 };
    start.focal = { 500.0, 500.0, 480.0 };
    spec.startCamera = start;
    spec.motion.kind = campath::MotionKind::Orbit;

    QTemporaryDir out;
    QVERIFY(out.isValid());
    SnapshotMovie movie(spec);
    MovieExporter exporter;
    QSignalSpy finished(&exporter, &MovieExporter::finished);
    QString why;
    QVERIFY2(exporter.start(movie.job(out.filePath(u"movie.mp4"_s), 30), &why), qPrintable(why));
    // The GUI keeps answering while the frames are on their way.
    QTest::qWait(1500);
    QVERIFY(exporter.running());
    QElapsedTimer timer;
    timer.start();
    exporter.cancel();
    QCOMPARE(finished.count(), 1);
    QVERIFY(finished.first().at(1).toBool());   // cancelled
    // Whatever was in flight ends and is dropped; nothing was written.
    QTest::qWait(500);
    QVERIFY(timer.elapsed() < 5000);
    QVERIFY(!QFile::exists(out.filePath(u"movie.mp4"_s)));
}

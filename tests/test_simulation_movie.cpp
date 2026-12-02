#include "TestSimulationMovie.h"

#include "gui/CameraPath.h"
#include "gui/FrameStamp.h"
#include "gui/ObjectTrack.h"
#include "gui/SnapshotMoviePlan.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <cmath>

using namespace visivo;
using campath::Camera;
using campath::CameraPath;
using campath::Motion;
using campath::MotionKind;

namespace {

Camera camera(double x, double y, double z, double fx = 0, double fy = 0, double fz = 0)
{
    Camera c;
    c.position = { x, y, z };
    c.focal = { fx, fy, fz };
    c.viewUp = { 0, 1, 0 };
    c.viewAngle = 30.0;
    return c;
}

double distanceOf(const Camera &c)
{
    return track::distance(c.position, c.focal, 0.0);
}

bool near(const std::array<double, 3> &a, const std::array<double, 3> &b, double eps = 1e-9)
{
    return track::distance(a, b, 0.0) < eps;
}

track::Object object(double x, double y, double z, quint64 id = 0, double mass = 1.0,
                     double radius = 1.0)
{
    track::Object o;
    o.position = { x, y, z };
    o.id = id;
    o.mass = mass;
    o.radius = radius;
    return o;
}

} // namespace

// ── Camera paths ────────────────────────────────────────────────────────────

void TestSimulationMovie::aPathStartsAndEndsOnItsKeyframes()
{
    CameraPath path;
    path.add(camera(0, 0, 10));
    path.add(camera(10, 0, 0, 1, 0, 0));
    path.add(camera(0, 5, -20, 0, 2, 0));
    const QList<Camera> cams = path.cameras(30);
    QCOMPARE(cams.size(), 30);
    QVERIFY(near(cams.first().position, { 0, 0, 10 }));
    QVERIFY(near(cams.last().position, { 0, 5, -20 }));
    QVERIFY(near(cams.last().focal, { 0, 2, 0 }));
    QVERIFY(near(path.cameras(1).first().position, { 0, 0, 10 }));   // one frame: the first keyframe
}

void TestSimulationMovie::twoKeyframesMeetHalfWayAtTheGeometricMeanDistance()
{
    CameraPath path;
    path.add(camera(0, 0, 100));
    path.add(camera(0, 0, 1));
    const Camera mid = path.at(0.5);
    // Distances move in their logarithms: a fly-in feels the same at any scale.
    QVERIFY(std::abs(distanceOf(mid) - 10.0) < 1e-9);
    QVERIFY(near(mid.focal, { 0, 0, 0 }));
}

void TestSimulationMovie::aSplinePassesThroughTheMiddleKeyframe()
{
    CameraPath path;
    path.add(camera(0, 0, 10));
    path.add(camera(10, 0, 0));
    path.add(camera(0, 0, -10));
    // Three keyframes, evenly spaced in time: the middle one at half the way.
    const Camera mid = path.at(0.5, false);
    QVERIFY(near(mid.position, { 10, 0, 0 }, 1e-9));
    // And between the first two it stays on the near side of the orbit, not a chord.
    QVERIFY(distanceOf(path.at(0.25, false)) > 9.9);
}

void TestSimulationMovie::easingSlowsTheEndsOnly()
{
    CameraPath path;
    path.add(camera(0, 0, 10, 0, 0, 0));
    path.add(camera(0, 0, 10, 100, 0, 0));
    // Focal point from x = 0 to 100.
    const double plain = path.at(0.1, false).focal[0];
    const double eased = path.at(0.1, true).focal[0];
    QVERIFY(eased < plain * 0.2);
    QVERIFY(std::abs(path.at(0.5, true).focal[0] - path.at(0.5, false).focal[0]) < 1e-9);
    QVERIFY(std::abs(campath::easeInOut(0.0)) < 1e-12);
    QVERIFY(std::abs(campath::easeInOut(1.0) - 1.0) < 1e-12);
    QVERIFY(std::abs(campath::easeInOut(2.0) - 1.0) < 1e-12);   // clamped
}

void TestSimulationMovie::keyframesAreAddedListedMovedAndRemoved()
{
    CameraPath path;
    QVERIFY(path.isEmpty());
    path.add(camera(1, 0, 0));
    path.add(camera(2, 0, 0));
    path.add(camera(3, 0, 0));
    QVERIFY(path.insert(1, camera(9, 0, 0)));
    QVERIFY(!path.insert(7, camera(0, 0, 1)));
    QCOMPARE(path.size(), 4);
    QCOMPARE(path.key(1).position[0], 9.0);
    QVERIFY(path.move(1, 3));   // 9 goes last
    QCOMPARE(path.key(3).position[0], 9.0);
    QCOMPARE(path.key(1).position[0], 2.0);
    QVERIFY(!path.move(0, 4));
    QVERIFY(path.replace(0, camera(5, 0, 0)));
    QCOMPARE(path.key(0).position[0], 5.0);
    QVERIFY(path.remove(0));
    QVERIFY(!path.remove(9));
    QCOMPARE(path.size(), 3);
    path.clear();
    QVERIFY(path.isEmpty());
    // A path with nothing in it, or a single keyframe, does not fail.
    QCOMPARE(path.cameras(3).size(), 3);
    path.add(camera(4, 0, 0));
    QCOMPARE(path.at(0.7).position[0], 4.0);
}

void TestSimulationMovie::theViewUpStaysPerpendicularToTheView()
{
    CameraPath path;
    path.add(camera(0, 0, 10));
    path.add(camera(10, 0, 0));
    for (const Camera &c : path.cameras(9)) {
        const double vx = c.position[0] - c.focal[0], vy = c.position[1] - c.focal[1],
                     vz = c.position[2] - c.focal[2];
        const double along = (vx * c.viewUp[0] + vy * c.viewUp[1] + vz * c.viewUp[2])
                / distanceOf(c);
        QVERIFY(std::abs(along) < 1e-9);
        QVERIFY(std::abs(std::sqrt(c.viewUp[0] * c.viewUp[0] + c.viewUp[1] * c.viewUp[1]
                                   + c.viewUp[2] * c.viewUp[2]) - 1.0) < 1e-9);
    }
}

void TestSimulationMovie::aRollBetweenTwoCamerasTurnsTheViewUpSmoothly()
{
    // Same view direction, opposite ups: the camera rolls half a turn; blending the
    // two ups as vectors would pass through zero and flip.
    Camera upside = camera(0, 0, 10);
    upside.viewUp = { 0, -1, 0 };
    CameraPath path;
    path.add(camera(0, 0, 10));
    path.add(upside);
    double previousAngle = 0.0;
    for (const Camera &c : path.cameras(21, false)) {
        QVERIFY(near(c.position, { 0, 0, 10 }, 1e-9));              // still looking along z
        QVERIFY(std::abs(c.viewUp[2]) < 1e-9);                        // up stays across the view
        QVERIFY(std::abs(std::hypot(c.viewUp[0], c.viewUp[1]) - 1.0) < 1e-9);
        // The roll angle of the up from +y, unwrapped: one steady turn (never
        // more than a quarter of the half turn between frames, never back).
        const double angle = std::atan2(std::abs(c.viewUp[0]), c.viewUp[1]);
        QVERIFY(angle >= previousAngle - 1e-9);
        QVERIFY(angle - previousAngle < M_PI / 4.0);
        previousAngle = angle;
    }
    QVERIFY(std::abs(previousAngle - M_PI) < 1e-6);
    // Half way it is a quarter turn: up across the screen.
    const Camera middle = path.at(0.5, false);
    QVERIFY(std::abs(middle.viewUp[1]) < 1e-9);
    QVERIFY(std::abs(std::abs(middle.viewUp[0]) - 1.0) < 1e-9);
}

void TestSimulationMovie::aQuarterTurnRollKeepsTheViewAndMeetsHalfWay()
{
    Camera rolled = camera(0, 0, 10);
    rolled.viewUp = { 1, 0, 0 };
    CameraPath path;
    path.add(camera(0, 0, 10));
    path.add(rolled);
    const Camera middle = path.at(0.5, false);
    QVERIFY(near(middle.position, { 0, 0, 10 }, 1e-9));
    const double h = std::sqrt(0.5);
    QVERIFY(near(middle.viewUp, { h, h, 0 }, 1e-9));
    // Through three keyframes the ups follow on without a jump at the middle one.
    Camera third = camera(0, 0, 10);
    third.viewUp = { 0, -1, 0 };
    path.add(third);
    const Camera before = path.at(0.499, false), after = path.at(0.501, false);
    QVERIFY(near(before.viewUp, after.viewUp, 2e-2));
    QVERIFY(near(path.at(0.5, false).viewUp, { 1, 0, 0 }, 1e-9));
}

void TestSimulationMovie::aFlyToEndsOnTheFramedObject()
{
    Motion motion;
    motion.kind = MotionKind::FlyTo;
    motion.target = { 50, 60, 70 };
    motion.radius = 2.0;
    const Camera start = camera(0, 0, 100);
    const QList<Camera> cams = campath::camerasOf(start, motion, 25);
    QCOMPARE(cams.size(), 25);
    QVERIFY(near(cams.first().position, start.position));
    const Camera framed = framing::frameTarget(start, motion.target, motion.radius, 1.0);
    QVERIFY(near(cams.last().position, framed.position, 1e-9));
    QVERIFY(near(cams.last().focal, { 50, 60, 70 }));
    // It arrives from the direction it looked along: the offset is parallel to the start's.
    QVERIFY(std::abs(cams.last().position[0] - 50.0) < 1e-9);
    QVERIFY(std::abs(cams.last().position[1] - 60.0) < 1e-9);
    QVERIFY(cams.last().position[2] > 70.0);
}

void TestSimulationMovie::anOrbitIsTheCardsOrbit()
{
    Motion motion;
    motion.kind = MotionKind::Orbit;
    motion.degrees = 360.0;
    const Camera start = camera(0, 0, 10);
    const QList<Camera> cams = campath::camerasOf(start, motion, 4);
    const QList<QJsonObject> expected = orbitCameras(framing::cameraToJson(start), 4, 360.0);
    QCOMPARE(cams.size(), 4);
    for (int i = 0; i < 4; ++i)
        QVERIFY(near(cams[i].position, framing::cameraFromJson(expected[i])->position));
}

void TestSimulationMovie::aMovieWithoutAMotionHoldsTheView()
{
    Motion motion;
    motion.kind = MotionKind::Hold;
    const QList<Camera> cams = campath::camerasOf(camera(1, 2, 3), motion, 5);
    QCOMPARE(cams.size(), 5);
    for (const Camera &c : cams)
        QVERIFY(near(c.position, { 1, 2, 3 }));
    // Keyframes with none held: the same.
    motion.kind = MotionKind::Keyframes;
    QCOMPARE(campath::camerasOf(camera(1, 2, 3), motion, 3).size(), 3);
}

// ── Frames over outputs ─────────────────────────────────────────────────────

void TestSimulationMovie::unfinishedOutputsAreLeftOut()
{
    const QVector<bool> openable{ true, true, false, true, false, true };
    QCOMPARE(simmovie::usableOutputs(openable, 6, -1, -1), (QVector<int>{ 0, 1, 3, 5 }));
    QCOMPARE(simmovie::usableOutputs(openable, 6, 1, 3), (QVector<int>{ 1, 3 }));
    // A range given backwards is the same range.
    QCOMPARE(simmovie::usableOutputs(openable, 6, 3, 1), (QVector<int>{ 1, 3 }));
    // An older backend marks nothing: every output counts.
    QCOMPARE(simmovie::usableOutputs({}, 3, -1, -1), (QVector<int>{ 0, 1, 2 }));
    QVERIFY(simmovie::usableOutputs(openable, 0, -1, -1).isEmpty());
    // Out-of-range ends are brought into the series.
    QCOMPARE(simmovie::usableOutputs(openable, 6, 4, 40), (QVector<int>{ 5 }));
}

void TestSimulationMovie::everyOutputGetsItsFrames()
{
    const auto plan = simmovie::schedule({ 0, 1, 3 }, simmovie::framesPerOutput(0.5, 30));
    QCOMPARE(plan.perOutput, 15);
    QCOMPARE(plan.frames(), 45);
    QCOMPARE(plan.outputOf(0), 0);
    QCOMPARE(plan.outputOf(14), 0);
    QCOMPARE(plan.outputOf(15), 1);
    QCOMPARE(plan.outputOf(44), 3);
    QCOMPARE(plan.outputOf(45), -1);
    QCOMPARE(plan.outputOf(-1), -1);
    QVERIFY(plan.opensOutput(0) && plan.opensOutput(15) && !plan.opensOutput(16));
    QCOMPARE(plan.subFrame(31), 1);
    // Never fewer than one frame an output.
    QCOMPARE(simmovie::framesPerOutput(0.0, 30), 1);
    QCOMPARE(simmovie::schedule({ 2 }, 0).frames(), 1);
}

void TestSimulationMovie::aMovieKnowsHowFarAlongAFrameIs()
{
    const auto plan = simmovie::schedule({ 0, 1 }, 5);
    QCOMPARE(plan.fraction(0), 0.0);
    QCOMPARE(plan.fraction(9), 1.0);
    QVERIFY(std::abs(plan.fraction(3) - 3.0 / 9.0) < 1e-12);
    QCOMPARE(simmovie::schedule({ 4 }, 1).fraction(0), 0.0);   // one frame: the start
}

// ── Following an object ─────────────────────────────────────────────────────

void TestSimulationMovie::theMostBoundParticleNamesTheObject()
{
    track::Track tr(object(10, 10, 10, 777, 5.0, 1.0), 0.0, 0.5);
    // The subhalo with the ID is 4 units away (inside ten reaches of 3), another
    // object stands right at the expected place with another ID.
    const QList<track::Object> sameId{ object(14, 10, 10, 777, 5.0) };
    const QList<track::Object> nearby{ object(10.1, 10, 10, 5, 5.0) };
    const auto step = track::matchInCatalogue(tr, sameId, nearby);
    QVERIFY(step.has_value());
    QCOMPARE(step->method, track::Method::MostBoundId);
    QCOMPARE(step->object.position[0], 14.0);
    // An ID so far away that it cannot be the object (ID reuse) is not taken.
    const QList<track::Object> far{ object(10 + 40, 10, 10, 777, 5.0) };
    const auto refused = track::matchInCatalogue(tr, far, nearby);
    QVERIFY(refused.has_value());
    QCOMPARE(refused->method, track::Method::NearestObject);
}

void TestSimulationMovie::theNearestObjectOfASimilarMassIsTheFallback()
{
    track::Track tr(object(10, 10, 10, 0, 5.0, 1.0), 0.0, 0.5);
    const QList<track::Object> nearby{ object(12.5, 10, 10, 1, 4.0), object(11.0, 10, 10, 2, 6.0),
                                       object(14, 10, 10, 3, 5.0) };
    const auto step = track::matchInCatalogue(tr, {}, nearby);
    QVERIFY(step);
    QCOMPARE(step->method, track::Method::NearestObject);
    QCOMPARE(step->object.position[0], 11.0);   // the closest within reach 3
    // Nothing within the reach: no match.
    QVERIFY(!track::matchInCatalogue(tr, {}, { object(20, 10, 10, 4, 5.0) }));
}

void TestSimulationMovie::aHeavierNeighbourIsNotTheObject()
{
    track::Track tr(object(10, 10, 10, 0, 5.0, 1.0), 0.0, 0.5);
    // A group ten times heavier right on the object is its host, not the object.
    QVERIFY(!track::matchInCatalogue(tr, {}, { object(10.2, 10, 10, 9, 50.0) }));
    // A mass nobody knows does not exclude.
    QVERIFY(track::matchInCatalogue(tr, {}, { object(10.2, 10, 10, 9, track::kNaN) }));
}

void TestSimulationMovie::theBoxIsPeriodic()
{
    track::Track tr(object(99.0, 50, 50, 5, 1.0, 1.0), 100.0, 0.5);
    // The object crossed the box face: it is at x = 1 now, 2 away through the face.
    const auto step = track::matchInCatalogue(tr, { object(1.0, 50, 50, 5, 1.0) }, {});
    QVERIFY(step);
    QCOMPARE(step->method, track::Method::MostBoundId);
    QCOMPARE(track::distance({ 99, 0, 0 }, { 1, 0, 0 }, 100.0), 2.0);
    QCOMPARE(track::wrapped({ 101.5, -0.5, 50 }, 100.0)[0], 1.5);
    QCOMPARE(track::wrapped({ 101.5, -0.5, 50 }, 100.0)[1], 99.5);
    QCOMPARE(track::wrapped({ 101.5, -0.5, 50 }, 0.0)[0], 101.5);   // no box: as given
}

void TestSimulationMovie::aBoxCentredOnTheOriginKeepsItsOwnRange()
{
    // Coordinates from -50 to 50, as a zoom-in run is often kept: the box starts
    // at -50, not at 0, so a target at -10 stays at -10.
    const double box = 100.0;
    QCOMPARE(track::boxOrigin(-49.9, 49.8, box), -50.0);
    QCOMPARE(track::boxOrigin(0.1, 99.9, box), 0.0);
    QCOMPARE(track::boxOrigin(-0.2, 99.9, box), 0.0);   // a few values just below zero: as written
    // A [0, box) patch with one value just below zero is not a centred box: a
    // target at 60 must not be wrapped to -40.
    QCOMPARE(track::boxOrigin(-0.2, 40.0, box), 0.0);
    QCOMPARE(track::wrapped({ 60, 0, 0 }, box, track::boxOrigin(-0.2, 40.0, box))[0], 60.0);
    // Little evidence either way (a patch that does not reach a quarter box below
    // zero): the box is taken as written.
    QCOMPARE(track::boxOrigin(-12.0, 8.0, box), 0.0);
    QCOMPARE(track::boxOrigin(track::kNaN, 5.0, box), 0.0);
    QCOMPARE(track::wrapped({ -10, 49, -50 }, box, -50.0)[0], -10.0);
    QCOMPARE(track::wrapped({ -10, 49, -50 }, box, -50.0)[2], -50.0);
    QCOMPARE(track::wrapped({ 52, -52, 0 }, box, -50.0)[0], -48.0);
    QCOMPARE(track::wrapped({ 52, -52, 0 }, box, -50.0)[1], 48.0);
    // A coasting object at -10 is aimed at -10 (+ its heading), not at 90.
    track::Track tr(object(-12, 0, 0, 1, 5.0, 1.0), box, 0.5, -50.0);
    track::Step first;
    first.method = track::Method::MostBoundId;
    first.object = object(-10, 0, 0, 1, 5.0);
    tr.accept(first);
    const auto lost = track::fromPeak(tr, std::nullopt);
    QCOMPARE(lost.method, track::Method::Coasting);
    QCOMPARE(lost.object.position[0], -8.0);
    // A peak is wrapped into the same range.
    QCOMPARE(track::fromPeak(tr, track::Vec{ -9.0, 0, 0 }).object.position[0], -9.0);
    // Across the face the track stays continuous (the step is the short way round)
    // and the position comes out on the other side of the range.
    track::Track runner(object(-49, 0, 0, 1, 5.0, 1.0), box, 0.5, -50.0);
    track::Step step;
    step.method = track::Method::NearestObject;
    step.object = object(48.0, 0, 0, 1, 5.0);   // 3 further on through the face (-49 - 3 = -52)
    runner.accept(step);
    QCOMPARE(runner.expected()[0], 45.0);        // 48 - 3
    QCOMPARE(track::distance(runner.last().position, { -49, 0, 0 }, box), 3.0);
}

void TestSimulationMovie::mostBoundIdsPast2Pow53AreKeptWhole()
{
    constexpr quint64 big = (quint64(1) << 53) + 1;   // a double reads it as 2^53
    // As the backend sends it (an integer or a string) it is exact.
    QCOMPARE(track::idFromVariant(QVariant::fromValue<qulonglong>(big)), big);
    QCOMPARE(track::idFromVariant(QVariant::fromValue<qlonglong>(qint64(big))), big);
    QCOMPARE(track::idFromVariant(QString::number(big)), big);
    // Through JSON, the way the backend's rows arrive.
    const QJsonDocument doc = QJsonDocument::fromJson(
            QStringLiteral("{\"most_bound_id\": %1}").arg(big).toUtf8());
    QCOMPARE(track::idFromVariant(doc.object().toVariantMap().value(QStringLiteral("most_bound_id"))),
             big);
    // A double that has already lost the digits is not trusted; a small one is.
    QCOMPARE(track::idFromVariant(double(big)), quint64(0));
    QCOMPARE(track::idFromVariant(1234.0), quint64(1234));
    QCOMPARE(track::idFromVariant(QVariant()), quint64(0));
    QCOMPARE(track::idFromVariant(-5.0), quint64(0));
    // Two IDs that a double cannot tell apart are told apart by the match.
    track::Track tr(object(0, 0, 0, big, 1.0, 1.0), 0.0, 1.0);
    const auto step = track::matchInCatalogue(
            tr, { object(0.5, 0, 0, big - 1), object(1.0, 0, 0, big) }, {});
    QVERIFY(step);
    QCOMPARE(step->object.id, big);
    QCOMPARE(step->object.position[0], 1.0);
}

void TestSimulationMovie::theDensityPeakIsTakenNearTheExpectedPlace()
{
    track::Track tr(object(10, 10, 10, 1, 5.0, 1.0), 0.0, 0.5);
    const auto near_ = track::fromPeak(tr, track::Vec{ 11.0, 10, 10 });
    QCOMPARE(near_.method, track::Method::DensityPeak);
    QCOMPARE(near_.object.position[0], 11.0);
    // Another clump, far away, is not the object.
    const auto far_ = track::fromPeak(tr, track::Vec{ 40.0, 10, 10 });
    QCOMPARE(far_.method, track::Method::Coasting);
    QCOMPARE(far_.object.position[0], 10.0);
    QCOMPARE(track::fromPeak(tr, std::nullopt).method, track::Method::Coasting);
}

void TestSimulationMovie::aLostObjectCoastsOnItsHeading()
{
    track::Track tr(object(10, 10, 10, 1, 5.0, 1.0), 0.0, 0.5);
    track::Step first;
    first.method = track::Method::MostBoundId;
    first.object = object(12, 10, 10, 1, 5.0);
    tr.accept(first);
    // Expected: 2 more along x (the step is shorter than the reach of 3).
    QCOMPARE(tr.expected()[0], 14.0);
    const auto lost = track::fromPeak(tr, std::nullopt);
    QCOMPARE(lost.method, track::Method::Coasting);
    tr.accept(lost);
    QCOMPARE(tr.last().position[0], 14.0);
    QCOMPARE(tr.expected()[0], 16.0);   // the heading is kept
    // A step longer than the reach is capped, so a wrong match cannot throw the camera.
    track::Track fast(object(0, 0, 0, 1, 1.0, 1.0), 0.0, 0.5);
    track::Step jump;
    jump.method = track::Method::NearestObject;
    jump.object = object(30, 0, 0, 1, 1.0);
    fast.accept(jump);
    QCOMPARE(fast.expected()[0], 33.0);   // reach is 3 radii
}

void TestSimulationMovie::aSyntheticRunIsFollowedToItsEnd()
{
    // A run of 12 outputs in a box of 100: the object moves (3, 1, -2) an output
    // and crosses the box face in x; its most bound particle changes at output 8; the
    // catalogues of the last two outputs are not there; the last one has no
    // particles near either.
    const double box = 100.0;
    const track::Vec step{ 3, 1, -2 };
    const auto truth = [&](int k) {
        return track::wrapped({ 94.0 + step[0] * k, 50.0 + step[1] * k, 50.0 + step[2] * k }, box);
    };
    track::Track tr(object(truth(0)[0], truth(0)[1], truth(0)[2], 777, 10.0, 1.0), box, 0.5);
    QList<track::Method> methods;
    for (int k = 1; k < 12; ++k) {
        const track::Vec p = truth(k);
        const quint64 id = k < 8 ? 777 : 888;
        std::optional<track::Step> found;
        if (k <= 9) {
            // The catalogue: the object (with the ID of its output), and a host group ten
            // times heavier whose centre lies right at the object.
            QList<track::Object> sameId, nearby;
            nearby << object(p[0] + 0.1, p[1], p[2], 3, 100.0)
                   << object(p[0] + 0.3, p[1] - 0.2, p[2], id, 9.0, 1.0);
            if (id == 777)
                sameId << object(p[0] + 0.3, p[1] - 0.2, p[2], 777, 9.0, 1.0);
            found = track::matchInCatalogue(tr, sameId, nearby);
        }
        track::Step s;
        if (found) {
            s = *found;
        } else {
            s = track::fromPeak(tr, k == 11 ? std::optional<track::Vec>()
                                            : std::optional<track::Vec>(
                                                      track::Vec{ p[0] + 0.2, p[1], p[2] }));
        }
        methods << s.method;
        tr.accept(s);
        // Never further than one radius from the truth, the last output included (the
        // object keeps its heading, which is where it went).
        QVERIFY2(track::distance(tr.last().position, p, box) < 1.0, qPrintable(QString::number(k)));
    }
    QCOMPARE(methods.at(0), track::Method::MostBoundId);                // output 1
    QCOMPARE(methods.at(6), track::Method::MostBoundId);                // output 7, last with the ID
    QCOMPARE(methods.at(7), track::Method::NearestObject);              // output 8: the ID changed
    QCOMPARE(methods.at(9), track::Method::DensityPeak);                // output 10: no catalogue
    QCOMPARE(methods.at(10), track::Method::Coasting);                  // output 11: nothing found
    // The ID it was last found by is the object's name from output 8 on; a density
    // peak reads no ID and keeps it.
    QCOMPARE(tr.last().id, quint64(888));
}

// ── What a frame says ───────────────────────────────────────────────────────

void TestSimulationMovie::theDateIsTheRedshiftOrTheTime()
{
    QCOMPARE(stamp::dateText(1.2345, 0.3), QStringLiteral("z = 1.234"));
    QCOMPARE(stamp::dateText(0.0, 1.0), QStringLiteral("z = 0.000"));   // the last output is a redshift
    QCOMPARE(stamp::dateText(12.34, 0.07), QStringLiteral("z = 12.34"));
    // An isolated run: a time, and no redshift.
    QCOMPARE(stamp::dateText(-1.0, 2.5), QStringLiteral("t = 2.5"));
    QCOMPARE(stamp::dateText(std::nan(""), 2.5), QStringLiteral("t = 2.5"));
    QVERIFY(stamp::dateText(std::nan(""), std::nan("")).isEmpty());
}

void TestSimulationMovie::roundLengthsAreOneTwoOrFive()
{
    QCOMPARE(stamp::roundLength(1.0), 1.0);
    QCOMPARE(stamp::roundLength(37.0), 20.0);
    QCOMPARE(stamp::roundLength(99.0), 50.0);
    QCOMPARE(stamp::roundLength(100.0), 100.0);
    QCOMPARE(stamp::roundLength(0.3), 0.2);
    QCOMPARE(stamp::roundLength(0.0), 0.0);
    QCOMPARE(stamp::roundLength(-4.0), 0.0);
    QCOMPARE(stamp::roundLength(std::nan("")), 0.0);
}

void TestSimulationMovie::theScaleBarFollowsTheCameraDistance()
{
    // A camera 100 units from its focus at 30 degrees sees 2 * 100 * tan(15 deg) = 53.59 high.
    const Camera cam = camera(0, 0, 100);
    QVERIFY(std::abs(stamp::viewHeight(cam) - 2.0 * 100.0 * std::tan(15.0 * M_PI / 180.0)) < 1e-9);
    // 1 unit = 1 kpc, a 1080 px frame: 53.59 kpc across, the bar at most 25 % of the height.
    const auto bar = stamp::scaleBar(stamp::viewHeight(cam), 1.0, 1080);
    QVERIFY(bar.valid);
    QCOMPARE(bar.kpc, 10.0);   // 13.4 kpc rounded down
    QVERIFY(std::abs(bar.pixels - 10.0 / stamp::viewHeight(cam) * 1080) < 1e-9);
    QCOMPARE(bar.label, QStringLiteral("10 kpc"));
    // Twice as close: half the scene, the bar half as long.
    const auto closer = stamp::scaleBar(stamp::viewHeight(camera(0, 0, 50)), 1.0, 1080);
    QVERIFY(closer.kpc < bar.kpc);
    // A parallel view shows twice its scale.
    Camera flat = cam;
    flat.parallel = true;
    flat.parallelScale = 7.0;
    QCOMPARE(stamp::viewHeight(flat), 14.0);
    // The unit conversion of the snapshot: 1 unit = 0.5 kpc.
    QCOMPARE(stamp::scaleBar(stamp::viewHeight(cam), 0.5, 1080).kpc, 5.0);
}

void TestSimulationMovie::aTableWithoutALengthUnitHasNoScaleBar()
{
    QVERIFY(!stamp::scaleBar(50.0, 0.0, 1080).valid);
    QVERIFY(!stamp::scaleBar(0.0, 1.0, 1080).valid);
    QVERIFY(!stamp::scaleBar(50.0, 1.0, 0).valid);
    QVERIFY(!stamp::scaleBar(std::nan(""), 1.0, 1080).valid);
}

void TestSimulationMovie::lengthsAreNamedInTheUnitThatKeepsThemShort()
{
    QCOMPARE(stamp::lengthLabel(0.5), QStringLiteral("500 pc"));
    QCOMPARE(stamp::lengthLabel(20.0), QStringLiteral("20 kpc"));
    QCOMPARE(stamp::lengthLabel(1000.0), QStringLiteral("1 Mpc"));
    QCOMPARE(stamp::lengthLabel(2500.0), QStringLiteral("2.5 Mpc"));
}

void TestSimulationMovie::anIsolatedRunIsDatedByItsTimeNotItsHeadersRedshift()
{
    const QJsonObject comoving{ { "redshift", 0.667 }, { "time", 0.6 },
                                { "units", QJsonObject{ { "comoving", true } } } };
    QCOMPARE(stamp::snapshotRedshift(comoving), 0.667);
    const QJsonObject isolated{ { "redshift", 0.0 }, { "time", 2.5 },
                                { "units", QJsonObject{ { "comoving", false } } } };
    QVERIFY(std::isnan(stamp::snapshotRedshift(isolated)));
    QCOMPARE(stamp::dateText(stamp::snapshotRedshift(isolated), 2.5), QStringLiteral("t = 2.5"));
    // An older backend says nothing of the units: the header's redshift stands.
    QCOMPARE(stamp::snapshotRedshift(QJsonObject{ { "redshift", 1.5 } }), 1.5);
    QVERIFY(std::isnan(stamp::snapshotRedshift(QJsonObject())));
}

// test_particle_smooth.cpp
// See TestParticleSmooth.h.

#include "TestParticleSmooth.h"

#include "app/BackendClient.h"
#include "app/BackendTaskFollow.h"
#include "app/ParticleSmooth.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <QtMath>
#include <cmath>

using namespace Qt::StringLiterals;
namespace sm = visivo::smooth;

namespace {

QJsonObject baseBody()
{
    // What BackendClient's tabular body holds: the dataset, the filters and a
    // page of rows that a smoothing request has no use for.
    return QJsonObject{ { u"dataset_id"_s, u"d1"_s },
                        { u"filters"_s, QJsonArray{} },
                        { u"limit"_s, 100000 },
                        { u"offset"_s, 0 },
                        { u"fields"_s, QJsonArray{ u"x"_s } } };
}

QJsonObject body(const sm::Request &req)
{
    QJsonObject b = baseBody();
    sm::addSmoothFields(b, req);
    return b;
}

QVector<double> numbers(const QJsonValue &v)
{
    QVector<double> out;
    for (const QJsonValue &n : v.toArray())
        out.append(n.toDouble());
    return out;
}

sm::Request slice()
{
    sm::Request req;
    req.kind = sm::Kind::Slice;
    req.field = u"temperature"_s;
    req.centre = { 10.0, 20.0, 30.0 };
    req.width = 50.0;
    req.height = 40.0;
    req.pixels = 800;
    return req;
}

BackendTabularFilter box(std::array<double, 3> lo, std::array<double, 3> hi)
{
    BackendTabularFilter f;
    f.shape = u"box"_s;
    f.minimum = lo;
    f.maximum = hi;
    return f;
}

BackendTabularFilter sphere(std::array<double, 3> centre, double radius)
{
    BackendTabularFilter f;
    f.shape = u"sphere"_s;
    f.centre = centre;
    f.radius = radius;
    return f;
}

sm::Availability gas()
{
    sm::Availability a;
    a.particleTable = true;
    a.cartesian = true;
    a.onBackend = true;
    a.component = QJsonObject{ { u"type"_s, 0 }, { u"name"_s, u"gas"_s },
                               { u"catalogue_kind"_s, u"particles"_s } };
    a.columns = { u"x"_s, u"y"_s, u"z"_s, u"rho"_s, u"hsml"_s, u"temperature"_s };
    return a;
}

}   // namespace

void TestParticleSmooth::anAxisPlaneNamesItsAxisAndCentre()
{
    sm::Request req = slice();
    req.planeMode = sm::PlaneMode::AxisX;
    const QJsonObject plane = body(req).value(u"plane"_s).toObject();
    QCOMPARE(plane.value(u"axis"_s).toString(), u"x"_s);
    QCOMPARE(numbers(plane.value(u"centre"_s)), (QVector<double>{ 10.0, 20.0, 30.0 }));
    // The centre places an axis plane: no normal to contradict it.
    QVERIFY(!plane.contains(u"normal"_s));
    QVERIFY(!plane.contains(u"up"_s));
    req.planeMode = sm::PlaneMode::AxisY;
    QCOMPARE(body(req).value(u"plane"_s).toObject().value(u"axis"_s).toString(), u"y"_s);
    req.planeMode = sm::PlaneMode::AxisZ;
    QCOMPARE(body(req).value(u"plane"_s).toObject().value(u"axis"_s).toString(), u"z"_s);
}

void TestParticleSmooth::theCameraPlaneSendsNormalAndUp()
{
    sm::Request req = slice();
    req.planeMode = sm::PlaneMode::Camera;
    req.normal = { 0.0, 0.6, 0.8 };
    req.up = { 0.0, 0.8, -0.6 };
    const QJsonObject plane = body(req).value(u"plane"_s).toObject();
    QCOMPARE(numbers(plane.value(u"normal"_s)), (QVector<double>{ 0.0, 0.6, 0.8 }));
    QCOMPARE(numbers(plane.value(u"up"_s)), (QVector<double>{ 0.0, 0.8, -0.6 }));
    QVERIFY(!plane.contains(u"axis"_s));
    QCOMPARE(numbers(plane.value(u"centre"_s)), (QVector<double>{ 10.0, 20.0, 30.0 }));
}

void TestParticleSmooth::aSliceBodyCarriesTheWindowAndItsPixels()
{
    const QJsonObject b = body(slice());
    QCOMPARE(b.value(u"dataset_id"_s).toString(), u"d1"_s);
    QCOMPARE(b.value(u"field"_s).toString(), u"temperature"_s);
    QCOMPARE(b.value(u"width"_s).toDouble(), 50.0);
    QCOMPARE(b.value(u"height"_s).toDouble(), 40.0);
    QCOMPARE(b.value(u"pixels"_s).toInt(), 800);
    QCOMPARE(b.value(u"kernel"_s).toString(), u"m4"_s);
    QCOMPARE(b.value(u"kernel_scale"_s).toDouble(), 1.0);
    QCOMPARE(b.value(u"weighting"_s).toString(), u"volume"_s);
    QCOMPARE(b.value(u"normalise"_s).toBool(), true);
    // A slice has no box.
    QVERIFY(!b.contains(u"lo"_s));
    QVERIFY(!b.contains(u"resolution"_s));
}

void TestParticleSmooth::aCubeBodyCarriesTheBoxAndItsResolution()
{
    sm::Request req = slice();
    req.kind = sm::Kind::Cube;
    req.lo = { -5.0, -6.0, -7.0 };
    req.hi = { 5.0, 6.0, 7.0 };
    req.resolution = 96;
    req.kernel = u"wendland_c4"_s;
    req.kernelScale = 1.5;
    const QJsonObject b = body(req);
    QCOMPARE(numbers(b.value(u"lo"_s)), (QVector<double>{ -5.0, -6.0, -7.0 }));
    QCOMPARE(numbers(b.value(u"hi"_s)), (QVector<double>{ 5.0, 6.0, 7.0 }));
    QCOMPARE(b.value(u"resolution"_s).toInt(), 96);
    QCOMPARE(b.value(u"kernel"_s).toString(), u"wendland_c4"_s);
    QCOMPARE(b.value(u"kernel_scale"_s).toDouble(), 1.5);
    QVERIFY(!b.contains(u"plane"_s));
    QVERIFY(!b.contains(u"pixels"_s));
}

void TestParticleSmooth::aMassWeightingSendsNoNormalisation()
{
    sm::Request req = slice();
    req.weighting = sm::Weighting::Mass;
    req.normalise = false;   // a stale tick: the mean is always normalised
    const QJsonObject b = body(req);
    QCOMPARE(b.value(u"weighting"_s).toString(), u"mass"_s);
    // The backend refuses "mass, not normalised": the request must not say it.
    QVERIFY(!b.contains(u"normalise"_s));
    req.weighting = sm::Weighting::Volume;
    req.normalise = false;
    QCOMPARE(body(req).value(u"normalise"_s).toBool(true), false);
}

void TestParticleSmooth::thePeriodIsTheDatasetsUnlessChosen()
{
    sm::Request req = slice();
    // The dataset's own box: nothing sent, the backend reads it from the snapshot.
    QVERIFY(!body(req).contains(u"period"_s));
    req.periodMode = sm::PeriodMode::None;
    QVERIFY(body(req).contains(u"period"_s));
    QCOMPARE(body(req).value(u"period"_s).toDouble(-1.0), 0.0);
    req.periodMode = sm::PeriodMode::Length;
    req.period = 25000.0;
    QCOMPARE(body(req).value(u"period"_s).toDouble(), 25000.0);
}

void TestParticleSmooth::theRowPagingOfTheTabularBodyIsDropped()
{
    const QJsonObject b = body(slice());
    QVERIFY(!b.contains(u"limit"_s));
    QVERIFY(!b.contains(u"offset"_s));
    QVERIFY(!b.contains(u"fields"_s));
    QVERIFY(b.contains(u"filters"_s));   // the selection is kept
}

void TestParticleSmooth::positionFieldsAreSentOnlyAsATriple()
{
    sm::Request req = slice();
    QVERIFY(!body(req).contains(u"position_fields"_s));   // the backend's x, y, z
    req.positionFields = { u"px"_s, u"py"_s };
    QVERIFY(!body(req).contains(u"position_fields"_s));
    req.positionFields = { u"px"_s, u"py"_s, u"pz"_s };
    QCOMPARE(body(req).value(u"position_fields"_s).toArray().size(), 3);
}

void TestParticleSmooth::theVoxelLimitIsInMebiValues()
{
    sm::Request req = slice();
    // The default is the backend's own (2^26).
    QCOMPARE(body(req).value(u"max_voxels"_s).toDouble(), 67108864.0);
    req.millionVoxels = 1024;
    QCOMPARE(body(req).value(u"max_voxels"_s).toDouble(), 1073741824.0);
    req.millionVoxels = 100000;   // never beyond the hard ceiling
    QCOMPARE(body(req).value(u"max_voxels"_s).toDouble(), 1073741824.0);
}

void TestParticleSmooth::theCameraNormalIsMinusTheDirectionOfProjection()
{
    visivo::framing::Camera cam;
    cam.position = { 0.0, 0.0, 10.0 };
    cam.focal = { 1.0, 2.0, 0.0 };
    cam.viewUp = { 0.0, 1.0, 0.0 };
    // Looking down -z: the direction of projection is (1, 2, -10) - (0, 0, 10)
    // normalised, and the normal points back at the viewer.
    const std::optional<sm::CameraPlane> plane = sm::cameraPlane(cam);
    QVERIFY(plane);
    const double length = std::sqrt(1.0 * 1.0 + 2.0 * 2.0 + 10.0 * 10.0);
    QCOMPARE(plane->normal[0], -1.0 / length);
    QCOMPARE(plane->normal[1], -2.0 / length);
    QCOMPARE(plane->normal[2], 10.0 / length);
    QCOMPARE(plane->centre, (sm::Vec3{ 1.0, 2.0, 0.0 }));
    QCOMPARE(plane->up, (sm::Vec3{ 0.0, 1.0, 0.0 }));
    // From the side: a camera on +x sees the plane whose normal is +x.
    cam.position = { 7.0, 0.0, 0.0 };
    cam.focal = { 0.0, 0.0, 0.0 };
    const std::optional<sm::CameraPlane> side = sm::cameraPlane(cam);
    QVERIFY(side);
    QCOMPARE(side->normal, (sm::Vec3{ 1.0, 0.0, 0.0 }));
}

void TestParticleSmooth::aPerspectiveCameraWindowIsTheViewAtTheFocalPoint()
{
    visivo::framing::Camera cam;
    cam.position = { 0.0, 0.0, 10.0 };
    cam.focal = { 0.0, 0.0, 0.0 };
    cam.viewAngle = 60.0;
    cam.parallel = false;
    const std::optional<sm::CameraPlane> plane = sm::cameraPlane(cam);
    QVERIFY(plane);
    QVERIFY(std::abs(plane->size - 2.0 * 10.0 * std::tan(M_PI / 6.0)) < 1e-9);
}

void TestParticleSmooth::aParallelCameraWindowIsTwiceItsScale()
{
    visivo::framing::Camera cam;
    cam.position = { 0.0, 0.0, 10.0 };
    cam.parallel = true;
    cam.parallelScale = 3.5;
    const std::optional<sm::CameraPlane> plane = sm::cameraPlane(cam);
    QVERIFY(plane);
    QCOMPARE(plane->size, 7.0);
}

void TestParticleSmooth::aDegenerateCameraGivesNoPlane()
{
    visivo::framing::Camera cam;
    cam.position = { 1.0, 2.0, 3.0 };
    cam.focal = { 1.0, 2.0, 3.0 };
    QVERIFY(!sm::cameraPlane(cam));
}

void TestParticleSmooth::theCameraPlaneIsReadFromTheViewsJson()
{
    const QJsonObject json{ { u"position"_s, QJsonArray{ 0.0, -10.0, 0.0 } },
                            { u"focal_point"_s, QJsonArray{ 0.0, 0.0, 0.0 } },
                            { u"view_up"_s, QJsonArray{ 0.0, 0.0, 1.0 } },
                            { u"parallel"_s, true },
                            { u"parallel_scale"_s, 2.0 } };
    const std::optional<sm::CameraPlane> plane = sm::cameraPlane(json);
    QVERIFY(plane);
    QCOMPARE(plane->normal, (sm::Vec3{ 0.0, -1.0, 0.0 }));
    QCOMPARE(plane->up, (sm::Vec3{ 0.0, 0.0, 1.0 }));
    QCOMPARE(plane->size, 4.0);
    // A view that sent no vectors has no plane.
    QVERIFY(!sm::cameraPlane(QJsonObject{}));
}

void TestParticleSmooth::aSphereAndABoxGiveTheirBoundingBoxes()
{
    const auto fromBox = sm::selectionBounds(
            std::vector<BackendTabularFilter>{ box({ 1, 2, 3 }, { 4, 6, 8 }) });
    QVERIFY(fromBox);
    QCOMPARE(*fromBox, (sm::Bounds{ 1, 2, 3, 4, 6, 8 }));
    const auto fromSphere = sm::selectionBounds(
            std::vector<BackendTabularFilter>{ sphere({ 10, 20, 30 }, 5.0) });
    QVERIFY(fromSphere);
    QCOMPARE(*fromSphere, (sm::Bounds{ 5, 15, 25, 15, 25, 35 }));
    QCOMPARE(sm::boundsCentre(*fromSphere), (sm::Vec3{ 10, 20, 30 }));
}

void TestParticleSmooth::aBoxAroundATargetKeepsTheCurrentSize()
{
    const sm::Bounds current{ 0, 0, 0, 10, 20, 30 };
    const auto around = sm::boxAround({ 100, -50, 7 }, current);
    QVERIFY(around);
    QCOMPARE(*around, (sm::Bounds{ 95, -60, -8, 105, -40, 22 }));
    QCOMPARE(sm::boundsCentre(*around), (sm::Vec3{ 100, -50, 7 }));
    // A box with no size has none to keep; a centre that is not a number is no centre.
    QVERIFY(!sm::boxAround({ 1, 2, 3 }, sm::Bounds{ 0, 0, 0, 0, 0, 0 }));
    QVERIFY(!sm::boxAround({ 1, 2, 3 }, sm::Bounds{ 5, 0, 0, 1, 1, 1 }));
    QVERIFY(!sm::boxAround({ std::numeric_limits<double>::quiet_NaN(), 2, 3 }, current));
}

void TestParticleSmooth::severalRegionsGiveTheirIntersection()
{
    // The filters are ANDed: the particles kept are in every region.
    const auto both = sm::selectionBounds(std::vector<BackendTabularFilter>{
            box({ 0, 0, 0 }, { 10, 10, 10 }), sphere({ 8, 5, 5 }, 4.0) });
    QVERIFY(both);
    QCOMPARE(*both, (sm::Bounds{ 4, 1, 1, 10, 9, 9 }));
}

void TestParticleSmooth::noRegionOrDisjointRegionsGiveNoBounds()
{
    BackendTabularFilter scalar;
    scalar.field = u"temperature"_s;
    scalar.op = u">"_s;
    scalar.value = u"1e5"_s;
    QVERIFY(!sm::selectionBounds(std::vector<BackendTabularFilter>{ scalar }));
    QVERIFY(!sm::selectionBounds(std::vector<BackendTabularFilter>{}));
    QVERIFY(!sm::selectionBounds(std::vector<BackendTabularFilter>{
            box({ 0, 0, 0 }, { 1, 1, 1 }), box({ 5, 5, 5 }, { 6, 6, 6 }) }));
    QVERIFY(sm::usableBounds({ 0, 0, 0, 1, 1, 1 }));
    QVERIFY(!sm::usableBounds({ 0, 0, 0, 0, 1, 1 }));
    QVERIFY(!sm::usableBounds({ 0, 0, 0, std::nan(""), 1, 1 }));
}

void TestParticleSmooth::lengthBoxesShareOneShortSuffixFromTheTablesUnit()
{
    QCOMPARE(sm::lengthSuffix(u"kpc/h comoving"_s), u"ckpc/h"_s);
    QCOMPARE(sm::lengthSuffix(u"kpc comoving"_s), u"ckpc"_s);
    QCOMPARE(sm::lengthSuffix(u"Mpc"_s), u"Mpc"_s);
    QCOMPARE(sm::lengthSuffix(u"kpc/h"_s), u"kpc/h"_s);
    QCOMPARE(sm::lengthSuffix(QString()), QString());
}

void TestParticleSmooth::aRunNoParticleReachedIsNotOpenedAsAnImage()
{
    sm::Result r;
    r.valid = true;
    r.particles = 130000;
    r.kept = 0;
    const QString slice = sm::emptyProductReason(sm::Kind::Slice, r);
    QVERIFY(slice.contains(u"plane"_s) && slice.contains(u"130"_s));
    QVERIFY(sm::emptyProductReason(sm::Kind::Cube, r).contains(u"corners"_s));
    r.kept = 12;
    QVERIFY(sm::emptyProductReason(sm::Kind::Slice, r).isEmpty());
}

void TestParticleSmooth::theShepardBoxSaysWhyItIsLockedForTheMassWeightedMean()
{
    QVERIFY(sm::normaliseTip(true).contains(u"Always on"_s));
    QVERIFY(sm::normaliseTip(true).contains(u"ratio"_s));
    QVERIFY(!sm::normaliseTip(false).contains(u"Always on"_s));
}

void TestParticleSmooth::theEntryIsOfferedForGasWithASmoothingLength()
{
    QVERIFY(sm::unavailableReason(gas()).isEmpty());
    sm::Availability a = gas();
    a.columns = { u"x"_s, u"y"_s, u"z"_s, u"SmoothingLength"_s };
    QVERIFY(sm::unavailableReason(a).isEmpty());
}

void TestParticleSmooth::theEntryIsRefusedForOtherTablesAndComponents()
{
    sm::Availability a = gas();
    a.particleTable = false;
    QVERIFY(!sm::unavailableReason(a).isEmpty());
    a = gas();
    a.cartesian = false;   // a sky catalogue
    QVERIFY(!sm::unavailableReason(a).isEmpty());
    a = gas();
    a.onBackend = false;
    QVERIFY(sm::unavailableReason(a).contains(u"backend"_s));
    // Dark matter and stars have no smoothing length.
    a = gas();
    a.component.insert(u"type"_s, 1);
    QVERIFY(sm::unavailableReason(a).contains(u"gas"_s));
    // A SubFind catalogue lists objects.
    a = gas();
    a.component.insert(u"catalogue_kind"_s, u"subfind"_s);
    QVERIFY(sm::unavailableReason(a).contains(u"SubFind"_s));
    // Gas without the column (a RAMSES cell list, a trimmed table).
    a = gas();
    a.columns = { u"x"_s, u"y"_s, u"z"_s, u"rho"_s };
    QVERIFY(sm::unavailableReason(a).contains(u"smoothing length"_s));
}

void TestParticleSmooth::aPlainTableIsOfferedWithoutASmoothingLength()
{
    // No snapshot component: the backend estimates the lengths from the
    // neighbours, as the projected maps do.
    sm::Availability a;
    a.particleTable = true;
    a.cartesian = true;
    a.onBackend = true;
    a.columns = { u"x"_s, u"y"_s, u"z"_s, u"rho"_s };
    QVERIFY(sm::unavailableReason(a).isEmpty());
}

void TestParticleSmooth::aPlanIsParsedAndWorded()
{
    const QJsonObject reply{
        { u"valid"_s, true }, { u"error"_s, u""_s },
        { u"plan"_s, QJsonObject{ { u"shape"_s, QJsonArray{ 128, 96, 64 } },
                                  { u"voxels"_s, 786432 }, { u"bytes_estimate"_s, 3145728 },
                                  { u"peak_memory_bytes_estimate"_s, 12582912 },
                                  { u"passes"_s, 3 }, { u"fits"_s, true },
                                  { u"max_voxels"_s, 67108864 } } } };
    const sm::Plan plan = sm::parsePlan(reply);
    QVERIFY(plan.valid);
    QVERIFY(plan.fits);
    QCOMPARE(plan.shape, (QVector<int>{ 128, 96, 64 }));
    QCOMPARE(plan.voxels, qint64(786432));
    QCOMPARE(plan.passes, 3);
    QCOMPARE(plan.maxVoxels, qint64(67108864));
    const QString cube = sm::planSummary(sm::Kind::Cube, plan);
    QVERIFY(cube.contains(u"128 × 96 × 64 voxels"_s));
    QVERIFY(cube.contains(u"Passes over the particles:</b> 3"_s));
    QVERIFY(cube.contains(u"12.0 MiB"_s));
    // An image has no passes to speak of.
    QVERIFY(sm::planSummary(sm::Kind::Slice, plan).contains(u"128 × 96 pixels"_s));
    QVERIFY(!sm::planSummary(sm::Kind::Slice, plan).contains(u"Passes"_s));
}

void TestParticleSmooth::aRefusedPlanSaysWhy()
{
    // A grid over the limit is a valid plan that does not fit: the run is off,
    // and the reason shown.
    const QJsonObject tooBig{
        { u"valid"_s, true }, { u"error"_s, u""_s },
        { u"plan"_s, QJsonObject{ { u"shape"_s, QJsonArray{ 1024, 1024, 1024 } },
                                  { u"voxels"_s, 1073741824.0 }, { u"fits"_s, false },
                                  { u"reason"_s, u"too <many> voxels"_s } } } };
    const sm::Plan big = sm::parsePlan(tooBig);
    QVERIFY(big.valid);
    QVERIFY(!big.fits);
    const QString text = sm::planSummary(sm::Kind::Cube, big);
    QVERIFY(text.contains(u"Too large"_s));
    QVERIFY(text.contains(u"too &lt;many&gt; voxels"_s));   // shown as text
    // The backend's own refusal (a plane that is not one, a box with no extent).
    const sm::Plan refused = sm::parsePlan(QJsonObject{
            { u"valid"_s, false }, { u"error"_s, u"The up vector is parallel to the normal."_s } });
    QVERIFY(!refused.valid);
    QVERIFY(sm::planSummary(sm::Kind::Slice, refused).contains(u"parallel to the normal"_s));
    QVERIFY(sm::planSummary(sm::Kind::Slice, sm::failedPlan(QString())).contains(u"no plan"_s));
}

void TestParticleSmooth::aResultNeedsAFileToOpen()
{
    const QJsonObject done{
        { u"valid"_s, true }, { u"error"_s, u""_s },
        { u"path"_s, u"/work/sph_cube_rho.fits"_s }, { u"filename"_s, u"sph_cube_rho.fits"_s },
        { u"shape"_s, QJsonArray{ 64, 64, 64 } },
        { u"units"_s, QJsonObject{ { u"value_unit"_s, u"g cm-3"_s } } },
        { u"statistics"_s, QJsonObject{ { u"particles"_s, 5000 }, { u"kept"_s, 4800 },
                                        { u"dropped"_s, 10 }, { u"unresolved"_s, 7 },
                                        { u"min"_s, 1e-30 }, { u"max"_s, 4e-24 } } } };
    const sm::Result r = sm::parseResult(done);
    QVERIFY(r.valid);
    QCOMPARE(r.path, u"/work/sph_cube_rho.fits"_s);
    QCOMPARE(r.valueUnit, u"g cm-3"_s);
    QCOMPARE(r.unresolved, qint64(7));
    QCOMPARE(r.maximum, 4e-24);
    const QString text = sm::resultSummary(sm::Kind::Cube, r);
    QVERIFY(text.contains(u"sph_cube_rho.fits"_s));
    QVERIFY(text.contains(u"10 dropped"_s));
    QVERIFY(text.contains(u"half a voxel"_s));
    // The backend says "valid" but names nothing: there is nothing to open.
    QJsonObject nofile = done;
    nofile.remove(u"path"_s);
    const sm::Result none = sm::parseResult(nofile);
    QVERIFY(!none.valid);
    QVERIFY(!none.error.isEmpty());
    // A refused run: the backend's words are the error.
    const sm::Result refused = sm::parseResult(
            QJsonObject{ { u"valid"_s, false }, { u"error"_s, u"No particle selected."_s } });
    QVERIFY(!refused.valid);
    QCOMPARE(refused.error, u"No particle selected."_s);
    QVERIFY(std::isnan(refused.minimum));
}

void TestParticleSmooth::theRoutesAreTheBackends()
{
    QCOMPARE(sm::taskRoute(sm::Kind::Slice), u"/v1/tasks/particle_smooth_slice"_s);
    QCOMPARE(sm::taskRoute(sm::Kind::Cube), u"/v1/tasks/particle_smooth_cube"_s);
    QCOMPARE(sm::planRoute(sm::Kind::Slice), u"/v1/particle_smooth/slice/plan"_s);
    QCOMPARE(sm::planRoute(sm::Kind::Cube), u"/v1/particle_smooth/cube/plan"_s);
    // The task kinds get the short create timeout and the long status one.
    QCOMPARE(sm::taskRoute(sm::Kind::Velocity), u"/v1/tasks/particle_velocity_field"_s);
    QCOMPARE(sm::planRoute(sm::Kind::Velocity), u"/v1/particle_velocity_field/plan"_s);
    for (const sm::Kind kind : { sm::Kind::Slice, sm::Kind::Cube, sm::Kind::Velocity })
        QVERIFY(visivo::taskCreateKinds().contains(
                sm::taskRoute(kind).mid(sm::taskRoute(kind).lastIndexOf(u'/') + 1)));
}

void TestParticleSmooth::aReplyIsUsedOnlyWhileItsAskIsTheLatest()
{
    sm::ReplyTicket ticket;
    const unsigned first = ticket.begin();
    QVERIFY(ticket.current(first));
    // A second read overtakes the first: the first's reply, arriving later, is dropped.
    const unsigned second = ticket.begin();
    QVERIFY(!ticket.current(first));
    QVERIFY(ticket.current(second));
    // An edit under the read in flight (plane, centre, window) drops it too.
    ticket.invalidate();
    QVERIFY(!ticket.current(second));
    // And the next read is wanted again.
    QVERIFY(ticket.current(ticket.begin()));

    // The dialog's two tickets: a full read in flight, then the plane mode
    // changes (both invalidated): neither the direction nor the numbers are
    // written; a read begun after the change is wanted.
    sm::ReplyTicket plane;
    sm::ReplyTicket inputs;
    const unsigned fullPlane = plane.begin();
    const unsigned fullInputs = inputs.begin();
    plane.invalidate();
    inputs.invalidate();
    QVERIFY(!plane.current(fullPlane));
    QVERIFY(!inputs.current(fullInputs));
    QVERIFY(plane.current(plane.begin()));
    QVERIFY(inputs.current(inputs.begin()));
}

void TestParticleSmooth::aClickOnMakeIsNeverDropped()
{
    // The grid is this form's and fits: go.
    QCOMPARE(sm::runStepOnClick(false, true, true), sm::RunStep::Run);
    // The edit that lost focus on the press restarted the check: wait for it.
    QCOMPARE(sm::runStepOnClick(false, true, false), sm::RunStep::WaitForPlan);
    // A form that cannot be asked (camera not read) is explained, not ignored.
    QCOMPARE(sm::runStepOnClick(false, false, false), sm::RunStep::Explain);
    // Only a run already under way ignores a click.
    QCOMPARE(sm::runStepOnClick(true, true, true), sm::RunStep::Ignore);
    QCOMPARE(sm::runStepOnClick(true, false, false), sm::RunStep::Ignore);
}

void TestParticleSmooth::aRefusedGridSaysWhyInTheStatus()
{
    sm::Plan too_big;
    too_big.valid = true;
    too_big.fits = false;
    QVERIFY(sm::refusedGridStatus(too_big).contains(u"too large"_s));
    QCOMPARE(sm::refusedGridStatus(sm::failedPlan(u"No connection"_s)), u"No connection"_s);
    QVERIFY(!sm::refusedGridStatus(sm::failedPlan(QString())).isEmpty());
}

void TestParticleSmooth::aClickWaitsForCameraReadsStillOnTheirWay()
{
    // The grid on screen is current, yet a read is about to rewrite the form.
    QCOMPARE(sm::runStepOnClick(false, true, true, 1), sm::RunStep::WaitForPlan);
    QCOMPARE(sm::runStepOnClick(false, true, true, 0), sm::RunStep::Run);
}

void TestParticleSmooth::aRunKeptByAnEarlierReadStartsOnlyOnTheGridAfterIt()
{
    sm::RunGate gate;
    bool cancelled = false;
    const unsigned read = gate.readRequested(cancelled);
    QVERIFY(!cancelled);
    gate.arm();    // Make clicked with the read in flight
    // The grid that comes first is for the old camera inputs: waited past.
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::Wait);
    QVERIFY(gate.pending());
    QCOMPARE(gate.readReplied(read, true), sm::RunGate::Reply::KeepsRun);
    QVERIFY(gate.pending());
    // The grid computed from the updated inputs: now it runs, once.
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::Run);
    QVERIFY(!gate.pending());
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::NotWaiting);
}

void TestParticleSmooth::everyEarlierReadMustBeAppliedBeforeTheRun()
{
    sm::RunGate gate;
    bool cancelled = false;
    const unsigned a = gate.readRequested(cancelled);
    const unsigned b = gate.readRequested(cancelled);
    gate.arm();
    QCOMPARE(gate.readReplied(a, true), sm::RunGate::Reply::KeepsRun);
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::Wait);
    QCOMPARE(gate.readReplied(b, true), sm::RunGate::Reply::KeepsRun);
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::Run);
}

void TestParticleSmooth::aReadAskedAfterTheClickCancelsAtOnce()
{
    // Codex's sequence: a later read used to cancel only on its reply, so a
    // grid finishing first ran with the old camera inputs.
    sm::RunGate gate;
    gate.arm();
    bool cancelled = false;
    const unsigned later = gate.readRequested(cancelled);
    QVERIFY(cancelled);
    QVERIFY(!gate.pending());
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::NotWaiting);
    // Its reply, and the form it writes, belong to no waiting run.
    QCOMPARE(gate.readReplied(later, true), sm::RunGate::Reply::NotWaiting);
    QCOMPARE(gate.camerasReading(), 0u);
}

void TestParticleSmooth::aFailedReadOfEitherKindCancelsTheRun()
{
    // Codex's sequence: a failed centre-only read kept the run, which then ran
    // with the old centre.
    sm::RunGate gate;
    bool cancelled = false;
    const unsigned read = gate.readRequested(cancelled);
    gate.arm();
    QCOMPARE(gate.readReplied(read, false), sm::RunGate::Reply::CancelsRun);
    QVERIFY(!gate.pending());
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::NotWaiting);
    // One failure among several ends it for good.
    sm::RunGate two;
    const unsigned x = two.readRequested(cancelled);
    const unsigned y = two.readRequested(cancelled);
    two.arm();
    QCOMPARE(two.readReplied(x, true), sm::RunGate::Reply::KeepsRun);
    QCOMPARE(two.readReplied(y, false), sm::RunGate::Reply::CancelsRun);
    QCOMPARE(two.planArrived(true), sm::RunGate::AfterPlan::NotWaiting);
}

void TestParticleSmooth::anEditCancelsTheRunAndARefusedGridEndsIt()
{
    sm::RunGate gate;
    gate.arm();
    gate.edited();
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::NotWaiting);
    gate.arm();
    QCOMPARE(gate.planArrived(false), sm::RunGate::AfterPlan::Refused);
    QVERIFY(!gate.pending());
    // No read in flight and a current grid: the plain case runs at once.
    gate.arm();
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::Run);
}

void TestParticleSmooth::typingEndsTheWaitAndTheGridDoesNotRearmIt()
{
    sm::RunGate gate;
    gate.arm();
    gate.edited();    // the first keystroke
    // The grid that comes back afterwards runs nothing, and nothing re-arms the
    // gate behind the user's back: only a new click does.
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::NotWaiting);
    QVERIFY(!gate.pending());
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::NotWaiting);
    // The automatic start consumes the wait: a second grid does not start again.
    gate.arm();
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::Run);
    QCOMPARE(gate.planArrived(true), sm::RunGate::AfterPlan::NotWaiting);
}

void TestParticleSmooth::aLongFileNameCanBreakAfterItsSeparators()
{
    // A word-wrapped label cannot break inside a file name (#637).
    const QString shown = sm::breakableAfterSeparators(u"a/b_c.fits"_s);
    QCOMPARE(shown, u"a/\u200Bb_\u200Bc.fits"_s);
    QCOMPARE(QString(shown).remove(QChar(0x200B)), u"a/b_c.fits"_s);
    QCOMPARE(sm::breakableAfterSeparators(QString()), QString());
}

void TestParticleSmooth::aVelocityFieldIsACubeOfTheThreeComponents()
{
    sm::Request req;
    req.kind = sm::Kind::Velocity;
    req.field = u"temperature"_s;   // what the quantity box last showed: not sent
    req.weighting = sm::Weighting::Mass;
    req.normalise = false;          // nor is a Shepard choice: a velocity is always normalised
    req.lo = { 1.0, 2.0, 3.0 };
    req.hi = { 5.0, 6.0, 7.0 };
    req.resolution = 64;
    req.subtractBulk = true;
    const QJsonObject b = body(req);
    QVERIFY(!b.contains(u"field"_s));
    QVERIFY(!b.contains(u"normalise"_s));
    QCOMPARE(b.value(u"weighting"_s).toString(), u"mass"_s);
    QCOMPARE(numbers(b.value(u"lo"_s)), (QVector<double>{ 1.0, 2.0, 3.0 }));
    QCOMPARE(numbers(b.value(u"hi"_s)), (QVector<double>{ 5.0, 6.0, 7.0 }));
    QCOMPARE(b.value(u"resolution"_s).toInt(), 64);
    QVERIFY(b.value(u"subtract_bulk"_s).toBool());
    QVERIFY(!b.contains(u"plane"_s));
    // Without the choice nothing is sent, so the backend subtracts nothing.
    req.subtractBulk = false;
    QVERIFY(!body(req).contains(u"subtract_bulk"_s));
    // A slice and a cube do not carry it either way.
    req.kind = sm::Kind::Cube;
    req.subtractBulk = true;
    QVERIFY(!body(req).contains(u"subtract_bulk"_s));
    QVERIFY(body(req).contains(u"field"_s));

    // The plan counts the three components; the run reads the particles once for each.
    sm::Plan plan;
    plan.valid = true;
    plan.shape = { 10, 10, 10 };
    plan.voxels = 1000;
    plan.bytes = 12000;
    plan.passes = 1;
    const QString text = sm::planSummary(sm::Kind::Velocity, plan);
    QVERIFY(text.contains(u"× 3 components"_s));
    QVERIFY(text.contains(QLocale().toString(3000)));
    QVERIFY(text.contains(u"<b>Passes over the particles:</b> 3"_s));

    // The result carries the box the viewer places the grid in.
    const sm::Result r = sm::parseResult(
            QJsonObject{ { u"valid"_s, true }, { u"path"_s, u"/w/sph_velocity_field.fits"_s },
                         { u"filename"_s, u"sph_velocity_field.fits"_s },
                         { u"viewer_box_mpc"_s, 0.408 } });
    QVERIFY(r.valid);
    QCOMPARE(r.viewerBoxMpc, 0.408);
    QVERIFY(sm::resultSummary(sm::Kind::Velocity, r).contains(u"velocity field"_s));
}

void TestParticleSmooth::aVelocityFieldIsOfferedWhereTheParticlesHaveVelocities()
{
    sm::Availability a;
    a.particleTable = true;
    a.cartesian = true;
    a.onBackend = true;
    a.columns = { u"x"_s, u"y"_s, u"z"_s, u"vx"_s, u"vy"_s, u"vz"_s, u"mass"_s };
    QVERIFY(sm::velocityUnavailableReason(a).isEmpty());
    // Dark matter of a snapshot has no smoothing length and the backend reads it
    // from the files without estimating one: not offered, with the reason.
    a.component = QJsonObject{ { u"type"_s, 1 } };
    QVERIFY(sm::velocityUnavailableReason(a).contains(u"smoothing length"_s));
    // The same component with the column (a gas type, or a reader that has one) is.
    a.columns << u"hsml"_s;
    QVERIFY(sm::velocityUnavailableReason(a).isEmpty());
    a.columns.removeLast();
    a.component = {};     // a loaded table without one: the backend estimates it
    QVERIFY(sm::velocityUnavailableReason(a).isEmpty());
    a.component = QJsonObject{ { u"type"_s, 1 } };
    a.columns = { u"x"_s, u"y"_s, u"z"_s, u"vx"_s, u"vy"_s, u"VZ"_s, u"vx"_s };
    QVERIFY(sm::velocityUnavailableReason(a).contains(u"velocity columns"_s));
    a.columns << u"vz"_s;
    a.onBackend = false;
    QVERIFY(!sm::velocityUnavailableReason(a).isEmpty());
    a.onBackend = true;
    a.component = QJsonObject{ { u"catalogue_kind"_s, u"subfind"_s } };
    QVERIFY(!sm::velocityUnavailableReason(a).isEmpty());
    a.component = {};
    a.cartesian = false;
    QVERIFY(!sm::velocityUnavailableReason(a).isEmpty());
}

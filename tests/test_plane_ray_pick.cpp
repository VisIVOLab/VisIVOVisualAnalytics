// test_plane_ray_pick.cpp
// See TestPlaneRayPick.h.
//
// The reference is built the other way round from the code under test: a 4x4
// view and projection matrix, as the renderer has, then either the plane's
// voxel centres projected forward to a click, or a click unprojected through
// the inverse of that matrix between the near and the far clipping plane, which
// is how the local picker (vtkRenderer::DisplayToWorld) makes its ray.

#include "TestPlaneRayPick.h"

#include "PlaneRayPick.h"
#include "RemotePickGuard.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include <array>
#include <cmath>

namespace {

using visivo::framing::Camera;
using Mat4 = std::array<double, 16>;   // row major
using Vec4 = std::array<double, 4>;

constexpr double kPi = 3.14159265358979323846;

Mat4 mul(const Mat4 &a, const Mat4 &b)
{
    Mat4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k)
                r[std::size_t(i * 4 + j)] += a[std::size_t(i * 4 + k)] * b[std::size_t(k * 4 + j)];
    return r;
}

Vec4 apply(const Mat4 &m, const Vec4 &v)
{
    Vec4 r{};
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 4; ++k)
            r[std::size_t(i)] += m[std::size_t(i * 4 + k)] * v[std::size_t(k)];
    return r;
}

Mat4 inverse(const Mat4 &m)
{
    // Gauss-Jordan with partial pivoting.
    double a[4][8];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            a[i][j] = m[std::size_t(i * 4 + j)];
            a[i][j + 4] = i == j ? 1.0 : 0.0;
        }
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[p][c]))
                p = r;
        for (int j = 0; j < 8; ++j)
            std::swap(a[c][j], a[p][j]);
        const double d = a[c][c];
        for (int j = 0; j < 8; ++j)
            a[c][j] /= d;
        for (int r = 0; r < 4; ++r) {
            if (r == c)
                continue;
            const double f = a[r][c];
            for (int j = 0; j < 8; ++j)
                a[r][j] -= f * a[c][j];
        }
    }
    Mat4 inv{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            inv[std::size_t(i * 4 + j)] = a[i][j + 4];
    return inv;
}

/// World to clip, as the renderer composes it: look-at view, then the
/// perspective (or orthographic) projection of a picture of aspect @p aspect.
Mat4 viewProjection(const Camera &c, double aspect, double nearZ, double farZ)
{
    using visivo::planepick::Vec3;
    const auto norm = [](Vec3 v) {
        const double n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        return Vec3{ v[0] / n, v[1] / n, v[2] / n };
    };
    const auto cross = [](const Vec3 &a, const Vec3 &b) {
        return Vec3{ a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
                     a[0] * b[1] - a[1] * b[0] };
    };
    const auto dot = [](const Vec3 &a, const Vec3 &b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    };
    const Vec3 f = norm({ c.focal[0] - c.position[0], c.focal[1] - c.position[1],
                          c.focal[2] - c.position[2] });
    const Vec3 s = norm(cross(f, c.viewUp));
    const Vec3 u = cross(s, f);
    const Mat4 view{ s[0], s[1], s[2], -dot(s, c.position),
                     u[0], u[1], u[2], -dot(u, c.position),
                     -f[0], -f[1], -f[2], dot(f, c.position),
                     0, 0, 0, 1 };
    Mat4 proj{};
    if (c.parallel) {
        const double hh = c.parallelScale, hw = hh * aspect;
        proj = { 1 / hw, 0, 0, 0,
                 0, 1 / hh, 0, -c.windowCenterY,
                 0, 0, -2 / (farZ - nearZ), -(farZ + nearZ) / (farZ - nearZ),
                 0, 0, 0, 1 };
    } else {
        const double t = 1.0 / std::tan(c.viewAngle * 0.5 * kPi / 180.0);
        proj = { t / aspect, 0, 0, 0,
                 0, t, c.windowCenterY, 0,
                 0, 0, -(farZ + nearZ) / (farZ - nearZ), -2 * farZ * nearZ / (farZ - nearZ),
                 0, 0, -1, 0 };
    }
    return mul(proj, view);
}

/// A point of the world to the picture's (u, v), as the renderer shows it.
std::array<double, 2> project(const Mat4 &vp, double x, double y, double z)
{
    const Vec4 p = apply(vp, { x, y, z, 1.0 });
    return { (p[0] / p[3] + 1.0) * 0.5, (p[1] / p[3] + 1.0) * 0.5 };
}

/// The local picker's way: the ray between the unprojected near and far points
/// of the click, cut with the plane z = channel; the pixel nearest the hit.
bool localPick(const Mat4 &vp, double u, double v, int channel, int &ix, int &iy)
{
    const Mat4 inv = inverse(vp);
    const Vec4 n = apply(inv, { 2 * u - 1, 2 * v - 1, -1.0, 1.0 });
    const Vec4 f = apply(inv, { 2 * u - 1, 2 * v - 1, 1.0, 1.0 });
    double p0[3], p1[3];
    for (int a = 0; a < 3; ++a) {
        p0[a] = n[std::size_t(a)] / n[3];
        p1[a] = f[std::size_t(a)] / f[3];
    }
    const double dz = p1[2] - p0[2];
    if (std::fabs(dz) < 1e-12)
        return false;
    const double t = (channel - p0[2]) / dz;
    ix = int(std::lround(p0[0] + t * (p1[0] - p0[0])));
    iy = int(std::lround(p0[1] + t * (p1[1] - p0[1])));
    return true;
}

/// A 700 x 700 x 158 HI cube seen from above and to one side, as the backend
/// frames it: in the cube's own voxels, the eye well off the cube.
Camera tiltedCamera()
{
    Camera c;
    c.focal = { 349.5, 349.5, 78.5 };
    c.position = { 349.5 + 900.0, 349.5 - 1100.0, 78.5 + 1400.0 };
    c.viewUp = { 0.0, 0.0, 1.0 };
    c.viewAngle = 30.0;
    return c;
}

constexpr int kNx = 700, kNy = 700, kPlane = 94;

} // namespace

void TestPlaneRayPick::aClickOnThePlaneCentreOfThePictureFindsTheCentreVoxel()
{
    // Looking straight down the spectral axis at the cube's centre, the middle
    // of the picture is the middle of the cube, whatever the channel.
    Camera c;
    c.focal = { 349.5, 349.5, 78.5 };
    c.position = { 349.5, 349.5, 78.5 + 2000.0 };
    c.viewUp = { 0.0, 1.0, 0.0 };
    const auto hit = visivo::planepick::pickPlane(c, 1.0, 0.5, 0.5, kPlane, kNx, kNy);
    QVERIFY(hit.has_value());
    QVERIFY(hit->inside);
    QVERIFY(std::fabs(hit->x - 349.5) < 1e-9);
    QVERIFY(std::fabs(hit->y - 349.5) < 1e-9);
    // x grows to the right of this picture and y upwards: the sky as drawn.
    const auto right = visivo::planepick::pickPlane(c, 1.0, 0.75, 0.5, kPlane, kNx, kNy);
    const auto up = visivo::planepick::pickPlane(c, 1.0, 0.5, 0.75, kPlane, kNx, kNy);
    QVERIFY(right && up);
    QVERIFY(right->x > hit->x);
    QVERIFY(std::fabs(right->y - hit->y) < 1e-9);
    QVERIFY(up->y > hit->y);
    QVERIFY(std::fabs(up->x - hit->x) < 1e-9);
}

void TestPlaneRayPick::everyVoxelIsFoundUnderItsOwnProjection()
{
    const Camera c = tiltedCamera();
    const double aspect = 1.0;
    const Mat4 vp = viewProjection(c, aspect, 10.0, 6000.0);
    int checked = 0;
    for (int y = 0; y < kNy; y += 37) {
        for (int x = 0; x < kNx; x += 41) {
            const std::array<double, 2> uv = project(vp, x, y, kPlane);
            const auto hit = visivo::planepick::pickPlane(c, aspect, uv[0], uv[1], kPlane, kNx, kNy);
            QVERIFY2(hit.has_value(), "a voxel of the plane was not found");
            QVERIFY(hit->inside);
            QCOMPARE(hit->ix, x);
            QCOMPARE(hit->iy, y);
            ++checked;
        }
    }
    QVERIFY(checked > 200);
}

void TestPlaneRayPick::theSameClickGivesTheSameVoxelAsTheLocalUnprojection()
{
    // Local: the click unprojected through the inverse of the renderer's matrix.
    // Remote: the helper, from the camera numbers the backend reports. The same
    // camera and the same click must name the same voxel, over the whole picture.
    const Camera c = tiltedCamera();
    const double aspect = 1.0;
    const Mat4 vp = viewProjection(c, aspect, 10.0, 6000.0);
    int compared = 0;
    for (int i = 0; i <= 40; ++i) {
        for (int j = 0; j <= 40; ++j) {
            const double u = 0.05 + 0.9 * i / 40.0;
            const double v = 0.05 + 0.9 * j / 40.0;
            int lx = 0, ly = 0;
            if (!localPick(vp, u, v, kPlane, lx, ly))
                continue;
            const auto hit = visivo::planepick::pickPlane(c, aspect, u, v, kPlane, kNx, kNy);
            QVERIFY(hit.has_value());
            QCOMPARE(hit->ix, lx);
            QCOMPARE(hit->iy, ly);
            ++compared;
        }
    }
    QVERIFY(compared > 1500);
}

void TestPlaneRayPick::aParallelCameraPicksTheSameWay()
{
    Camera c = tiltedCamera();
    c.parallel = true;
    c.parallelScale = 520.0;
    const double aspect = 1.0;
    const Mat4 vp = viewProjection(c, aspect, 10.0, 6000.0);
    for (int i = 0; i <= 20; ++i) {
        for (int j = 0; j <= 20; ++j) {
            const double u = 0.1 + 0.8 * i / 20.0;
            const double v = 0.1 + 0.8 * j / 20.0;
            int lx = 0, ly = 0;
            QVERIFY(localPick(vp, u, v, kPlane, lx, ly));
            const auto hit = visivo::planepick::pickPlane(c, aspect, u, v, kPlane, kNx, kNy);
            QVERIFY(hit.has_value());
            QCOMPARE(hit->ix, lx);
            QCOMPARE(hit->iy, ly);
        }
    }
}

void TestPlaneRayPick::aWidePictureUsesItsOwnAspect()
{
    // The backend draws at the widget's aspect, and the picture is what the
    // widget shows of it (frameRect): the click is taken relative to that.
    const Camera c = tiltedCamera();
    const double aspect = 1.78;
    const Mat4 vp = viewProjection(c, aspect, 10.0, 6000.0);
    for (int y = 40; y < kNy; y += 150) {
        for (int x = 40; x < kNx; x += 130) {
            const std::array<double, 2> uv = project(vp, x, y, kPlane);
            const auto hit = visivo::planepick::pickPlane(c, aspect, uv[0], uv[1], kPlane, kNx, kNy);
            QVERIFY(hit.has_value());
            QCOMPARE(hit->ix, x);
            QCOMPARE(hit->iy, y);
        }
    }
    // The wrong aspect would move the hit: it is part of the answer.
    const std::array<double, 2> uv = project(vp, 100, 100, kPlane);
    const auto squashed = visivo::planepick::pickPlane(c, 1.0, uv[0], uv[1], kPlane, kNx, kNy);
    QVERIFY(squashed.has_value());
    QVERIFY(squashed->ix != 100 || squashed->iy != 100);
}

void TestPlaneRayPick::aPictureMovedUpByTheWindowCentreIsPickedWhereItIsDrawn()
{
    // The cube window's channel slider covers the bottom of the frame, and the backend moves
    // the picture up to clear it (a negative vertical window centre, which GET .../camera
    // reports): a click lands where VTK drew the voxel, not where an untouched camera would.
    for (const bool parallel : { false, true }) {
        Camera c = tiltedCamera();
        c.parallel = parallel;
        c.parallelScale = 500.0;
        c.windowCenterY = -0.24;
        const double aspect = 4.0;
        const Mat4 vp = viewProjection(c, aspect, 10.0, 6000.0);
        for (int y = 60; y < kNy; y += 200) {
            for (int x = 60; x < kNx; x += 200) {
                const std::array<double, 2> uv = project(vp, x, y, kPlane);
                const auto hit =
                        visivo::planepick::pickPlane(c, aspect, uv[0], uv[1], kPlane, kNx, kNy);
                QVERIFY(hit.has_value());
                QCOMPARE(hit->ix, x);
                QCOMPARE(hit->iy, y);
            }
        }
    }
    // Read from the camera JSON, with a centre that is not a number or off the frame ignored.
    QJsonObject json = visivo::framing::cameraToJson(tiltedCamera());
    json.insert(QStringLiteral("window_center_y"), -0.24);
    QCOMPARE(visivo::framing::cameraFromJson(json)->windowCenterY, -0.24);
    json.insert(QStringLiteral("window_center_y"), 7.0);
    QCOMPARE(visivo::framing::cameraFromJson(json)->windowCenterY, 0.0);
}

void TestPlaneRayPick::theBackendsCameraJsonIsTakenAsIs()
{
    // GET /v1/render/{id}/camera: the keys render_session reports.
    const QJsonObject json{
        { QStringLiteral("position"), QJsonArray{ 349.5, 349.5, 2078.5 } },
        { QStringLiteral("focal_point"), QJsonArray{ 349.5, 349.5, 78.5 } },
        { QStringLiteral("view_up"), QJsonArray{ 0.0, 1.0, 0.0 } },
        { QStringLiteral("view_angle"), 30.0 },
        { QStringLiteral("parallel"), false },
        { QStringLiteral("parallel_scale"), 1.0 },
    };
    const auto cam = visivo::framing::cameraFromJson(json);
    QVERIFY(cam.has_value());
    const auto hit = visivo::planepick::pickPlane(*cam, 1.0, 0.5, 0.5, 78, kNx, kNy);
    QVERIFY(hit.has_value());
    QVERIFY(hit->inside);
    QVERIFY(std::fabs(hit->x - 349.5) < 1e-6);
    QVERIFY(std::fabs(hit->y - 349.5) < 1e-6);
    // A camera the backend could not report (no session camera yet) is no camera.
    QVERIFY(!visivo::framing::cameraFromJson(QJsonObject{}).has_value());
}

void TestPlaneRayPick::aClickPastTheCubeIsOutsideAndABackFacingPlaneIsNoHit()
{
    const Camera c = tiltedCamera();
    // The corner of the picture lands far past the cube's edge on the plane.
    const auto corner = visivo::planepick::pickPlane(c, 1.0, 0.0, 1.0, kPlane, kNx, kNy);
    QVERIFY(corner.has_value());
    QVERIFY(!corner->inside);

    // A plane behind the eye is not drawn: nothing to pick.
    Camera behind;
    behind.focal = { 349.5, 349.5, 78.5 };
    behind.position = { 349.5, 349.5, 500.0 };
    behind.viewUp = { 0.0, 1.0, 0.0 };
    QVERIFY(!visivo::planepick::pickPlane(behind, 1.0, 0.5, 0.5, 900, kNx, kNy).has_value());

    // Looking along the plane, the ray never meets it.
    Camera edgeOn;
    edgeOn.focal = { 349.5, 349.5, 94.0 };
    edgeOn.position = { 349.5 + 2000.0, 349.5, 94.0 };
    edgeOn.viewUp = { 0.0, 0.0, 1.0 };
    QVERIFY(!visivo::planepick::pickPlane(edgeOn, 1.0, 0.5, 0.5, 94, kNx, kNy).has_value());

    // And a degenerate camera or picture is refused, not divided by.
    Camera onEye;
    onEye.position = onEye.focal;
    QVERIFY(!visivo::planepick::pickPlane(onEye, 1.0, 0.5, 0.5, 0, kNx, kNy).has_value());
    QVERIFY(!visivo::planepick::pickPlane(c, 0.0, 0.5, 0.5, kPlane, kNx, kNy).has_value());
}

void TestPlaneRayPick::aDelayedAnswerIsUsedOnlyInTheViewItWasAskedFor()
{
    using visivo::planepick::ViewRevision;
    using visivo::planepick::answerStillValid;
    ViewRevision asked;
    asked.click = 7;
    asked.session = QStringLiteral("session-a");
    asked.remoteShown = true;
    asked.channel = 94;
    asked.viewCommands = 12;

    // Nothing moved while the camera was on its way.
    QVERIFY(answerStillValid(asked, asked));

    // Each of these makes the answer stale, on its own.
    ViewRevision now = asked;
    now.click = 8;   // another click
    QVERIFY(!answerStillValid(asked, now));
    now = asked;
    now.channel = 95;   // the channel changed: the plane the ray was cut with is gone
    QVERIFY(!answerStillValid(asked, now));
    now = asked;
    now.session = QStringLiteral("session-b");   // a replacement session
    QVERIFY(!answerStillValid(asked, now));
    now = asked;
    now.remoteShown = false;   // switched to Local meanwhile
    QVERIFY(!answerStillValid(asked, now));
    now = asked;
    now.viewCommands = 13;   // a turn, zoom, preset or resize was sent
    QVERIFY(!answerStillValid(asked, now));

    // A click made while the picture was not the backend's is never answered.
    ViewRevision local = asked;
    local.remoteShown = false;
    QVERIFY(!answerStillValid(local, local));
}

void TestPlaneRayPick::theCameraIsAskedOnlyOnceTheViewHasBeenStill()
{
    using visivo::planepick::settleWaitMs;
    QCOMPARE(settleWaitMs(-1, 300), 0);     // no view command was ever sent
    QCOMPARE(settleWaitMs(5000, 300), 0);   // long ago
    QCOMPARE(settleWaitMs(300, 300), 0);    // exactly settled
    QCOMPARE(settleWaitMs(0, 300), 300);    // just now: the whole window
    QCOMPARE(settleWaitMs(120, 300), 180);  // what is left of it
}

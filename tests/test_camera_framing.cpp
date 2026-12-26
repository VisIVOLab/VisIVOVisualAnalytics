#include "TestCameraFraming.h"

#include "gui/CameraFraming.h"

#include <QtTest>

#include <array>
#include <cmath>

namespace fr = visivo::framing;

namespace {
constexpr double kAngle = 30.0;     // VTK's default vertical view angle
constexpr double kRadius = 500.0;   // half the diagonal of a 700 x 700 x 158 box
}

void TestCameraFraming::aWidePaneIsLimitedByTheVerticalAngle()
{
    QCOMPARE(fr::limitingViewAngleDeg(kAngle, 2.0), kAngle);
    QCOMPARE(fr::limitingViewAngleDeg(kAngle, 1.0), kAngle);
    // A wider pane changes nothing about the distance that fits.
    QCOMPARE(fr::fitDistance(kRadius, kAngle, 3.0), fr::fitDistance(kRadius, kAngle, 1.5));
}

void TestCameraFraming::aTallPaneIsLimitedByTheHorizontalAngle()
{
    QVERIFY(fr::limitingViewAngleDeg(kAngle, 0.5) < kAngle);
    QVERIFY(fr::fitDistance(kRadius, kAngle, 0.5) > fr::fitDistance(kRadius, kAngle, 1.0));
    // Half as wide: the horizontal half-angle has tan = tan(15 deg) * 0.5.
    const double half = std::atan(std::tan(15.0 * fr::kPi / 180.) * 0.5) * 180. / fr::kPi;
    QVERIFY(std::abs(fr::limitingViewAngleDeg(kAngle, 0.5) - 2. * half) < 1e-9);
}

void TestCameraFraming::wideToWideLeavesTheCameraAlone()
{
    QCOMPARE(fr::distanceFactor(kAngle, 2.0, 1.2), 1.0);
    QCOMPARE(fr::distanceFactor(kAngle, 1.0, 4.0), 1.0);
    QCOMPARE(fr::parallelScaleFactor(2.0, 1.2), 1.0);
}

void TestCameraFraming::aFittedBoxStaysInViewWhenThePaneTurnsTall()
{
    // Stacked panes (wide) to side by side (tall): the same camera cuts the box...
    const double wide = 2.4;
    const double tall = 0.6;
    const double distance = fr::fitDistance(kRadius, kAngle, wide);
    QVERIFY(fr::sphereInView(kRadius, distance, kAngle, wide));
    QVERIFY(!fr::sphereInView(kRadius, distance, kAngle, tall));
    // ...and the moved one holds it, in both orientations.
    const double moved = distance * fr::distanceFactor(kAngle, wide, tall);
    QVERIFY(fr::sphereInView(kRadius, moved, kAngle, tall));
    QVERIFY(std::abs(moved - fr::fitDistance(kRadius, kAngle, tall)) < 1e-9 * moved);
    const double back = moved * fr::distanceFactor(kAngle, tall, wide);
    QVERIFY(fr::sphereInView(kRadius, back, kAngle, wide));
}

void TestCameraFraming::flippingTwiceReturnsToTheSameView()
{
    const double distance = 1234.5;
    const double there = distance * fr::distanceFactor(kAngle, 2.4, 0.6);
    const double again = there * fr::distanceFactor(kAngle, 0.6, 2.4);
    QVERIFY(std::abs(again - distance) < 1e-9 * distance);
    // A chain through other shapes still closes.
    double d = distance;
    const double shapes[] = { 2.4, 0.6, 0.9, 1.7, 0.3, 2.4 };
    for (int i = 0; i + 1 < 6; ++i)
        d *= fr::distanceFactor(kAngle, shapes[i], shapes[i + 1]);
    QVERIFY(std::abs(d - distance) < 1e-9 * distance);
}

void TestCameraFraming::aZoomedCameraKeepsItsRelativeZoom()
{
    // The user dollied in to 40 % of the fitted distance: still 40 % after the flip.
    const double wide = 2.4;
    const double tall = 0.6;
    const double zoomed = 0.4 * fr::fitDistance(kRadius, kAngle, wide);
    const double moved = zoomed * fr::distanceFactor(kAngle, wide, tall);
    QVERIFY(std::abs(moved / fr::fitDistance(kRadius, kAngle, tall) - 0.4) < 1e-9);
}

void TestCameraFraming::parallelScaleFollowsTheSameRule()
{
    // A tall pane of aspect 0.5 needs twice the vertical extent to show the same width.
    QVERIFY(std::abs(fr::parallelScaleFactor(2.0, 0.5) - 2.0) < 1e-12);
    QVERIFY(std::abs(fr::parallelScaleFactor(0.5, 2.0) - 0.5) < 1e-12);
    QVERIFY(std::abs(fr::parallelScaleFactor(0.5, 0.25) - 2.0) < 1e-12);
}

void TestCameraFraming::aSliverPaneDoesNotSendTheCameraToInfinity()
{
    const double factor = fr::distanceFactor(kAngle, 2.0, 1e-6);
    QVERIFY(std::isfinite(factor));
    QVERIFY(factor < 100.0);
}

void TestCameraFraming::aCoveredStripShrinksTheVisibleFit()
{
    // No strip: the old rule, to the digit.
    const fr::ViewShape plain{ 2.4, 0.0 };
    QCOMPARE(fr::fitDistance(kRadius, kAngle, plain), fr::fitDistance(kRadius, kAngle, 2.4));
    const fr::ViewShape tall{ 0.6, 0.0 };
    QCOMPARE(fr::fitDistance(kRadius, kAngle, tall), fr::fitDistance(kRadius, kAngle, 0.6));
    // A quarter of the height covered: the vertical angle limits more, so the camera backs off.
    const fr::ViewShape covered{ 2.4, 0.25 };
    QVERIFY(fr::fitDistance(kRadius, kAngle, covered) > fr::fitDistance(kRadius, kAngle, plain));
    // shapeOf turns pixels into the same thing.
    const fr::ViewShape s = fr::shapeOf(800., 200., 48.);
    QVERIFY(std::abs(s.aspect - 4.0) < 1e-12);
    QVERIFY(std::abs(s.bottomFraction - 0.24) < 1e-12);
    // An absurd strip is capped, a degenerate pane gives the default shape.
    QCOMPARE(fr::shapeOf(800., 100., 5000.).bottomFraction, fr::kMaxBottomFraction);
    QCOMPARE(fr::shapeOf(0., 100., 10.).aspect, 1.0);
}

void TestCameraFraming::theBoxKeepsClearOfTheStripInAShortPane()
{
    // Stacked panes: wide and short, 800 x 200 px, with a 48 px slider over the bottom.
    // The camera fitted for the whole frame (the session's first fit) puts the box's lower
    // edge under the slider; the refit leaves the whole box above it.
    const fr::ViewShape whole{ 4.0, 0.0 };
    const fr::ViewShape pane = fr::shapeOf(800., 200., 48.);
    const double fitted = fr::fitDistance(kRadius, kAngle, whole);
    QVERIFY(!fr::sphereInView(kRadius, fitted, kAngle, pane));
    const double moved = fitted * fr::distanceFactor(kAngle, whole, pane);
    QVERIFY(fr::sphereInView(kRadius, moved, kAngle, pane));
    QVERIFY(std::abs(moved - fr::fitDistance(kRadius, kAngle, pane)) < 1e-9 * moved);
    // The sphere's lower edge, projected: its tangent over the distance, in half-heights of
    // the whole pane (+1 top, -1 bottom) once the window centre has moved the picture up.
    const double half = std::tan(kAngle * fr::kPi / 360.);
    const double edge = fr::windowCenterY(pane) * -1.0   // the picture moved up by the strip
            - std::tan(std::asin(kRadius / moved)) / half;
    const double sliderTop = -1.0 + 2.0 * pane.bottomFraction;
    QVERIFY(edge >= sliderTop - 1e-9);
}

void TestCameraFraming::theStripRoundTripsAndKeepsRelativeZoom()
{
    const fr::ViewShape a = fr::shapeOf(800., 200., 48.);
    const fr::ViewShape b = fr::shapeOf(400., 700., 48.);
    const fr::ViewShape c = fr::shapeOf(1200., 500., 48.);
    double d = 1234.5;
    d *= fr::distanceFactor(kAngle, a, b);
    d *= fr::distanceFactor(kAngle, b, c);
    d *= fr::distanceFactor(kAngle, c, a);
    QVERIFY(std::abs(d - 1234.5) < 1e-9 * 1234.5);
    // The user dollied to 40 % of the fitted distance: still 40 % in another shape.
    const double zoomed = 0.4 * fr::fitDistance(kRadius, kAngle, a) * fr::distanceFactor(kAngle, a, b);
    QVERIFY(std::abs(zoomed / fr::fitDistance(kRadius, kAngle, b) - 0.4) < 1e-9);
    // Parallel projection follows the same rule and closes too.
    QVERIFY(std::abs(fr::parallelScaleFactor(a, b) * fr::parallelScaleFactor(b, a) - 1.0) < 1e-12);
    QVERIFY(fr::parallelScaleFactor({ 2.4, 0.0 }, { 2.4, 0.25 }) > 1.0);
}

void TestCameraFraming::theStripMovesThePictureUp()
{
    QCOMPARE(fr::windowCenterY({ 2.0, 0.0 }), 0.0);
    // VTK moves the picture down for a positive window centre: the strip asks for a negative one,
    // half the strip's height in half-heights of the pane (a strip of 25 % moves it by 25 %).
    QCOMPARE(fr::windowCenterY({ 2.0, 0.25 }), -0.25);
}

void TestCameraFraming::aViewThatCastsItsOwnRaysFramesAsTheWindowCentreDoes()
{
    // The ray-traced view (issue #1054) has no window centre: it puts the camera axis where
    // VTK's puts it, the middle of the part above the strip.
    QCOMPARE(fr::axisFromBottom({ 2.0, 0.0 }), 0.5);
    const fr::ViewShape pane = fr::shapeOf(900., 480., 48.);
    QCOMPARE(fr::axisFromBottom(pane), 0.55);
    QCOMPARE(fr::axisFromBottom(pane), pane.bottomFraction + (1.0 - pane.bottomFraction) / 2.0);
    // A centred renderer asked for a taller frame: the same pixels per tangent, and once the
    // top rows are cut the axis is where the off-axis view has it.
    const double height = 480., over = 48.;
    const double taller = fr::tallerViewAngleDeg(kAngle, (height + over) / height);
    const auto pixels = [](double h, double angle) {
        return h / 2.0 / std::tan(angle * fr::kPi / 360.);
    };
    QVERIFY(std::abs(pixels(height + over, taller) - pixels(height, kAngle)) < 1e-9);
    QVERIFY(std::abs((height + over) / 2.0 - over - (1.0 - fr::axisFromBottom(pane)) * height) < 1e-9);
}

void TestCameraFraming::theBackendTwinGivesTheSameNumbers()
{
    // The same four numbers backend/tests/test_render_framing.py asserts for _framing.py.
    QVERIFY(std::abs(fr::fitDistance(1.0, 30.0, { 2.4, 0.25 }) - 5.075554175374001) < 1e-9);
    QVERIFY(std::abs(fr::fitDistance(1.0, 30.0, { 0.6, 0.25 }) - 6.29995662028176) < 1e-9);
    QVERIFY(std::abs(fr::distanceFactor(30.0, { 2.4, 0.0 }, { 2.4, 0.25 }) - 1.313650085036411) < 1e-9);
    QVERIFY(std::abs(fr::distanceFactor(30.0, { 2.4, 0.0 }, { 0.6, 0.1 }) - 1.630548756648629) < 1e-9);
}

void TestCameraFraming::everyPresetHasAViewUpAcrossItsLineOfSight()
{
    // The six presets of the Camera menu (issue #1060): at the top and bottom the view up of
    // the front view would lie along the line of sight, and the view would have no roll.
    const double presets[][2] = { { 0, 0 }, { -180, 0 }, { -90, 0 },
                                  { 90, 0 }, { 0, 90 }, { 0, -90 } };
    for (const auto &preset : presets) {
        const fr::PresetAxes a = fr::presetAxes(preset[0], preset[1]);
        double dot = 0, direction = 0, up = 0;
        for (int i = 0; i < 3; ++i) {
            dot += a.direction[i] * a.viewUp[i];
            direction += a.direction[i] * a.direction[i];
            up += a.viewUp[i] * a.viewUp[i];
        }
        QVERIFY(std::abs(dot) < 1e-12);
        QVERIFY(std::abs(direction - 1.0) < 1e-12);
        QVERIFY(std::abs(up - 1.0) < 1e-12);
    }
    // From the top (the backend's camera_preset gives the same): x to the right, z down.
    const fr::PresetAxes top = fr::presetAxes(0., 90.);
    QVERIFY(std::abs(top.direction[1] - 1.0) < 1e-12);
    QVERIFY(std::abs(top.viewUp[2] + 1.0) < 1e-12);
}

void TestCameraFraming::theResetKeyIsRWithoutModifiers()
{
    QVERIFY(fr::isCameraResetKey('r', false));
    QVERIFY(fr::isCameraResetKey('R', false));
    QVERIFY(!fr::isCameraResetKey('r', true));
    QVERIFY(!fr::isCameraResetKey('w', false));
    QVERIFY(!fr::isCameraResetKey('\0', false));
}

void TestCameraFraming::aWheelNotchZoomsAsVtkDollies()
{
    // vtkInteractorStyle's wheel: Dolly(1.1 ^ (10 * 0.2)) for a notch of 120.
    QVERIFY(std::abs(fr::wheelZoomFactor(120.0) - std::pow(1.1, 2.0)) < 1e-12);
    QVERIFY(std::abs(fr::wheelZoomFactor(-120.0) * fr::wheelZoomFactor(120.0) - 1.0) < 1e-12);
    // A trackpad's small steps add up to one notch.
    double total = 1.0;
    for (int i = 0; i < 10; ++i)
        total *= fr::wheelZoomFactor(12.0);
    QVERIFY(std::abs(total - fr::wheelZoomFactor(120.0)) < 1e-12);
}

void TestCameraFraming::theOrientationMarkerProjectsAsVtks()
{
    // The axis tips of a vtkAxesActor in a 320 x 200 corner viewport, as VTK 9.6 projects
    // them for a camera at (0, 0, 1) turned by Azimuth(35), Elevation(25).
    const double az = 35.0 * fr::kPi / 180.0, el = 25.0 * fr::kPi / 180.0;
    const std::array<double, 3> direction{ -std::sin(az) * std::cos(el), -std::sin(el),
                                           -std::cos(az) * std::cos(el) };
    const std::array<double, 3> up{ 0.0, 1.0, 0.0 };
    const std::array<std::array<double, 2>, 3> vtk{ { { 49.530, -14.657 },
                                                      { 0.0, 53.950 },
                                                      { -35.978, -21.715 } } };
    for (int axis = 0; axis < 3; ++axis) {
        std::array<double, 3> tip{};
        tip[axis] = 1.0;
        const fr::MarkerPoint m = fr::markerPoint(direction, up, tip, 320.0, 200.0);
        QVERIFY(std::abs(m.x - vtk[axis][0]) < 0.01);
        QVERIFY(std::abs(m.y - vtk[axis][1]) < 0.01);
    }
    // Z points at the viewer here, X and Y less so.
    QVERIFY(fr::markerPoint(direction, up, { 0, 0, 1 }, 1, 1).towards
            > fr::markerPoint(direction, up, { 1, 0, 0 }, 1, 1).towards);
}

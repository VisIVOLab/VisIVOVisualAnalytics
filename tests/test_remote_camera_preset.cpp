// test_remote_camera_preset.cpp
// See TestRemoteCameraPreset.h.

#include "TestRemoteCameraPreset.h"

#include "RemoteCameraPreset.h"
#include "RemotePointStyle.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include <cmath>

void TestRemoteCameraPreset::theResetKeyIsNamedForTheSession()
{
    // "r" (issue #1055): no angles, the session keeps the direction on show.
    QCOMPARE(visivo::remote::cameraResetCommand(),
             (QVariantMap{ { QStringLiteral("type"), QStringLiteral("camera_reset") } }));
}

void TestRemoteCameraPreset::theResetKeyIsReadFromAKeyPress()
{
    using visivo::remote::isCameraResetKeyPress;
    QVERIFY(isCameraResetKeyPress(QStringLiteral("r"), Qt::NoModifier));
    QVERIFY(isCameraResetKeyPress(QStringLiteral("R"), Qt::ShiftModifier));
    QVERIFY(!isCameraResetKeyPress(QStringLiteral("r"), Qt::ControlModifier));
    QVERIFY(!isCameraResetKeyPress(QStringLiteral("r"), Qt::MetaModifier));
    QVERIFY(!isCameraResetKeyPress(QStringLiteral("w"), Qt::NoModifier));
    QVERIFY(!isCameraResetKeyPress(QString(), Qt::NoModifier));   // a lone modifier
}

void TestRemoteCameraPreset::vtkDefaultKeysAreToldApartFromTheApps()
{
    using visivo::remote::isVtkDefaultKey;
    // Stereo, wireframe / surface, pick, exit, style, fly-to, user, the image style's axis views.
    for (const char c : QByteArray("3wspeqjtcamfuxyzWSPEQ")) {
        const QString text(QLatin1Char{ c });
        QVERIFY2(isVtkDefaultKey(text, QChar(c).toUpper().unicode()), qPrintable(text));
    }
    // The character alone, and the key alone (a Ctrl chord types a control character).
    QVERIFY(isVtkDefaultKey(QStringLiteral("3"), 0));
    QVERIFY(isVtkDefaultKey(QStringLiteral("\x18"), Qt::Key_X));
    // The app's own keys, and + and -, to which VTK binds nothing.
    QVERIFY(!isVtkDefaultKey(QStringLiteral("r"), Qt::Key_R));
    QVERIFY(!isVtkDefaultKey(QStringLiteral("R"), Qt::Key_R));
    QVERIFY(!isVtkDefaultKey(QStringLiteral("+"), Qt::Key_Plus));
    QVERIFY(!isVtkDefaultKey(QStringLiteral("-"), Qt::Key_Minus));
    QVERIFY(!isVtkDefaultKey(QStringLiteral("1"), Qt::Key_1));
    QVERIFY(!isVtkDefaultKey(QString(), Qt::Key_Left));
    QVERIFY(!isVtkDefaultKey(QStringLiteral("\x1b"), Qt::Key_Escape));
    QVERIFY(!isVtkDefaultKey(QStringLiteral("\x7f"), Qt::Key_Delete));
    QVERIFY(!isVtkDefaultKey(QString(), Qt::Key_PageDown));
}

void TestRemoteCameraPreset::aResetFitsTheBoxFromTheDirectionOnShow()
{
    using visivo::remote::fittedCamera;
    namespace fr = visivo::framing;
    // Zoomed, panned and turned to look along +x.
    const QJsonObject camera{ { QStringLiteral("position"), QJsonArray{ 45, 3, 4 } },
                              { QStringLiteral("focal_point"), QJsonArray{ 50, 3, 4 } },
                              { QStringLiteral("view_up"), QJsonArray{ 0, 1, 0 } },
                              { QStringLiteral("view_angle"), 8.0 },   // zoomed in
                              { QStringLiteral("parallel"), false },
                              { QStringLiteral("parallel_scale"), 2.0 } };
    const std::array<double, 6> box{ 0, 20, 0, 40, 0, 40 };   // diagonal 60
    const QJsonObject wide = fittedCamera(camera, box, { 2.0, 0.0 });
    const QJsonArray focal = wide.value(QStringLiteral("focal_point")).toArray();
    QCOMPARE(focal, (QJsonArray{ 10.0, 20.0, 20.0 }));
    const QJsonArray position = wide.value(QStringLiteral("position")).toArray();
    // ResetCamera's distance: the box's sphere in the view angle.
    QCOMPARE(position.at(0).toDouble(), 10.0 - 30.0 / std::sin(15.0 * fr::kPi / 180.0));
    QCOMPARE(position.at(1).toDouble(), 20.0);
    QCOMPARE(position.at(2).toDouble(), 20.0);
    QCOMPARE(wide.value(QStringLiteral("view_up")), camera.value(QStringLiteral("view_up")));
    QCOMPARE(wide.value(QStringLiteral("view_angle")).toDouble(), 30.0);
    QCOMPARE(wide.value(QStringLiteral("parallel_scale")).toDouble(), 30.0);
    // A tall pane with a strip over its bottom: farther, as the raster view reframes it.
    const fr::ViewShape tall{ 0.5, 0.1 };
    const QJsonObject reframed = visivo::remote::reframedCamera(wide, { 2.0, 0.0 }, tall);
    const QJsonObject direct = fittedCamera(camera, box, tall);
    QCOMPARE(direct.value(QStringLiteral("position")).toArray().at(0).toDouble(),
             reframed.value(QStringLiteral("position")).toArray().at(0).toDouble());
    QCOMPARE(direct.value(QStringLiteral("parallel_scale")).toDouble(), 60.0);
}

void TestRemoteCameraPreset::aResetWithoutABoxOrACameraChangesNothing()
{
    using visivo::remote::fittedCamera;
    const QJsonObject camera{ { QStringLiteral("position"), QJsonArray{ 0, 0, 9 } },
                              { QStringLiteral("focal_point"), QJsonArray{ 0, 0, 0 } } };
    // VTK's bounds of nothing.
    QCOMPARE(fittedCamera(camera, { 1, -1, 1, -1, 1, -1 }, { 1.0, 0.0 }), camera);
    QCOMPARE(fittedCamera(camera, { 0, 1, 0, 1, 0, 1 }, { 0.0, 0.0 }), camera);
    QCOMPARE(fittedCamera({}, { 0, 1, 0, 1, 0, 1 }, { 1.0, 0.0 }), QJsonObject());
}

void TestRemoteCameraPreset::aPresetTurnsAboutTheFocalPointThenFits()
{
    using visivo::remote::presetTurnedCamera;
    const QJsonObject camera{ { QStringLiteral("position"), QJsonArray{ 1, 2, 13 } },
                              { QStringLiteral("focal_point"), QJsonArray{ 1, 2, 3 } },
                              { QStringLiteral("view_up"), QJsonArray{ 0, 1, 0 } } };
    // Top: from above, the view up turned with it (towards -z).
    const QJsonObject top = presetTurnedCamera(camera, 0.0, 90.0);
    const QJsonArray position = top.value(QStringLiteral("position")).toArray();
    const QJsonArray up = top.value(QStringLiteral("view_up")).toArray();
    QCOMPARE(position.at(0).toDouble(), 1.0);
    QCOMPARE(position.at(1).toDouble(), 12.0);
    QVERIFY(std::abs(position.at(2).toDouble() - 3.0) < 1e-9);
    QVERIFY(std::abs(up.at(1).toDouble()) < 1e-9);
    QCOMPARE(up.at(2).toDouble(), -1.0);
    // Then the box is fitted along that direction, wherever the camera was looking.
    const QJsonObject fitted =
            visivo::remote::fittedCamera(top, { 10, 20, 10, 20, 10, 20 }, { 1.0, 0.0 });
    QCOMPARE(fitted.value(QStringLiteral("focal_point")).toArray(),
             (QJsonArray{ 15.0, 15.0, 15.0 }));
    QVERIFY(fitted.value(QStringLiteral("position")).toArray().at(1).toDouble() > 20.0);
    QCOMPARE(presetTurnedCamera({}, 90.0, 0.0), QJsonObject());
}

void TestRemoteCameraPreset::aViewEnteredUnmovedIsFramedAsAReset()
{
    using visivo::remote::entryCamera;
    using visivo::remote::fittedCamera;
    const visivo::framing::ViewShape shape{ 2.0, 0.0 };
    const std::array<double, 6> box{ 0, 20, 0, 40, 0, 40 };
    // The window framed a box 3% larger (issue #1081), turned to look along +x.
    const QJsonObject carried = fittedCamera(
            { { QStringLiteral("position"), QJsonArray{ -1, 20, 20 } },
              { QStringLiteral("focal_point"), QJsonArray{ 0, 20, 20 } },
              { QStringLiteral("view_up"), QJsonArray{ 0, 1, 0 } } },
            { -0.3, 20.3, -0.6, 40.6, -0.6, 40.6 }, shape);
    const QJsonObject entered = entryCamera(carried, box, shape);
    QCOMPARE(entered, fittedCamera(carried, box, shape));
    QVERIFY(entered != carried);
    // Entering and then a reset give one framing.
    QCOMPARE(fittedCamera(entered, box, shape), entered);
}

void TestRemoteCameraPreset::aViewEnteredZoomedOrPannedIsKept()
{
    using visivo::remote::entryCamera;
    const visivo::framing::ViewShape shape{ 2.0, 0.0 };
    const std::array<double, 6> box{ 0, 20, 0, 40, 0, 40 };
    const QJsonObject fit = visivo::remote::fittedCamera(
            { { QStringLiteral("position"), QJsonArray{ 10, 20, 21 } },
              { QStringLiteral("focal_point"), QJsonArray{ 10, 20, 20 } } },
            box, shape);
    // Zoomed by the view angle, as VTK's Zoom does.
    QJsonObject zoomed = fit;
    zoomed.insert(QStringLiteral("view_angle"), 24.0);
    QCOMPARE(entryCamera(zoomed, box, shape), zoomed);
    // Zoomed by one wheel notch towards the focal point.
    QJsonObject dollied = fit;
    const double z = fit.value(QStringLiteral("position")).toArray().at(2).toDouble();
    dollied.insert(QStringLiteral("position"), QJsonArray{ 10.0, 20.0, 20.0 + (z - 20.0) / 1.21 });
    QCOMPARE(entryCamera(dollied, box, shape), dollied);
    // Panned: both points moved together.
    QJsonObject panned = fit;
    panned.insert(QStringLiteral("position"), QJsonArray{ 18.0, 20.0, z });
    panned.insert(QStringLiteral("focal_point"), QJsonArray{ 18.0, 20.0, 20.0 });
    QCOMPARE(entryCamera(panned, box, shape), panned);
    // No box, nothing to frame.
    QCOMPARE(entryCamera(dollied, { 1, -1, 1, -1, 1, -1 }, shape), dollied);
}

void TestRemoteCameraPreset::aResetKeyGoesToTheViewThePointerIsOn()
{
    using visivo::remote::resetKeyRoute;
    using Route = visivo::remote::ResetKeyRoute;
    // typing, view pointed, focus is it, focus is a view, focus searches by key
    QCOMPARE(resetKeyRoute(true, true, false, false, false), Route::Leave);
    QCOMPARE(resetKeyRoute(false, true, false, false, false), Route::PointedView);
    QCOMPARE(resetKeyRoute(false, true, false, true, false), Route::PointedView);
    QCOMPARE(resetKeyRoute(false, true, false, false, true), Route::PointedView);
    QCOMPARE(resetKeyRoute(false, true, true, true, false), Route::Leave);
    // Nothing under the pointer: a window just opened, or a button clicked.
    QCOMPARE(resetKeyRoute(false, false, false, false, false), Route::MainView);
    QCOMPARE(resetKeyRoute(false, false, false, true, false), Route::Leave);
    QCOMPARE(resetKeyRoute(false, false, false, false, true), Route::Leave);
}

void TestRemoteCameraPreset::theResizeCarriesTheStripAnOverlayCovers()
{
    // The cube window's channel slider covers the bottom of the frame: the backend reads
    // ``bottom_inset`` to frame the box above it. A view with nothing over it sends no key.
    const QJsonObject covered =
            QJsonObject::fromVariantMap(visivo::remote::resizeCommand(1600, 400, 96));
    QCOMPARE(covered.value(QStringLiteral("type")).toString(), QStringLiteral("resize"));
    QCOMPARE(covered.value(QStringLiteral("width")).toInt(), 1600);
    QCOMPARE(covered.value(QStringLiteral("height")).toInt(), 400);
    QCOMPARE(covered.value(QStringLiteral("bottom_inset")).toInt(), 96);
    const QJsonObject plain = QJsonObject::fromVariantMap(visivo::remote::resizeCommand(800, 600));
    QVERIFY(!plain.contains(QStringLiteral("bottom_inset")));
    QCOMPARE(plain.size(), 3);
}

void TestRemoteCameraPreset::aSwitchCarriesTheCameraBetweenPreviewAndCubeVoxels()
{
    using visivo::remote::resampledCamera;
    // A stride-4 block-mean preview: sample k is at cube voxel 4 k + 1.5.
    const auto preview = CubeLodGeometry::Sampling::blockMean(4);
    const QJsonObject local{ { QStringLiteral("position"), QJsonArray{ 10, 20, 300 } },
                             { QStringLiteral("focal_point"), QJsonArray{ 10, 20, 30 } },
                             { QStringLiteral("view_up"), QJsonArray{ 0, 1, 0 } },
                             { QStringLiteral("view_angle"), 30.0 },
                             { QStringLiteral("parallel"), false },
                             { QStringLiteral("parallel_scale"), 50.0 } };
    const QJsonObject cube = resampledCamera(local, preview, {});
    const QJsonArray position = cube.value(QStringLiteral("position")).toArray();
    const QJsonArray focal = cube.value(QStringLiteral("focal_point")).toArray();
    QCOMPARE(position.at(0).toDouble(), 41.5);
    QCOMPARE(position.at(2).toDouble(), 1201.5);
    QCOMPARE(focal.at(1).toDouble(), 81.5);
    QCOMPARE(focal.at(2).toDouble(), 121.5);
    // Directions and angles are those of the view; a length is scaled.
    QCOMPARE(cube.value(QStringLiteral("view_up")), local.value(QStringLiteral("view_up")));
    QCOMPARE(cube.value(QStringLiteral("view_angle")).toDouble(), 30.0);
    QCOMPARE(cube.value(QStringLiteral("parallel_scale")).toDouble(), 200.0);
    // And it is a camera the session takes.
    QVERIFY(!visivo::remote::setCameraCommand(cube).isEmpty());
}

void TestRemoteCameraPreset::aCameraCarriedThereAndBackIsTheSame()
{
    using visivo::remote::resampledCamera;
    const auto preview = CubeLodGeometry::Sampling::strided(3);
    const QJsonObject local{ { QStringLiteral("position"), QJsonArray{ -7.5, 2.0, 90.0 } },
                             { QStringLiteral("focal_point"), QJsonArray{ 1.0, 2.0, 3.0 } },
                             { QStringLiteral("parallel_scale"), 12.0 } };
    QCOMPARE(resampledCamera(resampledCamera(local, preview, {}), {}, preview), local);
    // No camera: nothing is made up.
    QVERIFY(resampledCamera(QJsonObject(), preview, {}).isEmpty());
}

void TestRemoteCameraPreset::thePresetIsNamedWithItsAngles()
{
    // Camera > Top is Elevation(90) on the local camera, and the same angles
    // go to the backend, as numbers in a JSON object it reads by these keys.
    const QJsonObject top =
            QJsonObject::fromVariantMap(visivo::remote::cameraPresetCommand(0.0, 90.0));
    QCOMPARE(top.value(QStringLiteral("type")).toString(), QStringLiteral("camera_preset"));
    QVERIFY(top.value(QStringLiteral("azimuth")).isDouble());
    QCOMPARE(top.value(QStringLiteral("azimuth")).toDouble(), 0.0);
    QCOMPARE(top.value(QStringLiteral("elevation")).toDouble(), 90.0);
    QCOMPARE(top.size(), 3);

    const QByteArray back = QJsonDocument(QJsonObject::fromVariantMap(
                                                  visivo::remote::cameraPresetCommand(-180.0, 0.0)))
                                    .toJson(QJsonDocument::Compact);
    QCOMPARE(QJsonDocument::fromJson(back).object().value(QStringLiteral("azimuth")).toDouble(),
             -180.0);
}

void TestRemoteCameraPreset::aLostSessionsCameraGoesToItsReplacement()
{
    // Issue #411: GET /v1/render/{id}/camera answered this before the session
    // was lost; its replacement is turned to it with set_camera, whose keys the
    // backend reads (render_session/_common.py, set_camera).
    const QJsonObject camera = QJsonDocument::fromJson(R"({
        "position": [10.5, -3, 400], "focal_point": [64, 64, 32], "view_up": [0, 1, 0],
        "view_angle": 30, "parallel": false, "parallel_scale": 55.2})")
                                       .object();
    const QJsonObject cmd =
            QJsonObject::fromVariantMap(visivo::remote::setCameraCommand(camera));
    QCOMPARE(cmd.value(QStringLiteral("type")).toString(), QStringLiteral("set_camera"));
    QCOMPARE(cmd.value(QStringLiteral("position")).toArray(),
             camera.value(QStringLiteral("position")).toArray());
    QCOMPARE(cmd.value(QStringLiteral("focal_point")).toArray().at(2).toDouble(), 32.0);
    QCOMPARE(cmd.value(QStringLiteral("view_up")).toArray().at(1).toDouble(), 1.0);
    QCOMPARE(cmd.value(QStringLiteral("view_angle")).toDouble(), 30.0);
    QCOMPARE(cmd.value(QStringLiteral("parallel")).toBool(), false);
    QCOMPARE(cmd.value(QStringLiteral("parallel_scale")).toDouble(), 55.2);

    // Without the three vectors there is no camera to give: nothing is sent.
    QVERIFY(visivo::remote::setCameraCommand(QJsonObject()).isEmpty());
    QJsonObject shortUp = camera;
    shortUp.insert(QStringLiteral("view_up"), QJsonArray{ 0, 1 });
    QVERIFY(visivo::remote::setCameraCommand(shortUp).isEmpty());
    QJsonObject text = camera;
    text.insert(QStringLiteral("position"), QJsonArray{ 1, QStringLiteral("x"), 3 });
    QVERIFY(visivo::remote::setCameraCommand(text).isEmpty());
    // The optional values only when they are what the backend takes.
    QJsonObject bare = camera;
    bare.remove(QStringLiteral("view_angle"));
    bare.insert(QStringLiteral("parallel"), QStringLiteral("no"));
    const QVariantMap bareCmd = visivo::remote::setCameraCommand(bare);
    QVERIFY(!bareCmd.isEmpty());
    QVERIFY(!bareCmd.contains(QStringLiteral("view_angle")));
    QVERIFY(!bareCmd.contains(QStringLiteral("parallel")));
}

void TestRemoteCameraPreset::thePointStyleFollowsTheSizeSlider()
{
    using visivo::remote::pointStyleCommand;
    // The splat default (25 on the slider) is 0.75 of the mean spacing, the
    // slider's own default 3, and every slider step in between is a size of
    // its own: a drag must not reach the backend as the same command.
    const QVariantMap splats = pointStyleCommand(true, 25, 2.0);
    QCOMPARE(splats.value(QStringLiteral("type")).toString(), QStringLiteral("set_point_style"));
    QCOMPARE(splats.value(QStringLiteral("mode")).toString(), QStringLiteral("gaussian"));
    QCOMPARE(splats.value(QStringLiteral("size")).toDouble(), 0.75);
    QCOMPARE(splats.value(QStringLiteral("intensity")).toInt(), 35);
    QCOMPARE(pointStyleCommand(true, 100, 2.0).value(QStringLiteral("size")).toDouble(), 3.0);
    // Splats end where the backend's point session clamps them, and every
    // step of the whole slider in between is a larger size: the right fifth
    // of the slider and its first steps used to be flat (issue #456).
    using namespace ParticleSplatDefaults;
    QCOMPARE(splatSizeForSlider(kSliderMinimum), 0.25);
    QCOMPARE(splatSizeForSlider(kSliderMaximum), 12.0);
    for (int value = kSliderMinimum; value < kSliderMaximum; ++value) {
        QVERIFY2(splatSizeForSlider(value + 1) > splatSizeForSlider(value),
                 qPrintable(QStringLiteral("splats flat at %1").arg(value)));
        QVERIFY2(pointSizeForSlider(value + 1) > pointSizeForSlider(value),
                 qPrintable(QStringLiteral("points flat at %1").arg(value)));
        QVERIFY(pointStyleCommand(true, value, 1.0) != pointStyleCommand(true, value + 1, 1.0));
        QVERIFY(pointStyleCommand(false, value + 1, 2.0).value(QStringLiteral("size")).toInt()
                >= pointStyleCommand(false, value, 2.0).value(QStringLiteral("size")).toInt());
    }
    // Splats are sized in the data, not on screen: the pixel ratio is not
    // applied to them.
    QCOMPARE(pointStyleCommand(true, 60, 1.0), pointStyleCommand(true, 60, 2.0));
    // The local splat is sized from the same step.
    QCOMPARE(ParticleSplatDefaults::splatRadiusForSlider(8.0, 100), 3.0);

    // Points go in the backend's physical pixels.
    const QVariantMap points = pointStyleCommand(false, 200, 2.0);
    QCOMPARE(points.value(QStringLiteral("mode")).toString(), QStringLiteral("points"));
    QCOMPARE(points.value(QStringLiteral("size")).toInt(), 16);
    QCOMPARE(pointStyleCommand(false, 200, 1.0).value(QStringLiteral("size")).toInt(), 8);
    // Where points were not clamped, they keep the size they had, so a view
    // opened at the slider's default does not change.
    for (int value = 75; value <= 300; ++value)
        QCOMPARE(pointSizeForSlider(value), 4.0 * value / 100.0);
    QCOMPARE(pointSizeForSlider(kDefaultSliderValue), 4.0);
    // The backend's points start at one physical pixel.
    QCOMPARE(pointStyleCommand(false, kSliderMinimum, 1.0).value(QStringLiteral("size")).toInt(),
             1);
    QCOMPARE(pointStyleCommand(false, kSliderMaximum, 2.0).value(QStringLiteral("size")).toInt(),
             32);
    // The splat default keeps its size too.
    QCOMPARE(splatSizeForSlider(initialSliderValue()), kInitialSize);
}

void TestRemoteCameraPreset::aTableWithoutLocalRowsStillGetsTheNewSize()
{
    // A table shown only by the backend has no local rows: the slider used to
    // return before the Remote view was told (issue #456).
    int local = 0;
    int server = 0;
    visivo::remote::SizeSliderTargets targets;
    targets.restyleLocal = [&local]() { ++local; };
    targets.updateServerViews = [&server]() { ++server; };
    visivo::remote::applySizeSlider(false, targets);
    QCOMPARE(local, 0);
    QCOMPARE(server, 1);
    visivo::remote::applySizeSlider(true, targets);
    QCOMPARE(local, 1);
    QCOMPARE(server, 2);
    // A window that has no server view leaves the local one restyled.
    targets.updateServerViews = nullptr;
    visivo::remote::applySizeSlider(true, targets);
    QCOMPARE(local, 2);
}

void TestRemoteCameraPreset::theSessionFramesForTheSizeItTakes()
{
    using visivo::remote::resizeCommand;
    using visivo::remote::sessionShape;
    const visivo::framing::ViewShape pane = sessionShape(resizeCommand(966, 1348, 96));
    QCOMPARE(pane.aspect, 966. / 1348.);
    QCOMPARE(pane.bottomFraction, 96. / 1348.);
    QCOMPARE(sessionShape(resizeCommand(1600, 400)).bottomFraction, 0.);
    // The backend's limits on the size (_pipeline.py, "resize").
    QCOMPARE(sessionShape(resizeCommand(8000, 1000)).aspect, 4096. / 1000.);
    QCOMPARE(sessionShape(resizeCommand(10, 10)).aspect, 1.);
}

void TestRemoteCameraPreset::aCameraGoesToAnotherPaneShapeAsThatPaneWouldReframeIt()
{
    // Issue #1059: the Local view was framed for a narrower pane than the session was told,
    // and the session showed the box 11 % smaller.
    using visivo::remote::reframedCamera;
    namespace fr = visivo::framing;
    const fr::ViewShape narrow{ 0.633, 0.071 }, wide{ 0.712, 0.071 };
    const QJsonObject camera{ { QStringLiteral("position"), QJsonArray{ 97.5, 139.5, 1121.7 } },
                              { QStringLiteral("focal_point"), QJsonArray{ 97.5, 139.5, 54. } },
                              { QStringLiteral("view_angle"), 30. },
                              { QStringLiteral("parallel"), false } };
    const QJsonObject carried = reframedCamera(camera, narrow, wide);
    const QJsonArray position = carried.value(QStringLiteral("position")).toArray();
    QCOMPARE(position.at(0).toDouble(), 97.5);
    QCOMPARE(position.at(1).toDouble(), 139.5);
    QCOMPARE(position.at(2).toDouble() - 54., 1067.7 * fr::distanceFactor(30., narrow, wide));
    QVERIFY(position.at(2).toDouble() < 1121.7);   // a wider pane: the camera comes closer
    // There and back is the same camera, and the same shape changes nothing.
    const QJsonArray back = reframedCamera(carried, wide, narrow)
                                    .value(QStringLiteral("position")).toArray();
    QCOMPARE(back.at(2).toDouble(), 1121.7);
    QCOMPARE(reframedCamera(camera, wide, wide), camera);
    // A shape nobody knows yet leaves the camera as it is.
    QCOMPARE(reframedCamera(camera, { 0., 0. }, wide), camera);
    QCOMPARE(reframedCamera(camera, wide, { 0., 0. }), camera);
    // A parallel projection keeps its place and changes its scale.
    QJsonObject flat = camera;
    flat.insert(QStringLiteral("parallel"), true);
    flat.insert(QStringLiteral("parallel_scale"), 100.);
    const QJsonObject scaled = reframedCamera(flat, wide, narrow);
    QCOMPARE(scaled.value(QStringLiteral("position")), flat.value(QStringLiteral("position")));
    QCOMPARE(scaled.value(QStringLiteral("parallel_scale")).toDouble(),
             100. * fr::parallelScaleFactor(wide, narrow));
}

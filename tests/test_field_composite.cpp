// test_field_composite.cpp
// The picture of several fields and the bars beside it (#825): FieldComposite.h, the code the
// 2-D slice and a pane that shows another variable of the output (Add Field on that pane)
// both draw their fields with. Built offscreen; a process of its own because it links
// QtWidgets and VTK, which the main suite deliberately does not.

#include "FieldComposite.h"
#include "VolumeColorbar.h"

#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkPointData.h>
#include <vtkSmartPointer.h>

#include <QApplication>
#include <QWidget>
#include <QTest>

namespace vf = visivo::fields;

namespace {

vtkSmartPointer<vtkImageData> plane(int w, int h, float value, double origin = 0.0, double spacing = 1.0)
{
    auto img = vtkSmartPointer<vtkImageData>::New();
    img->SetDimensions(w, h, 1);
    img->SetOrigin(origin, 0.0, 0.0);
    img->SetSpacing(spacing, spacing, 1.0);
    img->AllocateScalars(VTK_FLOAT, 1);
    auto *p = static_cast<float *>(img->GetScalarPointer());
    for (int i = 0; i < w * h; ++i)
        p[i] = value;
    return img;
}

vtkSmartPointer<vtkLookupTable> tableOf(const char *map, double lo, double hi)
{
    auto lut = vtkSmartPointer<vtkLookupTable>::New();
    LutScale::build(lut, map, LutScale::Mode::Linear, lo, hi, 2.0);
    return lut;
}

/// A field added with typed Min and Max over 0..1, in the given map.
std::unique_ptr<FieldLook> fieldIn(const char *map)
{
    auto f = std::make_unique<FieldLook>();
    f->name = QStringLiteral("vx1");
    f->colourMap = QString::fromLatin1(map);
    f->lut = vtkSmartPointer<vtkLookupTable>::New();
    f->lo = 0.0;
    f->hi = 1.0;
    return f;
}

struct Rgba
{
    int r, g, b, a;
};

Rgba pixelOf(vtkImageData *rgba, int x, int y)
{
    int d[3];
    rgba->GetDimensions(d);
    const auto *p = static_cast<const unsigned char *>(rgba->GetScalarPointer()) + 4 * (y * d[0] + x);
    return { p[0], p[1], p[2], p[3] };
}

}   // namespace

class TestFieldComposite : public QObject
{
    Q_OBJECT

private slots:
    void layered_theFieldCoversTheBaseWhereItIsSet();
    void layered_aTransparentFieldLeavesTheBase();
    void hiddenBase_leavesTheFieldAlone();
    void nothingShown_isNoPicture();
    void aPlaneOfAnotherSize_isNotCombined();
    void mirrored_theAxisOutsideThePlaneSaysSo();
    void mirrored_thePictureIsOnItsOwnFrame();
    void bars_standSideBySideNeverOnTopOfEachOther();
    void bars_aHiddenLayerLeavesNoGap();
    void rampBounds_typedEndsStand();
};

void TestFieldComposite::layered_theFieldCoversTheBaseWhereItIsSet()
{
    auto base = plane(4, 3, 0.5f);
    auto lut = tableOf("Viridis", 0.0, 1.0);
    auto extra = plane(4, 3, 1.0f);
    auto look = fieldIn("PureCyan");
    vf::ComposeRequest rq;
    rq.base = { base, lut, true, 1.0 };
    rq.extras.push_back({ look.get(), extra });
    const vf::ComposeResult r = vf::composeLayers(rq);
    QCOMPARE(r.status, vf::ComposeResult::Status::Ok);
    QVERIFY(r.image);
    int d[3];
    r.image->GetDimensions(d);
    QCOMPARE(d[0], 4);
    QCOMPARE(d[1], 3);
    // The top of the cyan map, opaque, over the base.
    const Rgba px = pixelOf(r.image, 1, 1);
    QCOMPARE(px.a, 255);
    QCOMPARE(px.r, 0);
    QVERIFY(px.g > 200 && px.b > 200);
    // The field's table was built for its own plane (typed range kept).
    QVERIFY(look->sliceRangeKnown);
    QCOMPARE(look->sliceRange[0], 0.0);
    QCOMPARE(look->sliceRange[1], 1.0);
}

void TestFieldComposite::layered_aTransparentFieldLeavesTheBase()
{
    auto base = plane(2, 2, 0.5f);
    auto lut = tableOf("Viridis", 0.0, 1.0);
    auto extra = plane(2, 2, 1.0f);
    auto look = fieldIn("PureCyan");
    look->opacity = 0.0;
    vf::ComposeRequest rq;
    rq.base = { base, lut, true, 1.0 };
    rq.extras.push_back({ look.get(), extra });
    const vf::ComposeResult r = vf::composeLayers(rq);
    QCOMPARE(r.status, vf::ComposeResult::Status::Ok);
    // What the base alone looks like through its table.
    double rgb[3];
    lut->GetColor(0.5, rgb);
    const Rgba px = pixelOf(r.image, 0, 0);
    QVERIFY(std::abs(px.r - int(rgb[0] * 255.0 + 0.5)) <= 1);
    QVERIFY(std::abs(px.g - int(rgb[1] * 255.0 + 0.5)) <= 1);
    QVERIFY(std::abs(px.b - int(rgb[2] * 255.0 + 0.5)) <= 1);
}

void TestFieldComposite::hiddenBase_leavesTheFieldAlone()
{
    auto base = plane(2, 2, 0.5f);
    auto extra = plane(2, 2, 1.0f);
    auto look = fieldIn("PureCyan");
    vf::ComposeRequest rq;
    auto lut = tableOf("Viridis", 0.0, 1.0);
    rq.base = { base, lut, /*shown=*/false, 1.0 };
    rq.extras.push_back({ look.get(), extra });
    const vf::ComposeResult r = vf::composeLayers(rq);
    QCOMPARE(r.status, vf::ComposeResult::Status::Ok);
    const Rgba px = pixelOf(r.image, 0, 0);
    QCOMPARE(px.r, 0);
    QCOMPARE(px.a, 255);
}

void TestFieldComposite::nothingShown_isNoPicture()
{
    auto base = plane(2, 2, 0.5f);
    vf::ComposeRequest rq;
    auto lut = tableOf("Viridis", 0.0, 1.0);
    rq.base = { base, lut, /*shown=*/false, 1.0 };
    QCOMPARE(vf::composeLayers(rq).status, vf::ComposeResult::Status::NoLayers);
}

void TestFieldComposite::aPlaneOfAnotherSize_isNotCombined()
{
    auto base = plane(4, 4, 0.5f);
    auto extra = plane(3, 3, 1.0f);
    auto look = fieldIn("PureCyan");
    vf::ComposeRequest rq;
    auto lut = tableOf("Viridis", 0.0, 1.0);
    rq.base = { base, lut, true, 1.0 };
    rq.extras.push_back({ look.get(), extra });
    const vf::ComposeResult r = vf::composeLayers(rq);
    QCOMPARE(r.status, vf::ComposeResult::Status::SizeMismatch);
    QVERIFY(r.message.contains(QStringLiteral("vx1")));
    QVERIFY(r.message.contains(QStringLiteral("3 x 3")));
    QVERIFY(!r.image);
}

void TestFieldComposite::mirrored_theAxisOutsideThePlaneSaysSo()
{
    auto base = plane(4, 2, 0.5f);
    auto extra = plane(4, 2, 1.0f);
    auto look = fieldIn("PureCyan");
    vf::ComposeRequest rq;
    auto lut = tableOf("Viridis", 0.0, 1.0);
    rq.base = { base, lut, true, 1.0 };
    rq.extras.push_back({ look.get(), extra });
    rq.layout = vf::Layout::Mirrored;
    rq.seamColumn = [](int width, double, double) { return width; };   // the axis at the right edge
    const vf::ComposeResult r = vf::composeLayers(rq);
    QCOMPARE(r.status, vf::ComposeResult::Status::NothingToMirror);
    QVERIFY(r.message.contains(QStringLiteral("Mirrored")));
}

void TestFieldComposite::mirrored_thePictureIsOnItsOwnFrame()
{
    auto base = plane(6, 2, 0.5f, /*origin=*/10.0, /*spacing=*/2.0);
    auto extra = plane(6, 2, 1.0f, 10.0, 2.0);
    auto look = fieldIn("PureCyan");
    vf::ComposeRequest rq;
    auto lut = tableOf("Viridis", 0.0, 1.0);
    rq.base = { base, lut, true, 1.0 };
    rq.extras.push_back({ look.get(), extra });
    rq.layout = vf::Layout::Mirrored;
    rq.seamColumn = [](int, double, double) { return 2; };
    const vf::ComposeResult r = vf::composeLayers(rq);
    QCOMPARE(r.status, vf::ComposeResult::Status::Ok);
    const vf::SplitLayout split = vf::splitLayout(6, 2, /*mirrored=*/true);
    int d[3];
    r.image->GetDimensions(d);
    QCOMPARE(d[0], split.outWidth);
    QCOMPARE(d[1], 2);
    // On the plane's pixel grid: same spacing, the origin moved by the columns left of it.
    QCOMPARE(r.image->GetSpacing()[0], 2.0);
    QCOMPARE(r.image->GetOrigin()[0], 10.0 + split.indexOffset * 2.0);
}

void TestFieldComposite::bars_standSideBySideNeverOnTopOfEachOther()
{
    QWidget host;
    host.resize(500, 300);
    host.show();
    auto lutA = tableOf("Viridis", 0.0, 1.0);
    auto lutB = tableOf("PureCyan", 0.0, 10.0);
    QPointer<VolumeColorbar> a, b;
    std::vector<vf::BarLayer> layers(2);
    layers[0] = { &a, lutA, LutScale::Mode::Linear, 2.0, 0.0, 1.0, QStringLiteral("prs"), {}, true };
    layers[1] = { &b, lutB, LutScale::Mode::Linear, 2.0, 0.0, 10.0, QStringLiteral("vx1"),
                  QStringLiteral("auto: plane"), true };
    vf::showLayerBars(&host, &host, layers);
    QVERIFY(a && b);
    QVERIFY(!a->isHidden() && !b->isHidden());
    // Children of the host (beside the picture's own widget, not a layer over it).
    QCOMPARE(a->parentWidget(), &host);
    QCOMPARE(b->parentWidget(), &host);
    QCOMPARE(a->rightOffset(), 0);
    QCOMPARE(b->rightOffset(), a->width() + vf::kBarGap);
    QVERIFY(!a->geometry().intersects(b->geometry()));
}

void TestFieldComposite::bars_aHiddenLayerLeavesNoGap()
{
    QWidget host;
    host.resize(500, 300);
    host.show();
    auto lut = tableOf("Viridis", 0.0, 1.0);
    QPointer<VolumeColorbar> a, b;
    std::vector<vf::BarLayer> layers(2);
    layers[0] = { &a, lut, LutScale::Mode::Linear, 2.0, 0.0, 1.0, QStringLiteral("prs"), {}, true };
    layers[1] = { &b, lut, LutScale::Mode::Linear, 2.0, 0.0, 1.0, QStringLiteral("vx1"), {}, true };
    vf::showLayerBars(&host, &host, layers);
    // The first layer is switched off: the other takes its place at the edge.
    layers[0].wanted = false;
    vf::showLayerBars(&host, &host, layers);
    QVERIFY(a->isHidden());
    QVERIFY(!b->isHidden());
    QCOMPARE(b->rightOffset(), 0);
    // Both off: both are hidden, none is left drawn.
    layers[1].wanted = false;
    vf::showLayerBars(&host, &host, layers);
    QVERIFY(b->isHidden());
}

void TestFieldComposite::rampBounds_typedEndsStand()
{
    FieldLook f;
    f.lo = 2.0;
    f.hi = 5.0;
    const auto r = vf::rampBounds(f, 0.0, 1.0);
    QCOMPARE(r[0], 2.0);
    QCOMPARE(r[1], 5.0);
    // Not typed, no volume read: the range of the plane.
    FieldLook g;
    const auto s = vf::rampBounds(g, 0.25, 0.75);
    QCOMPARE(s[0], 0.25);
    QCOMPARE(s[1], 0.75);
}

QTEST_MAIN(TestFieldComposite)
#include "test_field_composite.moc"

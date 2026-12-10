#include "FieldComposite.h"

#include "FieldSelection.h"
#include "LayerBlendLut.h"
#include "VolumeColorbar.h"
#include <QFontMetrics>

#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkPointData.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

using namespace Qt::StringLiterals;

namespace visivo::fields {

namespace {

/// \a img's values through \a lut as RGBA bytes: the image viewer's Additive
/// blend maps its layers the same way (LayerBlendLut.h), clamping to the
/// table's range and leaving no-data pixels transparent.
void mapThrough(vtkLookupTable *lut, vtkImageData *img, std::vector<std::uint8_t> &out)
{
    const std::size_t n = static_cast<std::size_t>(img->GetNumberOfPoints());
    out.assign(n * 4, 0);
    if (!lut || img->GetScalarType() != VTK_FLOAT)
        return;
    std::vector<float> scratch;
    visivo::blend::mapThroughTable(lut, static_cast<const float *>(img->GetScalarPointer()), n,
                                   out.data(), scratch);
}

}   // namespace

std::array<double, 2> rampBounds(const FieldLook &f, double fallbackLo, double fallbackHi,
                                 double dataMin)
{
    double lo = f.lo ? *f.lo : (f.rampRangeKnown ? f.rampRange[0] : fallbackLo);
    double hi = f.hi ? *f.hi : (f.rampRangeKnown ? f.rampRange[1] : fallbackHi);
    // A typed Max below the automatic Min (the median): the typed end stands and
    // the ramp starts lower, at the field's 1st percentile, or at its minimum.
    if (!f.lo && f.hi && f.rampRangeKnown && !(hi > lo)) {
        if (f.rampFloor < hi)
            lo = f.rampFloor;
        else if (dataMin < hi)   // below even the 1st percentile: the data's floor
            lo = dataMin;
    }
    if (!(hi > lo))
        hi = lo + std::max(1e-12, std::abs(lo) * 1e-6);
    return { lo, hi };
}

std::array<double, 2> applyPlaneRange(FieldLook &f, vtkImageData *img, bool rangeLocked)
{
    // The table: typed Min/Max, else this plane's range (kept while the
    // range is locked, as the window's own slice does).
    // Each end on its own: a typed end stands, an auto one follows the plane.
    std::array<double, 2> own{ 0.0, 1.0 };
    const bool lockedKnown = rangeLocked && f.sliceRangeKnown;
    if (!(f.lo && f.hi) && !lockedKnown)
        if (vtkDataArray *s = img->GetPointData()->GetScalars())
            s->GetFiniteRange(own.data(), 0);
    const bool logScale = f.scale == LutScale::Mode::Log;
    const double logFloor = logScale && !f.lo ? LutScale::sampledPositiveFloor(img) : 0.0;
    const auto range = tableRange(f.lo, f.hi, lockedKnown, f.sliceRange, own, logScale, logFloor);
    f.sliceRange = { range[0], range[1] };
    f.sliceRangeKnown = true;
    LutScale::build(f.lut, f.colourMap.toStdString(), f.scale, range[0], range[1], f.scaleGamma);
    f.lut->SetNanColor(0., 0., 0., 0.);
    return range;
}

ComposeResult composeLayers(ComposeRequest &rq)
{
    ComposeResult result;
    vtkImageData *mainImage = rq.base.frame;
    if (!mainImage)
        return result;
    int dims[3] = { 0, 0, 0 };
    mainImage->GetDimensions(dims);
    const std::size_t pixels = std::size_t(dims[0]) * std::size_t(dims[1]);

    struct Layer
    {
        std::vector<std::uint8_t> rgba;
        double opacity{ 1.0 };
    };
    std::vector<Layer> layers;
    if (rq.base.shown) {
        Layer l;
        l.opacity = rq.base.opacity;
        mapThrough(rq.base.lut, mainImage, l.rgba);
        layers.push_back(std::move(l));
    }
    for (const ExtraLayer &e : rq.extras) {
        FieldLook &f = *e.look;
        vtkImageData *img = e.plane;
        int d[3] = { 0, 0, 0 };
        img->GetDimensions(d);
        const double *fo = img->GetOrigin(), *fs = img->GetSpacing();
        const double *mo = mainImage->GetOrigin(), *ms = mainImage->GetSpacing();
        if (d[0] != dims[0] || d[1] != dims[1] || std::abs(fo[0] - mo[0]) > 1e-9
            || std::abs(fo[1] - mo[1]) > 1e-9 || std::abs(fs[0] - ms[0]) > 1e-9
            || std::abs(fs[1] - ms[1]) > 1e-9) {
            result.status = ComposeResult::Status::SizeMismatch;
            result.message = u"%1's plane is %2 x %3 pixels, not %4 x %5 as the plane it is "
                             u"combined with: not combined."_s
                                     .arg(f.name).arg(d[0]).arg(d[1]).arg(dims[0]).arg(dims[1]);
            return result;
        }
        const auto range = applyPlaneRange(f, img, rq.rangeLocked);
        const double lo = range[0], hi = range[1];
        Layer l;
        l.opacity = f.opacity;
        mapThrough(f.lut, img, l.rgba);
        // Opacity by value (Layered, Additive): the pixel's alpha follows its
        // value, so a field fades into the ones below instead of ending in an
        // edge. Split and Mirrored draw each half as it is.
        const bool rampDrawn = f.byValue.on && img->GetScalarType() == VTK_FLOAT
                && (rq.layout == Layout::Layered || rq.layout == Layout::Additive);
        if (rampDrawn) {
            const auto rb = rampBounds(f, lo, hi, e.dataMin);
            applyOpacityRamp(l.rgba.data(), static_cast<const float *>(img->GetScalarPointer()),
                             std::size_t(img->GetNumberOfPoints()), f.byValue, rb[0], rb[1],
                             f.threshold.has_value(), f.threshold.value_or(0.0));
        } else if (rq.layout == Layout::Layered && !layers.empty()
                   && img->GetScalarType() == VTK_FLOAT) {
            // Without the ramp, over another field the quiet part of this one
            // lets the field below show (its lowest colour would cover it).
            clearBelowLimit(l.rgba.data(), static_cast<const float *>(img->GetScalarPointer()),
                            std::size_t(img->GetNumberOfPoints()), lo, f.threshold.has_value(),
                            f.threshold.value_or(0.0));
        }
        layers.push_back(std::move(l));
    }
    if (layers.empty())
        return result;

    // The composite's pixels and where they sit on the plane's frame.
    Layout layout = rq.layout;
    if (usesHalves(layout) && layers.size() < 2)
        layout = Layout::Layered;
    std::vector<visivo::blend::Rgba8> out;
    int outWidth = dims[0];
    int indexOffset = 0;
    if (usesHalves(layout)) {
        const int seam = rq.seamColumn
                ? rq.seamColumn(dims[0], mainImage->GetOrigin()[0], mainImage->GetSpacing()[0])
                : dims[0] / 2;
        const SplitLayout split = splitLayout(dims[0], seam, layout == Layout::Mirrored);
        outWidth = split.outWidth;
        indexOffset = split.indexOffset;
        out.resize(std::size_t(std::max(0, outWidth)) * std::size_t(dims[1]));
        composeSplit(split, layers[0].rgba.data(), layers[1].rgba.data(), layers[0].opacity,
                     layers[1].opacity, dims[1], out.data());
    } else {
        out.resize(pixels);
        std::vector<ColourLayer> colour;
        for (const Layer &l : layers)
            colour.push_back({ l.rgba.data(), l.opacity });
        compose(layout, colour, pixels, out.data());
    }
    if (outWidth <= 0) {
        // The axis lies at or beyond the plane's right edge: no side is left to mirror.
        result.status = ComposeResult::Status::NothingToMirror;
        if (layout == Layout::Mirrored)
            result.message = u"Mirrored: the axis is outside this slice, so there is nothing to "
                             u"reflect. Move the axis into the slice (the seam / axis box) or "
                             u"pick another layout."_s;
        return result;
    }

    // One RGBA picture on the plane's own frame: the right half keeps its place
    // when mirrored, so everything drawn in plane pixels still lands.
    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, outWidth - 1, 0, dims[1] - 1, 0, 0);
    const double *origin = mainImage->GetOrigin();
    const double *spacing = mainImage->GetSpacing();
    image->SetOrigin(origin[0] + indexOffset * spacing[0], origin[1], origin[2]);
    image->SetSpacing(spacing[0], spacing[1], spacing[2]);
    image->AllocateScalars(VTK_UNSIGNED_CHAR, 4);
    std::memcpy(image->GetScalarPointer(), out.data(), out.size() * sizeof(visivo::blend::Rgba8));
    result.image = image;
    result.status = ComposeResult::Status::Ok;
    return result;
}

void paintFieldBar(VolumeColorbar *bar, const std::function<void(double, double *)> &colourAt,
                   LutScale::Mode mode, double gamma, double lo, double hi, const QString &title,
                   std::optional<double> thresholdPosition, const QString &thresholdCaption,
                   const QString &note)
{
    bar->setFromScale([=](double u) { return LutScale::valueAt(mode, u, lo, hi, gamma); }, colourAt);
    bar->setTitle(title);
    bar->setNote(note);   // where an auto end comes from (plane or volume)
    bar->setThreshold(thresholdPosition, thresholdCaption);
}

void stackBars(const QList<QPointer<VolumeColorbar>> &bars, int firstOffset)
{
    int offset = firstOffset;
    for (const auto &bar : bars) {
        if (!bar || bar->isHidden())
            continue;
        bar->setRightOffset(offset);
        offset += bar->width() + kBarGap;
    }
}

void showLayerBars(QWidget *owner, QWidget *host, const std::vector<BarLayer> &layers)
{
    QList<QPointer<VolumeColorbar>> order;
    for (const BarLayer &l : layers) {
        QPointer<VolumeColorbar> &bar = *l.bar;
        if (!l.wanted) {
            if (bar)
                bar->hide();   // its kept label width stays: the composite hides between channels
            continue;
        }
        if (!bar) {
            bar = new VolumeColorbar(owner);
            bar->hide();
        }
        // A pane is remounted into another host now and then: the bar follows it.
        if (bar->parentWidget() != host)
            bar->attachTo(host);
        vtkLookupTable *lut = l.lut;
        // The channel on screen moves the range, and with it the labels: the bar keeps the
        // widest it has shown (for this quantity), so the picture beside it does not change
        // scale from one channel to the next (#841).
        QString kept = bar->look().title == l.title ? bar->look().labelReserve : QString();
        paintFieldBar(
                bar, [lut](double value, double *rgb) { lut->GetColor(value, rgb); }, l.mode,
                l.gamma, l.lo, l.hi, l.title, std::nullopt, QString(), l.note);
        const QFontMetrics fm(VolumeColorbar::barFont());
        const auto advance = [&fm](const QString &text) { return fm.horizontalAdvance(text); };
        for (const auto &tick : bar->look().ticks)
            kept = visivo::colourbar::widerLabel(kept, tick.second, advance);
        bar->setLabelReserve(kept);
        bar->show();
        order << bar;
    }
    stackBars(order, 0);
}

}   // namespace visivo::fields

#include "vtkWindowImage.h"
#include "CommandGate.h"
#include "FileSheet.h"
#include "ImageLayerContext.h"
#include "ui_vtkWindowImage.h"
#include "RegionReadout.h"

#include "ImageLayerController.h"
#include "LayerBlend.h"
#include "LayerBlendLut.h"
#include "LayerListModel.h"
#include "LutColourBar.h"
#include "ColourBarColumn.h"
#include "ColourBarLayout.h"
#include "VolumeColorbar.h"
#include "PublicationFigureSpec.h"
#include "RgbToolBlock.h"
#include "ToolRowText.h"
#include "WorkspaceChrome.h"
#include "app/LayerSelection.h"
#include "theme/VisivoTheme.h"

#include <QCheckBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFutureWatcher>
#include <QBuffer>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <vtkCommand.h>
#include <vtkImageData.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkImageStack.h>
#include <vtkLookupTable.h>
#include <vtkMatrix4x4.h>
#include <vtkRenderWindow.h>

#include <algorithm>
#include <limits>
#include <cmath>
#include <cstring>

using namespace Qt::Literals::StringLiterals;
using namespace visivo::blend;

namespace {
// The caption of the Parameters tab: the tool's own name.
const QString kMakeRgbTool = u"Colour by wavelength"_s;
}   // namespace

// The Blend mode and "Colour by wavelength" (issues #45, #881).
//
// Each layer already has a colour map, a range and a stretch; what the stack
// lacked was a way to COMBINE layers other than painting one over another. In
// Blend mode the visible layers (the visibility box is the only selector) are
// summed in colour, per pixel, on the base image's grid, and the sum is drawn as
// one more image on top of the stack. The layers themselves are untouched: their
// cards keep controlling each "channel", and switching back to Overlay just hides
// the sum. "Colour by wavelength" is a shortcut that gives the chosen layers
// black-to-hue maps (N images, N hues from red to blue).

namespace {

/// The picture on screen is built on at most this many pixels of the base grid;
/// a larger base is shown reduced (the saved PNG is always full size).
constexpr long long kDisplayPixels = 2'500'000;
/// Rows composed at a time, which bounds the scratch memory of a full-size save.
constexpr int kBandRows = 128;
/// The blend image sits above every layer (layer numbers are 0..n-1).
constexpr int kBlendLayerNumber = 1000;
/// A full-size PNG is one RGBA buffer; past this it would not fit.
constexpr long long kMaxSavePixels = 400'000'000;

/// The pixels of \a data as floats: the image's own buffer when it is a
/// single-component float image (what every FITS layer is), else a converted
/// copy held in \a owned.
FloatImage floatView(vtkImageData *data, std::vector<float> &owned)
{
    int ext[6];
    data->GetExtent(ext);
    FloatImage view;
    view.width = ext[1] - ext[0] + 1;
    view.height = ext[3] - ext[2] + 1;
    if (view.width < 1 || view.height < 1)
        return {};
    if (data->GetScalarType() == VTK_FLOAT && data->GetNumberOfScalarComponents() == 1) {
        view.data = static_cast<const float *>(data->GetScalarPointer(ext[0], ext[2], ext[4]));
        return view;
    }
    owned.resize(static_cast<std::size_t>(view.width) * static_cast<std::size_t>(view.height));
    std::size_t i = 0;
    for (int y = 0; y < view.height; ++y)
        for (int x = 0; x < view.width; ++x)
            owned[i++] = static_cast<float>(
                    data->GetScalarComponentAsDouble(ext[0] + x, ext[2] + y, ext[4], 0));
    view.data = owned.data();
    return view;
}

/// One layer in the sum.
struct Part
{
    vtkSmartPointer<vtkImageData> data;
    vtkSmartPointer<vtkLookupTable> lut;
    Affine2D toBase;        ///< its pixel indices -> the base image's
    double weight{ 1.0 };   ///< the layer's opacity
    ChannelGain gain{ 1.f, 1.f, 1.f };   ///< the hue balance of "Colour by wavelength" (hueBalance)
    QString name;           ///< what the layer list calls it (the figure's legend)
    int row{ -1 };          ///< its row in the layer list
};

/// The layer's pixels as they are now, owned by the caller. A worker (a saved PNG, a figure)
/// reads them later and on its own thread, while a unit chosen for the layer rewrites its
/// buffer in place on the GUI thread (#882): it must not read the layer's own.
vtkSmartPointer<vtkImageData> pixelsForWorker(vtkImageData *data)
{
    auto copy = vtkSmartPointer<vtkImageData>::New();
    copy->DeepCopy(data);
    return copy;
}

/// The base image's grid and the layers that go into the sum, in stack order.
struct Parts
{
    vtkSmartPointer<vtkImageData> baseData;
    vtkSmartPointer<vtkImageSlice> baseActor;
    Affine2D baseWorld;     ///< the base image's pixel indices -> the plane
    int width{ 0 };
    int height{ 0 };
    std::vector<Part> parts;
};

/// What the window's layers contribute right now: the visible layers (#881; the
/// per-card tick of #577 is gone). False when nothing can be blended (no base
/// image, no layer in the set).
bool collectParts(const LayerListModel &layers, const QList<bool> &visible,
                  const QHash<const vtkImageSlice *, HueMark> &marks, Parts &out)
{
    const int master = layers.getMasterIndex();
    out.baseData = layers.getImageData(master);
    out.baseActor = layers.getLayerActor(master);
    if (!out.baseData || !out.baseActor)
        return false;
    int ext[6];
    out.baseData->GetExtent(ext);
    out.width = ext[1] - ext[0] + 1;
    out.height = ext[3] - ext[2] + 1;
    if (out.width < 1 || out.height < 1)
        return false;
    out.baseWorld = vtkWindowImage::layerDataToWorld(out.baseData, out.baseActor);
    bool ok = false;
    const Affine2D worldToBase = out.baseWorld.inverse(&ok);
    if (!ok)
        return false;

    for (int row : visivo::layersel::blendRows(visible)) {
        vtkImageSlice *actor = layers.getLayerActor(row);
        vtkImageData *data = layers.getImageData(row);
        vtkLookupTable *lut = layers.getLookupTable(row);
        if (!actor || !data || !lut)
            continue;
        int e[6];
        data->GetExtent(e);
        if (e[1] < e[0] || e[3] < e[2])
            continue;
        Part p;
        p.data = data;
        p.lut = lut;
        p.toBase = worldToBase.after(vtkWindowImage::layerDataToWorld(data, actor));
        p.weight = layers.getLayerOpacity(row);
        p.name = layers.data(layers.index(row), Qt::DisplayRole).toString();
        p.row = row;
        out.parts.push_back(std::move(p));
    }
    // The layers "Colour by wavelength" coloured carry the balance of the set it applied
    // (not of what is visible now); a layer whose map was changed by hand, or that was
    // never coloured by the tool, keeps its own colours.
    for (Part &p : out.parts) {
        const auto mark = marks.constFind(layers.getLayerActor(p.row));
        if (mark != marks.constEnd() && mark->map == layers.getColorMapName(p.row))
            p.gain = mark->gain;
    }
    return !out.parts.empty();
}

/// Whether layer @p row can contribute to a blend on the base image: it overlaps the base's
/// footprint. True for the base itself, and whenever it cannot be told (no image on the stack
/// yet, as when a layer has just been added): "Colour by wavelength" pre-ticks what this says.
bool layerMayOverlapBase(const LayerListModel &layers, int row)
{
    const int master = layers.getMasterIndex();
    if (row == master)
        return true;
    vtkImageData *baseData = layers.getImageData(master);
    vtkImageSlice *baseActor = layers.getLayerActor(master);
    vtkImageData *data = layers.getImageData(row);
    vtkImageSlice *actor = layers.getLayerActor(row);
    if (!baseData || !baseActor || !data || !actor)
        return true;
    int be[6], e[6];
    baseData->GetExtent(be);
    data->GetExtent(e);
    bool ok = false;
    const Affine2D worldToBase = vtkWindowImage::layerDataToWorld(baseData, baseActor).inverse(&ok);
    if (!ok)
        return true;
    const Affine2D toBase = worldToBase.after(vtkWindowImage::layerDataToWorld(data, actor));
    return footprintOverlapsBase(toBase, e[1] - e[0] + 1, e[3] - e[2] + 1, be[1] - be[0] + 1,
                                 be[3] - be[2] + 1);
}

/// The sum of the layers on one band: \a values[k] holds layer k's resampled
/// pixels of the band (NaN = no data), \a out receives the band's RGBA pixels.
void blendBand(const std::vector<const float *> &values, const std::vector<vtkLookupTable *> &luts,
               const std::vector<double> &weights, const std::vector<ChannelGain> &gains,
               std::size_t pixels, Rgba8 *out,
               std::vector<Accum> &acc, std::vector<unsigned char> &rgba)
{
    acc.assign(pixels, Accum{});
    rgba.resize(pixels * 4);
    std::vector<float> clamped;
    for (std::size_t k = 0; k < values.size(); ++k) {
        // The table maps with the layer's range, stretch and colour map, so the
        // blend is made of exactly the colours the layer shows on its own.
        // mapThroughTable clamps the values to the range first: a saturated
        // pixel takes the top colour whatever the table's out-of-range
        // settings, which a copy made for the worker did not keep (saved PNGs
        // showed 0 where the screen showed the brightest colour).
        mapThroughTable(luts[k], values[k], pixels, rgba.data(), clamped);
        for (std::size_t p = 0; p < pixels; ++p) {
            if (!std::isnan(values[k][p]))
                accumulate(acc[p], &rgba[p * 4], weights[k], gains[k]);
        }
    }
    for (std::size_t p = 0; p < pixels; ++p)
        out[p] = finish(acc[p]);
}

/// The composite of \a parts on the base grid of \a width x \a height pixels, seen
/// decimated by \a step (1: every pixel). Runs on a worker thread with its own
/// copies of the lookup tables. A null image comes back with \a error set.
QImage composeBlend(const std::vector<Part> &parts, int width, int height, int step,
                    QString *error)
{
    const int outW = (width + step - 1) / step;
    const int outH = (height + step - 1) / step;
    if (static_cast<long long>(outW) * outH > kMaxSavePixels) {
        *error = u"The image is too large to save in one piece (%1 x %2 pixels)."_s.arg(width).arg(
                height);
        return {};
    }
    QImage image(outW, outH, QImage::Format_RGBA8888);
    if (image.isNull()) {
        *error = u"There is not enough memory for a %1 x %2 image."_s.arg(outW).arg(outH);
        return {};
    }

    std::vector<std::vector<float>> owned(parts.size());
    std::vector<FloatImage> views;
    std::vector<vtkLookupTable *> luts;
    std::vector<double> weights;
    std::vector<ChannelGain> gains;
    for (std::size_t k = 0; k < parts.size(); ++k) {
        views.push_back(floatView(parts[k].data, owned[k]));
        luts.push_back(parts[k].lut);
        weights.push_back(parts[k].weight);
        gains.push_back(parts[k].gain);
    }

    std::vector<std::vector<float>> band(parts.size());
    std::vector<Rgba8> out;
    std::vector<Accum> acc;
    std::vector<unsigned char> rgba;
    for (int row0 = 0; row0 < outH; row0 += kBandRows) {
        const int row1 = std::min(outH, row0 + kBandRows);
        const std::size_t pixels = static_cast<std::size_t>(row1 - row0) * static_cast<std::size_t>(outW);
        std::vector<const float *> ptrs;
        for (std::size_t k = 0; k < parts.size(); ++k) {
            band[k].resize(pixels);
            resampleRows(views[k], parts[k].toBase, step, outW, row0, row1, band[k].data());
            ptrs.push_back(band[k].data());
        }
        out.resize(pixels);
        blendBand(ptrs, luts, weights, gains, pixels, out.data(), acc, rgba);
        // The data's row 0 is the bottom of the sky; a picture starts at the top.
        for (int y = row0; y < row1; ++y)
            std::memcpy(image.scanLine(outH - 1 - y),
                        out.data() + static_cast<std::size_t>(y - row0) * static_cast<std::size_t>(outW),
                        static_cast<std::size_t>(outW) * sizeof(Rgba8));
    }
    return image;
}

/// The full-size composite, written to \a path; returns an error text, empty on success.
QString writeBlendPng(std::vector<Part> parts, int width, int height, QString path)
{
    QString error;
    const QImage image = composeBlend(parts, width, height, 1, &error);
    if (image.isNull())
        return error;
    if (!image.save(path, "PNG"))
        return u"Could not write %1."_s.arg(path);
    return {};
}

/// The colour of a table entry as the blend adds it: after the layer's channel gain.
QString hexColour(vtkLookupTable *lut, vtkIdType entry, const ChannelGain &gain)
{
    double rgba[4]{ 0.0, 0.0, 0.0, 1.0 };
    lut->GetTableValue(entry, rgba);
    applyGain(rgba, gain);
    const auto byte = [](double v) { return std::clamp(static_cast<int>(std::lround(v * 255.0)), 0, 255); };
    return QStringLiteral("#%1%2%3")
            .arg(byte(rgba[0]), 2, 16, QLatin1Char('0'))
            .arg(byte(rgba[1]), 2, 16, QLatin1Char('0'))
            .arg(byte(rgba[2]), 2, 16, QLatin1Char('0'));
}

}   // namespace

/// The blend image and what it was built from, so a frame that changes nothing
/// the sum depends on costs a few comparisons instead of a recomputation.
struct vtkWindowImage::BlendState
{
    vtkSmartPointer<vtkImageSlice> actor;
    vtkSmartPointer<vtkImageData> image;
    vtkSmartPointer<vtkMatrix4x4> matrix;
    bool inStack{ false };

    /// One layer's pixels on the (reduced) base grid. Keyed by the image it
    /// came from and where that image sits, since resampling is the costly part
    /// and a change of colour range or stretch does not touch it.
    struct Resampled
    {
        vtkSmartPointer<vtkImageData> data;
        unsigned long mtime{ 0 };
        Affine2D toBase;
        std::vector<float> values;
    };
    std::vector<Resampled> cache;

    vtkSmartPointer<vtkImageData> baseData;
    unsigned long baseMtime{ 0 };
    Affine2D baseWorld;
    int step{ 0 };
    std::vector<unsigned long long> colourSignature;
};

namespace {
bool sameAffine(const Affine2D &p, const Affine2D &q)
{
    return p.a == q.a && p.b == q.b && p.c == q.c && p.d == q.d && p.e == q.e && p.f == q.f;
}
}   // namespace

/// A layer's pixel indices -> the plane the window draws in: the image's own
/// origin and spacing, then the actor's transform (the layer's rotation).
Affine2D vtkWindowImage::layerDataToWorld(vtkImageData *data, vtkImageSlice *actor)
{
    int ext[6];
    double origin[3], spacing[3];
    data->GetExtent(ext);
    data->GetOrigin(origin);
    data->GetSpacing(spacing);
    Affine2D d;
    d.a = spacing[0];
    d.d = spacing[1];
    d.e = origin[0] + spacing[0] * ext[0];
    d.f = origin[1] + spacing[1] * ext[2];

    vtkMatrix4x4 *m = actor->GetMatrix();
    Affine2D w;
    w.a = m->GetElement(0, 0);
    w.b = m->GetElement(0, 1);
    w.c = m->GetElement(1, 0);
    w.d = m->GetElement(1, 1);
    w.e = m->GetElement(0, 3);
    w.f = m->GetElement(1, 3);
    return w.after(d);
}

void vtkWindowImage::setupLayerBlend()
{
    this->m_blend = std::make_shared<BlendState>();

    this->m_actBlend = new QAction(u"Blend"_s, this);
    this->m_actBlend->setCheckable(true);
    this->m_actBlend->setToolTip(
            u"Add the colours of the visible layers together instead of painting each over the "
            u"one below (hide a layer to take it out of the sum). A layer's opacity is its "
            u"weight. Red, green and blue layers sum to white where all three are bright."_s);
    this->m_actMakeRgb = new QAction(u"Colour by Wavelength…"_s, this);
    // A tool switched on here, in View, or by the button of the Blend block in the layer
    // list: its parameters are a block of the right Inspector (#685).
    this->m_actMakeRgb->setCheckable(true);
    ToolRowText::markPanelTool(this->m_actMakeRgb);
    this->m_actMakeRgb->setToolTip(
            u"Give each image a black-to-colour map so that N images get N hues from red (the "
            u"longest wavelength) to blue, and add them in the Blend. Each layer's range and "
            u"stretch stay on its own card."_s);
    this->m_actSaveBlend = new QAction(u"Save Blend as PNG…"_s, this);
    this->m_actSaveBlend->setToolTip(
            u"Write the blend at the full resolution of the base image: the pixels "
            u"only, without axes, grid or colour bar (the publication figure draws one image)."_s);

    ui->menuView->addAction(this->m_actBlend);
    ui->menuView->addAction(this->m_actMakeRgb);
    QObject::connect(this->m_actBlend, &QAction::toggled, this, &vtkWindowImage::setBlendOn);
    QObject::connect(this->m_actMakeRgb, &QAction::toggled, this,
                     &vtkWindowImage::setMakeRgbToolOn);
    QObject::connect(this->m_actSaveBlend, &QAction::triggered, this,
                     &vtkWindowImage::saveBlendPng);
    // The Blend switch itself is the Compare control under the list's header; its block
    // (the colour and save buttons) is buildBlendRow's, under that control.
    this->applyBlendGates(false);
    // File > Export > the same action.
    if (ui->menuFile) {
        QMenu *exportMenu = nullptr;
        for (QAction *a : ui->menuFile->actions())
            if (a->menu() && a->menu()->objectName() == u"menuExport"_s)
                exportMenu = a->menu();
        if (!exportMenu) {
            exportMenu = ui->menuFile->addMenu(u"Export"_s);
            exportMenu->setObjectName(u"menuExport"_s);
            exportMenu->setToolTipsVisible(true);
        }
        exportMenu->addAction(this->m_actSaveBlend);
    }

    if (auto *win = ui->vtk->renderWindow())
        win->AddObserver(vtkCommand::StartEvent, this, &vtkWindowImage::onBlendRenderStart);
}

void vtkWindowImage::applyBlendGates(bool blendOn)
{
    // What the Blend block offers is only there while Blend is on; the menu entries say why
    // they are grey in the other modes.
    CommandGate::applyGate(
            this->m_actSaveBlend.data(),
            blendOn ? CommandGate::allow()
                    : CommandGate::deny(u"Needs a blend to save: switch Compare to Blend."_s));
    CommandGate::applyGate(
            this->m_actMakeRgb.data(),
            blendOn ? CommandGate::allow()
                    : CommandGate::deny(u"Colour by wavelength works on the Blend: switch "
                                        u"Compare to Blend first."_s));
}

QWidget *vtkWindowImage::buildBlendRow(QWidget *parent)
{
    if (!this->m_blend)
        this->setupLayerBlend();
    auto *row = new QWidget(parent);
    auto *layout = new QVBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    // One under the other, each as wide as the list: side by side they were cut in a narrow
    // dock ("lour by wavelen").
    auto *buttons = new QVBoxLayout;
    buttons->setSpacing(4);
    auto *colour = new QPushButton(u"Colour by wavelength"_s, row);
    colour->setToolTip(this->m_actMakeRgb->toolTip());
    // The button switches the tool on, and shows its block again when it is already on
    // (another tool's block may be over it).
    QObject::connect(colour, &QPushButton::clicked, this, [this]() {
        if (this->m_actMakeRgb->isChecked())
            this->setMakeRgbToolOn(true);
        else
            this->m_actMakeRgb->setChecked(true);
    });
    auto *save = new QPushButton(u"Save blend as PNG…"_s, row);
    save->setToolTip(this->m_actSaveBlend->toolTip());
    QObject::connect(save, &QPushButton::clicked, this->m_actSaveBlend, &QAction::trigger);
    for (QPushButton *button : { colour, save })
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    buttons->addWidget(colour);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    auto *hint = new QLabel(
            u"The visible layers are added. Colour by wavelength gives N images N hues, from "
            u"red (longest wavelength) to blue."_s,
            row);
    hint->setWordWrap(true);
    hint->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(hint);
    return row;
}

void vtkWindowImage::setBlendOn(bool on)
{
    const QScopeGuard syncCompare([this]() { this->syncCompareStrip(); });
    // The action and its callers (the Compare control, other modes) are views of one
    // switch: setting the action fires its toggled(), which comes back here. Only the
    // outermost call acts.
    if (this->m_blendSyncing)
        return;
    this->m_blendSyncing = true;
    if (this->m_actBlend)
        this->m_actBlend->setChecked(on);
    this->m_blendSyncing = false;
    // Off first: the modes below put visibility back, which renders, and a
    // render with the blend already on would hide the layers they are restoring.
    if (!on)
        this->m_blendOn = false;
    // The blend is a view of several layers at once: Step mode, which shows one,
    // and Blink, which alternates them, give way to it.
    if (on && this->m_stepActive && this->m_actStepLayers)
        this->m_actStepLayers->setChecked(false);
    // The sum is drawn over the layers, so a blink under it would not show.
    if (on && this->m_actBlink && this->m_actBlink->isChecked())
        this->m_actBlink->setChecked(false);
    // A swipe keeps two layers on screen under the divider; the sum would cover them.
    if (on && this->m_swipeActive && this->m_actSwipe)
        this->m_actSwipe->setChecked(false);
    // The sum would cover every panel's layer with the one picture of the stack.
    if (on && this->panelsActive() && this->m_actPanels)
        this->m_actPanels->setChecked(false);
    this->m_blendOn = on;
    this->applyBlendGates(on);
    // The tool is a way of colouring the blend: with the Blend off it has nothing to act on.
    if (!on && this->m_actMakeRgb && this->m_actMakeRgb->isChecked())
        this->m_actMakeRgb->setChecked(false);
    // Built now, outside a render, so the image joins the stack before a frame.
    if (on)
        this->onBlendRenderStart();
    else
        this->releaseLayersUnderBlend();
    this->syncRgbBars();
    this->vtkRender();
    if (on) {
        // The bars have just joined the strip and the layout is still settling around the view:
        // one more frame once it has, so the first Blend does not wait for a second toggle (#899).
        QTimer::singleShot(0, this, [this]() {
            if (this->m_blendOn)
                this->vtkRender();
        });
    }
    this->statusBar()->showMessage(
            on ? u"Blend: the colours of the visible layers are summed."_s
               : u"Overlay: each layer is drawn over the one below."_s,
            4000);
}

void vtkWindowImage::syncRgbBars()
{
    // One bar for each layer of the blend, in the strip beside the image (never over
    // the data), in place of the master layer's single bar, which would describe one
    // channel only. Without a blend (or with one layer) the single bar is back.
    Parts src;
    const bool want = this->m_blendOn && this->layers && this->barColumn
            && collectParts(*this->layers, this->userLayerVisibility(), this->m_hueMarks, src)
            && src.parts.size() >= 2;
    const std::size_t count = want ? src.parts.size() : 0;
    const QFontMetrics titleFm(VolumeColorbar::barFont());
    // The master bar goes first: the strip is planned for the bars that stay, not for it.
    // A panel has its own bar too: this can run (queued after a render) once the panels have
    // started, and must not bring the master bar back beside theirs (#916).
    if (this->colourBar) {
        const int panelBars = this->panelsActive() ? visivo::panels::panelCount(this->m_panelLayout) : 0;
        this->colourBar->setShown(
                visivo::colourbar::masterBarShown(static_cast<int>(count), panelBars));
    }
    while (this->m_rgbBars.size() < count) {
        auto *bar = new LutColourBar(this->barColumn, this);
        bar->setShown(false);
        this->m_rgbBars.push_back(bar);
    }
    for (std::size_t i = 0; i < this->m_rgbBars.size(); ++i) {
        LutColourBar *bar = this->m_rgbBars[i];
        if (i >= count) {
            bar->setShown(false);
            bar->setLookupTable(nullptr);
            continue;
        }
        const Part &p = src.parts[i];
        const int row = p.row;
        bar->setScale([this, row]() {
            return row >= 0 && row < this->layers->rowCount()
                    ? std::make_pair(this->layers->scaleMode(row), this->layers->scaleGamma(row))
                    : std::make_pair(LutScale::Mode::Linear, 2.0);
        });
        bar->setLookupTable(p.lut);
        bar->setChannelGain(p.gain);   // the colours the picture adds, not the raw table's
        // The layer's own name, as the readout and the figure titles write it ("Hi-GAL Mosaic
        // 250 um" for a cutout's cached file), the file name on a second line of the tooltip.
        // A name with no spaces is one long word, which the bar would not break: its own width
        // would crowd the picture out (#883), so it is shortened in the middle. The layer list
        // has the whole name.
        const QString layerName = visivo::readoutLayerName(p.name, 200);
        bar->setTitle(titleFm.elidedText(layerName, Qt::ElideMiddle, visivo::colourbar::kTextWrapPx));
        bar->setFullTitle(layerName, p.name);   // the slim bar's short name and tooltip (#959)
        bar->setNote(this->layerValueUnit(row));
        bar->setSlimNote(true);   // the unit stays on the bar when many layers make it slim (#948)
        bar->setShown(true);
    }
    // The bars stand side by side by themselves while the channels have their own.
    this->barColumn->setAutoStack(count > 0);
    // Many layers must not take the picture's room: slim bars, then rows (#883, item 13).
    this->barColumn->setMaxShare(count > 0 ? visivo::colourbar::kCaptionShare : 0.0);
}

void vtkWindowImage::hideLayersUnderBlend(bool onlyJoined)
{
    if (!this->layers)
        return;
    if (!this->m_blendHidesLayers) {
        this->rememberVisibility();
        this->m_blendHidesLayers = true;
        onlyJoined = false;
        // The layer list keeps showing what the user has on, not the hidden actors.
        this->showUserVisibility(true);
    }
    // A layer that joined since is on, as the user last saw it.
    const QList<bool> now = this->layers->visibility();
    bool joined = false;
    for (int row = 0; row < now.size(); ++row) {
        const vtkImageSlice *actor = this->layers->getLayerActor(row);
        if (!this->m_visibilitySaved.contains(actor)) {
            this->m_visibilitySaved.insert(actor, now.at(row));
            joined = true;
        }
    }
    // From a frame: a tick the user just made is on its way to the saved state
    // (onVisibilityEdited); hiding it here first would lose it.
    if (onlyJoined && !joined)
        return;
    this->driveVisibility(QList<bool>(now.size(), false));
}

void vtkWindowImage::releaseLayersUnderBlend()
{
    if (!this->m_blendHidesLayers)
        return;
    this->m_blendHidesLayers = false;
    // Actors first: telling the list renders, and not with every layer hidden.
    this->restoreVisibility();
    this->showUserVisibility(false);
}

void vtkWindowImage::showUserVisibility(bool on)
{
    if (!this->layers)
        return;
    // The model tells the views the boxes changed; that is not a tick.
    const bool outer = this->m_driveVisibility;
    this->m_driveVisibility = true;
    if (on) {
        this->layers->setShownVisibility([this](int row) {
            const vtkImageSlice *actor = this->layers ? this->layers->getLayerActor(row) : nullptr;
            // A layer that joined since the hide is on screen as it is.
            return visivo::layersel::shownVisibility(this->m_visibilitySaved, actor,
                                                     this->layers->visibility().value(row, true));
        });
    } else {
        this->layers->setShownVisibility({});
    }
    this->m_driveVisibility = outer;
}

QList<bool> vtkWindowImage::userLayerVisibility() const
{
    if (this->m_blendHidesLayers && this->layers)
        return this->savedVisibilityByRow();
    return this->layers ? this->layers->visibility() : QList<bool>();
}

void vtkWindowImage::dropBlendCache()
{
    if (!this->m_blend)
        return;
    BlendState &b = *this->m_blend;
    b.cache.clear();
    b.baseData = nullptr;
    b.step = 0;   // differs from any real step: the next blend is rebuilt in full
    b.colourSignature.clear();
}

void vtkWindowImage::onBlendRenderStart()
{
    if (!this->m_blend || !this->layers)
        return;
    BlendState &b = *this->m_blend;
    // The bars of the channels follow the blend set. They are made once the render is
    // over: widgets are not built inside a VTK render callback.
    const auto followBars = [this](std::vector<unsigned long long> key) {
        if (key == this->m_rgbBarKey)
            return;
        this->m_rgbBarKey = std::move(key);
        QTimer::singleShot(0, this, [this]() { this->syncRgbBars(); });
    };
    // No composite on screen: the layers are what is drawn.
    const auto hide = [this, &b, followBars]() {
        if (b.actor)
            b.actor->SetVisibility(false);
        this->releaseLayersUnderBlend();
        followBars({});
    };
    if (!this->m_blendOn) {
        hide();
        return;
    }
    Parts src;
    if (!collectParts(*this->layers, this->userLayerVisibility(), this->m_hueMarks, src)) {
        hide();
        return;
    }

    {
        // The tables, and the gain each bar is drawn with.
        std::vector<unsigned long long> key;
        for (const Part &p : src.parts) {
            key.push_back(reinterpret_cast<std::uintptr_t>(p.lut.Get()));
            for (float g : p.gain) {
                unsigned int bits = 0;
                std::memcpy(&bits, &g, sizeof(bits));
                key.push_back(bits);
            }
        }
        followBars(std::move(key));
    }
    const int step = displayStep(src.width, src.height, kDisplayPixels);
    const int outW = (src.width + step - 1) / step;
    const int outH = (src.height + step - 1) / step;
    const std::size_t outPixels = static_cast<std::size_t>(outW) * static_cast<std::size_t>(outH);

    // What depends on where the images are: redone only when they moved.
    bool geometryChanged = b.step != step || b.baseData.Get() != src.baseData.Get()
            || b.baseMtime != src.baseData->GetMTime() || !sameAffine(b.baseWorld, src.baseWorld)
            || b.cache.size() != src.parts.size() || !b.image;
    b.cache.resize(src.parts.size());
    for (std::size_t k = 0; k < src.parts.size(); ++k) {
        const Part &p = src.parts[k];
        BlendState::Resampled &c = b.cache[k];
        if (c.data.Get() == p.data.Get() && c.mtime == p.data->GetMTime()
            && sameAffine(c.toBase, p.toBase) && c.values.size() == outPixels
            && !geometryChanged)
            continue;
        std::vector<float> owned;
        const FloatImage view = floatView(p.data, owned);
        c.values.resize(outPixels);
        resampleRows(view, p.toBase, step, outW, 0, outH, c.values.data());
        c.data = p.data;
        c.mtime = p.data->GetMTime();
        c.toBase = p.toBase;
        geometryChanged = true;
    }

    // What depends on colour: each layer's table (range, stretch, map) and weight.
    std::vector<unsigned long long> signature;
    for (const Part &p : src.parts) {
        signature.push_back(p.lut->GetMTime());
        unsigned long long bits = 0;
        std::memcpy(&bits, &p.weight, sizeof(bits));
        signature.push_back(bits);
        for (float g : p.gain) {
            unsigned int gbits = 0;
            std::memcpy(&gbits, &g, sizeof(gbits));
            signature.push_back(gbits);
        }
    }
    const bool coloursChanged = signature != b.colourSignature;

    if (geometryChanged || coloursChanged) {
        if (!b.image)
            b.image = vtkSmartPointer<vtkImageData>::New();
        int dims[3];
        b.image->GetDimensions(dims);
        if (dims[0] != outW || dims[1] != outH
            || b.image->GetScalarType() != VTK_UNSIGNED_CHAR
            || b.image->GetNumberOfScalarComponents() != 4) {
            b.image->SetDimensions(outW, outH, 1);
            b.image->AllocateScalars(VTK_UNSIGNED_CHAR, 4);
        }
        // Output pixel 0 stands for base pixels [0, step), centred (step-1)/2.
        int bext[6];
        double bo[3], bs[3];
        src.baseData->GetExtent(bext);
        src.baseData->GetOrigin(bo);
        src.baseData->GetSpacing(bs);
        b.image->SetSpacing(bs[0] * step, bs[1] * step, 1.0);
        b.image->SetOrigin(bo[0] + bs[0] * (bext[0] + (step - 1) / 2.0),
                           bo[1] + bs[1] * (bext[2] + (step - 1) / 2.0), 0.0);

        std::vector<vtkLookupTable *> luts;
        std::vector<double> weights;
        std::vector<ChannelGain> gains;
        for (const Part &p : src.parts) {
            luts.push_back(p.lut);
            weights.push_back(p.weight);
            gains.push_back(p.gain);
        }
        auto *out = reinterpret_cast<Rgba8 *>(b.image->GetScalarPointer());
        std::vector<Accum> acc;
        std::vector<unsigned char> rgba;
        for (int row0 = 0; row0 < outH; row0 += kBandRows) {
            const int rows = std::min(kBandRows, outH - row0);
            const std::size_t first = static_cast<std::size_t>(row0) * static_cast<std::size_t>(outW);
            std::vector<const float *> ptrs;
            for (const auto &c : b.cache)
                ptrs.push_back(c.values.data() + first);
            blendBand(ptrs, luts, weights, gains, static_cast<std::size_t>(rows) * static_cast<std::size_t>(outW),
                      out + first, acc, rgba);
        }
        b.image->Modified();

        b.baseData = src.baseData;
        b.baseMtime = src.baseData->GetMTime();
        b.baseWorld = src.baseWorld;
        b.step = step;
        b.colourSignature = std::move(signature);
    }

    if (!b.actor) {
        b.actor = vtkSmartPointer<vtkImageSlice>::New();
        vtkNew<vtkImageSliceMapper> mapper;
        mapper->SetInputData(b.image);
        mapper->BorderOn();
        b.actor->SetMapper(mapper);
        b.actor->GetProperty()->SetInterpolationTypeToNearest();
        b.actor->GetProperty()->SetLayerNumber(kBlendLayerNumber);
        b.matrix = vtkSmartPointer<vtkMatrix4x4>::New();
        b.actor->SetUserMatrix(b.matrix);
    }
    if (!b.inStack) {
        this->stack->AddImage(b.actor);
        b.inStack = true;
    }
    // The image is in the base's data coordinates, so it follows the base's turn.
    // (Only when it changed: a copy marks the stack modified on every frame.)
    vtkMatrix4x4 *baseMatrix = src.baseActor->GetMatrix();
    bool matrixChanged = false;
    for (int i = 0; i < 4 && !matrixChanged; ++i)
        for (int j = 0; j < 4; ++j)
            matrixChanged = matrixChanged || b.matrix->GetElement(i, j) != baseMatrix->GetElement(i, j);
    if (matrixChanged)
        b.matrix->DeepCopy(baseMatrix);
    b.actor->SetVisibility(true);
    this->hideLayersUnderBlend(/*onlyJoined=*/true);
}

double vtkWindowImage::layerWavelengthMetres(int row, bool fetch)
{
    const QString path = this->layers ? this->layers->layerFilepath(row) : QString();
    if (path.isEmpty())
        return std::numeric_limits<double>::quiet_NaN();
    const QStringList cards = fetch ? this->layerCardsForPath(path) : m_layerCards.value(path);
    return visivo::layerctx::wavelengthMetres(cards);
}

void vtkWindowImage::setMakeRgbToolOn(bool on)
{
    if (!on) {
        // Clicked while another tool's block covers this one: the entry brings
        // the block back, as the RGB... button does, instead of switching the
        // tool off behind the user's back. A second click, with it in front,
        // switches it off. (Not when Blend went off: the tool is then closed whatever
        // covers it.)
        if (this->m_blendOn && m_rgbBlock && m_workspaceChrome && m_workspaceChrome->inspectorPanel()
            && !m_rgbBlock->isVisible()) {
            this->m_actMakeRgb->setChecked(true);   // runs this again, for "on"
            return;
        }
        this->unmountToolBlock(kMakeRgbTool, m_rgbBlock);
        // Deleted: it is rebuilt from the layers each time the tool is switched
        // on, so its list starts as the layer cards say.
        if (m_rgbBlock)
            m_rgbBlock->deleteLater();
        m_rgbBlock = nullptr;
        // The hues are the layers' display state (their colour maps and the Blend mode of
        // the Compare control), not a result of the tool: like a colour map set on a card,
        // they stay when the tool's block goes. Said, so that nothing is left on show without
        // the user knowing how to undo it.
        if (this->m_blendOn)
            this->statusBar()->showMessage(
                    u"Hues kept: switch Compare back to Overlay (above the layer list, or in the "
                    u"View menu) to go back to normal blending."_s,
                    8000);
        return;
    }
    if (!this->layers) {
        this->m_actMakeRgb->setChecked(false);   // runs this again, for "off"
        return;
    }
    if (!m_rgbBlock) {
        auto *block = new RgbToolBlock(
                this->layers, [this](int row) { return this->layerWavelengthMetres(row); },
                [this](int row) { return !this->layers || layerMayOverlapBase(*this->layers, row); },
                this);
        block->hide();   // mounted below
        QObject::connect(block, &RgbToolBlock::applyRequested, this,
                         &vtkWindowImage::applyRgbComposite);
        // No Inspector: closing its tool window with the X switches the tool off.
        QObject::connect(block, &RgbToolBlock::windowClosed, this,
                         [this]() { this->m_actMakeRgb->setChecked(false); });
        m_rgbBlock = block;
    }
    this->mountToolBlock(kMakeRgbTool, m_rgbBlock);
}

void vtkWindowImage::applyRgbComposite(const std::vector<int> &chosen, const std::vector<int> &left)
{
    const int n = static_cast<int>(chosen.size());
    // The balance is that of the set applied here and stays with it: hiding a band later does
    // not recolour the others, and a map picked by hand afterwards drops out of it.
    std::vector<int> hues;
    for (int k = 0; k < n; ++k)
        hues.push_back(hueIndex(k, n));
    const ChannelGain gain = hueBalance(hues);
    const QString mapBefore = this->currentColorMapName();
    this->m_hueMarks.clear();
    for (int k = 0; k < n; ++k) {
        const int row = chosen[static_cast<std::size_t>(k)];
        this->layerController->setCurrentColorMap(row, hueMapName(k, n));
        this->m_hueMarks.insert(this->layers->getLayerActor(row), HueMark{ hueMapName(k, n), gain });
        // Full weight: the sum, not the opacity, mixes the colours.
        this->layerController->setCurrentOpacity(row, 1.0);
        this->layers->setData(this->layers->index(row), true, Qt::CheckStateRole);
    }
    // Layers left out must not be in the sum.
    for (int row : left)
        this->layers->setData(this->layers->index(row), false, Qt::CheckStateRole);
    // The chosen layers are the visible ones: they are the blend (the tool can only be
    // opened while Blend is on; this keeps the call safe from anywhere else).
    if (!this->m_blendOn)
        this->setBlendOn(true);
    else {
        this->syncRgbBars();
        this->vtkRender();
    }
    // The settings panel reads the selected layer when it is selected, not when its opacity
    // or colour map is set from here: it would keep showing the old values (#855).
    this->showCurrentLayerSettings();
    this->followColorMapChange(mapBefore);
}

std::shared_ptr<visivo::figure::RgbComposite> vtkWindowImage::rgbCompositeForFigure()
{
    if (!this->m_blendOn || !this->layers)
        return nullptr;
    Parts src;
    if (!collectParts(*this->layers, this->userLayerVisibility(), this->m_hueMarks, src))
        return nullptr;
    auto composite = std::make_shared<visivo::figure::RgbComposite>();
    // The worker gets its own copies of the tables: the window's go on changing.
    // The figure is a snapshot of this moment: pixels, tables, colour range and unit are all
    // those of now, so a unit chosen afterwards does not mix into it.
    for (Part &p : src.parts) {
        p.lut = visivo::blend::copyTableForWorker(p.lut);
        p.data = pixelsForWorker(p.data);
        visivo::figure::RgbChannel channel;
        // The survey's own name ("Hi-GAL Mosaic 160 um"), as the readouts show it, not the
        // file name; the figure wraps a long one itself, so it is not cut here.
        channel.name = visivo::readoutLayerName(p.name, 80);
        const double *range = p.lut->GetTableRange();
        channel.lo = range[0];
        channel.hi = range[1];
        channel.unit = this->layerShownUnit(p.row);   // each layer in the unit it is shown in
        // The layer's own stretch: its bar is drawn like the window's, not always linear.
        const LutScale::Mode mode = this->layers->scaleMode(p.row);
        channel.stretch = QString::fromLatin1(LutScale::figureName(mode));
        if (mode == LutScale::Mode::Power)
            channel.gamma = this->layers->scaleGamma(p.row);
        const vtkIdType last = p.lut->GetNumberOfTableValues() - 1;
        channel.lowColour = hexColour(p.lut, 0, p.gain);
        channel.highColour = hexColour(p.lut, std::max<vtkIdType>(last, 0), p.gain);
        composite->channels.push_back(channel);
    }
    composite->makePng = [parts = std::move(src.parts), width = src.width,
                          height = src.height](int maxSide) -> QByteArray {
        // A preview takes the decimation that brings the longest side under maxSide.
        int step = 1;
        while (maxSide > 0 && std::max(width, height) / step > maxSide)
            ++step;
        QString error;
        const QImage image = composeBlend(parts, width, height, step, &error);
        if (image.isNull())
            return {};
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return bytes;
    };
    return composite;
}

void vtkWindowImage::saveBlendPng()
{
    if (!this->m_blendOn || !this->layers)
        return;
    const QString path = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile,
            u"Save Blend as PNG"_s,
            QFileInfo(this->filepath).completeBaseName() + u"_rgb.png"_s, u"PNG image (*.png)"_s);
    if (path.isEmpty())
        return;
    // After the dialog, so the layers saved are the ones on screen now.
    Parts src;
    if (!collectParts(*this->layers, this->userLayerVisibility(), this->m_hueMarks, src)) {
        this->statusBar()->showMessage(u"There is no layer in the blend to save: show the layers to blend."_s, 4000);
        return;
    }

    // The worker gets its own copies of the tables: the window's go on changing.
    for (Part &p : src.parts) {
        p.lut = visivo::blend::copyTableForWorker(p.lut);
        p.data = pixelsForWorker(p.data);
    }
    this->showPersistentStatusMessage(u"Saving %1..."_s.arg(QFileInfo(path).fileName()));
    auto *watcher = new QFutureWatcher<QString>(this);
    QObject::connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, path]() {
        const QString error = watcher->result();
        watcher->deleteLater();
        if (error.isEmpty()) {
            this->statusBar()->showMessage(u"Saved %1"_s.arg(path), 6000);
        } else {
            this->statusBar()->clearMessage();
            QMessageBox::warning(this, u"Save Blend as PNG"_s, error);
        }
    });
    watcher->setFuture(QtConcurrent::run(&writeBlendPng, std::move(src.parts), src.width,
                                         src.height, path));
}

#include "vtkWindowCube.h"
#include "RegionMeasure.h"

#include "ColourBarColumn.h"
#include "LutColourBar.h"
#include "ui_vtkWindowCube.h"
#include <QtConcurrent>
#include <QFutureWatcher>
#include "CubeWcsUtil.h"
#include "CubeViewportGeometry.h"
#include "Pane2DView.h"
#include "SpectralAxisInfer.h"
#include "WcsAxisTicks.h"

#include "qcustomplot.h"
#include "ColorMaps.h"
#include "ChannelOverlay.h"
#include "SpectralStripText.h"
#include "CubeUiAssembler.h"
#include "CubeVRController.h"
#include "DiagnosticsWindow.h"
#include "theme/SegmentedToggle.h"
#include "CatalogueOverlayUtils.h"
#include "CatalogueTableModel.h"
#include "LUTCustomizerDialog.h"
#include "MomentMapController.h"
#include "NoiseController.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "ToolResultDialog.h"
#include "ProfileWidget.h"
#include "PvController.h"
#include "PvDiagramWidget.h"
#include "RemoteRenderWidget.h"
#include "SidebarPanel.h"
#include "Settings.h"
#include "BackendLocality.h"
#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <QVTKInteractor.h>
#include <vtkActor.h>
#include <vtkAxisActor2D.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkColorTransferFunction.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkFlyingEdges2D.h>
#include <vtkFlyingEdges3D.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkInteractorStyleImage.h>
#include <vtkInteractorStyleUser.h>
#include <vtkCubeSource.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkCallbackCommand.h>
#include <vtkCommand.h>
#include <vtkCubeAxesActor.h>
#include <vtkOutlineFilter.h>
#include <vtkPropPicker.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkPlaneSource.h>
#include <vtkPiecewiseFunction.h>
#include <vtkTexture.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkRenderWindow.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTransform.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkDataArray.h>
#include <vtkIdTypeArray.h>
#include <vtkPointData.h>
#include <vtkTextProperty.h>
#include <vtkTextRenderer.h>
#include <vtkTrivialProducer.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>

#include <QDir>
#include <QHostAddress>
#include <QSettings>
#include <QUrl>
#include <QFileInfo>
#include <QActionGroup>
#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLineEdit>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolBar>
#include <QToolButton>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleValidator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include "ChannelMapsSettings.h"
#include "ChannelMapsWindow.h"

#include <QFileDialog>
#include <QStandardPaths>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QList>
#include <QMetaObject>
#include <QMenu>
#include <QMessageBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QGroupBox>
#include <QSlider>
#include <QSpinBox>
#include <QTableView>
#include <QThread>
#include <QtConcurrentRun>
#include <QVBoxLayout>

#include <QFont>
#include <QFontMetrics>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeWcs;
using namespace CubeGeom;

// ── WCS / spectral-axis formatting + overlay ─────────────────────────
// Extracted verbatim from vtkWindowCube.cpp. Spectral-axis descriptors, WCS
// coordinate formatting, and the slice/moment celestial overlays.
// Shared axis/coordinate-format helpers come from CubeWcs (CubeWcsUtil).

namespace {
constexpr int overlayTickCount = 5;  // moved here with the WCS overlay methods

// Spectral-axis inference (inferSpectralAxisDescriptor + its label/clean helpers)
// now lives in SpectralAxisInfer.h (E-04) so it can be unit-tested; callers below
// use spectralaxis::inferSpectralAxisDescriptor.
}  // namespace

vtkWindowCube::SpectralAxisDescriptor vtkWindowCube::spectralAxisDescriptor() const
{
    // A table in another quantity or frame (issue #496), labelled with it.
    if (this->m_spectralAxis.tableActive) {
        auto descriptor = spectralaxis::inferSpectralAxisDescriptor(
                this->m_spectralAxis.ctype, this->m_spectralAxis.unit, true);
        descriptor.trusted = true;
        descriptor.inferred = false;
        descriptor.physical = true;
        descriptor.sourceLabel = this->m_spectralAxis.ctype;
        if (descriptor.label.trimmed().isEmpty())
            descriptor.label = u"Spectral"_s;
        if (!this->m_spectralAxis.frameName.isEmpty())
            descriptor.label += u" [%1]"_s.arg(this->m_spectralAxis.frameName);
        return descriptor;
    }
    auto withFrame = [this](SpectralAxisDescriptor d) {
        if (d.physical && !this->m_spectralAxis.nativeFrame.isEmpty())
            d.label += u" [%1]"_s.arg(this->m_spectralAxis.nativeFrame);
        return d;
    };
    const bool hasBackendSpectralMetadata = !this->remoteSpectralAxisType.trimmed().isEmpty()
            || !this->remoteSpectralAxisUnit.trimmed().isEmpty();
    if (hasBackendSpectralMetadata) {
        auto descriptor =
                spectralaxis::inferSpectralAxisDescriptor(this->remoteSpectralAxisType,
                                           !this->remoteSpectralAxisUnit.trimmed().isEmpty()
                                                   ? this->remoteSpectralAxisUnit
                                                   : this->remoteDatasetCunit[2],
                                           true);
        descriptor.trusted = true;
        descriptor.inferred = false;
        descriptor.physical = true;
        descriptor.sourceLabel = this->remoteDatasetCtype[2].trimmed().isEmpty()
                ? this->remoteSpectralAxisType.trimmed()
                : this->remoteDatasetCtype[2].trimmed();
        if (descriptor.label.trimmed().isEmpty()) {
            descriptor.label = u"Spectral"_s;
        }
        return withFrame(descriptor);
    }
    return withFrame(spectralaxis::inferSpectralAxisDescriptor(this->remoteDatasetCtype[2],
                                                               this->remoteDatasetCunit[2],
                                                               this->remoteHasWcsAxis(2)));
}

double vtkWindowCube::spectralAxisValue(double datasetVoxelIndex, bool *ok) const
{
    // The table: one value per channel, linear between two (a fractional
    // index is a position between channels, as on the linear axis).
    const QVector<double> &table = this->m_spectralAxis.values;
    if (this->m_spectralAxis.tableActive && !table.isEmpty()) {
        const double i = std::clamp(datasetVoxelIndex, 0.0, double(table.size() - 1));
        const int lo = int(std::floor(i));
        const int hi = std::min(lo + 1, int(table.size()) - 1);
        if (ok)
            *ok = true;
        return table[lo] + (table[hi] - table[lo]) * (i - lo);
    }
    const auto descriptor = this->spectralAxisDescriptor();
    if (descriptor.kind == SpectralAxisKind::Channel || !descriptor.physical) {
        if (ok) {
            *ok = false;
        }
        return datasetVoxelIndex;
    }

    // A profile along z of a grid is in the file's units, as labelled.
    return this->remoteVoxelToNative(2, datasetVoxelIndex, ok);
}

BackendSpectralChoice vtkWindowCube::spectralChoiceForProducts() const
{
    BackendSpectralChoice choice;
    if (this->m_spectralAxis.tableActive) {
        choice.quantity = this->m_spectralAxis.quantity;
        choice.frame = this->m_spectralAxis.frame;
        choice.restFreqHz = this->m_spectralAxis.restFreqHz;
        choice.unit = this->m_spectralAxis.displayUnit;
    }
    // The brightness is shown in another unit (issue #582): the map comes out in it.
    choice.displayUnit = this->brightnessDisplayUnit();
    return choice;
}

QString vtkWindowCube::formatSpectralAxisValue(double datasetVoxelIndex, int precision) const
{
    const auto descriptor = this->spectralAxisDescriptor();
    bool ok = false;
    const double value = this->spectralAxisValue(datasetVoxelIndex, &ok);
    if (descriptor.kind == SpectralAxisKind::Channel || !descriptor.physical || !ok) {
        return QString::number(std::lround(datasetVoxelIndex));
    }

    // The frame too, so the number is never read in the wrong one (#496).
    const QString frame = this->m_spectralAxis.tableActive ? this->m_spectralAxis.frameName
                                                           : this->m_spectralAxis.nativeFrame;
    const QString suffix = frame.isEmpty() ? QString() : u" "_s + frame;
    if (descriptor.unit.isEmpty()) {
        return QString::number(value, 'g', precision) + suffix;
    }
    return u"%1 %2"_s.arg(QString::number(value, 'g', precision), descriptor.unit) + suffix;
}

QString vtkWindowCube::formatSpectralStripValue(double datasetVoxelIndex) const
{
    const auto descriptor = this->spectralAxisDescriptor();
    bool ok = false;
    const double value = this->spectralAxisValue(datasetVoxelIndex, &ok);
    if (descriptor.kind == SpectralAxisKind::Channel || !descriptor.physical || !ok)
        return this->formatSpectralAxisValue(datasetVoxelIndex);
    // The channel's width: to the next channel, or to the previous one at the end of the axis.
    bool okNext = false;
    double next = this->spectralAxisValue(datasetVoxelIndex + 1.0, &okNext);
    if (!okNext || next == value)
        next = this->spectralAxisValue(datasetVoxelIndex - 1.0, &okNext);
    const double step = okNext ? next - value : 0.0;
    const QString frame = this->m_spectralAxis.tableActive ? this->m_spectralAxis.frameName
                                                           : this->m_spectralAxis.nativeFrame;
    const QString text = visivo::spectral::stripValueText(value, step, descriptor.unit, frame);
    return text.isEmpty() ? this->formatSpectralAxisValue(datasetVoxelIndex) : text;
}

void vtkWindowCube::setSpectralReadout(double datasetVoxelIndex)
{
    // The strips show the short text; the full-precision value is their tooltip.
    ui->lineSpectral->setText(this->formatSpectralStripValue(datasetVoxelIndex));
    ui->lineSpectral->setProperty("fullPrecision", this->formatSpectralAxisValue(datasetVoxelIndex));
}

void vtkWindowCube::setSpectralReadoutText(const QString &text)
{
    ui->lineSpectral->setText(text);
    ui->lineSpectral->setProperty("fullPrecision", QVariant());
}

void vtkWindowCube::pushSpectralReadout(ChannelOverlay *strip) const
{
    if (strip)
        strip->setSpectralLabel(ui->lineSpectral->text(),
                                ui->lineSpectral->property("fullPrecision").toString());
}

QString vtkWindowCube::spectralAxisTitle() const
{
    const auto descriptor = this->spectralAxisDescriptor();
    if (descriptor.unit.isEmpty() || descriptor.kind == SpectralAxisKind::Channel || !descriptor.physical) {
        return descriptor.label;
    }
    return u"%1 (%2)"_s.arg(descriptor.label, descriptor.unit);
}

void vtkWindowCube::pushSpectralAxisContext(ProfileWidget *plot) const
{
    if (!plot)
        return;
    // The CTYPE, not the pretty label: the line overlay has to know the velocity
    // CONVENTION (VOPT vs VRAD vs VELO), and "Optical Velocity" is a label, not a
    // convention. The unit is the descriptor's, which is what the plotted values
    // are in (remoteVoxelToWcs returns header units).
    const auto d = this->spectralAxisDescriptor();
    QString ctype = d.sourceLabel.trimmed();
    if (ctype.isEmpty())
        ctype = this->remoteSpectralAxisType.trimmed();
    if (ctype.isEmpty())
        ctype = this->remoteDatasetCtype[2].trimmed();
    plot->setSpectralAxisContext(ctype, d.unit, this->m_restFreqHz);
    plot->setDatasetPersistKey(this->datasetPersistKey());
}

QString vtkWindowCube::settingsIniPath()
{
    return QDir(QDir::home().absoluteFilePath(qApp->applicationName()))
            .absoluteFilePath(QStringLiteral("Settings.ini"));
}

QStringList vtkWindowCube::remoteRecommendDismissed()
{
    QSettings raw(settingsIniPath(), QSettings::IniFormat);
    return raw.value(QStringLiteral("Cube/remote_recommend_dismissed")).toStringList();
}

void vtkWindowCube::dismissRemoteRecommend(const QString &datasetKey)
{
    if (datasetKey.isEmpty())
        return;
    QSettings raw(settingsIniPath(), QSettings::IniFormat);
    QStringList all =
            raw.value(QStringLiteral("Cube/remote_recommend_dismissed")).toStringList();
    if (all.contains(datasetKey))
        return;
    all << datasetKey;
    // Bounded: this is a convenience list, not a history.
    while (all.size() > 64)
        all.removeFirst();
    raw.setValue(QStringLiteral("Cube/remote_recommend_dismissed"), all);
}

QString vtkWindowCube::remoteRecommendKey() const
{
    const QUrl url(this->remoteBackendUrl);
    // Scheme-aware default, so "https://host" and "https://host:443" are the
    // same backend and not two keys.
    const int defaultPort =
            url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 ? 443 : 80;
    const QString backend = url.host().isEmpty()
            ? this->remoteBackendUrl
            : QStringLiteral("%1:%2").arg(url.host().toLower()).arg(url.port(defaultPort));
    return backend + QLatin1Char('|') + this->datasetPersistKey();
}

bool vtkWindowCube::backendIsLocal() const
{
    return visivo::backendIsLocal(this->remoteBackendUrl);
}

void vtkWindowCube::applyAutoRenderModeOnOpen()
{
    // The cube is on a cluster (or another remote backend) with a GPU: moving it
    // to this desktop to draw it here would only cost time. applyRenderMode()
    // applies Auto's own test (the backend's preview_only, or the size above
    // the local full-resolution threshold); a small cube stays local.
    // A recommendation the user closed for this cube means "keep it here".
    if (this->m_renderMode != RenderMode::Auto || !this->m_serverSideRenderingAvailable
        || this->backendIsLocal()
        || vtkWindowCube::remoteRecommendDismissed().contains(this->remoteRecommendKey()))
        return;
    QTimer::singleShot(0, this, [this]() {
        if (this->m_renderMode == RenderMode::Auto)
            this->applyRenderMode(RenderMode::Auto, false);
    });
}

void vtkWindowCube::setServerSideRenderingAvailable(bool available)
{
    this->m_serverSideRenderingAvailable = available;
    // The render-mode choice is a capability, not a preference: with no offscreen
    // GPU context on the backend, Remote cannot start and the menu entry must say so instead of
    // failing on click.
    if (this->m_actionRenderRemote) {
        this->m_actionRenderRemote->setEnabled(available);
        if (!available) {
            const QString why =
                    u"This backend cannot render server-side (no offscreen GPU context on "
                    u"the backend: no EGL, or a Mac without a logged-in user session). "
                    u"Rendering happens here."_s;
            this->m_actionRenderRemote->setToolTip(why);
            this->m_actionRenderRemote->setStatusTip(why);
        }
    }
    // Re-compose the chip: the constructor built it with the default (capable)
    // before this arrived, so a backend without EGL was left offering Switch to Remote
    // — or, on a remote one, neither action at all.
    this->refreshRenderHint();
}

void vtkWindowCube::setRestFrequency(double restFreqHz)
{
    this->m_restFreqHz = restFreqHz > 0.0 ? restFreqHz : 0.0;
    // Kept apart too: Spectral Axis may replace the one above with a typed one, and the
    // kinematic model is built with the header's.
    this->setProperty("headerRestFreqHz", this->m_restFreqHz);
    // Widgets built before this arrives (MainWindow sets it right after the
    // constructor) get the value now — but only those actually showing a product
    // on the cube's own spectral axis. A blanket push handed the cube's CTYPE /
    // unit / RESTFRQ to a channel-axis product too, and "Load Lines…" then
    // converted to velocity and drew the result as channel indices.
    for (int i = 0; i < 4; ++i) {
        if (!this->m_paneSpectra[i])
            continue;
        const PaneView &v = this->m_slots[i].view;
        const auto it = (v.kind == ViewId::Product) ? this->m_products1d.constFind(v.productId)
                                                    : this->m_products1d.constEnd();
        // No product in this slot (a parked widget) → CLEAR. Treating "unknown"
        // as "the cube's axis" contaminated widgets that show nothing, and the
        // next product mounted there would inherit it.
        const bool onCubeAxis = (it != this->m_products1d.constEnd())
                && (it->xLabel.isEmpty() || it->xLabel == this->spectralAxisTitle());
        if (onCubeAxis)
            this->pushSpectralAxisContext(this->m_paneSpectra[i]);
        else
            this->m_paneSpectra[i]->setSpectralAxisContext(QString(), QString(), 0.0);
    }
    this->repushRowSpectralContext();   // the spectrum row's plots (#843)
    // The region spectrum is always on the cube's own axis.
    this->pushSpectralAxisContext(this->probePlotWidget);
}

QString vtkWindowCube::spectralAxisTooltip() const
{
    const auto descriptor = this->spectralAxisDescriptor();
    QString trust;
    if (descriptor.kind == SpectralAxisKind::Channel || !descriptor.physical) {
        trust = u"Fallback to channel index."_s;
    } else if (!this->remoteSpectralAxisType.trimmed().isEmpty()) {
        trust = u"Inferred from backend WCS."_s;
    } else if (descriptor.trusted) {
        trust = u"Trusted from FITS spectral metadata."_s;
    } else if (descriptor.inferred) {
        trust = u"Inferred from FITS CTYPE3."_s;
    } else {
        trust = u"Generic spectral-axis interpretation."_s;
    }

    const QString source = descriptor.sourceLabel.isEmpty() ? descriptor.label : descriptor.sourceLabel;
    const QString unit = descriptor.unit.isEmpty() ? u"unknown units"_s : descriptor.unit;
    return u"%1 Native axis: %2. Units: %3"_s.arg(trust, source, unit);
}

void vtkWindowCube::refreshSpectralAxisUi()
{
    const auto descriptor = this->spectralAxisDescriptor();
    const QString title = this->spectralAxisTitle();
    const QString tooltip = this->spectralAxisTooltip();
    ui->labelSliceHdr->setText(u"CUTTING PLANE (%1)"_s.arg(title).toUpper());
    ui->labelSliceHdr->setToolTip(tooltip);
    ui->lineSpectral->setToolTip(tooltip);
    ui->lineSpectral->setStatusTip(tooltip);
    qDebug().noquote()
            << QStringLiteral("[spectral] axis3 title=%1 unit=%2 source=%3")
                       .arg(descriptor.label,
                            descriptor.unit.isEmpty() ? QStringLiteral("unknown units")
                                                      : descriptor.unit,
                            !this->remoteSpectralAxisType.trimmed().isEmpty()
                                    ? QStringLiteral("backend_wcs")
                                    : descriptor.sourceLabel);
    this->updateDataStatePanel();
    this->updateSanityPanel();
    // The spectrum row's plots were grouped by the axis they were on: lay them out again for the
    // axis shown now (a switch from velocity to frequency changes which curves share a plot).
    // Only when it IS another axis: this runs on every slice shown.
    if (this->spectrumRowOpen()
        && visivo::spectrumrow::regroupNeeded(m_rowAxisKey, this->currentRowAxisKey()))
        this->rebuildSpectrumRow();
}

bool vtkWindowCube::remoteHasWcsAxis(int axis) const
{
    return axis >= 0 && axis < 3 && std::isfinite(this->remoteDatasetCrval[axis])
            && std::isfinite(this->remoteDatasetCrpix[axis])
            && std::isfinite(this->remoteDatasetCdelt[axis])
            && std::abs(this->remoteDatasetCdelt[axis]) > 1e-12;
}

double vtkWindowCube::remoteVoxelToNative(int axis, double voxelIndex, bool *ok) const
{
    const bool valid = this->remoteHasWcsAxis(axis);
    if (ok) {
        *ok = valid;
    }
    if (!valid) {
        return voxelIndex;
    }

    return this->remoteDatasetCrval[axis]
            + ((voxelIndex + 1.0) - this->remoteDatasetCrpix[axis]) * this->remoteDatasetCdelt[axis];
}

double vtkWindowCube::remoteVoxelToWcs(int axis, double voxelIndex, bool *ok) const
{
    const double native = this->remoteVoxelToNative(axis, voxelIndex, ok);
    // The axis-unit table: 1 unless a simulation grid is shown in physical units.
    const bool shown = axis >= 0 && axis < 3 && this->remoteHasWcsAxis(axis);
    return shown ? native * m_axisUnits.factor[std::size_t(axis)] : native;
}

QString vtkWindowCube::remoteFormatAxisCoordinate(int axis, double voxelIndex) const
{
    bool ok = false;
    const double world = this->remoteVoxelToWcs(axis, voxelIndex, &ok);
    if (!ok) {
        return QString::number(voxelIndex, 'g', 12);
    }

    const QString unit = (axis >= 0 && axis < 3) ? this->axisUnitLabel(axis) : QString();
    if (unit.isEmpty()) {
        return QString::number(world, 'g', 12);
    }
    return u"%1 %2"_s.arg(QString::number(world, 'g', 12), unit);
}

QString vtkWindowCube::remoteAxisTitle(int axis) const
{
    const QString base = axis == 0 ? u"X"_s : (axis == 1 ? u"Y"_s : u"Z"_s);
    const QString ctype = (axis >= 0 && axis < 3) ? this->remoteDatasetCtype[axis].trimmed() : QString();
    const QString cunit = (axis >= 0 && axis < 3) ? this->axisUnitLabel(axis) : QString();
    const QString label = ctype.isEmpty() ? base : ctype;
    return cunit.isEmpty() ? label : u"%1 (%2)"_s.arg(label, cunit);
}

int vtkWindowCube::selectedWcsFrame() const
{
    // None checked (a file in FK4-NO-E, see setSkyFrame) reads as the equatorial
    // slot, as the file is shown unconverted.
    return ui->actionGalactic->isChecked() ? WCS_GALACTIC
            : (ui->actionEcliptic->isChecked() ? WCS_ECLIPTIC : WCS_J2000);
}

visivo::SkyFrame vtkWindowCube::remoteNativeSkyFrame() const
{
    return visivo::skyFrameFromHeader(this->remoteDatasetCtype[0], this->remoteDatasetCtype[1],
                                      this->remoteDatasetRadesys, this->remoteDatasetEquinox);
}

int vtkWindowCube::remoteNativeCelestialFrame() const
{
    return CubeWcs::wcsSystemOf(this->remoteNativeSkyFrame());
}

void vtkWindowCube::setSkyFrame(const QString &radesys, double equinox)
{
    this->remoteDatasetRadesys = radesys;
    this->remoteDatasetEquinox = equinox;
    QAction *start = nullptr;
    switch (visivo::initialDisplayFrame(this->remoteNativeSkyFrame())) {
    case visivo::SkyFrame::Galactic:
        start = ui->actionGalactic;
        break;
    case visivo::SkyFrame::Ecliptic:
        start = ui->actionEcliptic;
        break;
    case visivo::SkyFrame::Fk5:
        start = ui->actionFK5;
        break;
    default:
        break;   // not on the sky: the frame menu does not apply
    }
    // FK4 without E-terms is shown as written: no other frame to choose, and none
    // of the three is the file's own, so none is checked.
    const bool convertible = visivo::skyFrameConvertible(this->remoteNativeSkyFrame());
    if (start && convertible && !start->isChecked()) {
        start->setChecked(true);
    } else if (start && !convertible) {
        // An exclusive group lets go of its checked action only when it is not
        // exclusive for a moment.
        QActionGroup *group = start->actionGroup();
        if (group)
            group->setExclusive(false);
        for (QAction *a : { ui->actionGalactic, ui->actionFK5, ui->actionEcliptic })
            a->setChecked(false);
        if (group)
            group->setExclusive(true);
    }
    for (QAction *other : { ui->actionGalactic, ui->actionEcliptic }) {
        other->setEnabled(convertible);
        other->setToolTip(convertible ? QString()
                                      : u"This file is in FK4 without E-terms (RADESYS = FK4-NO-E): "
                                        u"its coordinates are shown as they are, not converted."_s);
    }
    // The projection the coordinates go through (issue #741), read off the GUI thread.
    this->requestSkyHeader();
    this->changeLegendWCS();
}

bool vtkWindowCube::catalogueBlockedByFrame(const QString &title)
{
    // The axes show an FK4-NO-E file as written and never convert it; a catalogue
    // in J2000 or Galactic cannot be placed on it without a conversion libwcs has
    // no system for, so it is refused rather than placed on the B1950 stand-in.
    if (!this->remoteHasCelestialAxes() || visivo::skyFrameConvertible(this->remoteNativeSkyFrame()))
        return false;
    QMessageBox::warning(this, title,
                         u"This image is in FK4 without E-terms (RADESYS = FK4-NO-E), whose "
                         u"coordinates are not converted: the catalogue overlay cannot be placed "
                         u"on it."_s);
    return true;
}

bool vtkWindowCube::remoteHasCelestialAxes() const
{
    return this->remoteNativeCelestialFrame() >= 0 && this->remoteHasWcsAxis(0)
            && this->remoteHasWcsAxis(1);
}

bool vtkWindowCube::convertRemoteCelestialCoordinates(double nativeX, double nativeY, double &frameX,
                                                      double &frameY) const
{
    frameX = nativeX;
    frameY = nativeY;
    const int nativeFrame = this->remoteNativeCelestialFrame();
    const int targetFrame = this->selectedWcsFrame();
    if (nativeFrame < 0) {
        return false;
    }
    // FK4 without E-terms is shown as written (see vtkWindowImage).
    if (!visivo::skyFrameConvertible(this->remoteNativeSkyFrame()))
        return true;
    // A B1950 (FK4) cube is read at its own equinox (see vtkWindowImage).
    const double nativeEquinox =
            visivo::skyFrameEquinox(this->remoteNativeSkyFrame(), this->remoteDatasetEquinox);
    if (nativeFrame != targetFrame || nativeEquinox != 2000.0) {
        wcscon(nativeFrame, targetFrame, nativeEquinox, 2000.0, &frameX, &frameY, 2000.0);
    }
    return true;
}

visivo::skyproj::LinearPlane vtkWindowCube::remoteLinearSkyPlane() const
{
    return { { this->remoteDatasetCrval[0], this->remoteDatasetCrval[1] },
             { this->remoteDatasetCrpix[0], this->remoteDatasetCrpix[1] },
             { this->remoteDatasetCdelt[0], this->remoteDatasetCdelt[1] } };
}

QString vtkWindowCube::worldLabelAtPixel(double x, double y) const
{
    return visivo::measure::worldLabelAt(*this, x, y);
}

bool vtkWindowCube::remoteNativeSkyAt(double voxelX, double voxelY, double &lon, double &lat) const
{
    if (!this->remoteHasCelestialAxes())
        return false;
    // The cube's pixels are the file's (the same 0-based grid Link Views places
    // through this WCS), whatever preview stride is on screen. Only what has
    // arrived: a paint or a readout never waits on the backend.
    return visivo::skyproj::pixelToNative(this->m_linkSky.ready(), this->remoteLinearSkyPlane(),
                                          voxelX, voxelY, lon, lat);
}

bool vtkWindowCube::remoteFrameSkyAt(double voxelX, double voxelY, double &frameX,
                                     double &frameY) const
{
    double lon = 0.0;
    double lat = 0.0;
    if (!this->remoteNativeSkyAt(voxelX, voxelY, lon, lat))
        return false;
    return this->convertRemoteCelestialCoordinates(lon, lat, frameX, frameY)
            && std::isfinite(frameX) && std::isfinite(frameY);
}

bool vtkWindowCube::remoteNativePixelAt(double lon, double lat, double &voxelX, double &voxelY) const
{
    if (!this->remoteHasCelestialAxes())
        return false;
    return visivo::skyproj::nativeToPixel(this->m_linkSky.ready(), this->remoteLinearSkyPlane(),
                                          lon, lat, voxelX, voxelY);
}

void vtkWindowCube::requestSkyHeader()
{
    if (!this->remoteHasCelestialAxes())
        return;
    // Off the GUI thread, once (again ten seconds after a failure); cheap when
    // there is nothing to start, so every overlay pass may call it.
    this->m_linkSky.request(this->remoteBackendUrl, this->remoteBackendToken,
                            this->remoteSessionId, this->filepath, this, [this]() {
                                // The projected coordinates replace the linear ones.
                                this->invalidateWcsOverlayCache();
                                this->requestWcsOverlayRender();
                                this->reprojectCatalogueOverlay();
                                // The 3-D box's ranges, when it is on screen.
                                auto *rw = ui->vtkCube->renderWindow();
                                auto *renderer = rw ? rw->GetRenderers()->GetFirstRenderer()
                                                    : nullptr;
                                if (this->wcs3dAxesActor && renderer
                                    && renderer->HasViewProp(this->wcs3dAxesActor)) {
                                    this->refresh3dWcsAxes();
                                    rw->Render();
                                }
                            });
}

double vtkWindowCube::remoteFrameCoordinate(int axis, double voxelX, double voxelY) const
{
    bool okX = false;
    bool okY = false;
    // The slice plane's own axes: x and y, but a simulation volume sliced along
    // x or y shows another pair (issue #524).
    const std::array<int, 2> plane = this->slicePlaneAxes();
    // On the sky, through the file's projection (issue #741); the linear plane
    // below is for the axes that are not, and for a pixel off the projection.
    if (plane[0] == 0 && plane[1] == 1 && this->remoteHasCelestialAxes()) {
        double skyX = 0.0;
        double skyY = 0.0;
        if (this->remoteFrameSkyAt(voxelX, voxelY, skyX, skyY))
            return axis == 0 ? skyX : skyY;
        // Off the projection (outside a SIN disc, beyond a pole): no position,
        // and the formatter prints none.
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double nativeX = this->remoteVoxelToWcs(plane[0], voxelX, &okX);
    const double nativeY = this->remoteVoxelToWcs(plane[1], voxelY, &okY);
    double frameX = nativeX;
    double frameY = nativeY;
    if (okX && okY && this->remoteHasCelestialAxes())
        this->convertRemoteCelestialCoordinates(nativeX, nativeY, frameX, frameY);
    return axis == 0 ? frameX : frameY;
}

QString vtkWindowCube::formatRemoteOverlayCoordinate(int axis, double value, double axisSpan) const
{
    // A point off the projection has no coordinate: its tick is left blank.
    if (!std::isfinite(value))
        return QString();
    if (!std::isfinite(axisSpan))
        axisSpan = -1.0;
    if (!this->remoteHasCelestialAxes()) {
        return visivo::formatLinearTick(value, axisSpan);
    }
    if (!this->useSexagesimalWcsFormat) {
        return this->formatDegreeCoordinate(value, axisSpan);
    }
    return formatCelestialCoordinate(this->selectedWcsFrame(), axis, value, axisSpan);
}

QString vtkWindowCube::remoteOverlayAxisTitle(int axis) const
{
    if (!this->remoteHasCelestialAxes()) {
        return this->remoteAxisTitle(axis);
    }
    const int frame = this->selectedWcsFrame();
    if (frame == WCS_J2000 || !visivo::skyFrameConvertible(this->remoteNativeSkyFrame())) {
        return visivo::equatorialAxisTitle(axis, this->remoteNativeSkyFrame());
    }
    if (frame == WCS_GALACTIC) {
        return axis == 0 ? u"Galactic Longitude"_s : u"Galactic Latitude"_s;
    }
    return axis == 0 ? u"Ecliptic Longitude"_s : u"Ecliptic Latitude"_s;
}

QString vtkWindowCube::formatDegreeCoordinate(double value, double axisSpan) const
{
    // Precision follows the axis span (WcsAxisTicks.h): a 0.007° field must not print
    // "47.21" on every tick. A span ≤ 0 (the hover readout) keeps two decimals.
    return visivo::formatDegreeTick(value, axisSpan);
}

QString vtkWindowCube::currentWcsFrameLabel() const
{
    // X, Y, Z of a simulation are not on the sky: say so instead of naming
    // the frame the menu happens to have selected.
    if (!this->remoteHasCelestialAxes())
        return visivo::linearFrameLabel(this->remoteDatasetCtype[0], this->remoteDatasetCtype[1]);
    const int frame = this->selectedWcsFrame();
    return visivo::displayedFrameLabel(
            this->remoteNativeSkyFrame(),
            frame == WCS_GALACTIC ? visivo::SkyFrame::Galactic
                                  : (frame == WCS_ECLIPTIC ? visivo::SkyFrame::Ecliptic
                                                           : visivo::SkyFrame::Fk5));
}

QString vtkWindowCube::selectedFrameAxisTitle(int axis) const
{
    return this->remoteOverlayAxisTitle(axis);
}

void vtkWindowCube::ensureOverlayTickActors(
        vtkRenderer *renderer, std::vector<vtkSmartPointer<vtkTextActor>> &xActors,
        std::vector<vtkSmartPointer<vtkTextActor>> &yActors)
{
    if (!renderer) {
        return;
    }
    if (xActors.empty()) {
        for (int i = 0; i < overlayTickCount; ++i) {
            auto actor = vtkSmartPointer<vtkTextActor>::New();
            configureTickLabelActor(actor, false);
            backAxisText(actor, renderer);
            renderer->AddViewProp(actor);
            xActors.push_back(actor);
        }
    }
    if (yActors.empty()) {
        for (int i = 0; i < overlayTickCount; ++i) {
            auto actor = vtkSmartPointer<vtkTextActor>::New();
            configureTickLabelActor(actor, true);
            backAxisText(actor, renderer);
            renderer->AddViewProp(actor);
            yActors.push_back(actor);
        }
    }
}

void vtkWindowCube::invalidateWcsOverlayCache()
{
    this->lastSliceOverlayVisibleBounds = { std::numeric_limits<double>::quiet_NaN(),
                                            std::numeric_limits<double>::quiet_NaN(),
                                            std::numeric_limits<double>::quiet_NaN(),
                                            std::numeric_limits<double>::quiet_NaN() };
    this->lastMomentOverlayVisibleBounds = { std::numeric_limits<double>::quiet_NaN(),
                                             std::numeric_limits<double>::quiet_NaN(),
                                             std::numeric_limits<double>::quiet_NaN(),
                                             std::numeric_limits<double>::quiet_NaN() };
    this->lastSliceOverlayViewportSize = { -1, -1 };
    this->lastMomentOverlayViewportSize = { -1, -1 };
    // A product pane keeps its own cache, keyed on the camera, not on the frame or
    // the format its labels are in: without this a zoomed pane kept the old
    // labels until the next pan or zoom.
    for (int i = 0; i < 4; ++i)
        if (m_paneViews[i])
            m_paneViews[i]->invalidateOverlay(false);
}

void vtkWindowCube::applyDefaultWcsFormatForSelectedFrame()
{
    if (this->wcsFormatExplicitlyChosen) {
        return;
    }

    this->useSexagesimalWcsFormat = this->selectedWcsFrame() == WCS_J2000;
    if (this->actionWcsSexagesimal) {
        this->actionWcsSexagesimal->setChecked(this->useSexagesimalWcsFormat);
    }
    if (this->actionWcsDecimal) {
        this->actionWcsDecimal->setChecked(!this->useSexagesimalWcsFormat);
    }
}

void vtkWindowCube::requestWcsOverlayRender()
{
    QMetaObject::invokeMethod(
            this,
            [this]() {
                this->updateSliceWcsOverlay();
                this->updateMomentWcsOverlay();
                if (this->probeValid) {
                    this->refreshProbeOverlay();
                    auto *currentImage = this->viewingSlice()
                            ? vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0))
                            : vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
                    this->updateProbeReadout(currentImage);
                }
                for (int i = 0; i < 4; ++i)
                    if (m_paneViews[i])
                        m_paneViews[i]->invalidateOverlay(true);
                if (!ui || !ui->vtkImage) {
                    return;
                }
                if (this->viewingSlice() && this->sliceWin) {
                    this->sliceWin->Render();
                } else if (!this->viewingSlice() && this->momentWin) {
                    this->momentWin->Render();
                } else if (this->active2dWin()) {
                    this->active2dWin()->Render();
                }
                if (auto *w2d = this->active2dWidget()) w2d->update();
            },
            Qt::QueuedConnection);
}

double vtkWindowCube::dprFor(bool slice) const
{
    QVTKOpenGLNativeWidget *w = slice ? ui->vtkImage : m_vtkMoment.data();
    const double dpr = (w && w->devicePixelRatioF() > 0.) ? w->devicePixelRatioF() : 1.;
    return slice ? dpr * m_sliceExportScale : dpr;
}

bool vtkWindowCube::sliceChannelBarShown() const
{
    return this->channelOverlay2d && this->channelOverlay2d->parentWidget() == ui->vtkImage
            && m_sliceBackdropProductId.isEmpty();
}

CubeGeom::ImageGutter vtkWindowCube::rawGutter2dFor(bool slice) const
{
    // The gutter lives in RENDER-WINDOW (device) pixels — that is what
    // renderer->GetSize() reports; the bars are Qt widgets in logical pixels, so
    // their strip is scaled by the dpr (§3.0b).
    const double dpr = this->dprFor(slice);
    auto *win = slice ? this->sliceWin.GetPointer() : this->momentWin.GetPointer();
    // The room is what the colour bars shown on the host need (one, or several
    // fields side by side), measured from the bars themselves (#682).
    QWidget *barHost = slice ? static_cast<QWidget *>(ui->vtkImage)
                             : static_cast<QWidget *>(this->m_vtkMoment);
    if (auto *bar = slice ? this->m_sliceBar : this->m_momentBar)
        bar->ensureCurrent();   // never a stale width: the labels follow the range
    const double rightGutter = barHost ? ColourBarColumn::roomIfFull(barHost) * dpr : 0.;
    // The channel bar sits over the slice's bottom edge while it shows channels:
    // the axes go above it, not under it.
    const bool bar = slice && this->sliceChannelBarShown();
    CubeGeom::ImageGutter g = CubeGeom::fitGutterWithBottomReserve(
            CubeGeom::imageGutter(this->showWcsAxes, rightGutter, dpr),
            win ? win->GetSize() : nullptr, bar ? ChannelOverlay::reservedHeight() * dpr : 0.);
    // A pane too narrow for its bars: the Y axis labels keep their room, the bars
    // go slim, and only when even that does not fit do they give way (#682).
    const int *size = win ? win->GetSize() : nullptr;
    if (barHost && size && size[0] > 0) {
        const double axisWanted = this->showWcsAxes ? CubeGeom::ImageGutter{}.left : 12.;
        const auto fit = ColourBarColumn::fitToPane(barHost, size[0] / dpr, axisWanted, g.right / dpr);
        if (fit.override) {
            g.left = fit.left * dpr;
            g.right = fit.right * dpr;
        }
    }
    return g;
}

CubeGeom::ImageGutter vtkWindowCube::gutter2dFor(bool slice) const
{
    const double dpr = this->dprFor(slice);
    const CubeGeom::ImageGutter g = this->rawGutter2dFor(slice);
    // The image stands in the room left of the bars, which stay at the pane's right edge (#993);
    // down the pane, [image + bottom labels] has equal margins above and below (#846). Its edges
    // are what the overlay draws (visivo::axisReach: the numbers it places the labels and titles
    // with), not the room the gutter keeps for them; the channel bar's strip is left out. The
    // slice view drops the y title in a squeezed axis column and the x title above a short pane;
    // the moment view always draws both.
    // The margin to the channel slider is measured to its top edge, which stands a margin above
    // the reserved strip's bottom.
    const double reserve = slice && this->sliceChannelBarShown() ? ChannelOverlay::sliderTopHeight() * dpr : 0.;
    const bool yTitle = !slice || g.left >= 0.8 * CubeGeom::ImageGutter{}.left * dpr;
    // Whether the x title is drawn goes by the whole reserved strip, as the overlay and the
    // map panes decide it; the margin below is measured to the slider's top edge.
    const double titleReserve = slice && this->sliceChannelBarShown() ? ChannelOverlay::reservedHeight() * dpr : 0.;
    const bool xTitle = !slice || !(titleReserve > 0. && g.bottom - titleReserve < 46. * dpr);
    // What the overlay measured on its actors; until it has, the estimate from the offsets it uses.
    const visivo::AxisReach &seen = slice ? m_slice2dReach : m_moment2dReach;
    visivo::AxisReach reach = !this->showWcsAxes ? visivo::AxisReach{}
            : seen.bottom > 0.0 ? seen : visivo::axisReach(true, 0, yTitle, xTitle, dpr);
    // Measured on the screen's pixels: a movie frame drawn denser reaches as much further.
    if (slice && this->showWcsAxes && seen.bottom > 0.0) {
        reach.bottom *= m_sliceExportScale;
        reach.top *= m_sliceExportScale;
    }
    return CubeGeom::centredDown(g, reach.bottom, reach.top, reserve);
}

void vtkWindowCube::noteAxesReach(bool slice, const visivo::AxisReach &measured)
{
    if (slice && m_sliceExportScale != 1.0)
        return;   // a movie frame's pixels, not the pane's
    visivo::AxisReach &kept = slice ? m_slice2dReach : m_moment2dReach;
    if (!visivo::axisReachMoved(kept, measured))
        return;
    kept = measured;
    // Not from inside this frame's render: the layout (and with it the picture's place) follows.
    QTimer::singleShot(0, this, [this, slice]() { this->layout2dPaneFor(slice, /*force=*/false); });
}

void vtkWindowCube::layout2dPane(bool force)
{
    // Resize / mode-switch: the currently-visible pane IS the one to re-fit.
    this->layout2dPaneFor(this->viewingSlice(), force);
}

bool vtkWindowCube::layout2dPaneFor(bool slice, bool force, bool byUser)
{
    auto *win = slice ? this->sliceWin.GetPointer() : this->momentWin.GetPointer();
    if (!win) {
        return false;
    }
    auto *renderers = win->GetRenderers();
    auto *renderer = renderers ? renderers->GetFirstRenderer() : nullptr;
    if (!renderer) {
        return false;
    }
    const int *size = renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0) {
        return false;
    }
    // The gutter (hence the data-area size) depends on the LUT range via the
    // measured colorbar column, so a range change must re-fit even at the same
    // viewport (§3.0b). Key the guard on both — but skip when NEITHER changed, so a
    // bare render (or a range drag that doesn't move the label width) keeps the zoom.
    const auto gutter = this->gutter2dFor(slice);
    const std::array<int, 2> viewport = { size[0], size[1] };
    auto &lastFit = slice ? this->m_slice2dFitSize : this->m_moment2dFitSize;
    auto &lastRight = slice ? this->m_slice2dFitRight : this->m_moment2dFitRight;
    auto &lastBottom = slice ? this->m_slice2dFitBottom : this->m_moment2dFitBottom;
    auto &lastLeft = slice ? this->m_slice2dFitLeft : this->m_moment2dFitLeft;
    auto &lastTop = slice ? this->m_slice2dFitTop : this->m_moment2dFitTop;
    if (!force && viewport == lastFit && gutter.right == lastRight && gutter.bottom == lastBottom
        && gutter.left == lastLeft) {
        return false;   // same geometry — do NOT touch the camera, the user may have zoomed
    }

    // The slice pane frames what it draws: the combined picture of several
    // fields when it is on (issue #525; wider than the slice when mirrored).
    auto *image = slice ? this->sliceFrameImage()
            : vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
    CubeGeom::ImageRect dataArea;
    // A resize or a relayout frames the whole image again only while the user has not zoomed or
    // panned (issue #1085); "r" and another plane do (FittedView::forget). With the viewport of
    // the last fit and only the gutter moved (a colour bar label got wider on another channel)
    // the zoom and pan stay too.
    auto &fittedView = slice ? this->m_slice2dFitted : this->m_moment2dFitted;
    if (byUser)
        fittedView.forget();
    const bool gutterOnly = !force && lastFit[0] > 0 && viewport == lastFit;
    CubeGeom::ImageGutter before = gutter;   // the gutter of the last fit, all four sides
    before.left = lastLeft;
    before.right = lastRight;
    before.top = lastTop;
    before.bottom = lastBottom;
    const bool fitted = CubeGeom::fitImageInGutterUnlessZoomed(
            renderer, image, gutter, gutterOnly ? &before : nullptr, fittedView, &dataArea);
    // Only re-lay the colorbar when we actually fit (valid data area). If the fit
    // failed (e.g. the widget was just shown and its size is still stale), keep the
    // previous colorbar rather than fall back to the inner box — that fallback made
    // the moment swatch start below the data top when switching views (§3.0c). The
    // next valid layout (resize / mode-switch) lays it against the real data area.
    if (fitted) {
        // The bars stand at the pane's right edge in the band every pane shares, down to just
        // above the channel strip while it shows (#993).
        if (QWidget *barHost = slice ? static_cast<QWidget *>(ui->vtkImage)
                                     : static_cast<QWidget *>(this->m_vtkMoment))
            ColourBarColumn::setBottomReserve(
                    barHost, slice && this->sliceChannelBarShown() ? ChannelOverlay::reservedHeight() : 0);
        lastFit = viewport;   // only remember a viewport we actually fit into
        lastRight = gutter.right;
        lastBottom = gutter.bottom;
        lastLeft = gutter.left;
        lastTop = gutter.top;
        // STEP6-P1/P2: the slice just re-letterboxed to its own bounds, discarding any shared
        // Linked-2D zoom. If Linked·camera holds a shared view, re-adopt it so the slice rejoins
        // the group instead of snapping to full-frame. (Only the SLICE viewport; the singular
        // moment path never participates in the pane camera link.)
        if (slice && !byUser && this->m_linkViews && this->m_linkCamera && this->m_linked2DValid)
            this->applySliceCameraNormalized(this->m_linked2DCenter, this->m_linked2DWorldHeight,
                                             /*render=*/false,   // win->Render() runs just below
                                             /*refit=*/true);
        // STEP6-P1 / #358: a fit is not the user's move. Record the post-fit camera (or the
        // re-assert above) so its frame is not sent to the linked views.
        if (slice) {
            if (!byUser)
                this->refitSliceCamera();
            // Whatever fitted the slice (the first channel, a resize, the switch back from the
            // 3-D view, the layout button) framed the plane on screen: the next channel of it
            // keeps this view (#757). Channels that landed while the pane was hidden fitted
            // nothing, so only this fit can tell that the plane is framed. A fit that only
            // moved the gutter kept the old camera: it frames nothing new.
            if (!gutterOnly && this->m_displayedSliceGrid[0] > 0 && this->m_displayedSliceGrid[1] > 0)
                this->m_sliceFramedGrid = { this->m_displayedSliceGrid[0], this->m_displayedSliceGrid[1],
                                            static_cast<int>(this->m_displayedSliceAxis) };
        }
    }
    this->invalidateWcsOverlayCache();   // keep last — makes the next EndEvent recompute
    win->Render();
    return fitted;
}

void vtkWindowCube::updateSliceWcsOverlay()
{
    if (!this->sliceWcsOverlayInitialized || !this->sliceWin) {
        qDebug().noquote() << QStringLiteral("[wcs-overlay] slice overlay not initialized win=%1")
                                      .arg(reinterpret_cast<quintptr>(this->sliceWin.GetPointer()), 0, 16);
        return;
    }
    // Cheap once asked: a header that failed is asked for again after a while.
    this->requestSkyHeader();

    auto *rendererCollection = this->sliceWin->GetRenderers();
    auto *renderer = rendererCollection ? rendererCollection->GetFirstRenderer() : nullptr;
    // §3.1: this is the SLICE window's own overlay — load slice data unconditionally
    // (not gated by viewingSlice()), or at 4 panes the slice pane loses its axes
    // whenever the moment pane is the active one.
    auto *imageData = this->sliceFrameImage();
    if (!renderer || !this->sliceOverlayXAxis.GetPointer() || !this->sliceOverlayYAxis.GetPointer()
        || !this->sliceOverlayXTitleActor.GetPointer() || !this->sliceOverlayYTitleActor.GetPointer()) {
        qDebug().noquote()
                << QStringLiteral("[wcs-overlay] slice missing objects renderer=%1 win=%2 xAxis=%3 yAxis=%4 xTitle=%5 yTitle=%6 image=%7")
                           .arg(reinterpret_cast<quintptr>(renderer), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->sliceWin.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->sliceOverlayXAxis.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->sliceOverlayYAxis.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->sliceOverlayXTitleActor.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->sliceOverlayYTitleActor.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(imageData), 0, 16);
        return;
    }
    // Per-actor visibility is decided by the full update below (leftmost label,
    // crowded labels, a title with no room); switching everything on here undid
    // it on every render that hits the cache. Hidden axes hide everything.
    if (!this->showWcsAxes || !renderer || !imageData) {
        if (!this->showWcsAxes)
            this->set2dWcsOverlayVisible(false);
        return;
    }
    this->ensureOverlayTickActors(renderer, this->sliceOverlayXTickActors, this->sliceOverlayYTickActors);
    if (this->sliceOverlayXTickActors.size() < overlayTickCount
        || this->sliceOverlayYTickActors.size() < overlayTickCount) {
        qDebug().noquote()
                << QStringLiteral("[wcs-overlay] slice tick actors incomplete x=%1 y=%2")
                           .arg(this->sliceOverlayXTickActors.size())
                           .arg(this->sliceOverlayYTickActors.size());
        return;
    }

    const std::array<int, 2> pa = this->slicePlaneAxes();   // x and y, unless sliced along x or y
    const auto visible = computeVisibleImageBounds2D(renderer, imageData);
    if (!visible.valid) {
        this->sliceOverlayXAxis->VisibilityOff();
        this->sliceOverlayYAxis->VisibilityOff();
        this->sliceOverlayXTitleActor->VisibilityOff();
        this->sliceOverlayYTitleActor->VisibilityOff();
        return;
    }

    const int *size = renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0) {
        return;
    }

    const std::array<double, 4> visibleBounds = { visible.xmin, visible.xmax, visible.ymin, visible.ymax };
    const std::array<int, 2> viewportSize = { size[0], size[1] };
    // Camera MTime is part of the key: a pan/zoom that keeps the full image visible
    // leaves visibleBounds unchanged but moves the projected axis rect, so the axes
    // must recompute anyway.
    const unsigned long camMTime = renderer->GetActiveCamera()->GetMTime();
    if (visibleBounds == this->lastSliceOverlayVisibleBounds
        && viewportSize == this->lastSliceOverlayViewportSize
        && camMTime == this->lastSliceOverlayCameraMTime) {
        return;
    }
    this->lastSliceOverlayVisibleBounds = visibleBounds;
    this->lastSliceOverlayViewportSize = viewportSize;
    this->lastSliceOverlayCameraMTime = camMTime;
    // A tool's hint stays clear of the axes where they now stand.
    QTimer::singleShot(0, this, [this]() { this->placeToolHints(); });

    const auto gutter = this->gutter2dFor(/*slice=*/true);
    const double dpr = this->dprFor(/*slice=*/true);   // offsets below are logical px × dpr
    // Derive the data area at the CURRENT viewport size — never a cached member,
    // which goes stale across the multiple resizes a dock toggle produces (§2.7).
    const auto frame = CubeGeom::axisFrameFor(size, renderer->GetActiveCamera(), imageData,
                                              gutter, 16.);
    if (!frame.valid) {
        this->sliceOverlayXAxis->VisibilityOff();
        this->sliceOverlayYAxis->VisibilityOff();
        this->sliceOverlayXTitleActor->VisibilityOff();
        this->sliceOverlayYTitleActor->VisibilityOff();
        for (auto &tick : this->sliceOverlayXTickActors)
            if (tick)
                tick->VisibilityOff();
        for (auto &tick : this->sliceOverlayYTickActors)
            if (tick)
                tick->VisibilityOff();
        return;
    }
    const double axisX = frame.left;
    const double xRight = frame.right;
    const double yTop = frame.top;
    const double bottomMargin = frame.bottom;
    configureAxisActor(this->sliceOverlayXAxis, axisX, bottomMargin, xRight, bottomMargin);
    configureAxisActor(this->sliceOverlayYAxis, axisX, yTop, axisX, bottomMargin);
    this->sliceOverlayXAxis->SetTitle("");
    this->sliceOverlayXTitleActor->SetInput(this->remoteOverlayAxisTitle(pa[0]).toStdString().c_str());
    // Titles travel with their axis (§2.7): centred under the tick row (data.y-18),
    // and left of the tick column (data.x-10); floored so they stay on screen.
    this->sliceOverlayXTitleActor->SetDisplayPosition(static_cast<int>((axisX + xRight) / 2.),
                                                      static_cast<int>(std::max(bottomMargin - visivo::kXTitleOffset * dpr, 10. * dpr)));
    this->sliceOverlayYAxis->SetTitle("");
    this->sliceOverlayYTitleActor->SetInput(this->remoteOverlayAxisTitle(pa[1]).toStdString().c_str());
    this->sliceOverlayYTitleActor->SetDisplayPosition(static_cast<int>(std::max(axisX - visivo::kYTitleOffset * dpr, 12. * dpr)),
                                                      static_cast<int>((bottomMargin + yTop) / 2.));

    // The axes run along the image as it is on screen (CubeGeom::axisFrameFor): the
    // frame's ends carry the coordinates under them, panned, zoomed or fitted.
    const double rxMin = frame.xmin;
    const double rxMax = frame.xmax;
    const double ryMin = frame.ymin;
    const double ryMax = frame.ymax;
    bool xOk = false;
    bool yOk = false;
    const double xMin = this->remoteVoxelToWcs(pa[0], rxMin, &xOk);
    const double xMax = this->remoteVoxelToWcs(pa[0], rxMax, &xOk);
    const double yMin = this->remoteVoxelToWcs(pa[1], ryMin, &yOk);
    const double yMax = this->remoteVoxelToWcs(pa[1], ryMax, &yOk);
    this->sliceOverlayXAxis->SetRange(xOk ? xMin : rxMin, xOk ? xMax : rxMax);
    this->sliceOverlayYAxis->SetRange(yOk ? yMax : ryMax, yOk ? yMin : ryMin);
    this->sliceOverlayXAxis->LabelVisibilityOff();
    this->sliceOverlayYAxis->LabelVisibilityOff();
    this->sliceOverlayXAxis->VisibilityOn();
    this->sliceOverlayYAxis->VisibilityOn();
    // A narrow pane squeezes the axis column (fitGutterToViewport): the numbers
    // stay, the rotated title would sit on top of them.
    const bool narrowAxis = this->rawGutter2dFor(/*slice=*/true).left < 0.8 * CubeGeom::ImageGutter{}.left * dpr;
    // A short pane above the channel bar: the title would land on the bar.
    const double barRoom = this->sliceChannelBarShown() ? ChannelOverlay::reservedHeight() * dpr : 0.;
    const bool shortAxis = barRoom > 0. && bottomMargin - barRoom < 46. * dpr;
    this->sliceOverlayXTitleActor->SetVisibility(!shortAxis);
    this->sliceOverlayYTitleActor->SetVisibility(!narrowAxis);
    // (b) axis WCS span (from the tick extremes, honouring the paired celestial conversion)
    // so the degree formatter uses enough precision that adjacent ticks never coincide.
    // Each axis is read along its own edge (WcsAxisTicks.h): in another frame
    // than the native one, b changes along x as well, and the y axis read on the
    // diagonal printed the latitude of points far from it.
    const bool sliceLongitude = this->remoteHasCelestialAxes() && pa[0] == 0;
    const double sliceSpanX =
            visivo::axisTickSpan(this->remoteFrameCoordinate(0, rxMin, ryMin),
                                 this->remoteFrameCoordinate(0, rxMax, ryMin), sliceLongitude);
    const double sliceSpanY = std::fabs(this->remoteFrameCoordinate(1, rxMin, ryMax)
                                        - this->remoteFrameCoordinate(1, rxMin, ryMin));
    int sliceYLabelChars = 0;
    for (int i = 0; i < overlayTickCount; ++i) {
        const double t = overlayTickCount == 1 ? 0.0
                                               : static_cast<double>(i)
                        / static_cast<double>(overlayTickCount - 1);
        const visivo::AxisVoxel atX = visivo::xAxisTickVoxel(t, rxMin, rxMax, ryMin);
        const visivo::AxisVoxel atY = visivo::yAxisTickVoxel(t, ryMin, ryMax, rxMin);
        const double frameX = this->remoteFrameCoordinate(0, atX.x, atX.y);
        const double frameY = this->remoteFrameCoordinate(1, atY.x, atY.y);
        this->sliceOverlayXTickActors[static_cast<std::size_t>(i)]->SetInput(
                this->formatRemoteOverlayCoordinate(0, frameX, sliceSpanX).toStdString().c_str());
        this->sliceOverlayXTickActors[static_cast<std::size_t>(i)]->SetDisplayPosition(
                static_cast<int>(axisX + t * (xRight - axisX)),
                static_cast<int>(bottomMargin - visivo::kXTickOffset * dpr));
        const QString yLabel = this->formatRemoteOverlayCoordinate(1, frameY, sliceSpanY);
        sliceYLabelChars = std::max(sliceYLabelChars, int(yLabel.size()));
        this->sliceOverlayYTickActors[static_cast<std::size_t>(i)]->SetInput(
                yLabel.toStdString().c_str());
        this->sliceOverlayYTickActors[static_cast<std::size_t>(i)]->SetDisplayPosition(
                static_cast<int>(axisX - visivo::kYTickGap * dpr),
                static_cast<int>(bottomMargin + t * (yTop - bottomMargin)));
        this->sliceOverlayYTickActors[static_cast<std::size_t>(i)]->VisibilityOn();
    }
    // Drop the leftmost x label (it collides with the bottom y label in the
    // corner, and that value is readable from the y axis anyway) and keep only
    // as many of the others as fit side by side (#544).
    CubeWcs::thinXTickLabels(renderer, this->sliceOverlayXTickActors, xRight - axisX, dpr,
                             /*skipFirst=*/true);
    // Zoomed out, the picture is short: only the y labels that do not overlap (#1079).
    CubeWcs::thinYTickLabels(renderer, this->sliceOverlayYTickActors, yTop - bottomMargin, dpr);
    // The y title clears the tick labels, whatever their precision.
    this->sliceOverlayYTitleActor->SetDisplayPosition(
            static_cast<int>(visivo::yAxisTitleX(axisX, axisX - visivo::kYTitleOffset * dpr, 12. * dpr,
                                                 sliceYLabelChars, visivo::kYLabelCharWidth * dpr, visivo::kYTickGap * dpr)),
            static_cast<int>((bottomMargin + yTop) / 2.));
    // What the axes now draw beyond the picture, read from the actors: the plot block is
    // centred on it (#846).
    this->noteAxesReach(/*slice=*/true,
                        CubeWcs::measureAxesReach(renderer, this->sliceOverlayXTickActors,
                                                  this->sliceOverlayYTickActors,
                                                  this->sliceOverlayXTitleActor, this->sliceOverlayYTitleActor,
                                                  axisX, bottomMargin, yTop));
    qDebug().noquote()
            << QStringLiteral("[wcs-overlay] updated ticks for slice x=%1..%2 y=%3..%4 size=%5x%6 actor=%7 endpoints=(%8,%9)->(%10,%11) outer=%12")
                       .arg(visible.xmin, 0, 'g', 12)
                       .arg(visible.xmax, 0, 'g', 12)
                       .arg(visible.ymin, 0, 'g', 12)
                       .arg(visible.ymax, 0, 'g', 12)
                       .arg(size[0])
                       .arg(size[1])
                       .arg(this->sliceOverlayXAxis->GetVisibility())
                       .arg(axisX, 0, 'g', 12)
                       .arg(yTop, 0, 'g', 12)
                       .arg(axisX, 0, 'g', 12)
                       .arg(bottomMargin, 0, 'g', 12)
                       .arg(xRight, 0, 'g', 12);
}

void vtkWindowCube::updateMomentWcsOverlay()
{
    if (!this->momentWcsOverlayInitialized || !this->momentWin) {
        qDebug().noquote() << QStringLiteral("[wcs-overlay] moment overlay not initialized win=%1")
                                      .arg(reinterpret_cast<quintptr>(this->momentWin.GetPointer()), 0, 16);
        return;
    }
    // Cheap once asked: a header that failed is asked for again after a while.
    this->requestSkyHeader();

    auto *rendererCollection = this->momentWin->GetRenderers();
    auto *renderer = rendererCollection ? rendererCollection->GetFirstRenderer() : nullptr;
    auto *imageData = vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
    if (!renderer || !this->momentOverlayXAxis.GetPointer() || !this->momentOverlayYAxis.GetPointer()
        || !this->momentOverlayXTitleActor.GetPointer() || !this->momentOverlayYTitleActor.GetPointer()) {
        qDebug().noquote()
                << QStringLiteral("[wcs-overlay] moment missing objects renderer=%1 win=%2 xAxis=%3 yAxis=%4 xTitle=%5 yTitle=%6 image=%7")
                           .arg(reinterpret_cast<quintptr>(renderer), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->momentWin.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->momentOverlayXAxis.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->momentOverlayYAxis.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->momentOverlayXTitleActor.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->momentOverlayYTitleActor.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(imageData), 0, 16);
        return;
    }
    // Per-actor visibility is decided by the full update below (leftmost label,
    // crowded labels, a title with no room); switching everything on here undid
    // it on every render that hits the cache. Hidden axes hide everything.
    if (!this->showWcsAxes || !renderer || !imageData) {
        if (!this->showWcsAxes)
            this->set2dWcsOverlayVisible(false);
        return;
    }
    this->ensureOverlayTickActors(renderer, this->momentOverlayXTickActors, this->momentOverlayYTickActors);
    if (this->momentOverlayXTickActors.size() < overlayTickCount
        || this->momentOverlayYTickActors.size() < overlayTickCount) {
        qDebug().noquote()
                << QStringLiteral("[wcs-overlay] moment tick actors incomplete x=%1 y=%2")
                           .arg(this->momentOverlayXTickActors.size())
                           .arg(this->momentOverlayYTickActors.size());
        return;
    }

    const auto visible = computeVisibleImageBounds2D(renderer, imageData);
    if (!visible.valid) {
        this->momentOverlayXAxis->VisibilityOff();
        this->momentOverlayYAxis->VisibilityOff();
        this->momentOverlayXTitleActor->VisibilityOff();
        this->momentOverlayYTitleActor->VisibilityOff();
        return;
    }

    const int *size = renderer->GetSize();
    if (!size || size[0] <= 0 || size[1] <= 0) {
        return;
    }

    const std::array<double, 4> visibleBounds = { visible.xmin, visible.xmax, visible.ymin, visible.ymax };
    const std::array<int, 2> viewportSize = { size[0], size[1] };
    // Camera MTime is part of the key (see updateSliceWcsOverlay): a pan/zoom that
    // keeps the full image visible still moves the projected axis rect.
    const unsigned long camMTime = renderer->GetActiveCamera()->GetMTime();
    if (visibleBounds == this->lastMomentOverlayVisibleBounds
        && viewportSize == this->lastMomentOverlayViewportSize
        && camMTime == this->lastMomentOverlayCameraMTime) {
        return;
    }
    this->lastMomentOverlayVisibleBounds = visibleBounds;
    this->lastMomentOverlayViewportSize = viewportSize;
    this->lastMomentOverlayCameraMTime = camMTime;

    const auto gutter = this->gutter2dFor(/*slice=*/false);
    const double dpr = this->dprFor(/*slice=*/false);   // offsets below are logical px × dpr
    // Derive the data area at the CURRENT viewport size — never a cached member (§2.7).
    const auto frame = CubeGeom::axisFrameFor(size, renderer->GetActiveCamera(), imageData,
                                              gutter, 16.);
    if (!frame.valid) {
        this->momentOverlayXAxis->VisibilityOff();
        this->momentOverlayYAxis->VisibilityOff();
        this->momentOverlayXTitleActor->VisibilityOff();
        this->momentOverlayYTitleActor->VisibilityOff();
        for (auto &tick : this->momentOverlayXTickActors)
            if (tick)
                tick->VisibilityOff();
        for (auto &tick : this->momentOverlayYTickActors)
            if (tick)
                tick->VisibilityOff();
        return;
    }
    const double axisX = frame.left;
    const double xRight = frame.right;
    const double yTop = frame.top;
    const double bottomMargin = frame.bottom;
    configureAxisActor(this->momentOverlayXAxis, axisX, bottomMargin, xRight, bottomMargin);
    configureAxisActor(this->momentOverlayYAxis, axisX, yTop, axisX, bottomMargin);
    this->momentOverlayXAxis->SetTitle("");
    this->momentOverlayXTitleActor->SetInput(this->remoteOverlayAxisTitle(0).toStdString().c_str());
    // Titles travel with their axis (§2.7).
    this->momentOverlayXTitleActor->SetDisplayPosition(static_cast<int>((axisX + xRight) / 2.),
                                                       static_cast<int>(std::max(bottomMargin - visivo::kXTitleOffset * dpr, 10. * dpr)));
    this->momentOverlayYAxis->SetTitle("");
    this->momentOverlayYTitleActor->SetInput(this->remoteOverlayAxisTitle(1).toStdString().c_str());
    this->momentOverlayYTitleActor->SetDisplayPosition(static_cast<int>(std::max(axisX - visivo::kYTitleOffset * dpr, 12. * dpr)),
                                                       static_cast<int>((bottomMargin + yTop) / 2.));

    // Range and ticks from the frame's ends (see updateSliceWcsOverlay).
    const double rxMin = frame.xmin;
    const double rxMax = frame.xmax;
    const double ryMin = frame.ymin;
    const double ryMax = frame.ymax;
    bool xOk = false;
    bool yOk = false;
    const double xMin = this->remoteVoxelToWcs(0, rxMin, &xOk);
    const double xMax = this->remoteVoxelToWcs(0, rxMax, &xOk);
    const double yMin = this->remoteVoxelToWcs(1, ryMin, &yOk);
    const double yMax = this->remoteVoxelToWcs(1, ryMax, &yOk);
    this->momentOverlayXAxis->SetRange(xOk ? xMin : rxMin, xOk ? xMax : rxMax);
    this->momentOverlayYAxis->SetRange(yOk ? yMax : ryMax, yOk ? yMin : ryMin);
    this->momentOverlayXAxis->LabelVisibilityOff();
    this->momentOverlayYAxis->LabelVisibilityOff();
    this->momentOverlayXAxis->VisibilityOn();
    this->momentOverlayYAxis->VisibilityOn();
    this->momentOverlayXTitleActor->VisibilityOn();
    this->momentOverlayYTitleActor->VisibilityOn();
    const double momentSpanX = visivo::axisTickSpan(this->remoteFrameCoordinate(0, rxMin, ryMin),
                                                    this->remoteFrameCoordinate(0, rxMax, ryMin),
                                                    this->remoteHasCelestialAxes());
    const double momentSpanY = std::fabs(this->remoteFrameCoordinate(1, rxMin, ryMax)
                                         - this->remoteFrameCoordinate(1, rxMin, ryMin));
    int momentYLabelChars = 0;
    for (int i = 0; i < overlayTickCount; ++i) {
        const double t = overlayTickCount == 1 ? 0.0
                                               : static_cast<double>(i)
                        / static_cast<double>(overlayTickCount - 1);
        // Each axis along its own edge, as on the slice (WcsAxisTicks.h).
        const visivo::AxisVoxel atX = visivo::xAxisTickVoxel(t, rxMin, rxMax, ryMin);
        const visivo::AxisVoxel atY = visivo::yAxisTickVoxel(t, ryMin, ryMax, rxMin);
        const double frameX = this->remoteFrameCoordinate(0, atX.x, atX.y);
        const double frameY = this->remoteFrameCoordinate(1, atY.x, atY.y);
        this->momentOverlayXTickActors[static_cast<std::size_t>(i)]->SetInput(
                this->formatRemoteOverlayCoordinate(0, frameX, momentSpanX).toStdString().c_str());
        this->momentOverlayXTickActors[static_cast<std::size_t>(i)]->SetDisplayPosition(
                static_cast<int>(axisX + t * (xRight - axisX)),
                static_cast<int>(bottomMargin - visivo::kXTickOffset * dpr));
        const QString yLabel = this->formatRemoteOverlayCoordinate(1, frameY, momentSpanY);
        momentYLabelChars = std::max(momentYLabelChars, int(yLabel.size()));
        this->momentOverlayYTickActors[static_cast<std::size_t>(i)]->SetInput(
                yLabel.toStdString().c_str());
        this->momentOverlayYTickActors[static_cast<std::size_t>(i)]->SetDisplayPosition(
                static_cast<int>(axisX - visivo::kYTickGap * dpr),
                static_cast<int>(bottomMargin + t * (yTop - bottomMargin)));
        this->momentOverlayYTickActors[static_cast<std::size_t>(i)]->VisibilityOn();
    }
    // Leftmost label dropped (corner collision), the rest thinned to fit (#544).
    CubeWcs::thinXTickLabels(renderer, this->momentOverlayXTickActors, xRight - axisX, dpr,
                             /*skipFirst=*/true);
    CubeWcs::thinYTickLabels(renderer, this->momentOverlayYTickActors, yTop - bottomMargin, dpr);
    this->momentOverlayYTitleActor->SetDisplayPosition(
            static_cast<int>(visivo::yAxisTitleX(axisX, axisX - visivo::kYTitleOffset * dpr, 12. * dpr,
                                                 momentYLabelChars, visivo::kYLabelCharWidth * dpr, visivo::kYTickGap * dpr)),
            static_cast<int>((bottomMargin + yTop) / 2.));
    this->noteAxesReach(/*slice=*/false,
                        CubeWcs::measureAxesReach(renderer, this->momentOverlayXTickActors,
                                                  this->momentOverlayYTickActors,
                                                  this->momentOverlayXTitleActor, this->momentOverlayYTitleActor,
                                                  axisX, bottomMargin, yTop));
    qDebug().noquote()
            << QStringLiteral("[wcs-overlay] updated ticks for moment x=%1..%2 y=%3..%4 size=%5x%6 actor=%7 endpoints=(%8,%9)->(%10,%11) outer=%12")
                       .arg(visible.xmin, 0, 'g', 12)
                       .arg(visible.xmax, 0, 'g', 12)
                       .arg(visible.ymin, 0, 'g', 12)
                       .arg(visible.ymax, 0, 'g', 12)
                       .arg(size[0])
                       .arg(size[1])
                       .arg(this->momentOverlayXAxis->GetVisibility())
                       .arg(axisX, 0, 'g', 12)
                       .arg(yTop, 0, 'g', 12)
                       .arg(axisX, 0, 'g', 12)
                       .arg(bottomMargin, 0, 'g', 12)
                       .arg(xRight, 0, 'g', 12);
}

// ── The spectral axis in another quantity or frame (issue #496) ─────────────

void vtkWindowCube::setupSpectralAxisMenu()
{
    if (this->remoteDatasetId.isEmpty() || this->remoteDatasetDepth <= 1)
        return;
    auto *menu = ui->menuWCS->addMenu(u"Spectral Axis"_s);
    this->m_menuSpectralAxis = menu;
    menu->setToolTipsVisible(true);
    auto *quantities = new QActionGroup(this);
    const std::pair<const char *, const char *> qs[] = {
        { "native", "As in the File" }, { "frequency", "Frequency" },
        { "vrad", "Radio Velocity" }, { "vopt", "Optical Velocity" } };
    for (const auto &[key, text] : qs) {
        QAction *a = menu->addAction(QString::fromLatin1(text));
        a->setCheckable(true);
        a->setChecked(QLatin1String(key) == QLatin1String("native"));
        a->setData(QString::fromLatin1(key));
        quantities->addAction(a);
    }
    quantities->actions().at(2)->setToolTip(
            u"v = c (1 − ν/ν₀), with the rest frequency ν₀ of the header or the one you set."_s);
    quantities->actions().at(3)->setToolTip(u"v = c (ν₀/ν − 1)."_s);
    // m/s or km/s for a velocity, Hz to GHz for a frequency (issue #582): filled
    // from what the axis answers, since only it knows what it measures.
    m_menuSpectralUnit = menu->addMenu(u"Unit"_s);
    m_menuSpectralUnit->setToolTipsVisible(true);
    m_menuSpectralUnit->menuAction()->setVisible(false);
    menu->addSeparator();
    auto *frameMenu = menu->addMenu(u"Reference Frame"_s);
    frameMenu->setToolTipsVisible(true);
    auto *frames = new QActionGroup(this);
    const std::pair<const char *, const char *> fs[] = {
        { "native", "As in the File" }, { "BARYCENT", "Barycentric" }, { "LSRK", "LSRK" },
        { "LSRD", "LSRD" }, { "GEOCENTR", "Geocentric" }, { "TOPOCENT", "Topocentric" },
        { "GALACTOC", "Galactocentric" } };
    for (const auto &[key, text] : fs) {
        QAction *a = frameMenu->addAction(QString::fromLatin1(text));
        a->setCheckable(true);
        a->setChecked(QLatin1String(key) == QLatin1String("native"));
        a->setData(QString::fromLatin1(key));
        frames->addAction(a);
    }
    frameMenu->setToolTip(u"Needs the observation date and, for topocentric, the observatory's "
                          u"position in the header."_s);
    QAction *rest = menu->addAction(u"Rest Frequency…"_s);
    rest->setToolTip(u"The rest frequency the velocities are measured from."_s);

    QObject::connect(quantities, &QActionGroup::triggered, this, [this](QAction *a) {
        // Another quantity measures another thing: its own unit until one is picked.
        this->requestSpectralAxis(a->data().toString(), this->m_spectralAxis.askedFrame,
                                  this->m_spectralAxis.askedRestFreqHz, u"native"_s);
    });
    QObject::connect(frames, &QActionGroup::triggered, this, [this](QAction *a) {
        this->requestSpectralAxis(this->m_spectralAxis.askedQuantity, a->data().toString(),
                                  this->m_spectralAxis.askedRestFreqHz,
                                  this->m_spectralAxis.askedUnit);
    });
    QObject::connect(rest, &QAction::triggered, this, [this]() {
        const double current = this->m_spectralAxis.askedRestFreqHz > 0.0
                ? this->m_spectralAxis.askedRestFreqHz
                : this->m_restFreqHz;
        bool ok = false;
        const double ghz = QInputDialog::getDouble(
                this, u"Rest Frequency"_s,
                u"Rest frequency in GHz (the header's: %1):"_s.arg(
                        this->m_restFreqHz > 0.0 ? QString::number(this->m_restFreqHz / 1e9, 'f', 9)
                                                 : u"none"_s),
                current > 0.0 ? current / 1e9 : 0.0, 0.0, 1e7, 9, &ok);
        if (ok && ghz > 0.0)
            this->requestSpectralAxis(this->m_spectralAxis.askedQuantity,
                                      this->m_spectralAxis.askedFrame, ghz * 1e9,
                                      this->m_spectralAxis.askedUnit);
    });
    // The file's frame, for the labels, and the units it can be shown in, once.
    this->requestSpectralAxis(u"native"_s, u"native"_s, 0.0, u"native"_s, /*quiet=*/true);
}

void vtkWindowCube::rebuildSpectralUnitMenu()
{
    if (!m_menuSpectralUnit)
        return;
    m_menuSpectralUnit->clear();
    const QStringList &options = this->m_spectralAxis.unitOptions;
    // An axis that is neither a velocity nor a frequency, or in a unit astropy
    // cannot read, gets no conversion.
    m_menuSpectralUnit->menuAction()->setVisible(options.size() > 1);
    auto *group = new QActionGroup(m_menuSpectralUnit);
    for (const QString &unit : options) {
        QAction *a = m_menuSpectralUnit->addAction(unit);
        a->setCheckable(true);
        a->setChecked(unit == this->m_spectralAxis.shownUnit);
        a->setData(unit);
        group->addAction(a);
    }
    QObject::connect(group, &QActionGroup::triggered, this, [this](QAction *a) {
        this->requestSpectralAxis(this->m_spectralAxis.askedQuantity,
                                  this->m_spectralAxis.askedFrame,
                                  this->m_spectralAxis.askedRestFreqHz, a->data().toString());
    });
}

void vtkWindowCube::requestSpectralAxis(const QString &quantity, const QString &frame,
                                        double restFreqHz, const QString &unit, bool quiet,
                                        bool failQuietly)
{
    const QString url = this->remoteBackendUrl, token = this->remoteBackendToken;
    const QString session = this->remoteSessionId, dataset = this->remoteDatasetId;
    quint64 seq = 0;
    if (!quiet) {
        this->m_spectralAxis.askedQuantity = quantity;
        this->m_spectralAxis.askedFrame = frame;
        this->m_spectralAxis.askedRestFreqHz = restFreqHz;
        this->m_spectralAxis.askedUnit = unit;
        seq = ++this->m_spectralAxis.requestSeq;
    }
    auto *watcher = new QFutureWatcher<BackendSpectralAxisResult>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this,
                     [this, watcher, quantity, frame, restFreqHz, unit, quiet, failQuietly, seq]() {
        watcher->deleteLater();
        // A later pick is on its way: this answer is not the one wanted.
        if (!quiet && seq != this->m_spectralAxis.requestSeq)
            return;
        const BackendSpectralAxisResult r = watcher->result();
        auto syncMenu = [this]() {
            if (!this->m_menuSpectralAxis)
                return;
            const auto check = [](QMenu *m, const QString &key) {
                for (QAction *a : m->actions())
                    if (a->isCheckable())
                        a->setChecked(a->data().toString() == key);
            };
            check(this->m_menuSpectralAxis, this->m_spectralAxis.quantity);
            for (QAction *a : this->m_menuSpectralAxis->actions())
                if (a->menu())
                    check(a->menu(), this->m_spectralAxis.frame);
        };
        if (!r.valid || r.values.size() != this->remoteDatasetDepth) {
            if (!quiet && !failQuietly) {
                const QString why = r.valid ? u"%1 values for %2 channels"_s
                                                      .arg(r.values.size())
                                                      .arg(this->remoteDatasetDepth)
                                            : r.error;
                QMessageBox::warning(this, u"Spectral Axis"_s,
                                     u"The spectral axis cannot be shown that way: %1"_s.arg(why));
            }
            // Back to what is shown: the next pick builds on it.
            this->m_spectralAxis.askedQuantity = this->m_spectralAxis.quantity;
            this->m_spectralAxis.askedFrame = this->m_spectralAxis.frame;
            this->m_spectralAxis.askedRestFreqHz = this->m_spectralAxis.restFreqHz;
            this->m_spectralAxis.askedUnit = this->m_spectralAxis.displayUnit;
            syncMenu();
            return;
        }
        this->m_spectralAxis.nativeFrame = r.nativeFrame;
        if (quiet && quantity == u"native"_s && frame == u"native"_s) {
            // The startup question about the file's own axis: it describes the
            // menu only while nobody has chosen an axis since.
            if (!this->m_spectralAxis.tableActive && this->m_spectralAxis.requestSeq == 0) {
                this->m_spectralAxis.unitOptions = r.unitOptions;
                this->m_spectralAxis.shownUnit = r.unit;
                this->rebuildSpectralUnitMenu();
                // A velocity axis written in m/s opens in km/s (issue #742): the
                // readout, the spectrum, the PV axis and moments 1 and 2 then say
                // 100.1 km/s, not 100103.0 m s-1. The Unit menu still switches it,
                // and so does "As in the File"'s m/s.
                if (r.unit == u"m/s"_s && r.unitOptions.contains(u"km/s"_s))
                    this->requestSpectralAxis(u"native"_s, u"native"_s, 0.0, u"km/s"_s,
                                              /*quiet=*/false, /*failQuietly=*/true);
            }
            this->refreshSpectralAxisUi();   // the frame in the labels
            return;
        }
        // Limits typed in the old unit (the PV's part of the band) follow the new one.
        this->convertPvRangeForUnit(this->m_spectralAxis.shownUnit, r.unit);
        this->m_spectralAxis.unitOptions = r.unitOptions;
        this->m_spectralAxis.shownUnit = r.unit;
        this->rebuildSpectralUnitMenu();
        this->m_spectralAxis.displayUnit = unit.isEmpty() ? u"native"_s : unit;
        this->m_spectralAxis.quantity = quantity;
        this->m_spectralAxis.frame = frame;
        this->m_spectralAxis.restFreqHz = restFreqHz;
        const bool nativeAxis = quantity == u"native"_s && frame == u"native"_s
                && this->m_spectralAxis.displayUnit == u"native"_s;
        this->m_spectralAxis.tableActive = !nativeAxis;
        this->m_spectralAxis.values = r.values;
        this->m_spectralAxis.unit = r.unit;
        this->m_spectralAxis.ctype = r.ctype;
        this->m_spectralAxis.frameName = spectralaxis::knownSpectralFrame(r.frame);
        this->m_spectralAxis.note = r.note;
        // The line overlay places lines with the rest frequency in use.
        if (r.restFreqHz > 0.0)
            this->m_restFreqHz = r.restFreqHz;
        syncMenu();
        this->applySpectralAxisChange();
    });
    watcher->setFuture(QtConcurrent::run([=]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.spectralAxisTable(dataset, quantity, frame, restFreqHz, unit);
    }));
}

void vtkWindowCube::applySpectralAxisChange()
{
    // What reads the axis now reads it the new way: the slice's value, the
    // headers, every live plot. Spectra kept as products keep the axis they
    // were measured on (they are records); new ones take this one.
    // The channel on the slider (the displayed index may not be set yet).
    this->setSpectralReadout(this->clampRemoteSliceIndex(ui->spinSlice->value() - 1));
    // The channel scrubber(s) at the bottom of the views name the channel by it too.
    for (ChannelOverlay *co : this->channelOverlays())
        this->pushSpectralReadout(co);
    // The live probe spectrum first, so the plots that draw it (a pane, the spectrum row) are
    // laid out for the axis once, with its curve already on it.
    this->remapLiveProbeSpectrum();
    this->refreshSpectralAxisUi();
    this->pushSpectralAxisContext(this->probePlotWidget);
    this->refresh3dWcsAxesIfShown();
    this->updateLiveSpectrumHeader();
    // The live region spectrum is not a record: it is drawn again on the new axis.
    if (!m_regionLiveId.isEmpty())
        this->runLiveRegionSpectrum(/*allowFullRes=*/true, /*force=*/true);
    const QString note = this->m_spectralAxis.note.isEmpty()
            ? QString()
            : u" (%1)"_s.arg(this->m_spectralAxis.note);
    this->statusBar()->showMessage(
            u"Spectral axis: %1%2. Spectra measured from now on use it; saved ones keep theirs."_s
                    .arg(this->spectralAxisTitle(), note),
            8000);
}


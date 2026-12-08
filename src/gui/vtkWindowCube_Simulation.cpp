// vtkWindowCube_Simulation.cpp
// The cube window's side of a simulation volume (issue #524): the slice taken
// along x, y or z at a coordinate in the grid's units, and the physical units
// (UNIT_DENSITY, UNIT_LENGTH, UNIT_VELOCITY) the values, coordinates and time
// are shown in. The rules are in app/SimulationVolume.h; the backend serves
// the planes (/v1/cube/slice, axis) and the values already in the units asked
// for (value_scale); this is the window around them.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "ChannelOverlay.h"
#include "InspectorPanel.h"
#include "PhysicalUnitsControl.h"
#include "PlutoCompanionsDialog.h"
#include "RemoteLevels.h"
#include "app/BackendClient.h"
#include "app/PlutoCompanions.h"

#include <QComboBox>
#include <QMessageBox>
#include <QPointer>
#include <QToolButton>
#include <QDoubleValidator>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QSignalBlocker>
#include <QStatusBar>

#include <vtkLookupTable.h>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
using visivo::simvol::SliceAxis;

bool vtkWindowCube::detectSimulationVolume() const
{
    // The three axes named X, Y and Z: the grid of a simulation (a PLUTO
    // variable, a VBT field). A spectral cube has a sky pair and a spectral
    // axis, and an empty or unknown type keeps every tool as it always has.
    std::array<bool, 3> seen{ false, false, false };
    for (const QString &raw : this->remoteDatasetCtype) {
        const QString t = raw.trimmed().toUpper();
        const int i = t == u"X"_s ? 0 : (t == u"Y"_s ? 1 : (t == u"Z"_s ? 2 : -1));
        if (i < 0 || seen[std::size_t(i)])
            return false;
        seen[std::size_t(i)] = true;
    }
    return true;
}

std::array<int, 2> vtkWindowCube::slicePlaneAxes() const
{
    return visivo::simvol::planeAxes(m_sliceAxis);
}

void vtkWindowCube::refreshAxisUnits()
{
    m_axisUnits = AxisUnitsChoice();
    if (m_simulationVolume) {
        for (int axis = 0; axis < 3; ++axis) {
            const QString column = visivo::units::axisColumn(axis);
            m_axisUnits.factor[std::size_t(axis)] =
                    visivo::units::columnScale(m_physicalUnits, column, m_showPhysical);
            m_axisUnits.unit[std::size_t(axis)] = visivo::units::columnUnitLabel(
                    m_physicalUnits, column, m_showPhysical, this->remoteDatasetCunit[axis].trimmed());
        }
    }
    // The 3-D box prints these units on its axes.
    this->refresh3dWcsAxesIfShown();
}

QString vtkWindowCube::axisUnitLabel(int cubeAxis) const
{
    if (cubeAxis < 0 || cubeAxis >= 3)
        return QString();
    return m_simulationVolume ? m_axisUnits.unit[std::size_t(cubeAxis)]
                              : this->remoteDatasetCunit[cubeAxis].trimmed();
}

QString vtkWindowCube::sliceCoordinateText(int index) const
{
    const int axis = static_cast<int>(m_sliceAxis);
    const int clamped = this->clampRemoteSliceIndex(index);
    // remoteVoxelToWcs is in the units shown, the length factor included.
    bool ok = false;
    const double world = this->remoteVoxelToWcs(axis, double(clamped), &ok);
    if (!ok)
        return u"%1 = %2"_s.arg(visivo::simvol::axisLetter(m_sliceAxis)).arg(clamped + 1);
    // The plane spacing sets the digits: a grid on [100, 101] needs more than five.
    const double step = this->remoteVoxelToWcs(axis, 1.0) - this->remoteVoxelToWcs(axis, 0.0);
    return visivo::simvol::coordinateLabel(m_sliceAxis, world, this->axisUnitLabel(axis), step);
}

void vtkWindowCube::setPhysicalUnits(const visivo::units::PhysicalUnits &units)
{
    m_physicalUnits = units;
    m_showPhysical = units.hasValue() || units.hasLength();
    this->refreshAxisUnits();
    BackendClient::setDisplayValueScale(
            this->remoteDatasetId,
            visivo::units::columnScale(units, visivo::units::valueColumn(), m_showPhysical));
    // The unit the values carry follows (the header's own is kept for code units).
    this->setIntensityUnit(m_codeBunit, m_intensityUnitNote);
    this->refreshSimulationRows();
    if (m_simulationVolume)
        this->syncSliceAxisUi();
}

void vtkWindowCube::setSliceAxis(SliceAxis axis)
{
    if (!m_simulationVolume || axis == m_sliceAxis)
        return;
    // Another plane means another detail window and another set of planes in
    // flight; the cache is keyed by axis, so what was read stays valid.
    this->hideSliceDetail();
    m_sliceAxis = axis;
    // The old plane's index and grid describe nothing on the new axis: no
    // detail request may use them before the first plane arrives.
    this->m_displayedSliceIndex = -1;
    const int middle = this->remoteSliceCount() / 2;
    this->currentRequestedRemoteSliceIndex = middle;
    {
        const QSignalBlocker blockSlider(ui->sliderSlice);
        const QSignalBlocker blockSpin(ui->spinSlice);
        ui->sliderSlice->setMaximum(this->remoteSliceCount());
        ui->spinSlice->setMaximum(this->remoteSliceCount());
        ui->sliderSlice->setValue(middle + 1);
        ui->spinSlice->setValue(middle + 1);
    }
    this->syncSliceAxisUi();
    // The tools that read cube pixels follow the axis (the gate), and the
    // plane in the 3-D view moves to it.
    this->applyMomentToolGate();
    this->requestRemoteSlice(middle);
}

bool vtkWindowCube::goToSliceCoordinate(double typed)
{
    if (!m_simulationVolume)
        return false;
    const int axis = static_cast<int>(m_sliceAxis);
    // The file's coordinates are in code units; the number typed is in the
    // units shown (this axis's entry of the axis-unit table).
    const double code = typed / m_axisUnits.factor[std::size_t(axis)];
    bool inside = false;
    const int index = visivo::simvol::nearestPlane(code, this->remoteDatasetCrval[axis],
                                                   this->remoteDatasetCrpix[axis],
                                                   this->remoteDatasetCdelt[axis],
                                                   this->remoteSliceCount(), &inside);
    if (index < 0) {
        this->statusBar()->showMessage(u"This axis has no spacing: pick a plane with the slider."_s,
                                       5000);
        return false;
    }
    if (!inside) {
        const double a = this->remoteVoxelToWcs(axis, 0.0);
        const double b = this->remoteVoxelToWcs(axis, double(this->remoteSliceCount() - 1));
        const double step = this->remoteVoxelToWcs(axis, 1.0) - a;
        this->statusBar()->showMessage(
                u"%1 is outside the grid (%2 to %3): showing the nearest plane."_s.arg(
                        visivo::units::formatNumber(typed, step),
                        visivo::units::formatNumber(std::min(a, b), step),
                        visivo::units::formatNumber(std::max(a, b), step)),
                6000);
    }
    ui->spinSlice->setValue(index + 1);   // through the debounce, as the slider does
    return inside;
}

void vtkWindowCube::syncSliceAxisUi()
{
    if (!m_simulationVolume)
        return;
    const QString letter = visivo::simvol::axisLetter(m_sliceAxis);
    for (ChannelOverlay *co : this->channelOverlays()) {
        co->setSimulationAxis(letter);
        co->setRange(1, this->remoteSliceCount());
    }
    const int shown = this->clampRemoteSliceIndex(ui->spinSlice->value() - 1);
    ui->labelSliceHdr->setText(u"CUTTING PLANE (%1)"_s.arg(letter.toUpper()));
    ui->labelSliceHdr->setToolTip(
            u"The slice is taken along %1: planes of constant %1, stepped with the slider or "
            u"at a typed coordinate (Inspector, Slice)."_s.arg(letter));
    ui->lineSpectral->setText(this->sliceCoordinateText(shown));
    for (ChannelOverlay *co : this->channelOverlays()) {
        co->setChannel(shown + 1);
        co->setSpectralLabel(ui->lineSpectral->text());
    }
    if (m_sliceAxisCombo) {
        const QSignalBlocker block(m_sliceAxisCombo);
        m_sliceAxisCombo->setCurrentIndex(static_cast<int>(m_sliceAxis));
    }
    if (m_sliceCoordEdit) {
        m_sliceCoordEdit->setPlaceholderText(this->sliceCoordinateText(shown));
        // A coordinate typed earlier is not where the slider has taken the slice: the field
        // goes back to showing the plane's own (its placeholder), unless it is being typed in.
        if (!m_sliceCoordEdit->hasFocus())
            m_sliceCoordEdit->clear();
    }
    this->invalidateWcsOverlayCache();
    this->requestWcsOverlayRender();
}

void vtkWindowCube::refreshSimulationRows()
{
    if (m_unitsControl)
        m_unitsControl->setUnits(m_physicalUnits, m_showPhysical);
    if (m_actPhysicalUnits) {
        const bool known = m_physicalUnits.hasValue() || m_physicalUnits.hasLength();
        const QSignalBlocker block(m_actPhysicalUnits);
        m_actPhysicalUnits->setChecked(known && m_showPhysical);
        m_actPhysicalUnits->setEnabled(known);
        m_actPhysicalUnits->setToolTip(
                known ? u"Show values, coordinates and time in physical units; off shows the "
                        u"file's code units. The data are not changed."_s
                      : u"No physical units are known for this run (no definitions.h found next "
                        u"to the data). Type them with Units... first."_s);
    }
    if (m_simTimeLabel) {
        const QString text = visivo::units::timeLabel(m_physicalUnits, m_showPhysical);
        // Styled again, as every row that changes after it was built: the label
        // elides from the text it was last given.
        visivo::dock::styleValueLabel(m_simTimeLabel, text.isEmpty() ? u"-"_s : text);
    }
    this->updateSeriesTimelineUi();   // the timeline's time label follows the units (#586)
}

void vtkWindowCube::setPhysicalDisplay(bool physical)
{
    if (!m_simulationVolume || physical == m_showPhysical)
        return;
    // A seam typed for the Split / Mirrored fields is in the axis units shown:
    // it stays the same place when they change.
    const std::size_t seamAxis = std::size_t(this->slicePlaneAxes()[0]);
    const double oldSeamFactor = m_axisUnits.factor[seamAxis];
    m_showPhysical = physical;
    this->refreshAxisUnits();
    m_fieldSeam = visivo::fields::rescaleLimit(m_fieldSeam, oldSeamFactor,
                                               m_axisUnits.factor[seamAxis]);
    // The value unit on the colour bars, probe and spectra axes.
    this->setIntensityUnit(m_codeBunit, m_intensityUnitNote);
    this->refreshSimulationRows();
    this->reloadForDisplayUnits();
}

void vtkWindowCube::reloadForDisplayUnits()
{
    if (this->remoteDatasetId.isEmpty())
        return;
    // Every data route now answers in the units asked for.
    const double oldScale = BackendClient::displayValueScale(this->remoteDatasetId);
    const double newScale = visivo::units::columnScale(
            m_physicalUnits, visivo::units::valueColumn(), m_showPhysical);
    BackendClient::setDisplayValueScale(this->remoteDatasetId, newScale);
    this->rescaleVolumeForDisplayUnits(oldScale, newScale);
    this->remoteSliceCache.clear();
    this->hideSliceDetail();
    this->syncSliceAxisUi();
    this->requestRemoteSlice(this->clampRemoteSliceIndex(ui->spinSlice->value() - 1));
    // The 3-D cube again, from its preview, as the first open does. A preview
    // or full-resolution fetch still out was asked in the old units: its answer
    // is stale by id.
    ++this->currentRemoteHighResRequestId;
    this->usingHighResCube = false;
    this->m_deferredPreview.reset();
    this->setCubeOpenActionsEnabled(false);
    this->startRemotePreviewLoad();
    this->m_cubeStatsRequested = false;
    this->m_fullCubeStats = BackendCubeStatsResult{};
    this->fetchCubeStatsAsync();
    this->fieldsFollowUnits();
}

void vtkWindowCube::rescaleVolumeForDisplayUnits(double oldScale, double newScale)
{
    namespace vf = visivo::fields;
    // The same conversion the fields added to the view use (fieldsFollowUnits):
    // a limit keeps its physical value. A factor that cannot be applied leaves
    // everything as it was.
    const auto range = vf::rescaleRange(this->currentCubeVisibleRange[0],
                                        this->currentCubeVisibleRange[1], oldScale, newScale);
    const auto bounds = vf::rescaleRange(double(this->lowerBound), double(this->upperBound),
                                         oldScale, newScale);
    // A view drawn on the backend works in the file's own units (its threshold
    // and range come from the session), which the switch does not change.
    const bool onBackend = this->m_effectiveRenderMode == RenderMode::Remote
            || this->m_remoteSwitchInProgress;
    if (oldScale == newScale || !range || !bounds || onBackend) {
        this->refreshVolumeColorbar();   // the unit in its title may still have changed
        return;
    }
    // The preview that comes next sets all of these from its own data; until it
    // arrives the colour bar and the threshold must not keep the old unit's numbers.
    this->currentCubeVisibleRange = { range->first, range->second };
    this->lowerBound = static_cast<float>(bounds->first);
    this->upperBound = static_cast<float>(bounds->second);
    const double *table = this->lutVolume->GetTableRange();
    if (table[1] > table[0]) {
        if (const auto t = vf::rescaleRange(table[0], table[1], oldScale, newScale))
            LutScale::setRange(this->lutVolume, this->m_volumeScaleMode, t->first, t->second);
    }
    if (const auto threshold =
                vf::rescaleLimit(ui->lineThreshold->text().toDouble(), oldScale, newScale)) {
        const QSignalBlocker blockLine(ui->lineThreshold);
        ui->lineThreshold->setText(visivo::thresholdText(static_cast<float>(*threshold)));
    }
    this->refreshVolumeColorbar();
}

void vtkWindowCube::addSimulationDisplaySections(QVBoxLayout *rootLay)
{
    if (!rootLay || !m_simulationVolume)
        return;
    using visivo::dock::CollapsibleSection;
    using visivo::dock::makeKeyValueRow;
    QWidget *dockRoot = rootLay->parentWidget();
    // One row of a section: the same label column as the Inspector's rows.
    const auto addRow = [dockRoot](CollapsibleSection *section, const QString &key,
                                   QWidget *value) {
        section->contentLayout()->addWidget(makeKeyValueRow(key, value, dockRoot));
    };
    auto *slice = new CollapsibleSection(u"SLICE"_s, true, false, dockRoot);
    rootLay->addWidget(slice);

    m_sliceAxisCombo = new QComboBox();
    m_sliceAxisCombo->addItems({ u"X"_s, u"Y"_s, u"Z"_s });
    m_sliceAxisCombo->setCurrentIndex(static_cast<int>(m_sliceAxis));
    m_sliceAxisCombo->setToolTip(u"The axis the slice plane is normal to: x, y or z."_s);
    QObject::connect(m_sliceAxisCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        this->setSliceAxis(visivo::simvol::axisFromIndex(i));
    });
    addRow(slice, u"Along"_s, m_sliceAxisCombo.data());

    m_sliceCoordEdit = new QLineEdit();
    auto *validator = new QDoubleValidator(m_sliceCoordEdit);
    validator->setNotation(QDoubleValidator::ScientificNotation);
    m_sliceCoordEdit->setValidator(validator);
    m_sliceCoordEdit->setToolTip(
            u"Type a coordinate in the units shown and press Enter: the slice goes to the "
            u"nearest plane."_s);
    QObject::connect(m_sliceCoordEdit, &QLineEdit::returnPressed, this, [this]() {
        bool ok = false;
        const double typed = m_sliceCoordEdit->text().toDouble(&ok);
        if (ok)
            this->goToSliceCoordinate(typed);
    });
    addRow(slice, u"At"_s, m_sliceCoordEdit.data());

    auto *units = new CollapsibleSection(u"UNITS"_s, true, false, dockRoot);
    rootLay->addWidget(units);
    m_unitsControl = new PhysicalUnitsControl();
    m_unitsControl->setDataset(this->remoteBackendUrl, this->remoteBackendToken,
                               this->remoteSessionId, this->remoteDatasetId);
    QObject::connect(m_unitsControl, &PhysicalUnitsControl::displayChanged, this,
                     [this](bool physical) { this->setPhysicalDisplay(physical); });
    QObject::connect(m_unitsControl, &PhysicalUnitsControl::unitsChanged, this,
                     [this](const visivo::units::PhysicalUnits &units) {
                         // Units just typed are meant to be seen: the display
                         // switches to them (it stayed in code units when the
                         // dataset already had some and Physical was off).
                         m_showPhysical = units.hasValue() || units.hasLength();
                         m_physicalUnits = units;
                         if (m_unitsControl)
                             m_unitsControl->setUnits(units, m_showPhysical);
                         this->refreshAxisUnits();
                         this->setIntensityUnit(m_codeBunit, m_intensityUnitNote);
                         this->refreshSimulationRows();
                         this->reloadForDisplayUnits();
                     });
    addRow(units, u"Units"_s, m_unitsControl.data());

    // Where the run's dbl.out, grid.out and definitions.h are (issue #585): the
    // choice made when the output opened, changed here. PLUTO runs only.
    if (visivo::plutocompanions::isPlutoPath(this->filepath)) {
        auto *files = new QToolButton();
        files->setText(u"Files…"_s);
        files->setToolTip(u"Choose or change the dbl.out, grid.out and definitions.h this PLUTO "
                          u"run is read with. The choice is kept for the run folder."_s);
        QObject::connect(files, &QToolButton::clicked, this, [this]() {
            // The window can close while the dialog and its requests run.
            const QPointer<vtkWindowCube> self(this);
            const auto kept = PlutoCompanionsDialog::edit(
                    this->filepath, this->remoteBackendUrl, this->remoteBackendToken, this);
            if (!kept || !self)
                return;
            // A definitions file changes the units at once; the grid and the
            // variables were read when the dataset opened.
            if ((!kept->definitions.isEmpty() || kept->forget
                 || kept->cleared.contains(u"definitions"_s))
                && m_unitsControl)
                m_unitsControl->refreshFromBackend();
            const QString note = visivo::plutocompanions::needsReopen(*kept);
            if (!note.isEmpty())
                QMessageBox::information(this, u"PLUTO files"_s, note);
        });
        addRow(units, u"Run files"_s, files);
    }

    // The same controls in View > Units, where a user looks before the
    // Inspector (regroupViewMenu() puts the submenu in place).
    if (!m_menuUnits) {
        m_menuUnits = new QMenu(u"Units"_s, this);
        m_menuUnits->setToolTipsVisible(true);
        m_actPhysicalUnits = m_menuUnits->addAction(u"Physical Units"_s);
        m_actPhysicalUnits->setCheckable(true);
        QObject::connect(m_actPhysicalUnits, &QAction::toggled, this, [this](bool on) {
            if (m_unitsControl)
                m_unitsControl->setPhysical(on);
        });
        m_actSetUnits = m_menuUnits->addAction(u"Set Units..."_s);
        m_actSetUnits->setToolTip(
                u"Type the run's UNIT_DENSITY, UNIT_LENGTH and UNIT_VELOCITY, or a factor and "
                u"unit for this variable."_s);
        QObject::connect(m_actSetUnits, &QAction::triggered, this, [this]() {
            if (m_unitsControl)
                m_unitsControl->askForUnits();
        });
    }
    m_simTimeLabel = new QLabel(u"-"_s);
    visivo::dock::styleValueLabel(m_simTimeLabel, u"-"_s);
    addRow(units, u"Time"_s, m_simTimeLabel.data());
    this->refreshSimulationRows();
    this->addSeriesDisplaySection(rootLay);   // the run's outputs as a timeline (#586)
    this->addFieldDisplaySection(rootLay);
    this->addAmrDisplaySection(rootLay);
}

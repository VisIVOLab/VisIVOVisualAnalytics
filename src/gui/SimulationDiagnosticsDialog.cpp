#include "SimulationDiagnosticsDialog.h"

#include "CatalogueFormat.h"
#include "CatalogueSelectionState.h"
#include "app/BackendTaskFollow.h"
#include "app/SnapshotState.h"
#include "app/TaskQuitDrain.h"

#include "qcustomplot.h"
#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFile>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QRegularExpression>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QHeaderView>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace profiles = visivo::profiles;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

QCustomPlot *newPlot(QWidget *parent)
{
    auto *plot = new QCustomPlot(parent);
    plot->setMinimumHeight(300);
    return plot;
}

QLabel *newSummary(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QDoubleSpinBox *coordinateBox(QWidget *parent)
{
    auto *box = new QDoubleSpinBox(parent);
    box->setRange(-1e12, 1e12);
    box->setDecimals(6);
    return box;
}

/// A length in the table's units; 0 stands for "the backend's default".
QDoubleSpinBox *radiusBox(QWidget *parent)
{
    auto *box = new QDoubleSpinBox(parent);
    box->setRange(0.0, 1e12);
    box->setDecimals(6);
    box->setSpecialValueText(u"automatic"_s);
    return box;
}

QPen primaryPen(double width = 1.6)
{
    return QPen(QColor(QString::fromLatin1(VisivoTheme::kPrimary())), width);
}

}   // namespace

SimulationDiagnosticsDialog::SimulationDiagnosticsDialog(
        const QString &backendUrl, const QString &backendToken, const QString &sessionId,
        const QString &datasetId, const QStringList &numericFields,
        const std::vector<BackendTabularFilter> &filters, QWidget *parent)
    : QDialog(parent), m_backendUrl(backendUrl), m_backendToken(backendToken),
      m_sessionId(sessionId), m_datasetId(datasetId), m_filters(filters)
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowTitle(u"Selection diagnostics"_s);
    this->resize(820, 700);
    auto *outer = new QVBoxLayout(this);

    m_population = new QLabel(this);
    m_population->setWordWrap(true);
    m_population->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    outer->addWidget(m_population);
    this->updatePopulation();

    m_tabs = new QTabWidget(this);
    m_tabs->addTab(this->buildHistogramTab(numericFields), u"Histogram"_s);
    m_tabs->addTab(this->buildProfileTab(numericFields), u"Profile"_s);
    m_tabs->addTab(this->buildPhaseTab(numericFields), u"Phase diagram"_s);
    m_tabs->addTab(this->buildTotalsTab(), u"Totals"_s);
    outer->addWidget(m_tabs, 1);

    auto *runRow = new QHBoxLayout;
    m_run = new QPushButton(u"Compute"_s, this);
    m_run->setToolTip(u"Compute the current tab over the complete selected population."_s);
    QObject::connect(m_run, &QPushButton::clicked, this, &SimulationDiagnosticsDialog::run);
    runRow->addWidget(m_run);
    // A running simulation writes new snapshots (#601): the same check, on the newest one.
    m_rerun = new QPushButton(u"Run again on newest snapshot"_s, this);
    m_rerun->setToolTip(
            u"Run the last computation of this tab again, unchanged, on the newest complete "
            u"snapshot of this simulation's series: same fields, weights, centre mode and "
            u"binning. The snapshot is opened on the backend and this window then works on it."_s);
    QObject::connect(m_rerun, &QPushButton::clicked, this,
                     &SimulationDiagnosticsDialog::rerunOnNewest);
    runRow->addWidget(m_rerun);
    // Passes over every particle of a large snapshot take minutes: a backend
    // task, whose progress the bar shows and which Cancel stops.
    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 0);
    m_progress->setTextVisible(false);
    m_progress->setVisible(false);
    runRow->addWidget(m_progress, 1);
    m_cancel = new QPushButton(u"Cancel"_s, this);
    m_cancel->setVisible(false);
    QObject::connect(m_cancel, &QPushButton::clicked, this, &SimulationDiagnosticsDialog::cancel);
    runRow->addWidget(m_cancel);
    outer->addLayout(runRow);
    m_tick = new QTimer(this);
    m_tick->setInterval(1000);
    QObject::connect(m_tick, &QTimer::timeout, this, &SimulationDiagnosticsDialog::showProgress);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_saveCsv = buttons->addButton(u"Save CSV…"_s, QDialogButtonBox::ActionRole);
    m_savePng = buttons->addButton(u"Save PNG…"_s, QDialogButtonBox::ActionRole);
    m_savePdf = buttons->addButton(u"Save PDF…"_s, QDialogButtonBox::ActionRole);
    m_saveFits = buttons->addButton(u"Save FITS…"_s, QDialogButtonBox::ActionRole);
    QObject::connect(m_saveCsv, &QPushButton::clicked, this, &SimulationDiagnosticsDialog::saveCsv);
    QObject::connect(m_savePng, &QPushButton::clicked, this, &SimulationDiagnosticsDialog::savePng);
    QObject::connect(m_savePdf, &QPushButton::clicked, this, &SimulationDiagnosticsDialog::savePdf);
    QObject::connect(m_saveFits, &QPushButton::clicked, this,
                     &SimulationDiagnosticsDialog::saveFits);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);
    QObject::connect(m_tabs, &QTabWidget::currentChanged, this,
                     [this](int) { this->updateSaveButtons(); });
    this->updateSaveButtons();
}

QWidget *SimulationDiagnosticsDialog::buildHistogramTab(const QStringList &numericFields)
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *form = new QFormLayout;
    m_field = new QComboBox(page);
    m_field->addItems(numericFields);
    m_weight = new QComboBox(page);
    m_weight->addItem(u"None (particle count)"_s, QString());
    for (const QString &field : numericFields)
        m_weight->addItem(field, field);
    m_bins = new QSpinBox(page);
    m_bins->setRange(4, 512);
    m_bins->setValue(64);
    form->addRow(u"Quantity"_s, m_field);
    form->addRow(u"Weight"_s, m_weight);
    form->addRow(u"Bins"_s, m_bins);
    layout->addLayout(form);
    m_summary = newSummary(u"Choose a quantity and compute."_s, page);
    layout->addWidget(m_summary);
    m_plot = newPlot(page);
    m_plot->xAxis->setLabel(u"Quantity"_s);
    m_plot->yAxis->setLabel(u"Count"_s);
    layout->addWidget(m_plot, 1);
    return page;
}

QWidget *SimulationDiagnosticsDialog::buildProfileTab(const QStringList &numericFields)
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *form = new QFormLayout;

    m_geometry = new QComboBox(page);
    m_geometry->addItem(u"Spherical shells (r)"_s, static_cast<int>(profiles::Geometry::Spherical));
    m_geometry->addItem(u"Cylindrical annuli (R, distance from the axis)"_s,
                        static_cast<int>(profiles::Geometry::Cylindrical));
    m_geometry->addItem(u"Along the axis (z, signed height)"_s,
                        static_cast<int>(profiles::Geometry::Axial));
    m_geometry->setToolTip(
            u"Spherical: log-spaced shells about the centre. Cylindrical: log-spaced annuli in "
            u"the distance R from the axis through the centre, over the whole selection or a "
            u"slab in z. Along the axis: linear slabs in the signed height z, optionally "
            u"within R < the radius limit."_s);
    form->addRow(u"Geometry"_s, m_geometry);

    m_centreMode = new QComboBox(page);
    m_centreMode->addItem(u"Shrinking sphere"_s, static_cast<int>(profiles::CentreMode::ShrinkingSphere));
    m_centreMode->addItem(u"Point"_s, static_cast<int>(profiles::CentreMode::Point));
    m_centreMode->addItem(u"Selected SubFind target"_s, static_cast<int>(profiles::CentreMode::Target));
    m_centreMode->setToolTip(
            u"Shrinking sphere: the mass-weighted centre found by nested shrinking spheres "
            u"(Power et al. 2003), the default. Point: coordinates in the table's units, or "
            u"the particle selected in the window. SubFind target: the group or subhalo "
            u"selected in a SubFind catalogue window of this session."_s);
    form->addRow(u"Centre"_s, m_centreMode);

    auto *pointRow = new QWidget(page);
    auto *pointLayout = new QHBoxLayout(pointRow);
    pointLayout->setContentsMargins(0, 0, 0, 0);
    m_pointX = coordinateBox(pointRow);
    m_pointY = coordinateBox(pointRow);
    m_pointZ = coordinateBox(pointRow);
    pointLayout->addWidget(m_pointX);
    pointLayout->addWidget(m_pointY);
    pointLayout->addWidget(m_pointZ);
    m_usePicked = new QPushButton(u"Selected particle"_s, pointRow);
    m_usePicked->setToolTip(u"Fill in the position of the particle selected in the window."_s);
    pointLayout->addWidget(m_usePicked);
    form->addRow(u"Point (x, y, z)"_s, pointRow);
    m_targetLabel = new QLabel(page);
    m_targetLabel->setWordWrap(true);
    form->addRow(u"Target"_s, m_targetLabel);

    auto *rangeRow = new QWidget(page);
    auto *rangeLayout = new QHBoxLayout(rangeRow);
    rangeLayout->setContentsMargins(0, 0, 0, 0);
    m_rMin = radiusBox(rangeRow);
    m_rMax = radiusBox(rangeRow);
    rangeLayout->addWidget(m_rMin);
    rangeLayout->addWidget(new QLabel(u"to"_s, rangeRow));
    rangeLayout->addWidget(m_rMax);
    m_rangeLabel = new QLabel(page);
    form->addRow(m_rangeLabel, rangeRow);

    m_heightRow = new QWidget(page);
    auto *heightLayout = new QHBoxLayout(m_heightRow);
    heightLayout->setContentsMargins(0, 0, 0, 0);
    m_useHeight = new QCheckBox(m_heightRow);
    m_zMin = coordinateBox(m_heightRow);
    m_zMax = coordinateBox(m_heightRow);
    m_zMin->setValue(-1.0);
    m_zMax->setValue(1.0);
    heightLayout->addWidget(m_useHeight);
    heightLayout->addWidget(m_zMin, 1);
    heightLayout->addWidget(new QLabel(u"to"_s, m_heightRow));
    heightLayout->addWidget(m_zMax, 1);
    m_heightLabel = new QLabel(page);
    form->addRow(m_heightLabel, m_heightRow);

    m_profileBins = new QSpinBox(page);
    m_profileBins->setRange(4, 256);
    m_profileBins->setValue(32);
    m_binsLabel = new QLabel(page);
    form->addRow(m_binsLabel, m_profileBins);
    m_profileAxis = new QComboBox(page);
    m_profileAxis->addItem(u"Angular momentum of the centre"_s, QString());
    m_profileAxis->addItem(u"x"_s, u"x"_s);
    m_profileAxis->addItem(u"y"_s, u"y"_s);
    m_profileAxis->addItem(u"z"_s, u"z"_s);
    m_profileAxis->setToolTip(
            u"The polar axis of the polar and azimuthal velocity components. By default the "
            u"angular momentum of the particles in the smallest sphere about the centre that "
            u"holds 1000 of them; the radial velocity does not depend on it."_s);
    m_axisLabel = new QLabel(page);
    form->addRow(m_axisLabel, m_profileAxis);

    m_profileColumns = new QListWidget(page);
    m_profileColumns->setToolTip(
            u"Quantities profiled per shell besides the density: mass-weighted mean, σ and "
            u"16/50/84th percentiles. Velocity dispersions come with the profile whenever the "
            u"table has velocities."_s);
    QStringList columnChoices = numericFields;
    columnChoices << profiles::derivedProfileColumns(numericFields);
    for (const QString &field : columnChoices) {
        // The field is the item's data: the label of a derived one is not what the backend takes.
        auto *item = new QListWidgetItem(profiles::derivedLabel(field), m_profileColumns);
        item->setData(Qt::UserRole, field);
        if (field == u"mach_radial"_s)
            item->setToolTip(u"v_r / c_s per particle: the radial velocity about the centre "
                             u"over the gas sound speed (the sound_speed column); dimensionless, "
                             u"negative for inflow."_s);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    // A form row gives a list as little room as the layout can: it showed a row and a
    // half, with the Mach number out of sight (#642). Room for five rows at least, and
    // no more than eight: the list scrolls beyond that.
    {
        const int row = qMax(m_profileColumns->sizeHintForRow(0), m_profileColumns->fontMetrics().height() + 6);
        const int frame = 2 * m_profileColumns->frameWidth() + 2;
        m_profileColumns->setMinimumHeight(5 * row + frame);
        m_profileColumns->setMaximumHeight(8 * row + frame);
    }
    form->addRow(u"Quantities"_s, m_profileColumns);
    layout->addLayout(form);

    auto *showRow = new QHBoxLayout;
    showRow->addWidget(new QLabel(u"Show"_s, page));
    m_profileShow = new QComboBox(page);
    showRow->addWidget(m_profileShow, 1);
    layout->addLayout(showRow);
    QObject::connect(m_profileShow, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->plotProfile(); });

    m_profileSummary = newSummary(u"Choose a centre and compute."_s, page);
    layout->addWidget(m_profileSummary);
    m_profilePlot = newPlot(page);
    layout->addWidget(m_profilePlot, 1);

    QObject::connect(m_centreMode, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->updateCentreControls(); });
    QObject::connect(m_geometry, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->updateGeometryControls(); });
    QObject::connect(m_useHeight, &QCheckBox::toggled, this,
                     [this](bool) { this->updateGeometryControls(); });
    QObject::connect(m_usePicked, &QPushButton::clicked, this, [this]() {
        const auto point = m_pickedPoint ? m_pickedPoint() : std::nullopt;
        if (!point) {
            m_profileSummary->setText(u"No particle is selected in the window."_s);
            return;
        }
        m_pointX->setValue((*point)[0]);
        m_pointY->setValue((*point)[1]);
        m_pointZ->setValue((*point)[2]);
    });
    this->updateCentreControls();
    this->updateGeometryControls();
    return page;
}

void SimulationDiagnosticsDialog::updateGeometryControls()
{
    if (!m_geometry)
        return;
    const auto geometry = static_cast<profiles::Geometry>(m_geometry->currentData().toInt());
    const bool spherical = geometry == profiles::Geometry::Spherical;
    const bool axial = geometry == profiles::Geometry::Axial;
    m_heightLabel->setVisible(!spherical);
    m_heightRow->setVisible(!spherical);
    m_zMin->setEnabled(m_useHeight->isChecked());
    m_zMax->setEnabled(m_useHeight->isChecked());
    // An axial profile takes no inner radius: only the limit R < r_max.
    m_rMin->setEnabled(!axial);
    if (axial) {
        m_rangeLabel->setText(u"Radius limit (R <)"_s);
        m_rMin->setToolTip(u"Not used along the axis."_s);
        m_rMax->setToolTip(u"Only particles closer to the axis than this count; automatic: "
                           u"all of them (no volume density then, only the linear one)."_s);
        m_heightLabel->setText(u"Height range (z)"_s);
        m_useHeight->setToolTip(u"Unchecked: ± the automatic outer radius about the centre."_s);
        m_binsLabel->setText(u"Slabs (linear)"_s);
        m_profileBins->setToolTip(u"Linearly spaced slabs in z along the axis."_s);
    } else if (!spherical) {
        m_rangeLabel->setText(u"R range"_s);
        m_rMin->setToolTip(u"Automatic: R_max/1000."_s);
        m_rMax->setToolTip(u"Automatic: as the spherical outer radius."_s);
        m_heightLabel->setText(u"Slab (z)"_s);
        m_useHeight->setToolTip(u"Checked: only particles with z_min ≤ z < z_max count, and the "
                                u"volume density is given. Unchecked: the whole selection along "
                                u"the axis (surface density only)."_s);
        m_binsLabel->setText(u"Annuli (log)"_s);
        m_profileBins->setToolTip(u"Logarithmically spaced annuli in R."_s);
    } else {
        m_rangeLabel->setText(u"Radius range"_s);
        const QString tip = u"Radii in the table's length unit. Automatic: from the larger of the "
                            u"smallest distance and r_max/1000, out to the largest distance, "
                            u"half the box, or the edge of a box or sphere selection."_s;
        m_rMin->setToolTip(tip);
        m_rMax->setToolTip(tip);
        m_binsLabel->setText(u"Shells (log)"_s);
        m_profileBins->setToolTip(u"Logarithmically spaced shells."_s);
    }
    m_axisLabel->setText(spherical ? u"Polar axis"_s : u"Axis"_s);
    m_profileAxis->setToolTip(
            spherical
                    ? u"The polar axis of the polar and azimuthal velocity components. By "
                      u"default the angular momentum of the particles in the smallest sphere "
                      u"about the centre that holds 1000 of them; the radial velocity does not "
                      u"depend on it."_s
                    : u"The axis through the centre that R and z are measured from. By default "
                      u"the angular momentum of the particles in the smallest sphere about the "
                      u"centre that holds 1000 of them, or the table's z without velocities."_s);
}

QWidget *SimulationDiagnosticsDialog::buildTotalsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    m_totalsSummary = newSummary(
            u"Mass, centre-of-mass velocity, momentum, kinetic and thermal energy of the "
            u"complete selected population, in physical units when the table declares them."_s,
            page);
    layout->addWidget(m_totalsSummary);
    m_totalsTable = new QTableWidget(0, 4, page);
    m_totalsTable->setHorizontalHeaderLabels(
            { u"Quantity"_s, u"Physical value"_s, u"As stored"_s, u"Note"_s });
    m_totalsTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_totalsTable->horizontalHeader()->setStretchLastSection(true);
    m_totalsTable->verticalHeader()->setVisible(false);
    m_totalsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_totalsTable->setWordWrap(true);
    layout->addWidget(m_totalsTable, 1);
    return page;
}

QWidget *SimulationDiagnosticsDialog::buildPhaseTab(const QStringList &numericFields)
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *form = new QFormLayout;
    const QStringList axes = profiles::phaseAxisFields(numericFields);
    const auto axisRow = [&](QPointer<QComboBox> &field, QPointer<QCheckBox> &log,
                             QPointer<QSpinBox> &bins, int preferred) {
        auto *row = new QWidget(page);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        field = new QComboBox(row);
        for (const QString &name : axes)
            field->addItem(profiles::derivedLabel(name), name);
        if (preferred < field->count())
            field->setCurrentIndex(preferred);
        log = new QCheckBox(u"log"_s, row);
        log->setChecked(true);
        bins = new QSpinBox(row);
        bins->setRange(4, 512);
        bins->setValue(64);
        bins->setPrefix(u"bins "_s);
        rowLayout->addWidget(field, 1);
        rowLayout->addWidget(log);
        rowLayout->addWidget(bins);
        return row;
    };
    form->addRow(u"x"_s, axisRow(m_phaseX, m_phaseXLog, m_phaseXBins, 0));
    form->addRow(u"y"_s, axisRow(m_phaseY, m_phaseYLog, m_phaseYBins, 1));
    m_phaseWeight = new QComboBox(page);
    m_phaseWeight->addItem(u"None (particle count)"_s, QString());
    for (const QString &field : numericFields)
        m_phaseWeight->addItem(field, field);
    form->addRow(u"Weight"_s, m_phaseWeight);
    // The gas preset's own row (#594), shown by setGasPhasePreset() only.
    m_gasRow = new QWidget(page);
    auto *gasLayout = new QHBoxLayout(m_gasRow);
    gasLayout->setContentsMargins(0, 0, 0, 0);
    m_gasDensity = new QComboBox(m_gasRow);
    gasLayout->addWidget(m_gasDensity, 1);
    m_gasApply = new QPushButton(u"Gas ρ–T of all gas"_s, m_gasRow);
    m_gasApply->setToolTip(u"Density against temperature, weighted by mass, both axes "
                           u"logarithmic: sets the axes above to the preset and computes."_s);
    gasLayout->addWidget(m_gasApply);
    m_gasRow->setVisible(false);
    // Label and field are hidden together: a row's label is a widget of its own.
    m_gasLabel = new QLabel(u"Density"_s, page);
    m_gasLabel->setVisible(false);
    form->addRow(m_gasLabel, m_gasRow);
    m_phaseContours = new QCheckBox(u"Contours enclosing 50, 90 and 99 % of the weight"_s, page);
    m_phaseContours->setChecked(true);
    m_phaseContours->setToolTip(u"The smallest set of bins holding that fraction of the binned "
                                u"weight, outlined on the bin edges. Shown or hidden without "
                                u"computing again."_s);
    QObject::connect(m_phaseContours, &QCheckBox::toggled, this, [this]() {
        if (m_hasPhase)
            this->drawPhase();
    });
    form->addRow(m_phaseContours);
    m_phaseExport = new QCheckBox(u"Also write the histogram as FITS and CSV in the backend's "
                                  u"Workspace Exports"_s,
                                  page);
    m_phaseExport->setToolTip(u"Off by default: every run would add another pair of files. "
                              u"Ticked, the files are written in the same pass and Save FITS… "
                              u"and Save CSV… copy them to a file here. Not ticked, Save FITS… "
                              u"asks the backend for the FITS once, when you save, and Save "
                              u"CSV… writes the table of the diagram on show."_s);
    form->addRow(m_phaseExport);
    auto *note = new QLabel(u"radius, radial_velocity and the radial Mach number are measured "
                            u"from the centre chosen in the Radial profile tab. Values ≤ 0 on a log axis are dropped "
                            u"and counted."_s,
                            page);
    note->setWordWrap(true);
    note->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    form->addRow(note);
    layout->addLayout(form);
    m_phaseSummary = newSummary(u"Choose two quantities and compute."_s, page);
    layout->addWidget(m_phaseSummary);
    m_phasePlot = newPlot(page);
    layout->addWidget(m_phasePlot, 1);
    return page;
}

void SimulationDiagnosticsDialog::setCentreSources(PointSource pickedPoint,
                                                   TargetSource subfindTarget)
{
    m_pickedPoint = std::move(pickedPoint);
    m_subfindTarget = std::move(subfindTarget);
    this->updateCentreControls();
}

void SimulationDiagnosticsDialog::setGasPhasePreset(const profiles::GasPhasePreset &preset,
                                                    const QString &snapshotName)
{
    m_snapshotName = snapshotName;
    this->setWindowTitle(u"Phase diagram of all gas: %1"_s.arg(snapshotName));
    this->showGasPopulation();
    m_gasDensity->addItem(u"n_H, hydrogen number density [cm⁻³, physical]"_s, u"n_h"_s);
    m_gasDensity->addItem(u"Overdensity ρ / ⟨ρ_b⟩"_s, u"overdensity"_s);
    if (!preset.overdensityAvailable) {
        // Greyed, with the reason in the entry itself and in its tooltip.
        m_gasDensity->setItemText(1, u"Overdensity ρ / ⟨ρ_b⟩ (not available: Ω_b not stated)"_s);
        if (auto *model = qobject_cast<QStandardItemModel *>(m_gasDensity->model())) {
            if (QStandardItem *item = model->item(1)) {
                item->setEnabled(false);
                item->setToolTip(preset.overdensityReason);
            }
        }
        m_gasDensity->setToolTip(preset.overdensityReason);
    }
    m_gasLabel->setVisible(true);
    m_gasRow->setVisible(true);
    m_tabs->setCurrentIndex(2);
    QObject::connect(m_gasApply, &QPushButton::clicked, this,
                     &SimulationDiagnosticsDialog::applyGasPhasePreset);
    // A change of density, not a pick of the one already chosen: no run for nothing.
    QObject::connect(m_gasDensity, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->applyGasPhasePreset(); });
    this->applyGasPhasePreset();
}

void SimulationDiagnosticsDialog::applyGasPhasePreset()
{
    const bool overdensity = m_gasDensity->currentData().toString() == u"overdensity"_s;
    const profiles::PhaseRequest preset = profiles::gasPhaseRequest(m_datasetId, overdensity);
    // Each name is an entry of the pickers when the table has the column.
    const auto select = [](QComboBox *box, const QString &field) {
        int at = box->findData(field);
        if (at < 0)
            at = box->findText(field);
        if (at < 0)
            return false;
        box->setCurrentIndex(at);
        return true;
    };
    if (!select(m_phaseX, preset.x.field) || !select(m_phaseY, preset.y.field)
        || !select(m_phaseWeight, preset.weightField)) {
        m_phaseSummary->setText(u"This table lacks a column the gas preset needs (%1, %2, %3)."_s
                                        .arg(preset.x.field, preset.y.field, preset.weightField));
        return;
    }
    m_phaseXLog->setChecked(preset.x.log);
    m_phaseYLog->setChecked(preset.y.log);
    m_phaseXBins->setValue(preset.x.bins);
    m_phaseYBins->setValue(preset.y.bins);
    this->runKind(Kind::Phase);
}

void SimulationDiagnosticsDialog::changeEvent(QEvent *event)
{
    // The SubFind target is another window's selection: back from there,
    // the label says which target a run would use now.
    if (event->type() == QEvent::ActivationChange && this->isActiveWindow())
        this->updateCentreControls();
    QDialog::changeEvent(event);
}

void SimulationDiagnosticsDialog::updateCentreControls()
{
    if (!m_centreMode)
        return;
    const auto mode = static_cast<profiles::CentreMode>(m_centreMode->currentData().toInt());
    const bool point = mode == profiles::CentreMode::Point;
    // Asked each time, as the label is: the selection may have moved.
    const auto target = mode == profiles::CentreMode::Target && m_subfindTarget
            ? m_subfindTarget()
            : std::nullopt;
    // For a SubFind target the fields show where it is and cannot be typed
    // into (the backend finds the target itself).
    const profiles::PointFieldsState fields = profiles::pointFieldsFor(mode, target);
    for (QDoubleSpinBox *box : { m_pointX.data(), m_pointY.data(), m_pointZ.data() }) {
        if (!box)
            continue;
        box->setEnabled(fields.enabled);
        box->setReadOnly(fields.readOnly);
    }
    if (m_pointX && m_pointY && m_pointZ) {
        if (fields.show) {
            // What the user typed is kept, to give back when Point is chosen again.
            if (!m_showingTarget)
                m_typedPoint = { m_pointX->value(), m_pointY->value(), m_pointZ->value() };
            m_showingTarget = true;
            m_pointX->setValue((*fields.show)[0]);
            m_pointY->setValue((*fields.show)[1]);
            m_pointZ->setValue((*fields.show)[2]);
        } else if (m_showingTarget) {
            // Another centre, or no target to show any more: the typed point again.
            m_showingTarget = false;
            m_pointX->setValue(m_typedPoint[0]);
            m_pointY->setValue(m_typedPoint[1]);
            m_pointZ->setValue(m_typedPoint[2]);
        }
    }
    if (m_usePicked)
        m_usePicked->setEnabled(point && m_pickedPoint);
    if (!m_targetLabel)
        return;
    if (mode != profiles::CentreMode::Target) {
        m_targetLabel->setText(u"-"_s);
        return;
    }
    m_targetLabel->setText(target ? target->label
                                  : u"none: select a group or subhalo in a SubFind catalogue "
                                    u"window of this session"_s);
}

std::optional<profiles::CentreChoice> SimulationDiagnosticsDialog::chosenCentre(QString *why)
{
    profiles::CentreChoice centre;
    centre.mode = static_cast<profiles::CentreMode>(m_centreMode->currentData().toInt());
    if (centre.mode == profiles::CentreMode::Point) {
        centre.point = { m_pointX->value(), m_pointY->value(), m_pointZ->value() };
        centre.label = u"point (%1, %2, %3)"_s.arg(centre.point[0], 0, 'g', 8)
                               .arg(centre.point[1], 0, 'g', 8)
                               .arg(centre.point[2], 0, 'g', 8);
    } else if (centre.mode == profiles::CentreMode::Target) {
        // Asked now, not when the tab was built: the selection may have moved.
        const auto target = m_subfindTarget ? m_subfindTarget() : std::nullopt;
        this->updateCentreControls();
        if (!target) {
            if (why)
                *why = u"No SubFind target is selected in a catalogue window of this session."_s;
            return std::nullopt;
        }
        centre = *target;
    } else {
        centre.label = u"shrinking sphere"_s;
    }
    if (!centre.usable()) {
        if (why)
            *why = u"The centre is not complete."_s;
        return std::nullopt;
    }
    return centre;
}

void SimulationDiagnosticsDialog::updatePopulation()
{
    const QString snapshot = m_snapshotNote.isEmpty() ? QString() : m_snapshotNote + u"\n"_s;
    if (m_filters.empty()) {
        m_population->setText(snapshot + u"Population: complete dataset"_s);
        return;
    }
    QStringList regions;
    for (const BackendTabularFilter &filter : m_filters)
        if (filter.isSpatial() && !filter.name.trimmed().isEmpty())
            regions << filter.name.trimmed();
    QString text = u"Population: %1 applied selection predicate(s), evaluated on the full "
                   u"dataset"_s.arg(m_filters.size());
    if (!regions.isEmpty())
        text += u" (regions: %1)"_s.arg(regions.join(u", "_s));
    m_population->setText(snapshot + text);
}

void SimulationDiagnosticsDialog::showGasPopulation()
{
    m_population->setText(
            (m_snapshotNote.isEmpty() ? QString() : m_snapshotNote + u"\n"_s)
            + u"Population: all the gas particles of %1, read from the snapshot's files"_s.arg(
                      m_snapshotName));
}

SimulationDiagnosticsDialog::~SimulationDiagnosticsDialog()
{
    // Closed while a run is out: its worker cancels the task on the backend
    // and frees its thread.
    if (m_control)
        m_control->requestAbort();
    // A temporary dataset (the Data Hub's ρ–T) goes with its dialog, but only
    // after the worker still using it has returned.
    if (m_ownsDataset)
        closeDatasetInBackground(m_backendUrl, m_backendToken, m_sessionId, m_datasetId,
                                 m_future);
}

void SimulationDiagnosticsDialog::closeDatasetInBackground(const QString &backendUrl,
                                                           const QString &backendToken,
                                                           const QString &sessionId,
                                                           const QString &datasetId,
                                                           QFuture<void> after)
{
    if (datasetId.isEmpty() || visivo::TaskQuitDrain::instance().quitting())
        return;
    (void)QtConcurrent::run([backendUrl, backendToken, sessionId, datasetId, after]() mutable {
        after.waitForFinished();
        BackendClient client(backendUrl, backendToken);
        client.setSessionId(sessionId);
        QString error;
        client.closeDataset(datasetId, error);
    });
}

SimulationDiagnosticsDialog::Kind SimulationDiagnosticsDialog::currentKind() const
{
    switch (m_tabs ? m_tabs->currentIndex() : 0) {
    case 1:
        return Kind::Profile;
    case 2:
        return Kind::Phase;
    case 3:
        return Kind::Totals;
    default:
        return Kind::Histogram;
    }
}

QLabel *SimulationDiagnosticsDialog::summaryOf(Kind kind) const
{
    switch (kind) {
    case Kind::Profile:
        return m_profileSummary;
    case Kind::Phase:
        return m_phaseSummary;
    case Kind::Totals:
        return m_totalsSummary;
    case Kind::Histogram:
        break;
    }
    return m_summary;
}

QCustomPlot *SimulationDiagnosticsDialog::plotOf(Kind kind) const
{
    switch (kind) {
    case Kind::Profile:
        return m_profilePlot;
    case Kind::Phase:
        return m_phasePlot;
    case Kind::Totals:
        return nullptr;   // a table, no plot
    case Kind::Histogram:
        break;
    }
    return m_plot;
}

void SimulationDiagnosticsDialog::showProgress()
{
    if (!m_running || !m_control)
        return;
    const int percent = m_control->currentPercent();
    if (percent >= 0) {
        m_progress->setRange(0, 100);
        m_progress->setValue(percent);
    } else {
        m_progress->setRange(0, 0);
    }
    summaryOf(m_runningKind)->setText(visivo::describeTaskProgress(
            u"Computing over the complete selected population"_s, m_control->currentPhase(),
            m_elapsed.elapsed(), percent));
}

void SimulationDiagnosticsDialog::setFilters(const std::vector<BackendTabularFilter> &filters)
{
    if (visivo::selection::sameFilters(m_filters, filters))
        return;   // the same population: nothing to compute again
    m_filters = filters;
    this->updatePopulation();
    // A result of the old population next to the new population line would
    // be read as the new one's: every result is cleared, and the one under
    // way or on show computed again.
    const bool rerun = m_running || (currentKind() == Kind::Histogram && m_hasHistogram)
            || (currentKind() == Kind::Profile && m_hasProfile)
            || (currentKind() == Kind::Phase && m_hasPhase)
            || (currentKind() == Kind::Totals && m_hasTotals);
    const Kind kind = m_running ? m_runningKind : currentKind();
    this->clearAllResults();
    if (!rerun)
        return;
    if (const std::optional<Job> job = this->buildJob(kind)) {
        this->start(*job);
        return;
    }
    // The run cannot be set up again (its centre is gone, say). The one
    // under way, or queued, was built for the old population: stopped, so
    // its answer is not shown under the new population line.
    if (m_running) {
        const QString why = summaryOf(kind)->text();
        this->cancel();
        summaryOf(kind)->setText(u"Stopped: the selection changed and this computation could "
                                 u"not be set up again. %1"_s.arg(why));
    }
}

void SimulationDiagnosticsDialog::clearResult(Kind kind)
{
    switch (kind) {
    case Kind::Histogram:
        m_hasHistogram = false;
        break;
    case Kind::Profile:
        m_hasProfile = false;
        break;
    case Kind::Phase:
        m_hasPhase = false;
        ++m_phaseGeneration;
        break;
    case Kind::Totals:
        m_hasTotals = false;
        if (m_totalsTable)
            m_totalsTable->setRowCount(0);
        break;
    }
    if (QCustomPlot *plot = plotOf(kind)) {
        plot->clearPlottables();
        plot->clearItems();
        // The phase plot's colour scale and axis titles belong to the map
        // cleared: an empty layout, not a bar for nothing.
        if (kind == Kind::Phase) {
            plot->plotLayout()->clear();
            delete m_phaseMargins;
        }
        plot->replot();
    }
    this->updateSaveButtons();
}

void SimulationDiagnosticsDialog::clearAllResults()
{
    for (Kind kind : { Kind::Histogram, Kind::Profile, Kind::Phase, Kind::Totals })
        this->clearResult(kind);
}

void SimulationDiagnosticsDialog::updateSaveButtons()
{
    this->updateRerunButton();
    const Kind kind = currentKind();
    const bool has = kind == Kind::Histogram ? m_hasHistogram
            : kind == Kind::Profile          ? m_hasProfile
            : kind == Kind::Phase            ? m_hasPhase
                                             : m_hasTotals;
    if (m_saveCsv)
        m_saveCsv->setEnabled(has);
    if (m_savePng)
        m_savePng->setEnabled(has && kind != Kind::Totals);
    if (m_savePdf)
        m_savePdf->setEnabled(has && kind != Kind::Totals);
    // The FITS is the file the run wrote, or one the backend writes now by
    // computing the diagram on show again (not while another run is out).
    if (m_saveFits) {
        const bool written = m_hasPhase && m_phase.exportOf(u"fits"_s).has_value();
        m_saveFits->setEnabled(kind == Kind::Phase && m_hasPhase && !m_running);
        m_saveFits->setVisible(kind == Kind::Phase);
        m_saveFits->setToolTip(
                written ? u"Copy the histogram the backend wrote as FITS (mass per bin, a WCS "
                          u"per axis, the exact bin edges, the snapshot's provenance) to a "
                          u"file."_s
                        : u"Compute this diagram again on the backend with a FITS export (mass "
                          u"per bin, a WCS per axis, the exact bin edges, the snapshot's "
                          u"provenance), kept in its Workspace Exports, and copy it to a "
                          u"file. Asked once: a second Save copies the same file."_s);
    }
}

void SimulationDiagnosticsDialog::updateRerunButton()
{
    if (!m_rerun)
        return;
    const bool has = m_lastJob[static_cast<std::size_t>(currentKind())].has_value();
    m_rerun->setEnabled(has && !m_running && !m_inFlight && !m_findingNewest);
}

void SimulationDiagnosticsDialog::rerunOnNewest()
{
    const Kind kind = currentKind();
    if (!m_lastJob[static_cast<std::size_t>(kind)] || m_running || m_inFlight || m_findingNewest)
        return;
    // The request as it is now: a run started during the lookup does not replace it.
    const Job last = *m_lastJob[static_cast<std::size_t>(kind)];
    // A SubFind target is the row of one snapshot's catalogue: not carried over.
    const std::optional<profiles::CentreChoice> centre =
            kind == Kind::Profile ? std::optional<profiles::CentreChoice>(last.profile.centre)
                                  : last.phase.centre;
    if (kind == Kind::Profile || kind == Kind::Phase) {
        const QString refusal = profiles::rerunRefusal(centre);
        if (!refusal.isEmpty()) {
            summaryOf(kind)->setText(refusal);
            return;
        }
    }

    struct Found
    {
        QString error;
        bool already{ false };
        QString datasetId, sessionId, name, previousName;
    };
    m_findingNewest = true;
    this->updateRerunButton();
    summaryOf(kind)->setText(u"Looking for the newest complete snapshot of the series…"_s);
    // Not a child of the dialog: one closed during the lookup must still close
    // the dataset the worker opened.
    auto *watcher = new QFutureWatcher<Found>();
    const QPointer<SimulationDiagnosticsDialog> self(this);
    const QString url = m_backendUrl, token = m_backendToken, session = m_sessionId;
    QObject::connect(watcher, &QFutureWatcherBase::finished, qApp,
                     [self, watcher, kind, last, url, token, session]() {
        watcher->deleteLater();
        const Found found = watcher->result();
        if (!self) {
            if (!found.datasetId.isEmpty())
                closeDatasetInBackground(url, token,
                                         found.sessionId.isEmpty() ? session : found.sessionId,
                                         found.datasetId);
            return;
        }
        self->m_findingNewest = false;
        self->updateRerunButton();
        if (!found.error.isEmpty()) {
            self->summaryOf(kind)->setText(found.error);
            return;
        }
        if (found.already) {
            self->summaryOf(kind)->setText(
                    u"This is already the newest complete snapshot of the series (%1)."_s.arg(
                            found.name));
            return;
        }
        // The dialog moves to the snapshot it opened: its controls, filters and
        // the last request stay, the dataset they act on is the new one.
        if (self->m_ownsDataset)
            closeDatasetInBackground(self->m_backendUrl, self->m_backendToken, self->m_sessionId,
                                     self->m_datasetId, self->m_future);
        self->m_datasetId = found.datasetId;
        if (!found.sessionId.isEmpty())
            self->m_sessionId = found.sessionId;
        self->m_ownsDataset = true;
        self->m_snapshotName = found.name;
        QString note = u"Snapshot %1, the newest complete of the series (it was %2)."_s.arg(
                found.name, found.previousName);
        const QString centreNote = kind == Kind::Profile
                ? profiles::rerunCentreNote(
                        std::optional<profiles::CentreChoice>(last.profile.centre))
                : kind == Kind::Phase ? profiles::rerunCentreNote(last.phase.centre)
                                      : QString();
        if (!centreNote.isEmpty())
            note += u" "_s + centreNote;
        self->m_snapshotNote = note;
        // What was on show belongs to the snapshot left behind.
        self->clearAllResults();
        if (self->m_gasRow && self->m_gasRow->isVisibleTo(self)) {
            self->setWindowTitle(u"Phase diagram of all gas: %1"_s.arg(found.name));
            self->showGasPopulation();
        } else {
            self->updatePopulation();
        }
        Job again = last;
        again.exportPath.clear();
        again.histogram.datasetId = self->m_datasetId;
        again.profile = profiles::onDataset(again.profile, self->m_datasetId);
        again.phase = profiles::onDataset(again.phase, self->m_datasetId);
        self->start(again);
    });
    watcher->setFuture(QtConcurrent::run(
            [url = m_backendUrl, token = m_backendToken, session = m_sessionId,
             dataset = m_datasetId]() {
                Found found;
                BackendClient client(url, token);
                client.setSessionId(session);
                const BackendPointSeriesResult series = client.requestPointSeries(dataset, true);
                if (!series.valid) {
                    found.error = series.error.isEmpty()
                            ? u"The backend could not list the snapshots of this series."_s
                            : series.error;
                    return found;
                }
                if (series.states.isEmpty()) {
                    found.error = u"This backend does not say whether the snapshots of a series "
                                  u"are complete: update it to run on the newest one."_s;
                    return found;
                }
                const int newest = series.newestComplete;
                if (newest < 0) {
                    found.error = u"No complete snapshot was found in the series."_s;
                    return found;
                }
                const auto labelOf = [&series](int k) {
                    return visivo::snapshot::outputLabel(series.paths.value(k),
                                                         series.numbers.value(k));
                };
                found.name = labelOf(newest);
                found.previousName = labelOf(series.index);
                if (newest == series.index) {
                    found.already = true;
                    return found;
                }
                if (newest < series.index) {
                    found.error = u"The snapshot open (%1) is newer than the newest complete one "
                                  u"(%2): it was still being written when it was opened."_s.arg(
                            found.previousName, found.name);
                    return found;
                }
                // Newer than the open one, but without this particle type (an early
                // output with no stars yet) or one that does not open.
                if (visivo::snapshot::newestOffer(newest, series.index, series.available,
                                                  series.states)
                    != newest) {
                    found.error = u"The newest complete snapshot (%1) cannot be opened with "
                                  u"this particle type."_s.arg(found.name);
                    return found;
                }
                const QString path = series.paths.at(newest);
                const BackendCatalogueInfo opened =
                        client.openCatalogue(path, visivo::catalogueFormatForPath(path));
                if (!opened.valid) {
                    found.error = u"The newest snapshot (%1) could not be opened: %2"_s.arg(
                            found.name, opened.error);
                    return found;
                }
                found.datasetId = opened.datasetId;
                found.sessionId = opened.sessionId;
                return found;
            }));
}

void SimulationDiagnosticsDialog::run()
{
    this->runKind(currentKind());
}

std::optional<SimulationDiagnosticsDialog::Job> SimulationDiagnosticsDialog::buildJob(Kind kind)
{
    Job job;
    job.kind = kind;
    job.filters = m_filters;
    if (kind == Kind::Histogram) {
        if (m_field->currentText().isEmpty())
            return std::nullopt;
        job.histogram.datasetId = m_datasetId;
        job.histogram.field = m_field->currentText();
        job.histogram.weightField = m_weight->currentData().toString();
        job.histogram.bins = m_bins->value();
        job.histogram.filters = m_filters;
        return job;
    }
    if (kind == Kind::Profile) {
        QString why;
        const auto centre = this->chosenCentre(&why);
        if (!centre) {
            m_profileSummary->setText(why);
            return std::nullopt;
        }
        profiles::ProfileRequest &profile = job.profile;
        profile.datasetId = m_datasetId;
        profile.centre = *centre;
        profile.geometry = static_cast<profiles::Geometry>(m_geometry->currentData().toInt());
        const bool axial = profile.geometry == profiles::Geometry::Axial;
        profile.rMin = !axial && m_rMin->value() > 0.0 ? m_rMin->value() : kNaN;
        profile.rMax = m_rMax->value() > 0.0 ? m_rMax->value() : kNaN;
        if (std::isfinite(profile.rMin) && std::isfinite(profile.rMax)
            && profile.rMin >= profile.rMax) {
            m_profileSummary->setText(u"The inner radius must be smaller than the outer one."_s);
            return std::nullopt;
        }
        if (profile.geometry != profiles::Geometry::Spherical && m_useHeight->isChecked()) {
            if (m_zMin->value() >= m_zMax->value()) {
                m_profileSummary->setText(u"The lower height must be below the upper one."_s);
                return std::nullopt;
            }
            profile.zMin = m_zMin->value();
            profile.zMax = m_zMax->value();
        }
        profile.bins = m_profileBins->value();
        const QString axis = m_profileAxis->currentData().toString();
        if (axis == u"x"_s)
            profile.axis = std::array<double, 3>{ 1.0, 0.0, 0.0 };
        else if (axis == u"y"_s)
            profile.axis = std::array<double, 3>{ 0.0, 1.0, 0.0 };
        else if (axis == u"z"_s)
            profile.axis = std::array<double, 3>{ 0.0, 0.0, 1.0 };
        for (int i = 0; i < m_profileColumns->count(); ++i)
            if (m_profileColumns->item(i)->checkState() == Qt::Checked)
                profile.columns << m_profileColumns->item(i)->data(Qt::UserRole).toString();
        return job;
    }
    if (kind == Kind::Totals)
        return job;   // the dataset and the filters are all it needs
    profiles::PhaseRequest &phase = job.phase;
    phase.datasetId = m_datasetId;
    phase.x = { m_phaseX->currentData().toString(), m_phaseXLog->isChecked(), m_phaseXBins->value() };
    phase.y = { m_phaseY->currentData().toString(), m_phaseYLog->isChecked(), m_phaseYBins->value() };
    phase.weightField = m_phaseWeight->currentData().toString();
    if (m_phaseExport->isChecked())
        phase.exportFormats = { u"fits"_s, u"csv"_s };
    if (profiles::needsCentre(phase.x.field) || profiles::needsCentre(phase.y.field)) {
        QString why;
        const auto centre = this->chosenCentre(&why);
        if (!centre) {
            m_phaseSummary->setText(why);
            return std::nullopt;
        }
        phase.centre = *centre;
    }
    return job;
}

void SimulationDiagnosticsDialog::runKind(Kind kind)
{
    // A rerun on the newest snapshot is on its way: a run now would act on the
    // dataset about to be left.
    if (m_findingNewest)
        return;
    // Validated and built now, from the controls as they are: a run that
    // has to wait for the previous one goes out as it was asked.
    const std::optional<Job> job = this->buildJob(kind);
    if (job)
        this->start(*job);
}

void SimulationDiagnosticsDialog::start(const Job &job)
{
    // One request out at a time: a run given up on is dropped first, and
    // this one goes out when its worker has returned.
    if (m_inFlight) {
        if (m_control)
            m_control->requestAbort();
        ++m_runId;   // the old answer is not this one
        if (m_running && m_runningExportOnly)
            this->setPhaseSummary();   // the diagram stays; only the save was dropped
        else if (m_running && m_runningKind != job.kind)
            summaryOf(m_runningKind)->setText(u"Stopped: another computation was started."_s);
        m_rerunQueued = true;
        m_queuedJob = job;
        m_running = true;
        m_runningKind = job.kind;
        m_runningExportOnly = !job.exportPath.isEmpty();
        this->updateSaveButtons();
        m_run->setEnabled(false);
        m_progress->setRange(0, 0);
        m_progress->setVisible(true);
        m_cancel->setVisible(true);
        m_tick->stop();
        summaryOf(job.kind)->setText(u"Waiting for the previous run to stop…"_s);
        return;
    }

    const quint64 runId = ++m_runId;
    m_running = true;
    m_runningKind = job.kind;
    m_runningExportOnly = !job.exportPath.isEmpty();
    // A Save FITS is not a run to repeat on another snapshot.
    if (!m_runningExportOnly)
        m_lastJob[static_cast<std::size_t>(job.kind)] = job;
    m_inFlight = true;
    this->updateSaveButtons();
    m_control = std::make_shared<visivo::BackendTaskControl>();
    m_run->setEnabled(false);
    m_progress->setRange(0, 0);
    m_progress->setVisible(true);
    m_cancel->setVisible(true);
    m_elapsed.start();
    m_tick->start();
    summaryOf(job.kind)->setText(
            m_runningExportOnly ? u"Computing the diagram again to write its FITS…"_s
                                : u"Computing over the complete selected population…"_s);
    auto *watcher = new QFutureWatcher<Outcome>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, runId]() {
        watcher->deleteLater();
        m_inFlight = false;
        if (runId == m_runId) {
            const Outcome outcome = watcher->result();
            this->finishRun();
            if (outcome.exportOnly)
                this->finishExportRun(outcome);
            else
                this->present(outcome);
        } else if (!m_rerunQueued) {
            m_run->setEnabled(true);   // cancelled: free to compute again
        }
        if (m_rerunQueued) {
            m_rerunQueued = false;
            this->start(m_queuedJob);
        }
    });
    m_future = QtConcurrent::run([url = m_backendUrl, token = m_backendToken,
                                  session = m_sessionId, dataset = m_datasetId, job,
                                  control = m_control]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        Outcome outcome;
        outcome.kind = job.kind;
        outcome.phaseAsked = job.phase;
        outcome.phaseFilters = job.filters;
        if (job.kind == Kind::Histogram)
            outcome.histogram =
                    client.catalogueDiagnosticsFollowingTask(job.histogram, control.get());
        else if (job.kind == Kind::Profile)
            outcome.profile =
                    client.catalogueProfileFollowingTask(job.profile, job.filters, control.get());
        else if (job.kind == Kind::Totals)
            outcome.totals = client.catalogueTotalsFollowingTask(dataset, job.filters,
                                                                 control.get());
        else
            outcome.phase = client.cataloguePhaseDiagramFollowingTask(job.phase, job.filters,
                                                                      control.get());
        if (!job.exportPath.isEmpty()) {
            // A Save FITS: the file the backend wrote with this pass goes to
            // the path chosen, on this same worker.
            outcome.exportOnly = true;
            outcome.exportFor = job.exportFor;
            outcome.exportPath = job.exportPath;
            if (outcome.phase.cancelled || control->aborted()) {
                outcome.phase.cancelled = true;
            } else if (!outcome.phase.valid) {
                outcome.exportError = outcome.phase.error;
            } else if (const auto fits = outcome.phase.exportOf(u"fits"_s)) {
                QString error;
                // Written whole or not at all: a cancel, here or during the
                // copy, leaves a file already at the path as it was.
                if (!client.downloadExport(fits->filename, job.exportPath, error,
                                           &control->abortRequested)) {
                    if (control->aborted())
                        outcome.phase.cancelled = true;
                    else
                        outcome.exportError = error.isEmpty()
                                ? u"The file could not be copied from the backend."_s
                                : error;
                }
            } else {
                outcome.exportError = u"The backend wrote no FITS."_s;
            }
        }
        return outcome;
    });
    watcher->setFuture(m_future);
}

void SimulationDiagnosticsDialog::finishRun()
{
    m_running = false;
    m_tick->stop();
    m_progress->setVisible(false);
    m_cancel->setVisible(false);
    // Enabled again once the worker of a cancelled run has returned.
    m_run->setEnabled(!m_inFlight);
    this->updateSaveButtons();
}

void SimulationDiagnosticsDialog::cancel()
{
    if (!m_running)
        return;
    if (m_control)
        m_control->requestAbort();   // the worker sends DELETE to the task
    ++m_runId;                       // and its answer, if one comes, is ignored
    m_rerunQueued = false;
    const Kind kind = m_runningKind;
    const bool exportOnly = m_runningExportOnly;
    this->finishRun();
    if (exportOnly) {
        // Only the save is given up: the diagram on show is still the answer.
        this->setPhaseSummary(u"Cancelled: the FITS was not written."_s);
        return;
    }
    this->clearResult(kind);
    summaryOf(kind)->setText(u"Cancelled."_s);
}

void SimulationDiagnosticsDialog::present(const Outcome &outcome)
{
    switch (outcome.kind) {
    case Kind::Histogram:
        this->presentHistogram(outcome.histogram);
        break;
    case Kind::Profile:
        this->presentProfile(outcome.profile);
        break;
    case Kind::Phase:
        if (outcome.phase.valid) {
            m_phaseAsked = outcome.phaseAsked;
            m_phaseAskedFilters = outcome.phaseFilters;
        }
        this->presentPhase(outcome.phase);
        break;
    case Kind::Totals:
        this->presentTotals(outcome.totals);
        break;
    }
    this->updateSaveButtons();
}

void SimulationDiagnosticsDialog::presentHistogram(const BackendCatalogueDiagnosticsResponse &result)
{
    if (result.cancelled) {
        m_summary->setText(u"Cancelled."_s);
        this->clearResult(Kind::Histogram);
        return;
    }
    if (!result.valid) {
        m_summary->setText(u"Diagnostics failed: %1"_s.arg(result.error));
        this->clearResult(Kind::Histogram);   // what is plotted is not this population's
        return;
    }
    m_histogram = result;
    m_hasHistogram = true;
    QString text = u"%L1 selected rows; %L2 finite. %3 [%4]: min %5, max %6, mean %7, σ %8. %9."_s
            .arg(result.selectedRows).arg(result.finiteRows).arg(result.field)
            .arg(result.fieldUnit).arg(result.minimum, 0, 'g', 6)
            .arg(result.maximum, 0, 'g', 6).arg(result.mean, 0, 'g', 6)
            .arg(result.stddev, 0, 'g', 6).arg(result.weighting);
    if (result.weightedMean)
        text += u" Weighted mean %1; total weight %2 [%3]."_s
                        .arg(*result.weightedMean, 0, 'g', 6)
                        .arg(result.weightSum.value_or(0.0), 0, 'g', 6)
                        .arg(result.weightUnit);
    text += u" Selection: %1."_s.arg(result.selection.join(u" AND "_s));
    m_summary->setText(text);
    m_plot->clearPlottables();
    auto *bars = new QCPBars(m_plot->xAxis, m_plot->yAxis);
    QVector<double> centres, widths;
    centres.reserve(result.counts.size());
    widths.reserve(result.counts.size());
    for (int i = 0; i < result.counts.size(); ++i) {
        centres.append(0.5 * (result.binEdges[i] + result.binEdges[i + 1]));
        widths.append(result.binEdges[i + 1] - result.binEdges[i]);
    }
    bars->setData(centres, result.counts);
    if (!widths.isEmpty())
        bars->setWidth(widths.front());
    bars->setPen(primaryPen(1.0));
    bars->setBrush(QColor(QString::fromLatin1(VisivoTheme::kPrimary())).lighter(125));
    m_plot->xAxis->setLabel(u"%1 [%2]"_s.arg(result.field, result.fieldUnit));
    m_plot->yAxis->setLabel(result.weightField.isEmpty()
                                   ? u"Particle count"_s
                                   : u"Sum of %1 [%2]"_s.arg(result.weightField, result.weightUnit));
    m_plot->rescaleAxes();
    m_plot->replot();
}

void SimulationDiagnosticsDialog::presentProfile(const profiles::ProfileResult &result)
{
    if (result.cancelled) {
        m_profileSummary->setText(u"Cancelled."_s);
        this->clearResult(Kind::Profile);
        return;
    }
    if (!result.valid) {
        m_profileSummary->setText(u"Profile failed: %1"_s.arg(result.error));
        this->clearResult(Kind::Profile);
        return;
    }
    m_profile = result;
    m_hasProfile = true;
    const QString lengthUnit = profiles::unitOf(result.units, u"radius"_s);
    const bool spherical = result.geometry == profiles::Geometry::Spherical;
    const bool axial = result.geometry == profiles::Geometry::Axial;
    QString text = u"%L1 selected particles; centre %2 (%3, %4, %5)"_s
                           .arg(result.selectedRows)
                           .arg(result.centreMode)
                           .arg(result.centre[0], 0, 'g', 8)
                           .arg(result.centre[1], 0, 'g', 8)
                           .arg(result.centre[2], 0, 'g', 8);
    if (!lengthUnit.isEmpty())
        text += u" [%1]"_s.arg(lengthUnit);
    if (!spherical)
        text += u"; axis %1 (%2)"_s.arg(profiles::vectorText(result.axisVector), result.axisFrom);
    text += u"; %1 %2 from %3 to %4"_s.arg(result.rMid.size())
                    .arg(spherical ? u"shells in r"_s : axial ? u"slabs in z"_s : u"annuli in R"_s)
                    .arg(result.rMin, 0, 'g', 5)
                    .arg(result.rMax, 0, 'g', 5);
    if (result.geometry == profiles::Geometry::Cylindrical)
        text += std::isfinite(result.zMin)
                ? u" within the slab %1 ≤ z < %2"_s.arg(result.zMin, 0, 'g', 5)
                          .arg(result.zMax, 0, 'g', 5)
                : u" over the whole selection along the axis"_s;
    if (axial && std::isfinite(result.rLimit))
        text += u" within R < %1"_s.arg(result.rLimit, 0, 'g', 5);
    if (std::isfinite(result.completeRadius))
        text += u", complete out to %1 from the centre (incomplete bins, hollow, reach past the "
                u"selection or half the box)"_s.arg(result.completeRadius, 0, 'g', 5);
    if (axial)
        text += u". %L1 below z_min, %L2 above z_max"_s.arg(result.insideRMinCount)
                        .arg(result.outsideRMaxCount);
    else
        text += u". %L1 inside r_min, %L2 outside r_max"_s.arg(result.insideRMinCount)
                        .arg(result.outsideRMaxCount);
    if (!spherical && result.outsideRegionCount > 0)
        text += axial ? u", %L1 at R ≥ the limit"_s.arg(result.outsideRegionCount)
                      : u", %L1 outside the slab"_s.arg(result.outsideRegionCount);
    text += u"."_s;
    if (!spherical && result.density.isEmpty())
        text += axial ? u" No volume density without a radius limit."_s
                      : u" No volume density without a slab."_s;
    if (result.velocity.present) {
        text += u" Velocities are peculiar (no Hubble flow), relative to the centre velocity %1;"
                u" %2 %3."_s
                        .arg(profiles::vectorText(result.velocity.centreVelocity),
                             spherical ? u"polar axis"_s : u"components about the axis"_s,
                             profiles::vectorText(result.velocity.axis));
    }
    text += u" Values in the table's units as it states them (comoving and /h where the run "
            u"uses them); the CSV gives the factors to physical units."_s;
    const QString note = result.provenance.value(u"code_units_note"_s).toString();
    m_profileSummary->setToolTip(note);
    m_profileSummary->setText(text);

    const QString previous = m_profileShow->currentData().toString();
    const QSignalBlocker blocker(m_profileShow);
    m_profileShow->clear();
    if (result.geometry == profiles::Geometry::Cylindrical)
        m_profileShow->addItem(u"Surface density"_s, u"surface_density"_s);
    if (axial)
        m_profileShow->addItem(u"Linear density"_s, u"linear_density"_s);
    if (!result.density.isEmpty())
        m_profileShow->addItem(u"Density"_s, u"density"_s);
    m_profileShow->addItem(u"Enclosed mass"_s, u"enclosed_mass"_s);
    for (const profiles::ColumnProfile &c : result.columns)
        m_profileShow->addItem(u"%1 (median, 16–84%)"_s.arg(profiles::derivedLabel(c.name)), u"column:"_s + c.name);
    if (result.velocity.present && result.velocity.cylindricalComponents) {
        m_profileShow->addItem(u"Velocity dispersion σ_R, σ_φ, σ_z"_s, u"sigma_cyl"_s);
        m_profileShow->addItem(u"Mean velocity v_R, v_φ, v_z"_s, u"mean_cyl"_s);
    } else if (result.velocity.present) {
        m_profileShow->addItem(u"Velocity dispersion σ_r, σ_θ, σ_φ"_s, u"sigma"_s);
        m_profileShow->addItem(u"Anisotropy β"_s, u"beta"_s);
    }
    const int keep = m_profileShow->findData(previous);
    m_profileShow->setCurrentIndex(keep >= 0 ? keep : 0);
    this->plotProfile();
}

void SimulationDiagnosticsDialog::plotProfile()
{
    QCustomPlot *plot = m_profilePlot;
    if (!plot)
        return;
    plot->clearPlottables();
    plot->clearItems();
    if (!m_hasProfile) {
        plot->replot();
        return;
    }
    const profiles::ProfileResult &r = m_profile;
    const QString show = m_profileShow->currentData().toString();
    const bool axial = r.geometry == profiles::Geometry::Axial;
    const QString binName = axial ? u"z"_s
            : r.geometry == profiles::Geometry::Cylindrical ? u"R"_s
                                                            : u"r"_s;
    plot->xAxis->setLabel(profiles::axisTitle(binName, profiles::binUnit(r)));
    // Slabs in z are linear and signed: no log axis there.
    if (axial) {
        plot->xAxis->setScaleType(QCPAxis::stLinear);
        plot->xAxis->setTicker(QSharedPointer<QCPAxisTicker>::create());
    } else {
        plot->xAxis->setScaleType(QCPAxis::stLogarithmic);
        plot->xAxis->setTicker(QSharedPointer<QCPAxisTickerLog>::create());
    }

    // Complete shells drawn solid, the outer ones past the selection hollow:
    // their density is missing the volume outside it.
    const auto addCurve = [&](const QVector<double> &y, const QColor &colour,
                              const QString &name) {
        QVector<double> xs, ys, xo, yo;
        for (qsizetype i = 0; i < r.rMid.size() && i < y.size(); ++i) {
            if (!std::isfinite(y[i]))
                continue;
            const bool complete = i < r.complete.size() && r.complete[i];
            (complete ? xs : xo).append(r.rMid[i]);
            (complete ? ys : yo).append(y[i]);
        }
        auto *solid = plot->addGraph();
        solid->setName(name);
        solid->setData(xs, ys);
        solid->setPen(QPen(colour, 1.6));
        solid->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, 5));
        if (!xo.isEmpty()) {
            auto *open = plot->addGraph();
            open->setName(name + u" (incomplete)"_s);
            open->setData(xo, yo);
            open->setPen(QPen(colour, 1.0, Qt::DashLine));
            open->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, colour,
                                                  Qt::NoBrush, 5));
        }
    };
    const QColor primary(QString::fromLatin1(VisivoTheme::kPrimary()));
    bool logY = true;
    QString yTitle;
    if (show == u"density"_s) {
        addCurve(r.density, primary, u"density"_s);
        yTitle = profiles::axisTitle(u"ρ"_s, profiles::unitOf(r.units, u"density"_s));
    } else if (show == u"surface_density"_s) {
        addCurve(r.surfaceDensity, primary, u"Σ"_s);
        yTitle = profiles::axisTitle(u"Σ"_s, profiles::unitOf(r.units, u"surface_density"_s));
    } else if (show == u"linear_density"_s) {
        addCurve(r.linearDensity, primary, u"λ"_s);
        yTitle = profiles::axisTitle(u"λ = dM/dz"_s,
                                     profiles::unitOf(r.units, u"linear_density"_s));
    } else if (show == u"enclosed_mass"_s) {
        const QString name = u"M(<%1)"_s.arg(binName);
        addCurve(r.enclosedMass, primary, name);
        yTitle = profiles::axisTitle(name, profiles::unitOf(r.units, u"mass"_s));
    } else if (show == u"sigma"_s) {
        addCurve(r.velocity.sigmaR, primary, u"σ_r"_s);
        addCurve(r.velocity.sigmaTheta, QColor(230, 140, 40), u"σ_θ"_s);
        addCurve(r.velocity.sigmaPhi, QColor(90, 180, 90), u"σ_φ"_s);
        yTitle = profiles::axisTitle(u"σ, peculiar"_s, profiles::unitOf(r.units, u"velocity"_s));
        logY = false;
    } else if (show == u"sigma_cyl"_s) {
        addCurve(r.velocity.sigmaCylindricalR, primary, u"σ_R"_s);
        addCurve(r.velocity.sigmaPhi, QColor(230, 140, 40), u"σ_φ"_s);
        addCurve(r.velocity.sigmaZ, QColor(90, 180, 90), u"σ_z"_s);
        yTitle = profiles::axisTitle(u"σ, peculiar"_s, profiles::unitOf(r.units, u"velocity"_s));
        logY = false;
    } else if (show == u"mean_cyl"_s) {
        addCurve(r.velocity.meanCylindricalRadial, primary, u"v_R"_s);
        addCurve(r.velocity.meanAzimuthal, QColor(230, 140, 40), u"v_φ"_s);
        addCurve(r.velocity.meanVertical, QColor(90, 180, 90), u"v_z"_s);
        yTitle = profiles::axisTitle(u"mean velocity, peculiar"_s,
                                     profiles::unitOf(r.units, u"velocity"_s));
        logY = false;
    } else if (show == u"beta"_s) {
        addCurve(r.velocity.beta, primary, u"β"_s);
        yTitle = u"β = 1 − (σ_θ² + σ_φ²) / 2σ_r²"_s;
        logY = false;
    } else if (show.startsWith(u"column:"_s)) {
        const QString name = show.mid(7);
        for (const profiles::ColumnProfile &c : r.columns) {
            if (c.name != name)
                continue;
            addCurve(c.median, primary, u"median"_s);
            addCurve(c.p16, primary.lighter(140), u"16th percentile"_s);
            addCurve(c.p84, primary.lighter(140), u"84th percentile"_s);
            yTitle = profiles::axisTitle(
                    name == u"radial_velocity"_s ? u"radial velocity, peculiar"_s
                                                 : profiles::derivedLabel(name),
                    profiles::unitOf(r.units, name));
            // Log only for a positive quantity spanning decades.
            double lo = std::numeric_limits<double>::infinity(), hi = 0.0;
            for (double v : c.median)
                if (std::isfinite(v)) {
                    lo = std::min(lo, v);
                    hi = std::max(hi, v);
                }
            logY = lo > 0.0 && hi / lo > 100.0;
        }
    }
    plot->yAxis->setLabel(yTitle);
    if (logY) {
        plot->yAxis->setScaleType(QCPAxis::stLogarithmic);
        plot->yAxis->setTicker(QSharedPointer<QCPAxisTickerLog>::create());
    } else {
        plot->yAxis->setScaleType(QCPAxis::stLinear);
        plot->yAxis->setTicker(QSharedPointer<QCPAxisTicker>::create());
    }
    plot->legend->setVisible(plot->graphCount() > 1);
    plot->rescaleAxes();
    plot->replot();
}

void SimulationDiagnosticsDialog::presentPhase(const profiles::PhaseResult &result)
{
    if (result.cancelled) {
        m_phaseSummary->setText(u"Cancelled."_s);
        this->clearResult(Kind::Phase);
        return;
    }
    if (!result.valid) {
        m_phaseSummary->setText(u"Phase diagram failed: %1"_s.arg(result.error));
        this->clearResult(Kind::Phase);
        return;
    }
    m_phase = result;
    m_hasPhase = true;
    ++m_phaseGeneration;
    m_phaseClosure = profiles::closureText(result, !m_phaseAsked.weightField.isEmpty());
    if (profiles::closureGap(result) != 0)
        m_phaseClosure += u" The totals do not close: %L1 rows unaccounted for."_s.arg(
                profiles::closureGap(result));
    this->setPhaseSummary();
    this->drawPhase();
}

void SimulationDiagnosticsDialog::setPhaseSummary(const QString &extra)
{
    m_phaseSummary->setText(extra.isEmpty() ? m_phaseClosure : m_phaseClosure + u" "_s + extra);
}

void SimulationDiagnosticsDialog::drawPhase()
{
    const profiles::PhaseResult &result = m_phase;
    QCustomPlot *plot = m_phasePlot;
    plot->clearPlottables();
    plot->clearItems();
    plot->plotLayout()->clear();
    delete m_phaseMargins;
    auto *rect = new QCPAxisRect(plot);
    plot->plotLayout()->addElement(0, 0, rect);
    const qsizetype nx = result.xEdges.size() - 1;
    const qsizetype ny = result.yEdges.size() - 1;
    const bool xLog = m_phaseAsked.x.log;
    const bool yLog = m_phaseAsked.y.log;
    // On a log axis the edges are uniform in log10: the map is drawn there
    // and the axis says so. The map's range is that of the cell centres.
    const auto coord = [](double v, bool log) { return log ? std::log10(v) : v; };
    const auto centre = [&coord](const QVector<double> &edges, qsizetype i, bool log) {
        return 0.5 * (coord(edges[i], log) + coord(edges[i + 1], log));
    };
    auto *map = new QCPColorMap(rect->axis(QCPAxis::atBottom), rect->axis(QCPAxis::atLeft));
    map->data()->setSize(int(nx), int(ny));
    map->data()->setRange(QCPRange(centre(result.xEdges, 0, xLog), centre(result.xEdges, nx - 1, xLog)),
                          QCPRange(centre(result.yEdges, 0, yLog), centre(result.yEdges, ny - 1, yLog)));
    // Phase diagrams span decades: shown as log10 of the weight (or count),
    // with empty bins blank. A mass is in M_sun per bin when the backend gives
    // the factor to it (the stored unit is a code one).
    const bool weighted = !m_phaseAsked.weightField.isEmpty();
    const auto &values = weighted ? result.weights : result.counts;
    const double factor = weighted ? result.weightFactor : 1.0;
    for (qsizetype i = 0; i < nx; ++i)
        for (qsizetype j = 0; j < ny; ++j) {
            const double v = values[i][j] * factor;
            map->data()->setCell(int(i), int(j), v > 0.0 ? std::log10(v) : kNaN);
        }
    map->setInterpolate(false);
    auto *scale = new QCPColorScale(plot);
    plot->plotLayout()->addElement(0, 1, scale);
    scale->setType(QCPAxis::atRight);
    map->setColorScale(scale);
    map->setGradient(QCPColorGradient::gpThermal);
    map->rescaleDataRange(true);
    scale->axis()->setLabel(profiles::colourBarTitle(result, m_phaseAsked.weightField));
    m_phaseMargins = new QCPMarginGroup(plot);
    rect->setMarginGroup(QCP::msBottom | QCP::msTop, m_phaseMargins);
    scale->setMarginGroup(QCP::msBottom | QCP::msTop, m_phaseMargins);
    rect->axis(QCPAxis::atBottom)->setLabel(
            (xLog ? u"log10 "_s : QString())
            + profiles::phaseAxisTitle(m_phaseAsked.x.field, result.xUnit));
    rect->axis(QCPAxis::atLeft)->setLabel(
            (yLog ? u"log10 "_s : QString())
            + profiles::phaseAxisTitle(m_phaseAsked.y.field, result.yUnit));
    // The whole of the first and last bins, not the half the centres span.
    rect->axis(QCPAxis::atBottom)->setRange(coord(result.xEdges.first(), xLog),
                                            coord(result.xEdges.last(), xLog));
    rect->axis(QCPAxis::atLeft)->setRange(coord(result.yEdges.first(), yLog),
                                          coord(result.yEdges.last(), yLog));

    // Text over the map, kept by every export of the figure: the h and a the
    // conversions used, and what each contour outlines.
    const auto caption = [plot, rect](const QString &text, Qt::Alignment align, double x, double y,
                                      const QColor &ink, const QColor &back) {
        auto *item = new QCPItemText(plot);
        item->setClipAxisRect(rect);
        item->setClipToAxisRect(true);   // a long caption stops at the map, not the colour bar
        item->position->setType(QCPItemPosition::ptAxisRectRatio);
        item->position->setAxisRect(rect);
        item->setPositionAlignment(align);
        item->position->setCoords(x, y);
        item->setText(text);
        item->setColor(ink);
        item->setBrush(QBrush(back));
        item->setPadding(QMargins(4, 2, 4, 2));
        QFont font = item->font();
        font.setPointSizeF(std::max(7.0, font.pointSizeF() - 1.0));
        item->setFont(font);
    };
    const QString note = profiles::conversionNote(result.provenance);
    if (!note.isEmpty())
        caption(note, Qt::AlignLeft | Qt::AlignTop, 0.01, 0.01, QColor(20, 20, 20),
                QColor(255, 255, 255, 215));
    // Contours are of the weights (the level is in their unit), so of a weighted map.
    if (weighted && m_phaseContours->isChecked()) {
        static const QColor inks[] = { QColor(0, 229, 255), QColor(118, 255, 3),
                                       QColor(255, 64, 255) };
        // The unit the colour bar names: physical when the backend gives the factor.
        const QString unit = profiles::unitDisplay(
                result.weightPhysicalUnit.isEmpty() ? result.weightUnit : result.weightPhysicalUnit);
        int k = 0;
        for (const profiles::PhaseContour &c : result.contours) {
            const QColor ink = inks[k % 3];
            // On the edges of the outlined bins.
            for (const QVector<QPointF> &path : profiles::contourPaths(result.weights, c.level)) {
                QVector<double> xs, ys;
                for (const QPointF &p : path) {
                    xs << coord(result.xEdges.value(int(p.x())), xLog);
                    ys << coord(result.yEdges.value(int(p.y())), yLog);
                }
                auto *curve = new QCPCurve(rect->axis(QCPAxis::atBottom),
                                           rect->axis(QCPAxis::atLeft));
                curve->removeFromLegend();
                curve->setData(xs, ys);
                curve->setPen(QPen(ink, 1.6));
            }
            const QString label = u"%1: bins ≥ %2%3"_s.arg(
                    profiles::contourLabel(c, m_phaseAsked.weightField),
                    QString::number(c.level * factor, 'g', 3),
                    unit.isEmpty() ? QString() : u" "_s + unit);
            caption(label, Qt::AlignRight | Qt::AlignTop, 0.99, 0.01 + 0.07 * k, ink,
                    QColor(20, 20, 20, 190));
            ++k;
        }
    }
    plot->replot();
}

void SimulationDiagnosticsDialog::presentTotals(const profiles::TotalsResult &result)
{
    if (result.cancelled) {
        m_totalsSummary->setText(u"Cancelled."_s);
        this->clearResult(Kind::Totals);
        return;
    }
    if (!result.valid) {
        m_totalsSummary->setText(u"Totals failed: %1"_s.arg(result.error));
        this->clearResult(Kind::Totals);
        return;
    }
    m_totals = result;
    m_hasTotals = true;
    QString text = u"%L1 selected particles: %L2 with a mass, %L3 of them with velocities, %L4 "
                   u"with an internal energy."_s
                           .arg(result.selectedRows)
                           .arg(result.withMass)
                           .arg(result.withVelocity)
                           .arg(result.withEnergy);
    text += u" Velocities are peculiar, in the simulation frame; the centre-of-mass velocity "
            u"and its frame use the particles with velocities. A value that cannot be made "
            u"physical is left empty with the reason."_s;
    m_totalsSummary->setText(text);
    m_totalsTable->setRowCount(int(result.quantities.size()));
    for (int i = 0; i < result.quantities.size(); ++i) {
        const profiles::TotalsQuantity &q = result.quantities[i];
        const auto withUnit = [](const QVector<double> &v, const QString &unit) {
            const QString number = profiles::componentsText(v);
            return number.isEmpty() || unit.isEmpty() ? number : u"%1 %2"_s.arg(number, unit);
        };
        auto *name = new QTableWidgetItem(profiles::totalsLabel(q.name));
        name->setToolTip(q.name);
        m_totalsTable->setItem(i, 0, name);
        m_totalsTable->setItem(i, 1, new QTableWidgetItem(
                q.value.isEmpty() ? u"—"_s : withUnit(q.value, q.unit)));
        m_totalsTable->setItem(i, 2, new QTableWidgetItem(
                q.hasStored ? withUnit(q.storedValue, q.storedUnit) : u"—"_s));
        auto *note = new QTableWidgetItem(q.reason);
        note->setToolTip(q.reason);
        m_totalsTable->setItem(i, 3, note);
    }
    m_totalsTable->resizeRowsToContents();
}

void SimulationDiagnosticsDialog::savePng()
{
    const Kind kind = currentKind();
    if (kind == Kind::Totals)
        return;   // a table: Save CSV
    const QString name = kind == Kind::Histogram ? u"selection-diagnostics.png"_s
            : kind == Kind::Profile             ? u"profile.png"_s
                                                : this->defaultFigureName(u"png"_s);
    const QString path = QFileDialog::getSaveFileName(this, u"Save diagnostics plot"_s, name,
                                                      u"PNG image (*.png)"_s);
    if (!path.isEmpty() && plotOf(kind))
        plotOf(kind)->savePng(path, 1600, 1000, 1.0, -1);
}

QString SimulationDiagnosticsDialog::defaultFigureName(const QString &suffix) const
{
    // The preset's figure is named for the snapshot and the axes it shows.
    if (!m_snapshotName.isEmpty() && m_hasPhase) {
        QString stem = u"%1_phase_%2_%3"_s.arg(m_snapshotName, m_phaseAsked.x.field,
                                                m_phaseAsked.y.field);
        stem.replace(QRegularExpression(u"[^A-Za-z0-9._-]+"_s), u"_"_s);
        return stem + u"."_s + suffix;
    }
    return u"phase-diagram."_s + suffix;
}

void SimulationDiagnosticsDialog::savePdf()
{
    const Kind kind = currentKind();
    if (!plotOf(kind))
        return;   // a table: Save CSV
    const QString name = kind == Kind::Histogram ? u"selection-diagnostics.pdf"_s
            : kind == Kind::Profile             ? u"profile.pdf"_s
                                                : this->defaultFigureName(u"pdf"_s);
    const QString path = QFileDialog::getSaveFileName(this, u"Save diagnostics plot"_s, name,
                                                      u"PDF document (*.pdf)"_s);
    // The plot is looked up again: the picker is modal, and a run can have
    // redrawn the diagram meanwhile.
    QCustomPlot *plot = plotOf(kind);
    if (path.isEmpty() || !plot)
        return;
    // Vectors: the axes, text and contours stay sharp at any size.
    if (!plot->savePdf(path, 0, 0, QCP::epNoCosmetic, u"VisIVO Visual Analytics"_s,
                       this->windowTitle()))
        QMessageBox::warning(this, u"Save diagnostics"_s,
                             u"The PDF could not be written to %1."_s.arg(path));
}

void SimulationDiagnosticsDialog::saveFits()
{
    if (!m_hasPhase || m_running)
        return;
    // Everything the save needs is copied before the picker: it is modal, and
    // a result that arrives meanwhile replaces m_phase and its export list.
    const std::optional<profiles::PhaseExport> written = m_phase.exportOf(u"fits"_s);
    const profiles::PhaseRequest asked = m_phaseAsked;
    const std::vector<BackendTabularFilter> filters = m_phaseAskedFilters;
    const quint64 generation = m_phaseGeneration;
    const QString path = QFileDialog::getSaveFileName(
            this, u"Save the histogram as FITS"_s,
            written ? written->filename : this->defaultFigureName(u"fits"_s),
            u"FITS image (*.fits)"_s);
    if (path.isEmpty())
        return;
    if (written) {
        this->downloadExport(written->filename, path);
        return;
    }
    // The run did not ask for the export: the same request goes out again,
    // with a FITS export and nothing else, and the file is copied when it is
    // written. Progress and Cancel are the run's own.
    Job job;
    job.kind = Kind::Phase;
    job.filters = filters;
    job.phase = profiles::phaseRequestForExport(asked, u"fits"_s);
    job.exportPath = path;
    job.exportFor = generation;
    this->start(job);
}

void SimulationDiagnosticsDialog::finishExportRun(const Outcome &outcome)
{
    this->setPhaseSummary();
    if (outcome.phase.cancelled) {
        this->setPhaseSummary(u"Cancelled: the FITS was not written."_s);
        return;
    }
    if (!outcome.exportError.isEmpty()) {
        // After the finished handler has returned: the box runs a nested loop,
        // and the dialog may be gone when it ends.
        QTimer::singleShot(0, this, [this, error = outcome.exportError]() {
            QMessageBox::warning(this, u"Save diagnostics"_s,
                                 u"The FITS could not be saved: %1"_s.arg(error));
        });
        return;
    }
    // The diagram on show is the one asked for again: it now lists the file,
    // so a second Save copies it instead of computing once more.
    if (m_hasPhase && outcome.exportFor == m_phaseGeneration && !m_phase.exportOf(u"fits"_s))
        m_phase.exports += outcome.phase.exports;
    this->updateSaveButtons();
    this->setPhaseSummary(u"Saved %1 (the FITS is also kept in the backend's Workspace "
                          u"Exports)."_s.arg(outcome.exportPath));
}

void SimulationDiagnosticsDialog::downloadExport(const QString &workspaceFilename,
                                                 const QString &localPath)
{
    // Streamed from the backend's Workspace Exports, so it works for a remote
    // one too; on a worker, as a remote copy takes a while.
    auto *watcher = new QFutureWatcher<QString>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this,
                     [this, watcher, localPath]() {
                         watcher->deleteLater();
                         const QString error = watcher->result();
                         if (error.isEmpty())
                             this->setPhaseSummary(u"Saved %1."_s.arg(localPath));
                         else
                             QMessageBox::warning(this, u"Save diagnostics"_s, error);
                     });
    watcher->setFuture(QtConcurrent::run([url = m_backendUrl, token = m_backendToken,
                                          session = m_sessionId, workspaceFilename,
                                          localPath]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        QString error;
        if (!client.downloadExport(workspaceFilename, localPath, error))
            return error.isEmpty() ? u"The file could not be copied from the backend."_s : error;
        return QString();
    }));
}

void SimulationDiagnosticsDialog::saveCsv()
{
    const Kind kind = currentKind();
    const QString name = kind == Kind::Histogram ? u"selection-diagnostics.csv"_s
            : kind == Kind::Profile             ? u"profile.csv"_s
            : kind == Kind::Totals              ? u"selection-totals.csv"_s
                                                : this->defaultFigureName(u"csv"_s);
    const QString path = QFileDialog::getSaveFileName(this, u"Save diagnostics table"_s, name,
                                                      u"CSV table (*.csv)"_s);
    if (path.isEmpty())
        return;
    // A run that asked for the exports has the backend's CSV (non-empty bins,
    // exact edges, contour levels, provenance): that file, not a second form.
    if (kind == Kind::Phase && m_hasPhase) {
        if (const std::optional<profiles::PhaseExport> csv = m_phase.exportOf(u"csv"_s)) {
            this->downloadExport(csv->filename, path);
            return;
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, u"Save diagnostics"_s, file.errorString());
        return;
    }
    QTextStream out(&file);
    if (kind == Kind::Profile) {
        out << profiles::profileCsv(m_profile);
        return;
    }
    if (kind == Kind::Phase) {
        out << profiles::phaseCsv(m_phase, !m_phaseAsked.weightField.isEmpty());
        return;
    }
    if (kind == Kind::Totals) {
        out << profiles::totalsCsv(m_totals);
        return;
    }
    out << "# field," << m_histogram.field << '\n';
    out << "# field_unit," << m_histogram.fieldUnit << '\n';
    out << "# weighting," << m_histogram.weighting << '\n';
    out << "# selection," << m_histogram.selection.join(" AND ") << '\n';
    out << "bin_low,bin_high,count\n";
    for (int i = 0; i < m_histogram.counts.size(); ++i)
        out << QString::number(m_histogram.binEdges[i], 'g', 17) << ','
            << QString::number(m_histogram.binEdges[i + 1], 'g', 17) << ','
            << QString::number(m_histogram.counts[i], 'g', 17) << '\n';
}

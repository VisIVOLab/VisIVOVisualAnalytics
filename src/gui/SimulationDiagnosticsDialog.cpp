#include "SimulationDiagnosticsDialog.h"
#include "PlotColourBar.h"
#include "ToolParamBlock.h"

#include "CatalogueFormat.h"
#include "CatalogueSelectionState.h"
#include "WindowPlacement.h"
#include "app/BackendTaskFollow.h"
#include "app/SnapshotState.h"
#include "app/DatasetRelease.h"
#include "app/SelectionStatistics.h"
#include "app/TaskQuitDrain.h"

#include "WheelToScrollArea.h"
#include "qcustomplot.h"
#include "ResultPlotRow.h"
#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDynamicPropertyChangeEvent>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFile>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QRegularExpression>
#include <QScrollArea>
#include <QPushButton>
#include <QSpinBox>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QHeaderView>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace profiles = visivo::profiles;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// A tab's page in a scroll area: what the page asks for (a form, a summary and a plot of
/// 300 px) is the page's, not the dialog's minimum, so the window can be as small as the
/// screen needs and the buttons below the tabs stay in sight.
QScrollArea *scrolling(QWidget *page)
{
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(page);
    // The page is the tab's own background, as before.
    area->viewport()->setAutoFillBackground(false);
    return area;
}

/// The form of a parameters half, laid out as ToolParamBlock lays its rows: a field too
/// wide for "label | field" goes under its label rather than past the Inspector's edge.
QFormLayout *newParamForm(QWidget *host)
{
    auto *form = new QFormLayout(host);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(4);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    return form;
}

/// The name of a diagnostic, in the block's choice and the result window's title.
QString kindLabel(SimulationDiagnosticsDialog::Kind kind)
{
    using Kind = SimulationDiagnosticsDialog::Kind;
    switch (kind) {
    case Kind::Histogram:
        return u"Histogram"_s;
    case Kind::Profile:
        return u"Radial profile"_s;
    case Kind::Phase:
        return u"Phase diagram"_s;
    case Kind::Totals:
        return u"Totals"_s;
    case Kind::Star:
        return u"Star formation"_s;
    }
    return {};
}

QCustomPlot *newPlot(QWidget *parent)
{
    auto *plot = new QCustomPlot(parent);
    plot->setMinimumHeight(300);
    visivo::wheel::forwardWheelToScrollArea(plot);   // the page scrolls under the pointer (#1027)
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

/// Why the unit selected cannot be used for a run centred on @p centre, empty when it can.
QString radiusUnitRefusal(const QString &unit, const profiles::CentreChoice &centre,
                          const QJsonObject &component)
{
    for (const profiles::RadiusUnitChoice &choice : profiles::radiusUnitChoices(
                 centre.mode,
                 centre.mode == profiles::CentreMode::Target
                         ? std::optional<profiles::CentreChoice>(centre)
                         : std::nullopt,
                 component))
        if (choice.unit == unit && !choice.available())
            return choice.unavailableReason;
    return {};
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
    const auto addPage = [this](Kind kind, const Page &page, const QString &title) {
        auto *host = new QWidget;
        auto *layout = new QVBoxLayout(host);
        if (page.params) {
            layout->addWidget(page.params);
            m_params[static_cast<std::size_t>(kind)] = page.params;
        }
        layout->addWidget(page.result, 1);
        m_tabs->addTab(scrolling(host), title);
    };
    addPage(Kind::Histogram, this->buildHistogramTab(numericFields), kindLabel(Kind::Histogram));
    addPage(Kind::Profile, this->buildProfileTab(numericFields), u"Profile"_s);
    addPage(Kind::Phase, this->buildPhaseTab(numericFields), kindLabel(Kind::Phase));
    addPage(Kind::Totals, this->buildTotalsTab(), kindLabel(Kind::Totals));
    addPage(Kind::Star, this->buildStarTab(), kindLabel(Kind::Star));
    outer->addWidget(m_tabs, 1);

    // Compute, Run again, Cancel and the progress: one block that stays under the
    // tabs in the dialog and goes with the parameters to the Inspector when detached.
    // A grid, so it fits the Inspector's width too.
    m_runBar = new QWidget(this);
    auto *runRow = new QGridLayout(m_runBar);
    runRow->setContentsMargins(0, 0, 0, 0);
    m_run = VisivoTheme::makePrimaryButton(u"Compute"_s, m_runBar);
    m_run->setToolTip(u"Compute the current tab over the complete selected population."_s);
    QObject::connect(m_run, &QPushButton::clicked, this, &SimulationDiagnosticsDialog::run);
    // Enter in a field computes with what was typed there (not the first auto-default
    // button Qt would pick, which can be the gas preset's and resets the axes).
    m_run->setDefault(true);
    runRow->addWidget(m_run, 0, 0);
    // Passes over every particle of a large snapshot take minutes: a backend
    // task, whose progress the bar shows and which Cancel stops.
    m_cancel = VisivoTheme::makeSecondaryButton(u"Cancel"_s, m_runBar);
    m_cancel->setVisible(false);
    QObject::connect(m_cancel, &QPushButton::clicked, this, &SimulationDiagnosticsDialog::cancel);
    runRow->addWidget(m_cancel, 0, 1);
    // A running simulation writes new snapshots (#601): the same check, on the newest one.
    m_rerun = VisivoTheme::makeSecondaryButton(u"Run again on newest snapshot"_s, m_runBar);
    m_rerun->setToolTip(
            u"Run the last computation of this tab again, unchanged, on the newest complete "
            u"snapshot of this simulation's series: same fields, weights, centre mode and "
            u"binning. The snapshot is opened on the backend and this window then works on it."_s);
    QObject::connect(m_rerun, &QPushButton::clicked, this,
                     &SimulationDiagnosticsDialog::rerunOnNewest);
    runRow->addWidget(m_rerun, 1, 0, 1, 2);
    m_progress = new QProgressBar(m_runBar);
    m_progress->setRange(0, 0);
    m_progress->setTextVisible(false);
    m_progress->setVisible(false);
    runRow->addWidget(m_progress, 2, 0, 1, 2);
    outer->addWidget(m_runBar);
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
    m_closeButton = buttons->button(QDialogButtonBox::Close);
    outer->addWidget(buttons);
    QObject::connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) {
        this->updateSaveButtons();
        this->showParametersOfCurrent();
    });
    this->updateSaveButtons();
}

SimulationDiagnosticsDialog::Page
SimulationDiagnosticsDialog::buildHistogramTab(const QStringList &numericFields)
{
    auto *params = new QWidget(this);
    auto *form = newParamForm(params);
    m_field = new QComboBox(params);
    m_field->addItems(numericFields);
    m_weight = new QComboBox(params);
    m_weight->addItem(u"None (particle count)"_s, QString());
    for (const QString &field : numericFields)
        m_weight->addItem(field, field);
    m_bins = new QSpinBox(params);
    m_bins->setRange(4, 512);
    m_bins->setValue(64);
    form->addRow(u"Quantity"_s, m_field);
    form->addRow(u"Weight"_s, m_weight);
    form->addRow(u"Bins"_s, m_bins);
    auto *result = new QWidget(this);
    auto *layout = new QVBoxLayout(result);
    layout->setContentsMargins(0, 0, 0, 0);
    m_summary = newSummary(u"Choose a quantity and compute."_s, result);
    layout->addWidget(m_summary);
    m_plot = newPlot(result);
    m_plot->xAxis->setLabel(u"Quantity"_s);
    m_plot->yAxis->setLabel(u"Count"_s);
    layout->addWidget(m_plot, 1);
    return { params, result };
}

SimulationDiagnosticsDialog::Page
SimulationDiagnosticsDialog::buildProfileTab(const QStringList &numericFields)
{
    // Every control of the form below is a child of the parameters half; the result half
    // (the "Show" choice, summary and plot) is made after it.
    auto *page = new QWidget(this);
    auto *form = newParamForm(page);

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

    // One above the other: three six-decimal boxes side by side do not fit the Inspector.
    auto *pointRow = new QWidget(page);
    auto *pointLayout = new QVBoxLayout(pointRow);
    pointLayout->setContentsMargins(0, 0, 0, 0);
    pointLayout->setSpacing(4);
    m_pointX = coordinateBox(pointRow);
    m_pointY = coordinateBox(pointRow);
    m_pointZ = coordinateBox(pointRow);
    m_pointX->setPrefix(u"x  "_s);
    m_pointY->setPrefix(u"y  "_s);
    m_pointZ->setPrefix(u"z  "_s);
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

    // What the radii above (and the plot and the CSV) are measured in (#597).
    m_radiusUnit = new QComboBox(page);
    m_radiusUnit->setToolTip(
            u"Table units: the table's own length unit (a Gadget snapshot's comoving kpc/h). "
            u"Physical kpc: through the snapshot's a and h. R_200 / R_500: units of the radius "
            u"of the SubFind target, read from its catalogue row. The plot and the CSV state "
            u"the radii in this unit; the CSV also keeps the table's."_s);
    form->addRow(u"Radius in"_s, m_radiusUnit);
    m_radiusReason = newSummary(QString(), page);
    m_radiusReason->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    m_radiusReason->setVisible(false);
    form->addRow(m_radiusReason);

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

    auto *result = new QWidget(this);
    auto *layout = new QVBoxLayout(result);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *showRow = new QHBoxLayout;
    showRow->addWidget(new QLabel(u"Show"_s, result));
    m_profileShow = new QComboBox(result);
    showRow->addWidget(m_profileShow, 1);
    layout->addLayout(showRow);
    QObject::connect(m_profileShow, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->plotProfile(); });

    m_profileSummary = newSummary(u"Choose a centre and compute."_s, result);
    layout->addWidget(m_profileSummary);
    m_profilePlot = newPlot(result);
    layout->addWidget(m_profilePlot, 1);

    QObject::connect(m_centreMode, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->updateCentreControls(); });
    QObject::connect(m_geometry, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->updateGeometryControls(); });
    QObject::connect(m_radiusUnit, &QComboBox::currentIndexChanged, this,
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
    return { page, result };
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
        const QString tip = u"Radii in the unit chosen under Radius in. Automatic: from the larger "
                            u"of the smallest distance and r_max/1000, out to the largest "
                            u"distance, half the box, or the edge of a box or sphere selection."_s;
        m_rMin->setToolTip(tip);
        m_rMax->setToolTip(tip);
        m_binsLabel->setText(u"Shells (log)"_s);
        m_profileBins->setToolTip(u"Logarithmically spaced shells."_s);
    }
    // The unit the radii are typed in.
    const QString unit = m_radiusUnit ? m_radiusUnit->currentData().toString() : QString();
    const QString suffix = unit == u"kpc"_s    ? u" kpc"_s
            : unit == u"r200"_s ? u" R₂₀₀"_s
            : unit == u"r500"_s ? u" R₅₀₀"_s
                                : QString();
    for (QDoubleSpinBox *box : { m_rMin.data(), m_rMax.data(), m_zMin.data(), m_zMax.data() })
        if (box)
            box->setSuffix(suffix);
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

SimulationDiagnosticsDialog::Page SimulationDiagnosticsDialog::buildTotalsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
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
    return { nullptr, page };   // the totals take no parameter
}

SimulationDiagnosticsDialog::Page
SimulationDiagnosticsDialog::buildPhaseTab(const QStringList &numericFields)
{
    auto *page = new QWidget(this);
    auto *form = newParamForm(page);
    const QStringList axes = profiles::phaseAxisFields(numericFields);
    // The quantity on one row, its scale and bins on the next: with the combo too they do
    // not fit the Inspector's width.
    const auto axisRows = [&](const QString &name, QPointer<QComboBox> &field,
                              QPointer<QCheckBox> &log, QPointer<QSpinBox> &bins,
                              int preferred) {
        field = new QComboBox(page);
        for (const QString &axis : axes)
            field->addItem(profiles::derivedLabel(axis), axis);
        if (preferred < field->count())
            field->setCurrentIndex(preferred);
        form->addRow(name, field);
        auto *row = new QWidget(page);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        log = new QCheckBox(u"log"_s, row);
        log->setChecked(true);
        bins = new QSpinBox(row);
        bins->setRange(4, 512);
        bins->setValue(64);
        bins->setPrefix(u"bins "_s);
        rowLayout->addWidget(log);
        rowLayout->addWidget(bins, 1);
        form->addRow(row);
    };
    axisRows(u"x"_s, m_phaseX, m_phaseXLog, m_phaseXBins, 0);
    axisRows(u"y"_s, m_phaseY, m_phaseYLog, m_phaseYBins, 1);
    m_phaseWeight = new QComboBox(page);
    m_phaseWeight->addItem(u"None (particle count)"_s, QString());
    for (const QString &field : numericFields)
        m_phaseWeight->addItem(field, field);
    form->addRow(u"Weight"_s, m_phaseWeight);
    // The gas preset's own row (#594), shown by setGasPhasePreset() only.
    m_gasRow = new QWidget(page);
    auto *gasLayout = new QVBoxLayout(m_gasRow);
    gasLayout->setContentsMargins(0, 0, 0, 0);
    m_gasDensity = new QComboBox(m_gasRow);
    gasLayout->addWidget(m_gasDensity);
    m_gasApply = new QPushButton(u"Gas ρ–T of all gas"_s, m_gasRow);
    m_gasApply->setAutoDefault(false);   // Enter is Compute's (see m_run)
    m_gasApply->setToolTip(u"Density against temperature, weighted by mass, both axes "
                           u"logarithmic: sets the axes above to the preset and computes."_s);
    gasLayout->addWidget(m_gasApply);
    m_gasRow->setVisible(false);
    // Label and field are hidden together: a row's label is a widget of its own.
    m_gasLabel = new QLabel(u"Density"_s, page);
    m_gasLabel->setVisible(false);
    form->addRow(m_gasLabel, m_gasRow);
    // Short: a check box does not wrap, and the Inspector is 320 px wide.
    m_phaseContours = new QCheckBox(u"Mass-fraction contours"_s, page);
    m_phaseContours->setChecked(true);
    m_phaseContours->setToolTip(u"Contours enclosing 50, 90 and 99 % of the weight: the "
                                u"smallest set of bins holding that fraction of the binned "
                                u"weight, outlined on the bin edges. Shown or hidden without "
                                u"computing again."_s);
    QObject::connect(m_phaseContours, &QCheckBox::toggled, this, [this]() {
        if (m_hasPhase)
            this->drawPhase();
    });
    form->addRow(m_phaseContours);
    m_phaseExport = new QCheckBox(u"Also write FITS and CSV"_s, page);
    m_phaseExport->setToolTip(u"Also write the histogram as FITS and CSV in the backend's "
                              u"Workspace Exports. Off by default: every run would add another "
                              u"pair of files. "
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
    auto *result = new QWidget(this);
    auto *layout = new QVBoxLayout(result);
    layout->setContentsMargins(0, 0, 0, 0);
    m_phaseSummary = newSummary(u"Choose two quantities and compute."_s, result);
    layout->addWidget(m_phaseSummary);
    m_phasePlot = newPlot(result);
    layout->addWidget(m_phasePlot, 1);
    // The phase diagram's colour bar is the one bar of every viewer, beside the plot.
    m_phaseBar = new PlotColourBar(m_phasePlot);
    m_phaseBar->setBackground(Qt::white);
    return { page, result };
}

ToolParamBlock *SimulationDiagnosticsDialog::detachParameters(const QVector<Kind> &offered)
{
    if (m_detached || offered.isEmpty())
        return m_block;
    m_detached = true;
    // A block of the Inspector (the card and field sizing of every other tool there).
    // Parentless: the Inspector re-homes it, and the dialog deletes it with itself.
    m_block = new ToolParamBlock;
    m_block->installEventFilter(this);
    if (offered.size() > 1) {
        m_kindChoice = new QComboBox(m_block);
        for (Kind kind : offered)
            m_kindChoice->addItem(kindLabel(kind), static_cast<int>(kind));
        m_block->addRow(u"Diagnostic"_s, m_kindChoice);
        QObject::connect(m_kindChoice, &QComboBox::currentIndexChanged, this, [this](int) {
            if (m_kindChoice && m_tabs)
                m_tabs->setCurrentIndex(m_kindChoice->currentData().toInt());
        });
    }
    // The totals have no control: the block says so instead of showing nothing.
    if (!m_params[static_cast<std::size_t>(Kind::Totals)]) {
        auto *note = newSummary(u"The totals take no parameter: Compute gives the mass, "
                                u"centre-of-mass velocity, momentum and energies of the "
                                u"complete selected population."_s,
                                m_block);
        note->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
        m_params[static_cast<std::size_t>(Kind::Totals)] = note;
    }
    // Moved, not rebuilt: the controls and every connection on them are the ones the
    // dialog's tabs had.
    auto *host = new QWidget(m_block);
    auto *hostLayout = new QVBoxLayout(host);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    for (const QPointer<QWidget> &half : m_params) {
        if (!half)
            continue;
        half->setParent(host);
        hostLayout->addWidget(half);
    }
    m_block->addWidget(host);
    m_run->setDefault(false);
    for (QPushButton *button : { m_run.data(), m_rerun.data(), m_cancel.data() })
        button->setAutoDefault(false);   // the Inspector has no default button
    m_runBar->setParent(m_block);
    m_block->addWidget(m_runBar);
    m_runBar->show();

    // The window is the result alone now: the tabs are its pages, chosen from the block.
    if (QTabBar *bar = m_tabs->findChild<QTabBar *>())
        bar->hide();
    this->setAttribute(Qt::WA_DeleteOnClose, false);
    m_tabs->setCurrentIndex(static_cast<int>(offered.first()));
    this->showParametersOfCurrent();
    this->updateResultTitle();
    return m_block;
}

ToolParamBlock *SimulationDiagnosticsDialog::parametersBlock() const
{
    return m_block;
}

ToolParamBlock *SimulationDiagnosticsDialog::claimParameters()
{
    if (m_detached) {
        this->setAttribute(Qt::WA_DeleteOnClose, false);
        // The tool is on: the tab's X puts the result away (the next run, or its Session Data
        // row, brings it back) rather than deleting what the tool still drives.
        this->setProperty(ResultPlotRow::kParkOnCloseProperty, true);
    }
    return m_block;
}

bool SimulationDiagnosticsDialog::releaseParameters()
{
    if (!m_detached)
        return true;
    this->setProperty(ResultPlotRow::kParkOnCloseProperty, false);   // the tool is off: X deletes
    // The Cancel button and the progress bar are in the block, which leaves the screen with
    // the tool: a run still out is given up, as when the result window is closed on it.
    if (m_running)
        this->cancel();
    // The block comes back under this dialog, hidden: the Inspector it was in may close
    // (the SubFind window of an object tool, while this dialog is the gas window's), and a
    // run under way still needs the buttons and the progress bar that are in it.
    if (m_block) {
        m_block->hide();
        m_block->setParent(this);
    }
    // A result still on show stays until the user closes it; an unseen window has
    // nothing to keep (a run under way is cancelled with it, by the destructor).
    // A tab of the row counts as on show even when another tab is in front, or it is put away.
    if (this->isVisible() || this->hostedInRow()) {
        this->setAttribute(Qt::WA_DeleteOnClose, true);
        return true;
    }
    this->deleteLater();
    return false;
}

bool SimulationDiagnosticsDialog::hostedInRow() const
{
    return property(ResultPlotRow::kHostedProperty).toBool();
}

bool SimulationDiagnosticsDialog::event(QEvent *event)
{
    if (event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName()
                == ResultPlotRow::kHostedProperty
        && this->hostedInRow()) {
        // The tab's X closes it; the Close button of the window has no place in a row.
        if (m_closeButton)
            m_closeButton->hide();
        this->setSizeGripEnabled(false);
    }
    return QDialog::event(event);
}

void SimulationDiagnosticsDialog::done(int result)
{
    if (this->hostedInRow())
        return;   // Escape or Enter in a tab: the row closes tabs, not the dialog
    QDialog::done(result);
}

void SimulationDiagnosticsDialog::showResults()
{
    if (m_resultHost) {
        m_resultHost(this);
        return;
    }
    if (this->isVisible()) {
        this->raise();
        return;
    }
    this->show();
    this->raise();
    this->activateWindow();
}

void SimulationDiagnosticsDialog::refreshCentreControls()
{
    this->updateCentreControls();
    this->updateStarCentreControls();
}

void SimulationDiagnosticsDialog::showParametersOfCurrent()
{
    if (!m_detached)
        return;
    const Kind kind = currentKind();
    for (std::size_t i = 0; i < m_params.size(); ++i)
        if (m_params[i])
            m_params[i]->setVisible(i == static_cast<std::size_t>(kind));
    if (m_kindChoice) {
        const int at = m_kindChoice->findData(static_cast<int>(kind));
        if (at >= 0 && at != m_kindChoice->currentIndex()) {
            const QSignalBlocker blocker(m_kindChoice);
            m_kindChoice->setCurrentIndex(at);
        }
    }
    this->updateResultTitle();
}

void SimulationDiagnosticsDialog::updateResultTitle()
{
    if (!m_detached || m_presetTitle)
        return;
    this->setWindowTitle(u"Selection diagnostics: %1"_s.arg(kindLabel(currentKind()).toLower()));
}

bool SimulationDiagnosticsDialog::eventFilter(QObject *watched, QEvent *event)
{
    // The SubFind target and the picked particle are other windows' selections: the
    // block in the Inspector reads them again when it is shown, or its window is
    // brought back to the front.
    if (watched == m_block
        && (event->type() == QEvent::Show || event->type() == QEvent::WindowActivate))
        this->refreshCentreControls();
    return QDialog::eventFilter(watched, event);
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
    m_presetTitle = true;
    this->setWindowTitle(u"Phase diagram of all gas: %1"_s.arg(snapshotName));
    this->showGasPopulation();
    m_gasDensity->addItem(u"n_H, hydrogen number density [cm⁻³, physical]"_s, u"n_h"_s);
    m_gasDensity->addItem(u"Overdensity ρ / ⟨ρ_b⟩"_s, u"overdensity"_s);
    m_gasDensity->addItem(u"ρ in code units against the stored temperature, particle count"_s,
                          u"group_reference"_s);
    if (auto *model = qobject_cast<QStandardItemModel *>(m_gasDensity->model())) {
        if (QStandardItem *item = model->item(2)) {
            item->setToolTip(u"The simulation group's diagram: the Density block as stored, the "
                             u"run's own temperature block (not derived from the internal "
                             u"energy), one count per particle, 500 bins over the data range."_s);
            if (!preset.storedTemperatureAvailable) {
                item->setEnabled(false);
                item->setText(u"ρ in code units against the stored temperature (no TEMP block)"_s);
            }
        }
    }
    if (!preset.derivedAvailable) {
        // Only the stored-temperature diagram can be drawn (the run has no internal energy or no
        // mass): the derived choices are greyed with the reason, and the dialog opens on the stored
        // one.
        if (auto *model = qobject_cast<QStandardItemModel *>(m_gasDensity->model())) {
            for (int row : { 0, 1 })
                if (QStandardItem *item = model->item(row)) {
                    item->setEnabled(false);
                    item->setToolTip(preset.derivedUnavailableReason);
                }
        }
        m_gasDensity->setItemText(
                0, u"n_H (not available: %1)"_s.arg(preset.derivedUnavailableReason));
        m_gasDensity->setItemText(1, u"Overdensity ρ / ⟨ρ_b⟩ (not available)"_s);
        m_gasDensity->setToolTip(preset.derivedUnavailableReason);
        m_gasDensity->setCurrentIndex(2);
    } else if (!preset.overdensityAvailable) {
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
    const QString density = m_gasDensity->currentData().toString();
    const bool overdensity = density == u"overdensity"_s;
    const profiles::PhaseRequest preset = density == u"group_reference"_s
            ? profiles::gasPhaseReferenceRequest(m_datasetId)
            : profiles::gasPhaseRequest(m_datasetId, overdensity);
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
    if (event->type() == QEvent::ActivationChange && this->isActiveWindow()) {
        this->updateCentreControls();
        this->updateStarCentreControls();
    }
    QDialog::changeEvent(event);
}

void SimulationDiagnosticsDialog::updateCentreControls()
{
    if (!m_centreMode)
        return;
    this->updateRadiusUnitChoices();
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
    return this->centreFrom(
            static_cast<profiles::CentreMode>(m_centreMode->currentData().toInt()),
            { m_pointX->value(), m_pointY->value(), m_pointZ->value() }, why);
}

std::optional<profiles::CentreChoice> SimulationDiagnosticsDialog::centreFrom(
        profiles::CentreMode mode, const std::array<double, 3> &point, QString *why)
{
    profiles::CentreChoice centre;
    centre.mode = mode;
    if (centre.mode == profiles::CentreMode::Point) {
        centre.point = point;
        centre.label = u"point (%1, %2, %3)"_s.arg(centre.point[0], 0, 'g', 8)
                               .arg(centre.point[1], 0, 'g', 8)
                               .arg(centre.point[2], 0, 'g', 8);
    } else if (centre.mode == profiles::CentreMode::Target) {
        // Asked now, not when the tab was built: the selection may have moved.
        const auto target = m_subfindTarget ? m_subfindTarget() : std::nullopt;
        this->updateCentreControls();
        this->updateStarCentreControls();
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
    // The other particle type a star formation run opened, and one a worker still out
    // returns after this dialog is gone (nobody would keep it).
    if (m_inFlight && !visivo::TaskQuitDrain::instance().quitting()) {
        m_future.then([url = m_backendUrl, token = m_backendToken, session = m_sessionId](
                              const Outcome &outcome) {
            if (outcome.openedSibling.isEmpty())
                return;
            BackendClient client(url, token);
            client.setSessionId(session);
            QString error;
            client.closeDataset(outcome.openedSibling, error);
        });
    }
    this->closeSibling();
    // The block is parked in an Inspector, not a child of this window: it goes with the
    // controller it drives.
    delete m_block;
}

void SimulationDiagnosticsDialog::closeDatasetInBackground(const QString &backendUrl,
                                                           const QString &backendToken,
                                                           const QString &sessionId,
                                                           const QString &datasetId,
                                                           QFuture<void> after)
{
    visivo::closeDatasetInBackground(backendUrl, backendToken, sessionId, datasetId, after);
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
    case 4:
        return Kind::Star;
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
    case Kind::Star:
        return m_starSummary;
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
    case Kind::Star:
        return m_starPlot;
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
    // The star formation reads the gas and the stars inside an aperture whatever the window's
    // filters are: it is neither cleared nor run again by them.
    const bool starRunning = m_running && m_runningKind == Kind::Star;
    const bool rerun = (m_running && !starRunning)
            || (currentKind() == Kind::Histogram && m_hasHistogram)
            || (currentKind() == Kind::Profile && m_hasProfile)
            || (currentKind() == Kind::Phase && m_hasPhase)
            || (currentKind() == Kind::Totals && m_hasTotals);
    const Kind kind = m_running && !starRunning ? m_runningKind : currentKind();
    for (Kind other : { Kind::Histogram, Kind::Profile, Kind::Phase, Kind::Totals })
        this->clearResult(other);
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
    case Kind::Star:
        m_hasStar = false;
        ++m_starGeneration;
        break;
    }
    if (QCustomPlot *plot = plotOf(kind)) {
        plot->clearPlottables();
        plot->clearItems();
        // The phase plot's colour bar and axis titles belong to the map
        // cleared: an empty layout, not a bar for nothing.
        if (kind == Kind::Phase) {
            plot->plotLayout()->clear();
            delete m_phaseMargins;
            if (m_phaseBar)
                m_phaseBar->follow(nullptr);
        }
        plot->replot();
    }
    this->updateSaveButtons();
}

void SimulationDiagnosticsDialog::clearAllResults()
{
    for (Kind kind : { Kind::Histogram, Kind::Profile, Kind::Phase, Kind::Totals, Kind::Star })
        this->clearResult(kind);
}

void SimulationDiagnosticsDialog::updateSaveButtons()
{
    this->updateRerunButton();
    const Kind kind = currentKind();
    const bool has = kind == Kind::Histogram ? m_hasHistogram
            : kind == Kind::Profile          ? m_hasProfile
            : kind == Kind::Phase            ? m_hasPhase
            : kind == Kind::Star             ? m_hasStar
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
        const bool star = kind == Kind::Star;
        const bool written = star ? m_hasStar && m_star.exportOf(u"fits"_s).has_value()
                                  : m_hasPhase && m_phase.exportOf(u"fits"_s).has_value();
        m_saveFits->setEnabled(star ? m_hasStar && m_star.history.present && !m_running
                                    : kind == Kind::Phase && m_hasPhase && !m_running);
        m_saveFits->setVisible(kind == Kind::Phase || star);
        m_saveFits->setToolTip(
                star ? (written ? u"Copy the history the backend wrote as FITS (mass formed and "
                                  u"SFR per bin of lookback and cosmic time, the centre, "
                                  u"aperture, cosmology and definitions in the header) to a "
                                  u"file."_s
                                : u"Compute the history again on the backend with a FITS export "
                                  u"(the centre, aperture, cosmology and definitions in the "
                                  u"header), kept in its Workspace Exports, and copy it to a "
                                  u"file. Asked once: a second Save copies the same file."_s)
                     :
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
    const Kind kind = currentKind();
    // The star formation is of one object of one snapshot: a SubFind target is not carried
    // to another output, and the other particle type would have to be found again.
    const bool has = m_lastJob[static_cast<std::size_t>(kind)].has_value() && kind != Kind::Star;
    m_rerun->setEnabled(has && !m_running && !m_inFlight && !m_findingNewest);
}

void SimulationDiagnosticsDialog::rerunOnNewest()
{
    const Kind kind = currentKind();
    if (!m_lastJob[static_cast<std::size_t>(kind)] || m_running || m_inFlight || m_findingNewest)
        return;
    if (m_detached)
        this->showResults();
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
        QString path, format;
        QJsonObject component;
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
        // The other particle type belongs to the snapshot left behind, as do the windows that
        // held it: the star formation is asked of the new one's own files.
        self->closeSibling();
        self->m_siblingSource = nullptr;
        self->m_snapshotPath = found.path;
        self->m_snapshotFormat = found.format;
        self->m_snapshotComponent = found.component;
        self->updateStarControls();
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
                found.path = opened.path.isEmpty() ? path : opened.path;
                found.format = opened.format;
                found.component = opened.component;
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
        job.histogram.percentiles = visivo::selection::defaultPercentiles();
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
        const QString unitRefusal = radiusUnitRefusal(m_radiusUnit->currentData().toString(),
                                                      *centre, m_snapshotComponent);
        if (!unitRefusal.isEmpty()) {
            m_profileSummary->setText(unitRefusal);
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
        // The range above is in this unit; the R_200 / R_500 of it is the target row's.
        if (m_radiusUnit->currentData().toString() != u"table"_s)
            profile.radiusUnit = m_radiusUnit->currentData().toString();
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
    if (kind == Kind::Star)
        return this->buildStarJob();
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
    if (m_detached)
        this->showResults();   // the answer, or why there is none, is read here
    // Validated and built now, from the controls as they are: a run that
    // has to wait for the previous one goes out as it was asked.
    const std::optional<Job> job = this->buildJob(kind);
    if (job)
        this->start(*job);
}

void SimulationDiagnosticsDialog::start(const Job &job)
{
    // Which SubFind object this run is for (none for another centre). It becomes the
    // object of the result on show only when the run's result is accepted, so a run
    // dropped for another one never labels the result of an earlier run.
    if ((job.kind == Kind::Profile || job.kind == Kind::Star) && job.exportPath.isEmpty())
        (job.kind == Kind::Star ? m_pendingStarObject : m_pendingProfileObject) =
                profiles::ObjectIdentity::of(job.kind == Kind::Star ? job.star.centre
                                                                    : job.profile.centre);
    // One request out at a time: a run given up on is dropped first, and
    // this one goes out when its worker has returned.
    if (m_inFlight) {
        if (m_control)
            m_control->requestAbort();
        ++m_runId;   // the old answer is not this one
        if (m_running && m_runningExportOnly) {
            // The result stays; only the save was dropped.
            if (m_runningKind == Kind::Star)
                this->setStarSummary();
            else
                this->setPhaseSummary();
        }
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
            m_runningExportOnly ? u"Computing again to write the FITS…"_s
            : job.kind == Kind::Star ? u"Reading the gas and the stars of the aperture…"_s
                                     : u"Computing over the complete selected population…"_s);
    auto *watcher = new QFutureWatcher<Outcome>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, runId]() {
        watcher->deleteLater();
        m_inFlight = false;
        const Outcome outcome = watcher->result();
        // A dataset the run opened is this dialog's whichever answer is shown.
        if (!outcome.openedSibling.isEmpty()) {
            // Not when the dialog moved to another snapshot meanwhile: it is that one's.
            if (outcome.ownDataset == m_datasetId)
                this->adoptSibling(outcome.openedSibling);
            else
                closeDatasetInBackground(m_backendUrl, m_backendToken, m_sessionId,
                                         outcome.openedSibling);
        }
        if (runId == m_runId) {
            this->finishRun();
            if (outcome.exportOnly)
                this->finishExportRun(outcome);
            else
                this->present(outcome);
        } else if (!m_rerunQueued) {
            m_run->setEnabled(true);   // cancelled: free to compute again
            // The run was given up on and nothing took its place: its line says so, also
            // when the label was emptied meanwhile (a tab cleared by a new population).
            if (!m_running && summaryOf(outcome.kind)->text().isEmpty())
                summaryOf(outcome.kind)->setText(u"Cancelled."_s);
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
        outcome.starAsked = job.star;
        if (job.kind == Kind::Histogram) {
            outcome.histogram =
                    client.catalogueDiagnosticsFollowingTask(job.histogram, control.get());
        } else if (job.kind == Kind::Profile) {
            outcome.profile =
                    client.catalogueProfileFollowingTask(job.profile, job.filters, control.get());
        } else if (job.kind == Kind::Totals) {
            outcome.totals = client.catalogueTotalsFollowingTask(dataset, job.filters,
                                                                 control.get());
        } else if (job.kind == Kind::Star) {
            profiles::StarFormationRequest request = job.star;
            outcome.ownDataset = dataset;
            // The other particle type of the snapshot, when no window of the session
            // holds it: opened by the backend where it is, and kept by the dialog. A run
            // asked again (Save FITS) already has both.
            QString opened;
            const bool ownIsGas = request.gasDatasetId == dataset;
            QString &missing = ownIsGas ? request.starDatasetId : request.gasDatasetId;
            if (!request.gasDatasetId.isEmpty() && !request.starDatasetId.isEmpty()) {
                // both known
            } else if (!job.siblingDatasetId.isEmpty()) {
                missing = job.siblingDatasetId;
            } else {
                const BackendCatalogueInfo info = client.openCatalogue(
                        job.siblingPath, visivo::catalogueFormatForPath(job.siblingPath));
                if (!info.valid) {
                    outcome.star.error = u"The %1 of this snapshot could not be opened on the "
                                         u"backend: %2"_s.arg(ownIsGas ? u"stars"_s : u"gas"_s,
                                                              info.error);
                } else if (!info.sessionId.isEmpty() && info.sessionId != session) {
                    // Two tables of two sessions cannot be asked together.
                    BackendClient other(url, token);
                    other.setSessionId(info.sessionId);
                    QString closeError;
                    other.closeDataset(info.datasetId, closeError);
                    outcome.star.error = u"The %1 of this snapshot opened in another backend "
                                         u"session than this dialog's table: open it from its "
                                         u"own window first."_s.arg(ownIsGas ? u"stars"_s
                                                                             : u"gas"_s);
                } else {
                    opened = info.datasetId;
                    missing = opened;
                }
            }
            if (outcome.star.error.isEmpty())
                outcome.star = client.starFormationFollowingTask(request, control.get());
            outcome.starAsked = request;
            if (!opened.isEmpty()) {
                if (control->aborted() || outcome.star.cancelled) {
                    // Given up on (Cancel, or the dialog closed): nobody will keep it.
                    QString closeError;
                    client.closeDataset(opened, closeError);
                } else {
                    outcome.openedSibling = opened;
                }
            }
        } else {
            outcome.phase = client.cataloguePhaseDiagramFollowingTask(job.phase, job.filters,
                                                                      control.get());
        }
        if (!job.exportPath.isEmpty()) {
            // A Save FITS: the file the backend wrote with this pass goes to
            // the path chosen, on this same worker.
            const bool star = job.kind == Kind::Star;
            outcome.exportOnly = true;
            outcome.exportFor = job.exportFor;
            outcome.exportPath = job.exportPath;
            bool &cancelled = star ? outcome.star.cancelled : outcome.phase.cancelled;
            const bool valid = star ? outcome.star.valid : outcome.phase.valid;
            const QString runError = star ? outcome.star.error : outcome.phase.error;
            const std::optional<profiles::PhaseExport> fits =
                    star ? outcome.star.exportOf(u"fits"_s) : outcome.phase.exportOf(u"fits"_s);
            if (cancelled || control->aborted()) {
                cancelled = true;
            } else if (!valid) {
                outcome.exportError = runError;
            } else if (fits) {
                QString error;
                // Written whole or not at all: a cancel, here or during the
                // copy, leaves a file already at the path as it was.
                if (!client.downloadExport(fits->filename, job.exportPath, error,
                                           &control->abortRequested)) {
                    if (control->aborted())
                        cancelled = true;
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
        if (kind == Kind::Star)
            this->setStarSummary(u"Cancelled: the FITS was not written."_s);
        else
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
        // Only an accepted result takes the object of the run that made it.
        if (outcome.profile.valid)
            m_profileObject = m_pendingProfileObject;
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
    case Kind::Star:
        if (outcome.star.valid) {
            m_starAsked = outcome.starAsked;
            m_starObject = m_pendingStarObject;
        }
        this->presentStar(outcome.star);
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
    m_summary->setText(visivo::selection::statisticsText(result));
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
    const QString tableUnit = profiles::unitOf(result.units, u"radius"_s);
    // The lengths of the line below are in the unit the plot is in when one was asked for;
    // the centre is a position of the table.
    const bool scaled = result.radiusAxis.present && std::isfinite(result.radiusAxis.factor);
    const double f = scaled ? result.radiusAxis.factor : 1.0;
    const QString lengthUnit = scaled ? result.radiusAxis.unit : tableUnit;
    const bool spherical = result.geometry == profiles::Geometry::Spherical;
    const bool axial = result.geometry == profiles::Geometry::Axial;
    QString text = u"%L1 selected particles; centre %2 (%3, %4, %5)"_s
                           .arg(result.selectedRows)
                           .arg(result.centreMode)
                           .arg(result.centre[0], 0, 'g', 8)
                           .arg(result.centre[1], 0, 'g', 8)
                           .arg(result.centre[2], 0, 'g', 8);
    if (!tableUnit.isEmpty())
        text += u" [%1]"_s.arg(tableUnit);
    if (!spherical)
        text += u"; axis %1 (%2)"_s.arg(profiles::vectorText(result.axisVector), result.axisFrom);
    text += u"; %1 %2 from %3 to %4"_s.arg(result.rMid.size())
                    .arg(spherical ? u"shells in r"_s : axial ? u"slabs in z"_s : u"annuli in R"_s)
                    .arg(result.rMin * f, 0, 'g', 5)
                    .arg(result.rMax * f, 0, 'g', 5);
    if (!lengthUnit.isEmpty())
        text += u" [%1]"_s.arg(lengthUnit);
    if (result.geometry == profiles::Geometry::Cylindrical)
        text += std::isfinite(result.zMin)
                ? u" within the slab %1 ≤ z < %2"_s.arg(result.zMin * f, 0, 'g', 5)
                          .arg(result.zMax * f, 0, 'g', 5)
                : u" over the whole selection along the axis"_s;
    if (axial && std::isfinite(result.rLimit))
        text += u" within R < %1"_s.arg(result.rLimit * f, 0, 'g', 5);
    if (std::isfinite(result.completeRadius))
        text += u", complete out to %1 from the centre (incomplete bins, hollow, reach past the "
                u"selection or half the box)"_s.arg(result.completeRadius * f, 0, 'g', 5);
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
    if (result.radiusAxis.present)
        text += u" Radii in %1 (%2): the plot and the last columns of the CSV; the CSV's other "
                u"radius columns keep the table's unit."_s.arg(result.radiusAxis.unit,
                                                               result.radiusAxis.note);
    if (profiles::physicalDensity(result, u"density"_s).present
        || profiles::physicalDensity(result, u"surface_density"_s).present
        || profiles::physicalDensity(result, u"linear_density"_s).present)
        text += u" Densities in physical units with the radius in kpc (the CSV also keeps them "
                u"in the table's); other values in the table's units as it states them "
                u"(comoving and /h where the run uses them); the CSV gives the factors to "
                u"physical units."_s;
    else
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
            (complete ? xs : xo).append(r.shownMid()[i]);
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
        // With the radius in physical kpc the densities are physical too, so the two
        // axes agree; any other radius unit keeps the table's, named on the axis.
        const profiles::PhysicalDensity phys = profiles::physicalDensity(r, u"density"_s);
        addCurve(profiles::scaledBy(r.density, phys), primary, u"density"_s);
        yTitle = profiles::axisTitle(u"ρ"_s, phys.present ? profiles::unitDisplay(phys.unit)
                                                          : profiles::unitOf(r.units, u"density"_s));
    } else if (show == u"surface_density"_s) {
        const profiles::PhysicalDensity phys = profiles::physicalDensity(r, u"surface_density"_s);
        addCurve(profiles::scaledBy(r.surfaceDensity, phys), primary, u"Σ"_s);
        yTitle = profiles::axisTitle(u"Σ"_s, phys.present ? profiles::unitDisplay(phys.unit)
                                                          : profiles::unitOf(r.units, u"surface_density"_s));
    } else if (show == u"linear_density"_s) {
        const profiles::PhysicalDensity phys = profiles::physicalDensity(r, u"linear_density"_s);
        addCurve(profiles::scaledBy(r.linearDensity, phys), primary, u"λ"_s);
        yTitle = profiles::axisTitle(u"λ = dM/dz"_s,
                                     phys.present ? profiles::unitDisplay(phys.unit)
                                                  : profiles::unitOf(r.units, u"linear_density"_s));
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
    map->setGradient(QCPColorGradient::gpThermal);
    map->rescaleDataRange(true);
    // The bar stands beside the plot, in a strip of its own (PlotColourBar).
    if (m_phaseBar) {
        m_phaseBar->setTitle(profiles::colourBarTitle(result, m_phaseAsked.weightField));
        m_phaseBar->follow(map);
    }
    m_phaseMargins = new QCPMarginGroup(plot);
    rect->setMarginGroup(QCP::msBottom | QCP::msTop, m_phaseMargins);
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

void SimulationDiagnosticsDialog::setVisible(bool visible)
{
    // The first show puts the window inside the screen it is wanted on: as tall as the
    // screen allows (room for the title bar and the margins), up to what the longest tab
    // asks for. The tabs scroll, so the buttons below them are always in sight.
    if (visible && !m_placed && !this->hostedInRow()) {
        m_placed = true;
        QScreen *screen = visivo::screenForNewWindow(this->parentWidget());
        if (screen) {
            const QRect available = screen->availableGeometry();
            this->resize(std::min(900, available.width() - 40),
                         std::clamp(available.height() - 80, 300, 1100));
        }
        visivo::pullBackInside(this, visivo::placeInside(this, screen, true));
    }
    QDialog::setVisible(visible);
    // The result window closed on a run that is not finished: as when the dialog closed
    // with its window, the run is given up (the destructor does it for a deleted one).
    // A tab the user looked away from is hidden, not closed: its run goes on (closing the tab
    // deletes the dialog, and the destructor gives the run up).
    if (!visible && m_detached && m_running && !this->hostedInRow())
        this->cancel();
}

QString SimulationDiagnosticsDialog::pickSaveFile(const QString &title, const QString &name,
                                                  const QString &filter)
{
    const QPointer<SimulationDiagnosticsDialog> guard(this);
    const QString path = QFileDialog::getSaveFileName(this, title, name, filter);
    // The dialog may have been closed during the modal loop (its window, its parent, the
    // application): then nothing is saved, and the caller must not touch its members.
    if (!guard)
        return QString();
    // After the panel is gone, not while it closes: the window that takes the focus
    // back is chosen then.
    QTimer::singleShot(0, guard, [guard]() {
        if (!guard)
            return;
        guard->raise();
        guard->activateWindow();
    });
    return path;
}

void SimulationDiagnosticsDialog::savePng()
{
    const Kind kind = currentKind();
    if (kind == Kind::Totals)
        return;   // a table: Save CSV
    const QString name = kind == Kind::Histogram ? u"selection-diagnostics.png"_s
            : kind == Kind::Profile             ? u"profile.png"_s
                                                : this->defaultFigureName(u"png"_s);
    const QString path = this->pickSaveFile(u"Save diagnostics plot"_s, name,
                                    u"PNG image (*.png)"_s);
    if (path.isEmpty())
        return;   // cancelled, or the dialog is gone: no member is touched
    if (kind == Kind::Phase && m_phaseBar)
        m_phaseBar->savePng(path, 1600, 1000, 1.0, -1);   // the plot with its colour bar
    else if (plotOf(kind))
        plotOf(kind)->savePng(path, 1600, 1000, 1.0, -1);
}

QString SimulationDiagnosticsDialog::defaultFigureName(const QString &suffix) const
{
    if (currentKind() == Kind::Star)
        return u"star-formation-history."_s + suffix;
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
    const QString path = this->pickSaveFile(u"Save diagnostics plot"_s, name,
                                    u"PDF document (*.pdf)"_s);
    // An empty path first: the dialog may be gone (no member is touched then).
    if (path.isEmpty())
        return;
    // The plot is looked up again: the picker is modal, and a run can have
    // redrawn the diagram meanwhile.
    QCustomPlot *plot = plotOf(kind);
    if (!plot)
        return;
    // Vectors: the axes, text and contours stay sharp at any size.
    const bool saved = (kind == Kind::Phase && m_phaseBar)
            ? m_phaseBar->savePdf(path, 0, 0, QCP::epNoCosmetic, u"VisIVO Visual Analytics"_s,
                                  this->windowTitle())
            : plot->savePdf(path, 0, 0, QCP::epNoCosmetic, u"VisIVO Visual Analytics"_s,
                            this->windowTitle());
    if (!saved)
        QMessageBox::warning(this, u"Save diagnostics"_s,
                             u"The PDF could not be written to %1."_s.arg(path));
}

void SimulationDiagnosticsDialog::saveFits()
{
    if (currentKind() == Kind::Star) {
        if (!m_hasStar || !m_star.history.present || m_running)
            return;
        // Copied before the picker, which is modal: a result arriving meanwhile replaces them.
        const std::optional<profiles::PhaseExport> written = m_star.exportOf(u"fits"_s);
        const profiles::StarFormationRequest asked = m_starAsked;
        const quint64 generation = m_starGeneration;
        const QString path = this->pickSaveFile(
                u"Save the star formation history as FITS"_s,
                written ? written->filename : this->defaultFigureName(u"fits"_s),
                u"FITS table (*.fits)"_s);
        if (path.isEmpty())
            return;
        if (written) {
            this->downloadExport(written->filename, path, Kind::Star);
            return;
        }
        // The run wrote no FITS: the same request goes out again with that export alone.
        Job job;
        job.kind = Kind::Star;
        job.star = asked;
        job.star.exportFormats = { u"fits"_s };
        job.exportPath = path;
        job.exportFor = generation;
        this->start(job);
        return;
    }
    if (!m_hasPhase || m_running)
        return;
    // Everything the save needs is copied before the picker: it is modal, and
    // a result that arrives meanwhile replaces m_phase and its export list.
    const std::optional<profiles::PhaseExport> written = m_phase.exportOf(u"fits"_s);
    const profiles::PhaseRequest asked = m_phaseAsked;
    const std::vector<BackendTabularFilter> filters = m_phaseAskedFilters;
    const quint64 generation = m_phaseGeneration;
    const QString path = this->pickSaveFile(
            u"Save the histogram as FITS"_s,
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
    if (outcome.kind == Kind::Star) {
        this->setStarSummary();
        if (outcome.star.cancelled) {
            this->setStarSummary(u"Cancelled: the FITS was not written."_s);
            return;
        }
        if (!outcome.exportError.isEmpty()) {
            QTimer::singleShot(0, this, [this, error = outcome.exportError]() {
                QMessageBox::warning(this, u"Save diagnostics"_s,
                                     u"The FITS could not be saved: %1"_s.arg(error));
            });
            return;
        }
        // The history on show is the one asked for again: it now lists the file.
        if (m_hasStar && outcome.exportFor == m_starGeneration && !m_star.exportOf(u"fits"_s))
            m_star.exports += outcome.star.exports;
        this->updateSaveButtons();
        this->setStarSummary(u"Saved %1 (the FITS is also kept in the backend's Workspace "
                             u"Exports)."_s.arg(outcome.exportPath));
        return;
    }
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
                                                 const QString &localPath, Kind kind)
{
    // Streamed from the backend's Workspace Exports, so it works for a remote
    // one too; on a worker, as a remote copy takes a while.
    auto *watcher = new QFutureWatcher<QString>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this,
                     [this, watcher, localPath, kind]() {
                         watcher->deleteLater();
                         const QString error = watcher->result();
                         if (error.isEmpty() && kind == Kind::Star)
                             this->setStarSummary(u"Saved %1."_s.arg(localPath));
                         else if (error.isEmpty())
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
            : kind == Kind::Star                ? u"star-formation-history.csv"_s
                                                : this->defaultFigureName(u"csv"_s);
    const QString path = this->pickSaveFile(u"Save diagnostics table"_s, name,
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
    // The history's CSV: the backend's own when the run wrote one, else the same
    // table from the answer (no second pass over the stars for a table).
    if (kind == Kind::Star && m_hasStar) {
        if (const std::optional<profiles::PhaseExport> csv = m_star.exportOf(u"csv"_s)) {
            this->downloadExport(csv->filename, path, Kind::Star);
            return;
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, u"Save diagnostics"_s, file.errorString());
        return;
    }
    QTextStream out(&file);
    if (kind == Kind::Star) {
        out << profiles::starFormationCsv(m_star);
        return;
    }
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
    out << visivo::selection::csvStatisticsComments(m_histogram);
    out << "bin_low,bin_high,count\n";
    for (int i = 0; i < m_histogram.counts.size(); ++i)
        out << QString::number(m_histogram.binEdges[i], 'g', 17) << ','
            << QString::number(m_histogram.binEdges[i + 1], 'g', 17) << ','
            << QString::number(m_histogram.counts[i], 'g', 17) << '\n';
}

// ── Radius units (#597) ──────────────────────────────────────────────────────

namespace {

/// Fills a "radius in" choice once, then only greys the units that cannot be
/// chosen now (with the reason in their tool tip and, as a native menu shows
/// none, in @p reason's text), and moves a selection that became unavailable to the
/// first unit that is.
void applyRadiusChoices(QComboBox *combo, QLabel *reason,
                        const QVector<profiles::RadiusUnitChoice> &choices)
{
    if (!combo)
        return;
    if (combo->count() == 0) {
        const QSignalBlocker blocker(combo);
        for (const profiles::RadiusUnitChoice &choice : choices)
            combo->addItem(choice.label, choice.unit);
        combo->setCurrentIndex(-1);
    }
    auto *model = qobject_cast<QStandardItemModel *>(combo->model());
    QStringList reasons;
    for (int i = 0; i < combo->count(); ++i) {
        const QString unit = combo->itemData(i).toString();
        for (const profiles::RadiusUnitChoice &choice : choices) {
            if (choice.unit != unit)
                continue;
            if (model && model->item(i))
                model->item(i)->setEnabled(choice.available());
            combo->setItemData(i, choice.unavailableReason, Qt::ToolTipRole);
            if (!choice.available())
                reasons << u"%1: %2"_s.arg(choice.label, choice.unavailableReason);
        }
    }
    // The first fill picks a unit that can be used. After that a unit that became unavailable
    // stays selected, greyed with its reason: replacing it would run the typed number in
    // another unit, so a run is refused instead (see radiusUnitRefusal).
    const auto enabled = [model](int i) { return !model || !model->item(i) || model->item(i)->isEnabled(); };
    if (combo->currentIndex() < 0) {
        for (int i = 0; i < combo->count(); ++i)
            if (enabled(i)) {
                combo->setCurrentIndex(i);
                break;
            }
    }
    if (reason) {
        reason->setText(reasons.join(u"\n"_s));
        reason->setVisible(!reasons.isEmpty());
    }
}

}   // namespace

void SimulationDiagnosticsDialog::updateRadiusUnitChoices()
{
    if (!m_radiusUnit || !m_centreMode)
        return;
    const auto mode = static_cast<profiles::CentreMode>(m_centreMode->currentData().toInt());
    const auto target = mode == profiles::CentreMode::Target && m_subfindTarget
            ? m_subfindTarget()
            : std::nullopt;
    applyRadiusChoices(m_radiusUnit, m_radiusReason,
                       profiles::radiusUnitChoices(mode, target, m_snapshotComponent));
}

// ── Star formation of one object (#597) ──────────────────────────────────────

SimulationDiagnosticsDialog::Page SimulationDiagnosticsDialog::buildStarTab()
{
    auto *page = new QWidget(this);
    auto *paramsLayout = new QVBoxLayout(page);
    paramsLayout->setContentsMargins(0, 0, 0, 0);
    m_starAvailability = newSummary(QString(), page);
    m_starAvailability->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    paramsLayout->addWidget(m_starAvailability);

    m_starControls = new QWidget(page);
    auto *form = newParamForm(m_starControls);

    m_starCentreMode = new QComboBox(m_starControls);
    m_starCentreMode->addItem(u"Selected SubFind target"_s,
                              static_cast<int>(profiles::CentreMode::Target));
    m_starCentreMode->addItem(u"Point"_s, static_cast<int>(profiles::CentreMode::Point));
    m_starCentreMode->setToolTip(
            u"The aperture belongs to an object already found, so no centre is searched: the "
            u"group or subhalo selected in a SubFind catalogue window of this session, or a "
            u"point in the table's units."_s);
    form->addRow(u"Centre"_s, m_starCentreMode);
    auto *pointRow = new QWidget(m_starControls);
    auto *pointLayout = new QVBoxLayout(pointRow);   // stacked, as the profile's point
    pointLayout->setContentsMargins(0, 0, 0, 0);
    pointLayout->setSpacing(4);
    m_starX = coordinateBox(pointRow);
    m_starY = coordinateBox(pointRow);
    m_starZ = coordinateBox(pointRow);
    m_starX->setPrefix(u"x  "_s);
    m_starY->setPrefix(u"y  "_s);
    m_starZ->setPrefix(u"z  "_s);
    pointLayout->addWidget(m_starX);
    pointLayout->addWidget(m_starY);
    pointLayout->addWidget(m_starZ);
    form->addRow(u"Point (x, y, z)"_s, pointRow);
    m_starTargetLabel = new QLabel(m_starControls);
    m_starTargetLabel->setWordWrap(true);
    form->addRow(u"Target"_s, m_starTargetLabel);

    auto *apertureRow = new QWidget(m_starControls);
    auto *apertureLayout = new QVBoxLayout(apertureRow);
    apertureLayout->setContentsMargins(0, 0, 0, 0);
    apertureLayout->setSpacing(4);
    m_aperture = new QDoubleSpinBox(apertureRow);
    m_aperture->setRange(1e-6, 1e12);
    m_aperture->setDecimals(4);
    m_aperture->setValue(30.0);
    m_apertureUnit = new QComboBox(apertureRow);
    apertureLayout->addWidget(m_aperture);
    apertureLayout->addWidget(m_apertureUnit);
    m_aperture->setToolTip(u"The gas and the stars within this distance of the centre (the "
                           u"minimum-image distance in a periodic box)."_s);
    form->addRow(u"Aperture radius"_s, apertureRow);
    m_starUnitReason = newSummary(QString(), m_starControls);
    m_starUnitReason->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    m_starUnitReason->setVisible(false);
    form->addRow(m_starUnitReason);

    m_binWidth = new QDoubleSpinBox(m_starControls);
    m_binWidth->setRange(1.0, 1e4);
    m_binWidth->setDecimals(1);
    m_binWidth->setSuffix(u" Myr"_s);
    m_binWidth->setValue(100.0);
    m_binWidth->setToolTip(u"Width of the bins of lookback time the stars' formation is counted "
                           u"in. The last bin is shorter when the width does not divide the "
                           u"age of the universe at the snapshot."_s);
    form->addRow(u"Bin width"_s, m_binWidth);
    m_starTime = new QComboBox(m_starControls);
    m_starTime->addItem(u"Lookback time"_s, u"lookback"_s);
    m_starTime->addItem(u"Cosmic time"_s, u"cosmic"_s);
    m_starTime->setToolTip(u"The time axis of the plot: the time before the snapshot, or the "
                           u"time since the Big Bang. Changing it does not compute again."_s);
    form->addRow(u"Time axis"_s, m_starTime);
    paramsLayout->addWidget(m_starControls);

    auto *result = new QWidget(this);
    auto *layout = new QVBoxLayout(result);
    layout->setContentsMargins(0, 0, 0, 0);
    m_starSummary = newSummary(u"Choose a centre and an aperture and compute: the "
                               u"instantaneous rate of the gas and the star formation history "
                               u"of the stars within it."_s,
                               result);
    layout->addWidget(m_starSummary);
    m_starPlot = newPlot(result);
    layout->addWidget(m_starPlot, 1);

    QObject::connect(m_starCentreMode, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->updateStarCentreControls(); });
    QObject::connect(m_starTime, &QComboBox::currentIndexChanged, this, [this](int) {
        if (m_hasStar)
            this->plotStar();
    });
    this->updateStarControls();
    this->updateStarCentreControls();
    return { page, result };
}

void SimulationDiagnosticsDialog::updateStarControls()
{
    if (!m_starControls)
        return;
    const profiles::StarFormationAvailability availability =
            profiles::starFormationAvailability(m_snapshotFormat, m_snapshotPath,
                                                m_snapshotComponent);
    m_starControls->setEnabled(availability.available);
    m_starAvailability->setVisible(!availability.available);
    m_starAvailability->setText(availability.reason);
}

void SimulationDiagnosticsDialog::updateStarCentreControls()
{
    if (!m_starCentreMode)
        return;
    const auto mode = static_cast<profiles::CentreMode>(m_starCentreMode->currentData().toInt());
    const auto target = mode == profiles::CentreMode::Target && m_subfindTarget
            ? m_subfindTarget()
            : std::nullopt;
    const profiles::PointFieldsState fields = profiles::pointFieldsFor(mode, target);
    for (QDoubleSpinBox *box : { m_starX.data(), m_starY.data(), m_starZ.data() }) {
        if (!box)
            continue;
        box->setEnabled(fields.enabled);
        box->setReadOnly(fields.readOnly);
    }
    if (m_starX && m_starY && m_starZ) {
        if (fields.show) {
            // What the user typed is kept, to give back when Point is chosen again.
            if (!m_starShowingTarget)
                m_starTypedPoint = { m_starX->value(), m_starY->value(), m_starZ->value() };
            m_starShowingTarget = true;
            m_starX->setValue((*fields.show)[0]);
            m_starY->setValue((*fields.show)[1]);
            m_starZ->setValue((*fields.show)[2]);
        } else if (m_starShowingTarget) {
            m_starShowingTarget = false;
            m_starX->setValue(m_starTypedPoint[0]);
            m_starY->setValue(m_starTypedPoint[1]);
            m_starZ->setValue(m_starTypedPoint[2]);
        }
    }
    if (m_starTargetLabel)
        m_starTargetLabel->setText(
                mode != profiles::CentreMode::Target ? u"-"_s
                : target ? target->label
                         : u"none: select a group or subhalo in a SubFind catalogue window of "
                           u"this session"_s);
    QVector<profiles::RadiusUnitChoice> choices =
            profiles::radiusUnitChoices(mode, target, m_snapshotComponent);
    // The table's own unit last: a physical aperture is the usual one.
    std::rotate(choices.begin(), choices.begin() + 1, choices.end());
    applyRadiusChoices(m_apertureUnit, m_starUnitReason, choices);
}

std::optional<SimulationDiagnosticsDialog::Job> SimulationDiagnosticsDialog::buildStarJob()
{
    const profiles::StarFormationAvailability availability =
            profiles::starFormationAvailability(m_snapshotFormat, m_snapshotPath,
                                                m_snapshotComponent);
    if (!availability.available) {
        m_starSummary->setText(availability.reason);
        return std::nullopt;
    }
    QString why;
    const auto mode = static_cast<profiles::CentreMode>(m_starCentreMode->currentData().toInt());
    const auto centre =
            this->centreFrom(mode, { m_starX->value(), m_starY->value(), m_starZ->value() }, &why);
    if (!centre) {
        m_starSummary->setText(why);
        return std::nullopt;
    }
    Job job;
    job.kind = Kind::Star;
    profiles::StarFormationRequest &req = job.star;
    req.centre = *centre;
    req.aperture = m_aperture->value();
    req.radiusUnit = m_apertureUnit->currentData().toString();
    req.binWidthMyr = m_binWidth->value();
    // The unit chosen may have been greyed since (the target changed).
    const QString unitRefusal = radiusUnitRefusal(req.radiusUnit, *centre, m_snapshotComponent);
    if (!unitRefusal.isEmpty()) {
        m_starSummary->setText(unitRefusal);
        return std::nullopt;
    }
    const QString refusal = profiles::starFormationRefusal(req);
    if (!refusal.isEmpty()) {
        m_starSummary->setText(refusal);
        return std::nullopt;
    }
    // This dialog's table is one half; the other type of the same snapshot is a window's
    // open table of this session, or one this dialog opened before, or is opened by the run.
    const bool ownIsGas = availability.ownType == profiles::kGasType;
    (ownIsGas ? req.gasDatasetId : req.starDatasetId) = m_datasetId;
    const int siblingType = ownIsGas ? profiles::kStarType : profiles::kGasType;
    if (!m_openedSibling.isEmpty()) {
        job.siblingDatasetId = m_openedSibling;
    } else if (m_siblingSource) {
        job.siblingDatasetId = m_siblingSource(siblingType);
        // A window's table, borrowed: the window may close while this dialog (and a
        // Save FITS, which asks again with the same ids) still uses it.
        if (!job.siblingDatasetId.isEmpty())
            this->closeIfLastUser(
                    m_borrowedSibling.take(m_backendUrl, m_sessionId, job.siblingDatasetId));
        else
            // Its window is gone: the table held is still this dialog's, so it is not opened
            // a second time.
            job.siblingDatasetId = m_borrowedSibling.datasetId();
    }
    job.siblingPath = profiles::siblingReference(m_snapshotPath, siblingType);
    return job;
}

void SimulationDiagnosticsDialog::setSnapshot(const QString &path, const QString &format,
                                              const QJsonObject &component,
                                              SiblingSource openSibling)
{
    m_snapshotPath = path;
    m_snapshotFormat = format;
    m_snapshotComponent = component;
    m_siblingSource = std::move(openSibling);
    this->updateStarControls();
    this->updateStarCentreControls();
    this->updateRadiusUnitChoices();
}

void SimulationDiagnosticsDialog::showObject(bool starFormation)
{
    if (starFormation) {
        m_tabs->setCurrentIndex(4);
        m_starCentreMode->setCurrentIndex(m_starCentreMode->findData(
                static_cast<int>(profiles::CentreMode::Target)));
        this->updateStarCentreControls();
    } else {
        m_tabs->setCurrentIndex(1);
        m_geometry->setCurrentIndex(m_geometry->findData(
                static_cast<int>(profiles::Geometry::Spherical)));
        m_centreMode->setCurrentIndex(
                m_centreMode->findData(static_cast<int>(profiles::CentreMode::Target)));
        this->updateCentreControls();
        // The quantities of a gas object: temperature, entropy and the radial velocity of the
        // gas next to its density (the table's own columns, when it has them).
        for (int i = 0; i < m_profileColumns->count(); ++i) {
            const QString field = m_profileColumns->item(i)->data(Qt::UserRole).toString();
            const bool wanted = field == u"temperature"_s || field == u"entropy"_s
                    || field == u"radial_velocity"_s;
            m_profileColumns->item(i)->setCheckState(wanted ? Qt::Checked : Qt::Unchecked);
        }
        // Out to R_200 where the catalogue states it, else in physical kpc.
        const int r200 = m_radiusUnit->findData(u"r200"_s);
        auto *model = qobject_cast<QStandardItemModel *>(m_radiusUnit->model());
        if (r200 >= 0 && model && model->item(r200) && model->item(r200)->isEnabled()) {
            m_radiusUnit->setCurrentIndex(r200);
            m_rMin->setValue(0.01);
            m_rMax->setValue(1.0);
        } else {
            const int kpc = m_radiusUnit->findData(u"kpc"_s);
            if (kpc >= 0 && model && model->item(kpc) && model->item(kpc)->isEnabled())
                m_radiusUnit->setCurrentIndex(kpc);
            m_rMin->setValue(0.0);
            m_rMax->setValue(0.0);
        }
    }
    // One step from the object to its plot: the run starts here (Cancel stops it).
    this->run();
}

bool SimulationDiagnosticsDialog::canShowObject(const QString &datasetId,
                                                const profiles::CentreChoice &target,
                                                bool starFormation) const
{
    if (datasetId != m_datasetId)
        return false;
    const Kind kind = starFormation ? Kind::Star : Kind::Profile;
    // A run under way is the object's when it was started for it; a result on show when
    // the run that made it was: not whatever the target source answers now, the
    // selection moves on.
    if (m_running && m_runningKind == kind && !m_runningExportOnly)
        return (starFormation ? m_pendingStarObject : m_pendingProfileObject).is(target);
    if (starFormation ? m_hasStar : m_hasProfile)
        return (starFormation ? m_starObject : m_profileObject).is(target);
    // Nothing on that tab yet: it is computed for the live target, so that must be the object.
    const std::optional<profiles::CentreChoice> live = m_subfindTarget ? m_subfindTarget()
                                                                       : std::nullopt;
    return live && profiles::ObjectIdentity::of(*live).is(target);
}

void SimulationDiagnosticsDialog::showObjectAgain(bool starFormation)
{
    const Kind kind = starFormation ? Kind::Star : Kind::Profile;
    const bool has = starFormation ? m_hasStar : m_hasProfile;
    if (!has && !(m_running && m_runningKind == kind)) {
        this->showObject(starFormation);
        return;
    }
    m_tabs->setCurrentIndex(starFormation ? 4 : 1);
}

void SimulationDiagnosticsDialog::adoptSibling(const QString &datasetId)
{
    if (datasetId.isEmpty() || datasetId == m_openedSibling)
        return;
    if (!m_openedSibling.isEmpty())
        closeDatasetInBackground(m_backendUrl, m_backendToken, m_sessionId, m_openedSibling);
    m_openedSibling = datasetId;
}

void SimulationDiagnosticsDialog::closeSibling()
{
    // A table borrowed from a window is only let go of: it closes here when this dialog was
    // the last to use it (its window was closed meanwhile).
    this->closeIfLastUser(m_borrowedSibling.drop());
    if (m_openedSibling.isEmpty())
        return;
    closeDatasetInBackground(m_backendUrl, m_backendToken, m_sessionId, m_openedSibling, m_future);
    m_openedSibling.clear();
}

void SimulationDiagnosticsDialog::closeIfLastUser(
        const std::optional<visivo::DatasetLease::Ref> &letGo)
{
    // After the worker still reading it has returned.
    if (letGo)
        closeDatasetInBackground(letGo->backendUrl, m_backendToken, letGo->sessionId,
                                 letGo->datasetId, m_future);
}

void SimulationDiagnosticsDialog::presentStar(const profiles::StarFormationResult &result)
{
    if (result.cancelled) {
        m_starSummary->setText(u"Cancelled."_s);
        this->clearResult(Kind::Star);
        return;
    }
    if (!result.valid) {
        m_starSummary->setText(u"Star formation failed: %1"_s.arg(result.error));
        this->clearResult(Kind::Star);
        return;
    }
    m_star = result;
    m_hasStar = true;
    ++m_starGeneration;
    this->setStarSummary();
    this->plotStar();
}

void SimulationDiagnosticsDialog::setStarSummary(const QString &extra)
{
    QString text = u"Centre: %1. "_s.arg(m_starAsked.centre.label.isEmpty()
                                                ? u"as given"_s
                                                : m_starAsked.centre.label)
            + profiles::starFormationSummary(m_star);
    if (!extra.isEmpty())
        text += u" "_s + extra;
    m_starSummary->setText(text);
}

void SimulationDiagnosticsDialog::plotStar()
{
    QCustomPlot *plot = m_starPlot;
    if (!plot)
        return;
    plot->clearPlottables();
    plot->clearItems();
    if (!m_hasStar || !m_star.history.present) {
        plot->replot();
        return;
    }
    const profiles::StarFormationHistory &h = m_star.history;
    const bool lookback = m_starTime->currentData().toString() == u"lookback"_s;
    const QVector<double> &edges = lookback ? h.lookbackEdgesMyr : h.cosmicEdgesMyr;
    // A step outline, closed along zero for the fill: the last bin is shorter than the
    // others, so bars of one width would misstate it.
    auto *curve = new QCPCurve(plot->xAxis, plot->yAxis);
    curve->setName(u"mass formed per bin / bin width"_s);
    QVector<double> xs, ys;
    double top = 0.0;
    for (qsizetype i = 0; i < h.sfrMsunYr.size(); ++i) {
        const double sfr = h.sfrMsunYr[i];
        if (!std::isfinite(sfr))
            continue;
        xs << edges[i] / 1000.0 << edges[i + 1] / 1000.0;
        ys << sfr << sfr;
        top = std::max(top, sfr);
    }
    if (xs.isEmpty()) {
        plot->replot();
        return;
    }
    const double first = xs.first(), last = xs.last();
    xs << last << first;
    ys << 0.0 << 0.0;
    curve->setData(xs, ys);
    const QColor primary(QString::fromLatin1(VisivoTheme::kPrimary()));
    curve->setPen(QPen(primary, 1.4));
    QColor fill = primary;
    fill.setAlpha(60);
    curve->setBrush(fill);
    bool legend = false;
    if (m_star.rate.present && std::isfinite(m_star.rate.sfrMsunYr)) {
        // The gas's rate at the snapshot: where the history ends.
        auto *now = plot->addGraph();
        now->setName(u"instantaneous SFR of the gas"_s);
        const double at = lookback ? 0.0 : h.snapshotCosmicTimeMyr / 1000.0;
        now->setData({ std::isfinite(at) ? at : 0.0 }, { m_star.rate.sfrMsunYr });
        now->setLineStyle(QCPGraph::lsNone);
        now->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDiamond, QColor(220, 90, 40), 9));
        top = std::max(top, m_star.rate.sfrMsunYr);
        legend = true;
    }
    plot->legend->setVisible(legend);
    plot->xAxis->setLabel(lookback ? u"lookback time [Gyr]"_s : u"cosmic time [Gyr]"_s);
    plot->yAxis->setLabel(u"SFR [M☉ / yr]"_s);
    plot->xAxis->setScaleType(QCPAxis::stLinear);
    plot->xAxis->setTicker(QSharedPointer<QCPAxisTicker>::create());
    plot->yAxis->setScaleType(QCPAxis::stLinear);
    plot->yAxis->setTicker(QSharedPointer<QCPAxisTicker>::create());
    plot->rescaleAxes();
    // Older to the left, as a history is read.
    plot->xAxis->setRangeReversed(lookback);
    // Headroom for the definitions written on the figure.
    plot->yAxis->setRange(0.0, top > 0.0 ? top * 1.5 : 1.0);

    // What the figure is of, on the figure: it is saved as a PNG or a PDF on its own.
    const QJsonObject snapshot = m_star.provenance.value(u"snapshot"_s).toObject();
    const QJsonObject c = m_star.cosmology;
    QStringList lines;
    const QString unit = m_star.aperture.value(u"unit"_s).toString();
    QString where = u"r < %1 %2 of %3"_s.arg(m_star.aperture.value(u"radius"_s).toDouble(), 0, 'g', 5)
                            .arg(unit, m_starAsked.centre.label.isEmpty() ? u"the centre"_s
                                                                          : m_starAsked.centre.label);
    if (snapshot.contains(u"redshift"_s))
        where += u", z = %1"_s.arg(snapshot.value(u"redshift"_s).toDouble(), 0, 'g', 4);
    lines << where;
    lines << u"mass: %1; bins of %2 Myr"_s.arg(
            h.massField == u"initial_mass"_s ? u"initial mass (the mass formed)"_s
                                             : u"current mass, so the mass formed is underestimated"_s,
            QString::number(h.binWidthMyr, 'g', 5));
    if (!c.isEmpty())
        lines << u"Ω0 = %1, ΩΛ = %2, h = %3 (the snapshot's)"_s
                         .arg(c.value(u"omega0"_s).toDouble(), 0, 'g', 4)
                         .arg(c.value(u"omega_lambda"_s).toDouble(), 0, 'g', 4)
                         .arg(c.value(u"hubble_param"_s).toDouble(), 0, 'g', 4);
    auto *note = new QCPItemText(plot);
    note->position->setType(QCPItemPosition::ptAxisRectRatio);
    note->setPositionAlignment(Qt::AlignTop | Qt::AlignLeft);
    note->position->setCoords(0.02, 0.03);
    note->setTextAlignment(Qt::AlignLeft);
    QFont font = plot->font();
    font.setPointSizeF(std::max(7.0, font.pointSizeF() - 1.0));
    note->setFont(font);
    note->setText(lines.join(u"\n"_s));
    plot->replot();
}

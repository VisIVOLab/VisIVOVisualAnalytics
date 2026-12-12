// SedWindow.cpp — see SedWindow.h.

#include "SedWindow.h"
#include "FileSheet.h"
#include "WindowCloseShortcut.h"

#include "SedPlotStyle.h"
#include "app/LteCoRequest.h"
#include "app/ThemeManager.h"
#include "qcustomplot.h"
#include "theme/VisivoTheme.h"

#include <QCheckBox>
#include <QToolTip>

#include <limits>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QSignalBlocker>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

using namespace Qt::Literals::StringLiterals;

namespace {

enum BandColumn {
    ColUse = 0,
    ColUpperLimit,
    ColBand,        ///< wavelength in µm, with the catalogue's tag when it differs
    ColFlux,
    ColError,
    ColSize,
    ColLabel,
    BandColumnCount,
};

QColor curveColour(visivo::SedPlot::Curve curve)
{
    const visivo::SedPlot::Rgb rgb = visivo::SedPlot::curveColour(curve, VisivoTheme::isDark());
    return QColor(rgb.r, rgb.g, rgb.b);
}

/// Human name for a fit parameter, with its unit. The backend speaks in stable
/// keys; the table should not.
QString parameterLabel(const QString &key)
{
    static const QMap<QString, QString> kNames{
        { u"mass_msun"_s, u"Mass (M☉)"_s },
        { u"temperature_k"_s, u"Temperature (K)"_s },
        { u"beta"_s, u"β"_s },
        { u"lambda0_um"_s, u"λ₀ (µm)"_s },
        { u"size_arcsec"_s, u"Size (arcsec)"_s },
        { u"scale"_s, u"Size scale"_s },
        { u"luminosity_lsun"_s, u"L, greybody only (L☉)"_s },
        { u"l_over_m"_s, u"L/M (L☉/M☉)"_s },
    };
    return kNames.value(key, key);
}

/// Order the fit parameters are worth reading in, rather than QMap's alphabet.
QStringList parameterOrder(const QMap<QString, double> &parameters)
{
    static const QStringList kPreferred{
        u"mass_msun"_s, u"temperature_k"_s, u"beta"_s, u"lambda0_um"_s,
        u"size_arcsec"_s, u"scale"_s, u"luminosity_lsun"_s, u"l_over_m"_s,
    };
    QStringList out;
    for (const QString &key : kPreferred) {
        if (parameters.contains(key))
            out.append(key);
    }
    for (auto it = parameters.constBegin(); it != parameters.constEnd(); ++it) {
        if (!out.contains(it.key()))
            out.append(it.key());
    }
    return out;
}

QString formatValue(double value)
{
    if (!std::isfinite(value))
        return u"—"_s;
    const double magnitude = std::abs(value);
    if (magnitude != 0.0 && (magnitude < 1e-3 || magnitude >= 1e5))
        return QString::number(value, 'e', 3);
    return QString::number(value, 'g', 5);
}

/// Distinct wavelengths among the selected DETECTIONS.
///
/// Counting points instead lets two branches of one band — two counterparts at
/// 250 µm — stand in for two bands, and a "SED" of one wavelength is not one a
/// greybody can be fitted to.
int distinctDetectionWavelengths(const QVector<BackendSedPoint> &points)
{
    QVector<double> seen;
    for (const BackendSedPoint &point : points) {
        if (point.upperLimit)
            continue;
        bool known = false;
        for (double wavelength : seen)
            known = known || qFuzzyCompare(wavelength, point.wavelengthUm);
        if (!known)
            seen.append(point.wavelengthUm);
    }
    return static_cast<int>(seen.size());
}

QTableWidgetItem *readOnlyItem(const QString &text)
{
    auto *item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

/// A measured number: right-aligned, so magnitudes line up down the column.
QTableWidgetItem *numericItem(const QString &text)
{
    QTableWidgetItem *item = readOnlyItem(text);
    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return item;
}

/// Four significant figures. A flux quoted as 0.035743 Jy claims a precision
/// its own error bar does not have, and six digits per cell is what made the
/// table hard to read across.
QString formatQuantity(double value)
{
    if (!std::isfinite(value))
        return u"—"_s;
    return QString::number(value, 'g', 4);
}

/// What to call a band. For a Hi-GAL catalogue the tag *is* the wavelength, and
/// showing both put the same number in two adjacent columns; the tag only earns
/// its own text when it says something different (the MSX sub-bands, whose
/// columns are all named after 21 µm).
QString bandLabel(const visivo::SedPoint &point)
{
    const QString wavelength = QString::number(point.wavelengthUm, 'g', 4);
    bool numeric = false;
    const double tag = point.band.trimmed().toDouble(&numeric);
    if (numeric && qFuzzyCompare(tag, point.wavelengthUm))
        return wavelength;
    if (point.band.trimmed().isEmpty())
        return wavelength;
    return u"%1  (%2)"_s.arg(wavelength, point.band.trimmed());
}

}   // namespace

SedWindow::SedWindow(const visivo::SedBuildResult &sed, const QString &backendUrl,
                     const QString &backendToken, QWidget *parent)
    : QWidget(parent, Qt::Window),
      m_sed(sed),
      m_backendUrl(backendUrl),
      m_backendToken(backendToken)
{
    // Cmd+W closes it, as the title bar's button does (WindowCloseShortcut.h).
    visivo::installCloseWindowShortcut(this);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(m_sed.sourceLabel.isEmpty() ? u"SED"_s
                                               : u"SED — %1"_s.arg(m_sed.sourceLabel));
    resize(1080, 680);

    const bool rangeApplied = visivo::SedBuilder::applyDefaultFitRange(
            m_sed.points, visivo::SedBuilder::kDefaultFitMinWavelengthUm);
    m_rawPoints = m_sed.points;
    resetRowBranches();
    buildUi();
    refreshBandTable();

    connect(m_plot, &QCustomPlot::selectionChangedByUser,
            this, &SedWindow::onPlotSelectionChanged);
    // Which dot is which row? With eleven bands, four of them at the same
    // wavelength, the plot and the table were two lists you had to match by
    // eye. Hovering now says it outright.
    m_plot->setMouseTracking(true);
    connect(m_plot, &QCustomPlot::mouseMove, this, &SedWindow::showPointTooltip);
    connect(&m_fitWatcher, &QFutureWatcher<BackendSedFitResult>::finished,
            this, &SedWindow::onGreybodyFitFinished);
    // Every colour on the plot is the theme's, read when it is drawn.
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() {
        applyPlotTheme();
        refreshBandTable();
        replot();
    });
    connect(&m_modelWatcher, &QFutureWatcher<BackendSedModelsResult>::finished,
            this, &SedWindow::onModelFitFinished);

    // Ask the backend what ranges it suggests, so the dialog and the fit cannot
    // drift apart. Asynchronously: this runs while showCatalogueSourceSed() is
    // still on the stack, and a synchronous round trip would hold the window
    // closed for as long as the backend took to answer. A backend that never
    // answers leaves the spin boxes as built — the fit still runs, on the
    // server's own defaults.
    if (!m_backendUrl.isEmpty()) {
        const QString url = m_backendUrl;
        const QString token = m_backendToken;
        auto *watcher = new QFutureWatcher<BackendSedDefaults>(this);
        connect(watcher, &QFutureWatcher<BackendSedDefaults>::finished, this,
                [this, watcher]() {
                    watcher->deleteLater();
                    const BackendSedDefaults defaults = watcher->result();
                    // Do not overwrite something the user has already typed
                    // while the request was in flight.
                    if (defaults.valid && !m_parametersTouched)
                        applyDefaults(defaults);
                    else if (defaults.valid)
                        m_modelsServiceUrl = defaults.modelsServiceUrl;
                });
        watcher->setFuture(QtConcurrent::run([url, token]() {
            BackendClient client(url, token);
            return client.requestSedDefaults();
        }));
    }

    if (!m_sed.skippedBands.isEmpty()) {
        m_log->append(u"Bands without a usable flux, left out of the SED: %1"_s
                              .arg(m_sed.skippedBands.join(u", "_s)));
    }
    const bool anyBelowRange = std::any_of(
            m_rawPoints.cbegin(), m_rawPoints.cend(), [](const visivo::SedPoint &point) {
                return point.wavelengthUm < visivo::SedBuilder::kDefaultFitMinWavelengthUm;
            });
    if (anyBelowRange && rangeApplied) {
        m_log->append(u"Opened with the bands below 160 µm unticked: a single cold greybody "
                      u"describes λ ≥ 160 µm only (Elia et al. 2017, 2021). The Photometry tab "
                      u"shows which bands are ticked now."_s);
    } else if (anyBelowRange) {
        m_log->append(u"Opened with every band ticked: fewer than two are at λ ≥ 160 µm."_s);
    }
    if (m_sed.catalogueDistancePc > 0.0) {
        m_log->append(u"The catalogue gives a distance of %1 kpc (column '%2'). The fit uses "
                      u"the Distance field in the Fit tab; press <i>Use catalogue</i> there "
                      u"to take it."_s
                              .arg(QString::number(m_sed.catalogueDistancePc / 1e3, 'g', 4),
                                   m_sed.catalogueDistanceColumn.toHtmlEscaped()));
    }
    updateIdleStatus();
    replot();
}

SedWindow::~SedWindow()
{
    // Nothing to wait for. Every worker lambda captures by value, so a fit still
    // in flight is self-contained and simply finishes into a watcher whose
    // connections Qt has already dropped. Waiting here would freeze the whole
    // GUI for as long as the backend takes to answer — up to the transport's
    // two-minute timeout — because the user closed a window.
    m_fitWatcher.disconnect(this);
    m_modelWatcher.disconnect(this);
}

// ── construction ──────────────────────────────────────────────────────────────

void SedWindow::buildUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    layout->addWidget(splitter, 1);

    m_plot = new QCustomPlot(splitter);
    m_plot->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_plot->setMinimumWidth(420);
    // Selection on the plot is OFF until asked for, clicks included. It used to
    // be that the box governed only the rubber-band drag while a plain click
    // always toggled a band in or out of the fit — which meant a click intended
    // to bring the window forward, or a slightly-moved drag, silently changed
    // the data going into the fit. A toggle that governs one of the two gestures
    // it looks like it governs is worse than no toggle (user report).
    //
    // So: off, the plot is for looking — drag pans, wheel zooms, nothing you do
    // there changes the fit. On, clicking toggles a band and dragging rubber-
    // bands a group. iMultiSelect lets one band take in both the detections and
    // the upper limits, which are separate plottables.
    m_plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    m_plot->xAxis->setLabel(u"Wavelength (µm)"_s);
    m_plot->yAxis->setLabel(u"Flux (Jy)"_s);
    m_plot->legend->setVisible(true);
    applyPlotTheme();
    splitter->addWidget(m_plot);

    m_tabs = new QTabWidget(splitter);
    m_tabs->setMinimumWidth(380);
    splitter->addWidget(m_tabs);
    // The SED *is* the window; the tables serve it. Stretch factors alone left
    // the plot at barely a third of the width, which is where a curve and its
    // error bars stop being readable.
    splitter->setStretchFactor(0, 5);
    splitter->setStretchFactor(1, 4);
    splitter->setSizes({ 620, 460 });

    // ── Photometry ───────────────────────────────────────────────────────────
    auto *bandsPage = new QWidget(m_tabs);
    auto *bandsLayout = new QVBoxLayout(bandsPage);
    bandsLayout->setContentsMargins(6, 6, 6, 6);
    auto *bandsHint = new QLabel(
            u"<b>Use</b> — include the band in the fit.   "
            u"<b>UL</b> — treat its flux as an upper limit: it constrains the fit "
            u"without entering the χ².   Double-click a flux or σ to edit it."_s,
            bandsPage);
    bandsHint->setWordWrap(true);
    bandsLayout->addWidget(bandsHint);

    auto *rangeRow = new QWidget(bandsPage);
    auto *rangeLayout = new QHBoxLayout(rangeRow);
    rangeLayout->setContentsMargins(0, 0, 0, 0);
    const QString rangeWhy =
            u"Emission at 70 µm and shorter comes from warm, internally heated dust and "
            u"departs from a single cold greybody, so the cold-dust fit uses only "
            u"λ ≥ 160 µm (Elia et al. 2017, 2021)."_s;
    auto *rangeLabel = new QLabel(u"Fit λ ≥"_s, rangeRow);
    rangeLabel->setToolTip(rangeWhy);
    rangeLayout->addWidget(rangeLabel);
    m_fitMinWavelength = new QDoubleSpinBox(rangeRow);
    m_fitMinWavelength->setRange(0.0, 5000.0);
    m_fitMinWavelength->setDecimals(1);
    m_fitMinWavelength->setValue(visivo::SedBuilder::kDefaultFitMinWavelengthUm);
    m_fitMinWavelength->setSuffix(u" µm"_s);
    m_fitMinWavelength->setToolTip(rangeWhy);
    rangeLayout->addWidget(m_fitMinWavelength);
    // Applies when the value is committed (Enter, or leaving the field), not on
    // every arrow or wheel step: the bands follow the number, with no second
    // button. Only a changed value ticks again, so bands unticked by hand stay so.
    m_fitMinWavelength->setSingleStep(10.0);
    connect(m_fitMinWavelength, &QAbstractSpinBox::editingFinished, this, [this]() {
        if (m_fitMinWavelength->value() != m_appliedFitMin)
            applyFitRange();
    });
    auto *rangeNote = new QLabel(
            u"ticks one branch of every band from here up (Enter); 0 ticks all"_s, rangeRow);
    rangeNote->setToolTip(rangeWhy);
    rangeLayout->addWidget(rangeNote);
    rangeLayout->addStretch(1);
    bandsLayout->addWidget(rangeRow);

    m_scaleTo250 = new QCheckBox(u"Scale 350/500 µm to the 250 µm source size"_s, bandsPage);
    m_scaleTo250Tip =
            u"Multiply the 350 and 500 µm fluxes by θ₂₅₀/θ_λ, the ratio of the deconvolved "
            u"source sizes (beams 17.8, 25.0 and 35.7″), so that every band measures the same "
            u"gas. This is how the Hi-GAL clump catalogue (Elia et al. 2017, 2021) builds its "
            u"SEDs; the VLKB rows carry the unscaled fluxes."_s;
    m_scaleTo250->setToolTip(m_scaleTo250Tip);
    connect(m_scaleTo250, &QCheckBox::toggled, this, &SedWindow::setScaledTo250);
    bandsLayout->addWidget(m_scaleTo250);
    m_bandTable = new QTableWidget(bandsPage);
    m_bandTable->setColumnCount(BandColumnCount);
    m_bandTable->setHorizontalHeaderLabels(
            { u"Use"_s, u"UL"_s, u"λ (µm)"_s, u"Flux (Jy)"_s,
              u"σ (Jy)"_s, u"Size (\")"_s, u"Designation"_s });
    m_bandTable->horizontalHeader()->setStretchLastSection(true);
    m_bandTable->verticalHeader()->setVisible(false);
    m_bandTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_bandTable->setAlternatingRowColors(true);
    m_bandTable->setShowGrid(false);
    bandsLayout->addWidget(m_bandTable, 1);
    connect(m_bandTable, &QTableWidget::cellChanged, this, &SedWindow::onBandTableChanged);
    m_tabs->addTab(bandsPage, u"Photometry"_s);

    // ── Fit parameters ───────────────────────────────────────────────────────
    auto *fitPage = new QWidget(m_tabs);
    buildParameterPanel(fitPage);
    m_tabs->addTab(fitPage, u"Fit"_s);

    // ── Results ──────────────────────────────────────────────────────────────
    auto *resultPage = new QWidget(m_tabs);
    auto *resultLayout = new QVBoxLayout(resultPage);
    resultLayout->setContentsMargins(6, 6, 6, 6);
    // What the fit took, above its numbers (issue #863): the bands, and the Fit-tab settings,
    // which a fit pressed from the Photometry tab may never have shown the user.
    m_fitUsed = new QLabel(resultPage);
    m_fitUsed->setWordWrap(true);
    m_fitUsed->setTextFormat(Qt::PlainText);
    m_fitUsed->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    m_fitUsed->hide();
    resultLayout->addWidget(m_fitUsed);
    m_resultTable = new QTableWidget(resultPage);
    m_resultTable->setColumnCount(4);
    m_resultTable->setHorizontalHeaderLabels(
            { u"Model"_s, u"Parameter"_s, u"Value"_s, u"± (Δχ²=1)"_s });
    m_resultTable->horizontalHeader()->setStretchLastSection(true);
    m_resultTable->verticalHeader()->setVisible(false);
    resultLayout->addWidget(m_resultTable, 2);
    m_resultNotes = new QLabel(resultPage);
    m_resultNotes->setWordWrap(true);
    m_resultNotes->setTextFormat(Qt::RichText);
    m_resultNotes->setStyleSheet(u"QLabel { color: #d9534f; }"_s);
    m_resultNotes->hide();
    resultLayout->addWidget(m_resultNotes);
    m_log = new QTextBrowser(resultPage);
    m_log->setMinimumHeight(110);
    resultLayout->addWidget(m_log, 1);
    m_tabs->addTab(resultPage, u"Results"_s);

    // ── Theoretical models ───────────────────────────────────────────────────
    auto *modelPage = new QWidget(m_tabs);
    auto *modelLayout = new QVBoxLayout(modelPage);
    modelLayout->setContentsMargins(6, 6, 6, 6);
    auto *modelHint = new QLabel(
            u"Models from the VLKB grid, ranked by χ². Select a row to overplot it."_s, modelPage);
    modelHint->setWordWrap(true);
    modelLayout->addWidget(modelHint);

    auto *weights = new QGroupBox(u"Band weights"_s, modelPage);
    auto *weightForm = new QFormLayout(weights);
    const auto weightBox = [&](double value) {
        auto *box = new QDoubleSpinBox(weights);
        box->setRange(0.0, 100.0);
        box->setDecimals(2);
        box->setValue(value);
        return box;
    };
    m_weightMidIr = weightBox(1.0);
    m_weightFarIr = weightBox(1.0);
    m_weightSubmm = weightBox(1.0);
    m_prefilter = weightBox(0.0);
    m_deltaChi2 = weightBox(1.0);
    weightForm->addRow(u"Mid-IR"_s, m_weightMidIr);
    weightForm->addRow(u"Far-IR"_s, m_weightFarIr);
    weightForm->addRow(u"Sub-mm"_s, m_weightSubmm);
    weightForm->addRow(u"Pre-filter"_s, m_prefilter);
    weightForm->addRow(u"Δχ²"_s, m_deltaChi2);
    modelLayout->addWidget(weights);

    m_modelTable = new QTableWidget(modelPage);
    m_modelTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_modelTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_modelTable->verticalHeader()->setVisible(false);
    modelLayout->addWidget(m_modelTable, 1);
    connect(m_modelTable, &QTableWidget::itemSelectionChanged,
            this, &SedWindow::onModelSelected);
    m_tabs->addTab(modelPage, u"Models"_s);

    // ── Action bar ───────────────────────────────────────────────────────────
    auto *actions = new QWidget(this);
    auto *actionLayout = new QHBoxLayout(actions);
    actionLayout->setContentsMargins(0, 0, 0, 0);

    m_logAxes = new QCheckBox(u"Log axes"_s, actions);
    m_logAxes->setChecked(true);
    connect(m_logAxes, &QCheckBox::toggled, this, [this](bool) { replot(); });
    actionLayout->addWidget(m_logAxes);

    // Picking the bands on the plot is how the legacy tool did it, and it is
    // the natural gesture: the SED is what you are looking at. Off by default
    // so a drag still pans; the two gestures are the same mouse button.
    m_selectOnPlot = new QCheckBox(u"Select on plot"_s, actions);
    m_selectOnPlot->setToolTip(
            u"Click a point to put its band in or out of the fit, or drag a rectangle over "
            u"several. While this is off the plot only pans and zooms, and nothing you do "
            u"on it changes the fit — the two gestures share a mouse button."_s);
    connect(m_selectOnPlot, &QCheckBox::toggled, this, [this](bool on) {
        // Both gestures, not just the drag: see the interaction flags above.
        QCP::Interactions flags = m_plot->interactions();
        flags.setFlag(QCP::iSelectPlottables, on);
        flags.setFlag(QCP::iMultiSelect, on);
        m_plot->setInteractions(flags);
        m_plot->setSelectionRectMode(on ? QCP::srmSelect : QCP::srmNone);
    });
    actionLayout->addWidget(m_selectOnPlot);

    m_collapseBranches = new QCheckBox(u"Collapse branches"_s, actions);
    m_collapseBranches->setToolTip(
            u"A band-merged source can have more than one counterpart in the same band. "
            u"Collapsed, they are summed into a single point per band; expanded, each is a "
            u"separate branch you can choose between."_s);
    connect(m_collapseBranches, &QCheckBox::toggled, this, &SedWindow::setBranchesCollapsed);
    actionLayout->addWidget(m_collapseBranches);

    m_statusLabel = new QLabel(QString(), actions);
    actionLayout->addWidget(m_statusLabel, 1);

    m_fitButton = new QPushButton(u"Fit greybody"_s, actions);
    m_fitButton->setDefault(true);
    m_fitButton->setAutoDefault(true);
    connect(m_fitButton, &QPushButton::clicked, this, &SedWindow::runGreybodyFit);
    actionLayout->addWidget(m_fitButton);

    m_modelButton = new QPushButton(u"Fit theoretical models"_s, actions);
    connect(m_modelButton, &QPushButton::clicked, this, &SedWindow::runModelFit);
    actionLayout->addWidget(m_modelButton);

    auto *clearButton = new QPushButton(u"Clear fits"_s, actions);
    connect(clearButton, &QPushButton::clicked, this, &SedWindow::clearFits);
    actionLayout->addWidget(clearButton);

    auto *exportButton = new QPushButton(u"Export…"_s, actions);
    connect(exportButton, &QPushButton::clicked, this, &SedWindow::exportSed);
    actionLayout->addWidget(exportButton);

    layout->addWidget(actions);
}

void SedWindow::applyPlotTheme()
{
    // QCustomPlot defaults to a white sheet. Dropped into this application that
    // is not merely inconsistent: the photometry is drawn in a light ink chosen
    // for a dark panel, so on white the points were all but invisible.
    const QColor ink = QColor(QString::fromLatin1(VisivoTheme::kOnSurface()));
    const QColor muted = QColor(QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()));
    const QColor panel = QColor(QString::fromLatin1(VisivoTheme::kSurface()));

    m_plot->setBackground(QBrush(panel));
    m_plot->axisRect()->setBackground(QBrush(panel));
    for (QCPAxis *axis : { m_plot->xAxis, m_plot->yAxis, m_plot->xAxis2, m_plot->yAxis2 }) {
        axis->setBasePen(QPen(muted));
        axis->setTickPen(QPen(muted));
        axis->setSubTickPen(QPen(muted));
        axis->setTickLabelColor(ink);
        axis->setLabelColor(ink);
        axis->grid()->setPen(QPen(QColor(muted.red(), muted.green(), muted.blue(), 60),
                                  1, Qt::DotLine));
        axis->grid()->setSubGridVisible(true);
        axis->grid()->setSubGridPen(QPen(QColor(muted.red(), muted.green(), muted.blue(), 25),
                                         1, Qt::DotLine));
    }
    // A SED is read across four decades; the top and right edges stop the eye
    // from running off the plot at the ends of the curve. They are a FRAME:
    // their ticks are switched off entirely, because replot() only ever updates
    // the primary axes' scale and range, so opposite ticks would drift out of
    // alignment as soon as the user zoomed.
    for (QCPAxis *axis : { m_plot->xAxis2, m_plot->yAxis2 }) {
        axis->setVisible(true);
        axis->setTicks(false);
        axis->setSubTicks(false);
        axis->setTickLabels(false);
    }

    m_plot->legend->setBrush(QBrush(QColor(panel.red(), panel.green(), panel.blue(), 200)));
    m_plot->legend->setBorderPen(QPen(muted));
    m_plot->legend->setTextColor(ink);
    // One row per survey on top of the fits: kept small so it does not cover
    // the bands it names.
    QFont legendFont = m_plot->font();
    if (legendFont.pointSizeF() > 0.0)
        legendFont.setPointSizeF(std::max(7.0, legendFont.pointSizeF() - 1.0));
    m_plot->legend->setFont(legendFont);
    m_plot->legend->setIconSize(14, 10);
    m_plot->legend->setRowSpacing(0);
    // Top-left: a SED rises to a far-IR peak and falls, so that corner is the
    // one reliably free of data. elementCount() guards the index — the legend
    // is element 0 of the inset layout only while it lives in the axis rect.
    if (m_plot->axisRect()->insetLayout()->elementCount() > 0)
        m_plot->axisRect()->insetLayout()->setInsetAlignment(0, Qt::AlignTop | Qt::AlignLeft);
}

void SedWindow::buildParameterPanel(QWidget *page)
{
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);

    auto *common = new QGroupBox(u"Source and dust"_s, page);
    auto *commonForm = new QFormLayout(common);

    m_modelCombo = new QComboBox(common);
    m_modelCombo->addItem(u"Optically thin"_s, u"thin"_s);
    m_modelCombo->addItem(u"Optically thick"_s, u"thick"_s);
    m_modelCombo->addItem(u"Both (compare)"_s, u"both"_s);
    commonForm->addRow(u"Model"_s, m_modelCombo);

    // No default: the mass scales with D², so a distance nobody typed is a mass
    // nobody should trust. Empty until the user types one (as η_mb is, in the
    // CO isotopologue tool).
    m_distance = new QLineEdit(common);
    m_distance->setPlaceholderText(u"required, in pc"_s);
    m_distance->setClearButtonEnabled(true);
    m_distance->setToolTip(u"Distance to the source, in parsecs. Required: the fitted mass "
                           u"scales with the distance squared."_s);
    if (m_sed.catalogueDistancePc > 0.0) {
        auto *distanceRow = new QWidget(common);
        auto *distanceLayout = new QHBoxLayout(distanceRow);
        distanceLayout->setContentsMargins(0, 0, 0, 0);
        distanceLayout->addWidget(m_distance, 1);
        auto *useCatalogue = new QPushButton(
                u"Use catalogue (%1 kpc)"_s.arg(
                        QString::number(m_sed.catalogueDistancePc / 1e3, 'g', 4)),
                distanceRow);
        useCatalogue->setToolTip(
                u"The distance in the catalogue row (column '%1'). The VLKB distances are an "
                u"older set than those the Hi-GAL clump catalogue uses (Mège et al. 2021), "
                u"so check it before fitting."_s
                        .arg(m_sed.catalogueDistanceColumn));
        const double catalogueDistance = m_sed.catalogueDistancePc;
        connect(useCatalogue, &QPushButton::clicked, this, [this, catalogueDistance]() {
            if (m_distance)
                m_distance->setText(QString::number(catalogueDistance, 'g', 10));
        });
        distanceLayout->addWidget(useCatalogue);
        commonForm->addRow(u"Distance (pc)"_s, distanceRow);
    } else {
        commonForm->addRow(u"Distance (pc)"_s, m_distance);
    }

    m_kappaRef = new QDoubleSpinBox(common);
    m_kappaRef->setRange(1e-4, 100.0);
    m_kappaRef->setDecimals(4);
    m_kappaRef->setValue(0.1);
    m_kappaRef->setSuffix(u" cm²/g"_s);
    commonForm->addRow(u"κ(λ_ref)"_s, m_kappaRef);

    m_lambdaRef = new QDoubleSpinBox(common);
    m_lambdaRef->setRange(1.0, 5000.0);
    m_lambdaRef->setDecimals(1);
    m_lambdaRef->setValue(300.0);
    m_lambdaRef->setSuffix(u" µm"_s);
    commonForm->addRow(u"λ_ref"_s, m_lambdaRef);

    m_sizeArcsec = new QDoubleSpinBox(common);
    m_sizeArcsec->setRange(0.0, 3600.0);
    m_sizeArcsec->setDecimals(2);
    m_sizeArcsec->setValue(visivo::SedBuilder::representativeSizeArcsec(m_sed.points));
    m_sizeArcsec->setSuffix(u" \""_s);
    m_sizeArcsec->setToolTip(
            u"Angular size used by the optically thick model. Taken from the catalogue's "
            u"per-band FWHM (median over the bands in use) when it gives one."_s);
    commonForm->addRow(u"Source size"_s, m_sizeArcsec);

    m_colourCorrection = new QCheckBox(u"Apply PACS colour corrections"_s, common);
    m_colourCorrection->setChecked(true);
    m_colourCorrection->setToolTip(
            u"PACS fluxes are calibrated for a νF_ν = const source; a cold greybody needs a "
            u"temperature-dependent correction at 70, 100 and 160 µm."_s);
    commonForm->addRow(QString(), m_colourCorrection);
    layout->addWidget(common);

    // One row of [min] [max] [steps] per fitted parameter. A step count of 1
    // holds the parameter fixed at its minimum — the same convention the
    // backend uses, so what the panel shows is what is fitted.
    const auto addRange = [&](QGroupBox *box, QFormLayout *form, const QString &label,
                              QPointer<QDoubleSpinBox> &minBox, QPointer<QDoubleSpinBox> &maxBox,
                              QPointer<QSpinBox> &stepBox, double lo, double hi, int steps,
                              double rangeMin, double rangeMax, int decimals) {
        auto *row = new QWidget(box);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        minBox = new QDoubleSpinBox(row);
        maxBox = new QDoubleSpinBox(row);
        for (QDoubleSpinBox *spin : { minBox.data(), maxBox.data() }) {
            spin->setRange(rangeMin, rangeMax);
            spin->setDecimals(decimals);
        }
        minBox->setValue(lo);
        maxBox->setValue(hi);
        stepBox = new QSpinBox(row);
        stepBox->setRange(1, 2000);
        stepBox->setValue(steps);
        stepBox->setPrefix(u"× "_s);
        stepBox->setToolTip(u"Grid steps; 1 holds the parameter fixed at the minimum."_s);
        rowLayout->addWidget(minBox);
        rowLayout->addWidget(maxBox);
        rowLayout->addWidget(stepBox);
        form->addRow(label, row);
    };

    auto *thin = new QGroupBox(u"Optically thin: min / max / steps"_s, page);
    auto *thinForm = new QFormLayout(thin);
    addRange(thin, thinForm, u"Mass (M☉)"_s, m_massMin, m_massMax, m_massSteps,
             1.0, 5000.0, 30, 1e-3, 1e7, 3);
    addRange(thin, thinForm, u"Temperature (K)"_s, m_tempMin, m_tempMax, m_tempSteps,
             5.0, 50.0, 30, 0.1, 1000.0, 2);
    addRange(thin, thinForm, u"β"_s, m_betaMin, m_betaMax, m_betaSteps,
             2.0, 2.0, 1, 0.0, 5.0, 2);
    layout->addWidget(thin);

    auto *thick = new QGroupBox(u"Optically thick: min / max / steps"_s, page);
    auto *thickForm = new QFormLayout(thick);
    addRange(thick, thickForm, u"λ₀ (µm)"_s, m_lambda0Min, m_lambda0Max, m_lambda0Steps,
             10.0, 300.0, 30, 0.1, 5000.0, 2);
    addRange(thick, thickForm, u"Size scale"_s, m_scaleMin, m_scaleMax, m_scaleSteps,
             1.0, 1.0, 1, 0.01, 100.0, 3);
    layout->addWidget(thick);

    layout->addStretch(1);

    // Any edit here means two things: the backend's late defaults must not
    // overwrite what the user typed, and whatever is already plotted no longer
    // corresponds to the settings on screen.
    const auto touched = [this]() {
        m_parametersTouched = true;
        markResultsStale();
    };
    if (m_distance) {
        connect(m_distance, &QLineEdit::textChanged, this, [this, touched]() {
            m_distance->setStyleSheet(QString());
            touched();
        });
    }
    for (QDoubleSpinBox *box : { m_kappaRef.data(), m_lambdaRef.data(),
                                 m_sizeArcsec.data(), m_massMin.data(), m_massMax.data(),
                                 m_tempMin.data(), m_tempMax.data(), m_betaMin.data(),
                                 m_betaMax.data(), m_lambda0Min.data(), m_lambda0Max.data(),
                                 m_scaleMin.data(), m_scaleMax.data() }) {
        if (box)
            connect(box, &QDoubleSpinBox::valueChanged, this, touched);
    }
    for (QSpinBox *box : { m_massSteps.data(), m_tempSteps.data(), m_betaSteps.data(),
                           m_lambda0Steps.data(), m_scaleSteps.data() }) {
        if (box)
            connect(box, &QSpinBox::valueChanged, this, touched);
    }
    connect(m_modelCombo, &QComboBox::currentIndexChanged, this, touched);
    connect(m_colourCorrection, &QCheckBox::toggled, this, touched);
}

void SedWindow::refreshScaleTo250()
{
    if (!m_scaleTo250)
        return;
    // Greyed, with the reason, when the source has no SPIRE bands with sizes: it
    // used to untick itself and say why only in the Results log (#858).
    const visivo::SedBuilder::ScalingAvailability gate =
            visivo::SedBuilder::sizeScalingAvailability(m_rawPoints, m_scaleTo250->isChecked());
    const QString why = visivo::SedBuilder::sizeScalingWhy();
    m_scaleTo250->setEnabled(gate.enabled);
    m_scaleTo250->setToolTip(gate.enabled ? m_scaleTo250Tip + u"\n\n"_s + why
                                          : gate.reason + u"\n\n"_s + why);
}

void SedWindow::refreshBandTable()
{
    this->refreshScaleTo250();
    m_updatingTable = true;
    m_bandTable->clearContents();
    m_bandTable->setRowCount(static_cast<int>(m_sed.points.size()));
    for (int row = 0; row < static_cast<int>(m_sed.points.size()); ++row) {
        const visivo::SedPoint &point = m_sed.points[static_cast<std::size_t>(row)];

        auto *use = new QTableWidgetItem();
        use->setFlags((use->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        use->setCheckState(point.use ? Qt::Checked : Qt::Unchecked);
        m_bandTable->setItem(row, ColUse, use);

        auto *ul = new QTableWidgetItem();
        ul->setFlags((ul->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        ul->setCheckState(point.upperLimit ? Qt::Checked : Qt::Unchecked);
        m_bandTable->setItem(row, ColUpperLimit, ul);

        QTableWidgetItem *band = numericItem(bandLabel(point));
        if (point.alternative) {
            // An alternative counterpart in a band that already has one. Said
            // in the row itself, because "why are there two 250 µm rows" is the
            // first question the table otherwise raises.
            band->setToolTip(u"Another counterpart of this source in the same band. "
                             u"Tick it to fit this branch instead."_s);
            band->setForeground(
                    QBrush(QColor(QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()))));
        }
        m_bandTable->setItem(row, ColBand, band);

        QTableWidgetItem *flux = numericItem(formatQuantity(point.fluxJy));
        QTableWidgetItem *error = numericItem(point.errorJy > 0.0 ? formatQuantity(point.errorJy)
                                                                  : u"—"_s);
        // A summed row stands for several branches, and a typed total could
        // not be split back into them.
        if (!m_branchesCollapsed) {
            flux->setFlags(flux->flags() | Qt::ItemIsEditable);
            error->setFlags(error->flags() | Qt::ItemIsEditable);
        }
        if (point.fluxJy != point.catalogueFluxJy || point.errorJy != point.catalogueErrorJy) {
            QString why;
            if (std::isnan(point.sizeScale))
                why = u"Branches scaled to the 250 µm source size by different factors."_s;
            else if (point.sizeScale != 1.0)
                why = u"Scaled by %1 to the 250 µm source size."_s.arg(point.sizeScale, 0, 'f', 3);
            else
                why = u"Edited."_s;
            why += u" Catalogue: %1 ± %2 Jy."_s.arg(formatQuantity(point.catalogueFluxJy),
                                                     formatQuantity(point.catalogueErrorJy));
            flux->setToolTip(why);
            error->setToolTip(why);
            QFont italic = flux->font();
            italic.setItalic(true);
            flux->setFont(italic);
            error->setFont(italic);
        }
        m_bandTable->setItem(row, ColFlux, flux);
        m_bandTable->setItem(row, ColError, error);
        m_bandTable->setItem(row, ColSize,
                             numericItem(point.sizeArcsec > 0.0
                                                 ? QString::number(point.sizeArcsec, 'f', 1)
                                                 : u"—"_s));
        m_bandTable->setItem(row, ColLabel, readOnlyItem(point.label));
    }
    m_bandTable->resizeColumnsToContents();
    // Checkbox columns only ever hold a checkbox; leaving them sized to their
    // header text put the ticks off under the label.
    m_bandTable->setColumnWidth(ColUse, 46);
    m_bandTable->setColumnWidth(ColUpperLimit, 46);
    m_updatingTable = false;
}

void SedWindow::setBranchesCollapsed(bool collapsed)
{
    // Legacy behaviour, kept because it answers a real question: when a band
    // has several counterparts, is the source the brightest of them or all of
    // them together? Collapsed says "all of them", by summing the branches at
    // each wavelength into one point.
    if (collapsed == m_branchesCollapsed)
        return;
    propagateEditsToRawPoints();
    m_branchesCollapsed = collapsed;
    rebuildDisplayedPoints();
    photometryChanged();
}

void SedWindow::applyFitRange()
{
    if (!m_fitMinWavelength)
        return;
    propagateEditsToRawPoints();
    const double minimum = m_fitMinWavelength->value();
    m_appliedFitMin = minimum;
    if (visivo::SedBuilder::applyDefaultFitRange(m_rawPoints, minimum)) {
        m_log->append(u"Ticked the bands at λ ≥ %1 µm."_s.arg(minimum));
    } else {
        m_log->append(u"Fewer than two bands at λ ≥ %1 µm: every band is ticked."_s
                              .arg(minimum));
    }
    rebuildDisplayedPoints();
    photometryChanged();
}

void SedWindow::setScaledTo250(bool scaled)
{
    propagateEditsToRawPoints();
    if (scaled) {
        const visivo::SedBuilder::SizeScaling scaling =
                visivo::SedBuilder::sizeScalingTo250(m_rawPoints);
        if (!scaling.valid) {
            m_log->append(u"Not scaled: %1"_s.arg(scaling.errorMessage.toHtmlEscaped()));
            const QSignalBlocker blocker(m_scaleTo250);
            m_scaleTo250->setChecked(false);
            return;
        }
        QStringList applied;
        for (std::size_t i = 0; i < m_rawPoints.size(); ++i) {
            const double factor = scaling.factors[i];
            visivo::SedPoint &point = m_rawPoints[i];
            if (factor == 1.0 || point.edited)
                continue;
            point.fluxJy *= factor;
            point.errorJy *= factor;
            point.sizeScale = factor;
            applied.append(u"%1 µm × %2"_s.arg(point.wavelengthUm).arg(factor, 0, 'f', 3));
        }
        QString message = u"Scaled to the 250 µm size (%1″ deconvolved): %2."_s
                                  .arg(scaling.referenceSizeArcsec, 0, 'f', 1)
                                  .arg(applied.join(u", "_s));
        if (!scaling.observedSizeUsed.isEmpty()) {
            message += u" Observed size used at %1 µm, where the source is not larger than "
                       u"the beam."_s.arg(scaling.observedSizeUsed.join(u", "_s));
        }
        m_log->append(message);
    } else {
        for (visivo::SedPoint &point : m_rawPoints) {
            if (point.sizeScale == 1.0 || point.sizeScale <= 0.0)
                continue;
            point.fluxJy /= point.sizeScale;
            point.errorJy /= point.sizeScale;
            point.sizeScale = 1.0;
        }
        m_log->append(u"350/500 µm fluxes back to their catalogue scale."_s);
    }
    rebuildDisplayedPoints();
    photometryChanged();
}

void SedWindow::photometryChanged()
{
    refreshBandTable();
    if (m_sizeArcsec) {
        const double size = visivo::SedBuilder::representativeSizeArcsec(m_sed.points);
        if (size > 0.0)
            m_sizeArcsec->setValue(size);
    }
    markResultsStale();
    updateIdleStatus();
    replot();
}

void SedWindow::rebuildDisplayedPoints()
{
    if (!m_branchesCollapsed) {
        m_sed.points = m_rawPoints;
        resetRowBranches();
    } else {
        std::vector<visivo::SedPoint> summed;
        std::vector<std::vector<int>> groups;
        QStringList refused;

        // Group by wavelength FIRST, then decide what to do with the whole
        // group. Folding branch by branch into the previous point only ever
        // compares two neighbours, so a group of three — two detections and a
        // limit — came out half-summed.
        for (std::size_t first = 0; first < m_rawPoints.size();) {
            std::size_t last = first;
            while (last + 1 < m_rawPoints.size()
                   && m_rawPoints[last + 1].wavelengthUm == m_rawPoints[first].wavelengthUm) {
                ++last;
            }

            bool anyDetection = false;
            bool anyLimit = false;
            for (std::size_t i = first; i <= last; ++i) {
                anyDetection = anyDetection || !m_rawPoints[i].upperLimit;
                anyLimit = anyLimit || m_rawPoints[i].upperLimit;
            }

            if (anyDetection && anyLimit) {
                // A detection and an upper limit are not two measurements to
                // add up: summing 10 Jy and a "< 5 Jy" would hand the fit a
                // measured 15 Jy that nobody observed. The whole group stays as
                // it is — no partial sums — and the log says where and why.
                refused.append(QString::number(m_rawPoints[first].wavelengthUm));
                for (std::size_t i = first; i <= last; ++i) {
                    summed.push_back(m_rawPoints[i]);
                    groups.push_back({ static_cast<int>(i) });
                }
                first = last + 1;
                continue;
            }

            visivo::SedPoint total = m_rawPoints[first];
            total.alternative = false;
            std::vector<int> members{ static_cast<int>(first) };
            for (std::size_t i = first + 1; i <= last; ++i) {
                const visivo::SedPoint &branch = m_rawPoints[i];
                total.fluxJy += branch.fluxJy;
                total.catalogueFluxJy += branch.catalogueFluxJy;
                total.catalogueErrorJy = std::hypot(total.catalogueErrorJy,
                                                    branch.catalogueErrorJy);
                // In quadrature, not the legacy's linear sum: the branches are
                // independent measurements, and adding their errors linearly
                // overstates the uncertainty of the total.
                total.errorJy = std::sqrt(total.errorJy * total.errorJy
                                          + branch.errorJy * branch.errorJy);
                // The summed source is at least as large as its largest part.
                total.sizeArcsec = std::max(total.sizeArcsec, branch.sizeArcsec);
                if (branch.sizeScale != total.sizeScale)
                    total.sizeScale = std::numeric_limits<double>::quiet_NaN();
                // The aggregate is in the fit if any of its branches was: a band
                // the user had excluded outright stays excluded.
                total.use = total.use || branch.use;
                members.push_back(static_cast<int>(i));
            }
            if (members.size() > 1) {
                total.label = u"%1 (+%2 branches summed)"_s.arg(total.label)
                                      .arg(members.size() - 1);
            }
            summed.push_back(total);
            groups.push_back(std::move(members));
            first = last + 1;
        }

        if (!refused.isEmpty()) {
            m_log->append(u"Not collapsed at %1 µm: the band mixes a detection with an "
                          u"upper limit, and those cannot be added together."_s
                                  .arg(refused.join(u", "_s)));
        }
        m_sed.points = std::move(summed);
        m_rowBranches = std::move(groups);
        m_displayedBaseline = m_sed.points;
    }
}

void SedWindow::applyDefaults(const BackendSedDefaults &defaults)
{
    const auto apply = [](const QVector<double> &range, QDoubleSpinBox *minBox,
                          QDoubleSpinBox *maxBox, QSpinBox *stepBox) {
        if (range.size() != 3 || !minBox || !maxBox || !stepBox)
            return;
        minBox->setValue(range[0]);
        maxBox->setValue(range[1]);
        stepBox->setValue(static_cast<int>(range[2]));
    };
    apply(defaults.massRange, m_massMin, m_massMax, m_massSteps);
    apply(defaults.tempRange, m_tempMin, m_tempMax, m_tempSteps);
    apply(defaults.betaRange, m_betaMin, m_betaMax, m_betaSteps);
    apply(defaults.lambda0Range, m_lambda0Min, m_lambda0Max, m_lambda0Steps);
    apply(defaults.scaleRange, m_scaleMin, m_scaleMax, m_scaleSteps);
    if (m_kappaRef && defaults.kappaRef > 0.0)
        m_kappaRef->setValue(defaults.kappaRef);
    if (m_lambdaRef && defaults.lambdaRefUm > 0.0)
        m_lambdaRef->setValue(defaults.lambdaRefUm);
    // defaults.distancePc is deliberately not applied: the distance is required.
    m_modelsServiceUrl = defaults.modelsServiceUrl;
}

// ── interaction ───────────────────────────────────────────────────────────────

void SedWindow::onBandTableChanged(int row, int column)
{
    if (m_updatingTable || row < 0 || static_cast<std::size_t>(row) >= m_sed.points.size())
        return;
    visivo::SedPoint &point = m_sed.points[static_cast<std::size_t>(row)];
    if (column == ColFlux || column == ColError) {
        QTableWidgetItem *item = m_bandTable->item(row, column);
        if (!item || m_branchesCollapsed)
            return;
        const QString text = item->text().trimmed();
        double &target = column == ColFlux ? point.fluxJy : point.errorJy;
        // The cell shows a rounded value; committing it unchanged must not
        // overwrite the full-precision number behind it.
        const QString shown = column == ColError && target <= 0.0 ? u"—"_s
                                                                   : formatQuantity(target);
        if (text == shown) {
            QTimer::singleShot(0, this, [this]() { refreshBandTable(); });
            return;
        }
        // The table writes numbers in the C locale, so that is tried first: in
        // a locale whose group separator is "." the system parse would read a
        // shown 1.234 Jy back as 1234 Jy.
        bool ok = false;
        double value = text.toDouble(&ok);
        if (!ok) {
            QLocale locale;
            locale.setNumberOptions(QLocale::RejectGroupSeparator);
            value = locale.toDouble(text, &ok);
        }
        const bool valid = ok && std::isfinite(value)
                && (column == ColFlux ? value > 0.0 : value >= 0.0);
        if (!valid) {
            m_log->append(u"Not a valid %1: “%2”. A flux must be a positive number of Jy, "
                          u"an error zero or more."_s
                                  .arg(column == ColFlux ? u"flux"_s : u"error"_s,
                                       text.toHtmlEscaped()));
            QTimer::singleShot(0, this, [this]() { refreshBandTable(); });
            return;
        }
        target = value;
        // A typed value is the user's own number: switching the 250 µm scaling
        // off later must not divide it by a factor it never had. The other
        // quantity of the row keeps its scaled value, now as typed in.
        point.sizeScale = 1.0;
        point.edited = true;
        if (row < static_cast<int>(m_rowBranches.size())
            && m_rowBranches[static_cast<std::size_t>(row)].size() == 1) {
            const int member = m_rowBranches[static_cast<std::size_t>(row)].front();
            if (member >= 0 && static_cast<std::size_t>(member) < m_rawPoints.size()) {
                visivo::SedPoint &raw = m_rawPoints[static_cast<std::size_t>(member)];
                (column == ColFlux ? raw.fluxJy : raw.errorJy) = value;
                raw.sizeScale = 1.0;
                raw.edited = true;
            }
        }
        // Deferred: rebuilding the items inside their own cellChanged would
        // delete the item Qt is still editing.
        QTimer::singleShot(0, this, [this]() {
            refreshBandTable();
            replot();
        });
        markResultsStale();
        updateIdleStatus();
        return;
    }
    if (column == ColUse)
        point.use = m_bandTable->item(row, ColUse)->checkState() == Qt::Checked;
    else if (column == ColUpperLimit)
        point.upperLimit = m_bandTable->item(row, ColUpperLimit)->checkState() == Qt::Checked;
    else
        return;

    propagateEditsToRawPoints();
    markResultsStale();
    updateIdleStatus();
    syncPlotSelection();
    // The thick model's size follows the bands actually in use.
    if (m_sizeArcsec) {
        const double size = visivo::SedBuilder::representativeSizeArcsec(m_sed.points);
        if (size > 0.0)
            m_sizeArcsec->setValue(size);
    }
    replot();
}

QVector<int> SedWindow::selectedRows() const
{
    QVector<int> rows;
    for (int row = 0; row < static_cast<int>(m_sed.points.size()); ++row) {
        if (m_sed.points[static_cast<std::size_t>(row)].use)
            rows.append(row);
    }
    return rows;
}

QVector<QVector<int>> SedWindow::selectedBranches() const
{
    QVector<QVector<int>> branches;
    for (int row : selectedRows()) {
        QVector<int> members;
        if (row >= 0 && static_cast<std::size_t>(row) < m_rowBranches.size()) {
            for (int member : m_rowBranches[static_cast<std::size_t>(row)])
                members.append(member);
        }
        branches.append(members);
    }
    return branches;
}

QVector<BackendSedPoint> SedWindow::selectedPoints() const
{
    QVector<BackendSedPoint> points;
    for (const visivo::SedPoint &point : m_sed.points) {
        if (!point.use)
            continue;
        BackendSedPoint out;
        out.wavelengthUm = point.wavelengthUm;
        out.fluxJy = point.fluxJy;
        out.errorJy = point.errorJy;
        out.upperLimit = point.upperLimit;
        points.append(out);
    }
    return points;
}

QVector<double> SedWindow::rangeFrom(QDoubleSpinBox *minBox, QDoubleSpinBox *maxBox,
                                     QSpinBox *stepBox) const
{
    if (!minBox || !maxBox || !stepBox)
        return {};
    return { minBox->value(), maxBox->value(), static_cast<double>(stepBox->value()) };
}

void SedWindow::runGreybodyFit()
{
    if (m_fitWatcher.isRunning())
        return;
    double distancePc = 0.0;
    if (!requireDistance(&distancePc, u"SED fit"_s))
        return;
    // Before the bands are read: unticking changes which ones are fitted.
    if (!confirmColdDustBands())
        return;
    const QVector<BackendSedPoint> points = selectedPoints();
    if (distinctDetectionWavelengths(points) < 2) {
        QMessageBox::warning(this, u"SED fit"_s,
                             u"Select at least two detections at different wavelengths. Two "
                             u"branches of the same band are two measurements of one point on "
                             u"the spectrum, and upper limits constrain the fit but cannot "
                             u"define it."_s);
        return;
    }

    BackendSedFitRequest request;
    request.model = m_modelCombo->currentData().toString();
    request.points = points;
    request.distancePc = distancePc;
    request.kappaRef = m_kappaRef->value();
    request.lambdaRefUm = m_lambdaRef->value();
    request.colourCorrection = m_colourCorrection->isChecked();
    request.sizeArcsec = m_sizeArcsec->value();
    request.massRange = rangeFrom(m_massMin, m_massMax, m_massSteps);
    request.tempRange = rangeFrom(m_tempMin, m_tempMax, m_tempSteps);
    request.betaRange = rangeFrom(m_betaMin, m_betaMax, m_betaSteps);
    request.lambda0Range = rangeFrom(m_lambda0Min, m_lambda0Max, m_lambda0Steps);
    request.scaleRange = rangeFrom(m_scaleMin, m_scaleMax, m_scaleSteps);
    request.sourceLabel = m_sed.sourceLabel;

    if ((request.model == u"thick"_s || request.model == u"both"_s)
        && request.sizeArcsec <= 0.0) {
        if (request.model == u"thick"_s) {
            QMessageBox::warning(this, u"SED fit"_s,
                                 u"The optically thick model needs a source size, and this "
                                 u"catalogue gives none. Type one in the Fit tab."_s);
            return;
        }
        m_log->append(u"No source size available: only the optically thin model will be fitted."_s);
    }

    m_pending = FitProvenance{ selectedRows(), selectedBranches(), points, request.distancePc,
                               request.kappaRef,
                               request.lambdaRefUm, request.sizeArcsec,
                               request.colourCorrection, request.model, m_inputRevision };
    m_pending.observedForLuminosity = visivo::SedBuilder::observedLuminosityPoints(m_sed.points);

    setBusy(true, u"Fitting…"_s);
    const QString url = m_backendUrl;
    const QString token = m_backendToken;
    m_fitWatcher.setFuture(QtConcurrent::run([url, token, request]() {
        if (url.isEmpty()) {
            BackendSedFitResult failure;
            failure.error = u"No backend is configured to run the fit."_s;
            return failure;
        }
        BackendClient client(url, token);
        return client.requestSedFit(request);
    }));
}

void SedWindow::onGreybodyFitFinished()
{
    setBusy(false);
    const BackendSedFitResult result = m_fitWatcher.result();
    if (!result.valid) {
        m_log->append(u"<b>Fit failed:</b> %1"_s.arg(result.error.toHtmlEscaped()));
        updateIdleStatus();
        QMessageBox::warning(this, u"SED fit"_s, result.error);
        return;
    }

    m_fits = result.fits;
    m_provenance = m_pending;
    // The user is free to edit while the fit runs. Comparing the revision the
    // request carried with the current one is the only way to know whether the
    // answer still describes what is on screen.
    m_resultsStale = m_provenance.revision != m_inputRevision;
    showFitResults();
    if (m_resultsStale) {
        m_log->append(u"<i>The inputs changed while this fit was running: it describes the "
                      u"previous selection. Run it again.</i>"_s);
    }
    replot();
    m_tabs->setCurrentIndex(2);
    updateIdleStatus();
    for (const BackendSedFit &fit : m_fits)
        announceProduct(fit);
}

bool SedWindow::requireDistance(double *distancePc, const QString &title)
{
    const std::optional<double> value = visivo::lte::optionalNumber(m_distance->text());
    if (value && std::isfinite(*value) && *value > 0.0) {
        *distancePc = *value;
        return true;
    }
    m_distance->setStyleSheet(u"QLineEdit { border: 1px solid #d9534f; }"_s);
    m_tabs->setCurrentIndex(1);   // the Fit tab, where the field is
    m_distance->setFocus();
    QMessageBox::warning(this, title,
                         m_distance->text().trimmed().isEmpty()
                                 ? u"Type the distance to the source, in parsecs (Fit tab). The "
                                   u"mass scales with the distance squared, so there is no "
                                   u"default."_s
                                 : u"The distance is not a positive number of parsecs."_s);
    return false;
}

bool SedWindow::confirmColdDustBands()
{
    propagateEditsToRawPoints();
    const std::vector<double> shortBands = visivo::SedBuilder::tickedBandsShorterThan(
            m_rawPoints, visivo::SedBuilder::kColdDustMinWavelengthUm);
    if (shortBands.empty() || shortBands == m_coldDustAccepted)
        return true;
    QStringList names;
    for (double wavelength : shortBands)
        names << QString::number(wavelength, 'g', 4);
    QMessageBox box(QMessageBox::Warning, u"SED fit"_s,
                    u"Bands shorter than %1 µm are ticked (%2 µm)."_s
                            .arg(visivo::SedBuilder::kColdDustMinWavelengthUm, 0, 'g', 4)
                            .arg(names.join(u", "_s)),
                    QMessageBox::NoButton, this);
    box.setInformativeText(
            u"A greybody describes cold dust. Emission at these wavelengths comes from warmer "
            u"material, and fitting it with the rest usually pulls the temperature up and "
            u"leaves a poor fit."_s);
    QPushButton *exclude = box.addButton(u"Exclude them"_s, QMessageBox::AcceptRole);
    QPushButton *keep = box.addButton(u"Fit anyway"_s, QMessageBox::ActionRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(exclude);
    box.exec();
    if (box.clickedButton() == keep) {
        // The user knows their SED: not asked again for these bands, but asked if
        // the set of ticked short bands changes.
        m_coldDustAccepted = shortBands;
        return true;
    }
    if (box.clickedButton() != exclude)
        return false;
    if (!visivo::SedBuilder::untickBandsShorterThan(
                m_rawPoints, visivo::SedBuilder::kColdDustMinWavelengthUm)) {
        QMessageBox::information(
                this, u"SED fit"_s,
                u"Fewer than two bands remain above %1 µm, so the short ones stay in the fit."_s
                        .arg(visivo::SedBuilder::kColdDustMinWavelengthUm, 0, 'g', 4));
        return true;
    }
    m_log->append(u"Unticked the bands shorter than %1 µm: %2 µm."_s
                          .arg(visivo::SedBuilder::kColdDustMinWavelengthUm, 0, 'g', 4)
                          .arg(names.join(u", "_s)));
    // The field shows the limit now in force.
    if (m_fitMinWavelength) {
        const QSignalBlocker blocker(m_fitMinWavelength);
        m_fitMinWavelength->setValue(visivo::SedBuilder::kColdDustMinWavelengthUm);
        m_appliedFitMin = visivo::SedBuilder::kColdDustMinWavelengthUm;
    }
    rebuildDisplayedPoints();
    photometryChanged();
    return true;
}

void SedWindow::runModelFit()
{
    if (m_modelWatcher.isRunning())
        return;
    double distancePc = 0.0;
    if (!requireDistance(&distancePc, u"Theoretical models"_s))
        return;
    const QVector<BackendSedPoint> points = selectedPoints();
    if (distinctDetectionWavelengths(points) < 2) {
        QMessageBox::warning(this, u"Theoretical models"_s,
                             u"Select at least two bands at different wavelengths."_s);
        return;
    }

    setBusy(true, u"Querying the model grid…"_s);
    const QString url = m_backendUrl;
    const QString token = m_backendToken;
    const QString service = m_modelsServiceUrl;
    const QString label = m_sed.sourceLabel;
    const double distance = distancePc;
    const double prefilter = m_prefilter->value();
    const double midIr = m_weightMidIr->value();
    const double farIr = m_weightFarIr->value();
    const double submm = m_weightSubmm->value();
    const double deltaChi2 = m_deltaChi2->value();
    m_modelWatcher.setFuture(QtConcurrent::run(
            [url, token, points, distance, prefilter, midIr, farIr, submm, deltaChi2,
             service, label]() {
                if (url.isEmpty()) {
                    BackendSedModelsResult failure;
                    failure.error = u"No backend is configured to run the model fit."_s;
                    return failure;
                }
                BackendClient client(url, token);
                return client.requestSedModels(points, distance, prefilter, midIr, farIr,
                                               submm, deltaChi2, service, label);
            }));
}

void SedWindow::onModelFitFinished()
{
    setBusy(false);
    const BackendSedModelsResult result = m_modelWatcher.result();
    if (!result.valid) {
        m_log->append(u"<b>Model fit failed:</b> %1"_s.arg(result.error.toHtmlEscaped()));
        updateIdleStatus();
        QMessageBox::warning(this, u"Theoretical models"_s, result.error);
        return;
    }

    m_models = result.models;
    m_modelTable->setRowCount(0);
    m_modelTable->setColumnCount(result.columns.size());
    m_modelTable->setHorizontalHeaderLabels(result.columns);
    for (int row = 0; row < m_models.size(); ++row) {
        m_modelTable->insertRow(row);
        for (int column = 0; column < result.columns.size(); ++column) {
            const QVariant value = m_models[row].fields.value(result.columns[column]);
            const QString text = value.typeId() == QMetaType::Double
                    ? formatValue(value.toDouble())
                    : value.toString();
            m_modelTable->setItem(row, column, readOnlyItem(text));
        }
    }
    m_modelTable->resizeColumnsToContents();

    QString summary = u"%1 model(s) returned"_s.arg(result.totalModels);
    if (result.truncated)
        summary += u", showing the %1 best"_s.arg(m_models.size());
    if (result.skippedModels > 0)
        summary += u"; %1 row(s) had no usable χ² and were dropped"_s.arg(result.skippedModels);
    m_log->append(summary + u"."_s);

    m_tabs->setCurrentIndex(3);
    updateIdleStatus();
    if (!m_models.isEmpty())
        m_modelTable->selectRow(0);
}

void SedWindow::onModelSelected()
{
    const QModelIndexList selected = m_modelTable->selectionModel()->selectedRows();
    if (selected.isEmpty())
        return;
    replot();
}

void SedWindow::clearFits()
{
    m_fits.clear();
    m_models.clear();
    m_modelTable->setRowCount(0);
    m_resultTable->setRowCount(0);
    if (m_resultNotes)
        m_resultNotes->hide();
    if (m_fitUsed)
        m_fitUsed->hide();
    m_log->clear();
    m_resultsStale = false;
    updateIdleStatus();
    replot();
}

// ── plotting ──────────────────────────────────────────────────────────────────

void SedWindow::replot()
{
    if (!m_plot)
        return;
    m_plot->clearPlottables();
    m_plot->clearItems();

    const bool logAxes = m_logAxes && m_logAxes->isChecked();
    // A log axis cannot show a non-positive value; the SED builder already
    // refuses non-positive fluxes, so the only risk is an empty selection.
    if (logAxes) {
        m_plot->xAxis->setScaleType(QCPAxis::stLogarithmic);
        m_plot->yAxis->setScaleType(QCPAxis::stLogarithmic);
        auto ticker = QSharedPointer<QCPAxisTickerLog>::create();
        m_plot->xAxis->setTicker(ticker);
        m_plot->yAxis->setTicker(QSharedPointer<QCPAxisTickerLog>::create());
    } else {
        m_plot->xAxis->setScaleType(QCPAxis::stLinear);
        m_plot->yAxis->setScaleType(QCPAxis::stLinear);
        m_plot->xAxis->setTicker(QSharedPointer<QCPAxisTicker>::create());
        m_plot->yAxis->setTicker(QSharedPointer<QCPAxisTicker>::create());
    }

    plotObservedPoints();

    for (const BackendSedFit &fit : m_fits)
        plotFit(fit, curveColour(fit.model == u"thick"_s ? visivo::SedPlot::Curve::Thick
                                                         : visivo::SedPlot::Curve::Thin));

    const QModelIndexList selected =
            m_modelTable ? m_modelTable->selectionModel()->selectedRows() : QModelIndexList();
    if (!selected.isEmpty()) {
        const int row = selected.first().row();
        if (row >= 0 && row < m_models.size())
            plotModel(m_models[row], curveColour(visivo::SedPlot::Curve::Model));
    }

    // The axes follow the photometry, never the models: a greybody falls to
    // 1e-60 Jy at 5 µm, and rescaling to it squeezed the bands into the top few
    // pixels. The curves are cut by the frame instead (SedPlotStyle.h).
    const visivo::SedPlot::AxisRange xRange =
            visivo::SedPlot::wavelengthRange(m_sed.points, logAxes);
    const visivo::SedPlot::AxisRange yRange = visivo::SedPlot::fluxRange(m_sed.points, logAxes);
    if (xRange.valid && yRange.valid) {
        m_plot->xAxis->setRange(xRange.lower, xRange.upper);
        m_plot->yAxis->setRange(yRange.lower, yRange.upper);
    } else {
        m_plot->rescaleAxes();
        m_plot->xAxis->scaleRange(1.15, m_plot->xAxis->range().center());
        m_plot->yAxis->scaleRange(1.30, m_plot->yAxis->range().center());
    }
    m_plot->replot();
}

void SedWindow::plotObservedPoints()
{
    m_dataGraph = nullptr;
    m_ulGraph = nullptr;
    m_dataRows.clear();
    m_ulRows.clear();

    namespace sp = visivo::SedPlot;
    const bool dark = VisivoTheme::isDark();
    const bool logAxes = m_logAxes && m_logAxes->isChecked();
    const QColor neutral(QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()));
    const QColor ink(QString::fromLatin1(VisivoTheme::kOnSurface()));
    const auto toColour = [](sp::Rgb rgb, double alpha = 1.0) {
        return QColor::fromRgbF(rgb.r / 255.0, rgb.g / 255.0, rgb.b / 255.0, alpha);
    };
    const auto withAlpha = [](QColor colour, int alpha) {
        colour.setAlpha(alpha);
        return colour;
    };
    const sp::AxisRange yRange = sp::fluxRange(m_sed.points, logAxes);
    const double floor = yRange.valid ? yRange.lower : 0.0;

    // ── The links between the bands, behind the markers ──────────────────────
    //
    // Expanded, the band-merged tree as the legacy client drew it: every
    // counterpart joined to the one it was matched with in the next band, so
    // where a band has two counterparts the SED forks. A link between two bands
    // in the fit is drawn stronger: it is the spectrum being fitted. Collapsed,
    // there is one point per band and one line through them.
    //
    // QCustomPlot draws a layer in creation order, so these go first.
    const auto addSegment = [this](const QVector<double> &sx, const QVector<double> &sy,
                                   const QPen &pen) {
        auto *segment = m_plot->addGraph();
        segment->setData(sx, sy, /*alreadySorted=*/true);
        segment->setPen(pen);
        segment->setScatterStyle(QCPScatterStyle::ssNone);
        segment->setSelectable(QCP::stNone);
        segment->removeFromLegend();
    };
    const std::vector<sp::Edge> edges =
            m_branchesCollapsed ? std::vector<sp::Edge>() : sp::treeEdges(m_sed.points);
    if (!edges.empty()) {
        for (const sp::Edge &edge : edges) {
            const visivo::SedPoint &a = m_sed.points[static_cast<std::size_t>(edge.from)];
            const visivo::SedPoint &b = m_sed.points[static_cast<std::size_t>(edge.to)];
            const bool fitted = a.use && b.use && !a.upperLimit && !b.upperLimit;
            addSegment({ a.wavelengthUm, b.wavelengthUm }, { a.fluxJy, b.fluxJy },
                       fitted ? QPen(withAlpha(ink, 200), 1.6) : QPen(withAlpha(neutral, 150), 1.0));
        }
    } else {
        QVector<double> lineX;
        QVector<double> lineY;
        for (int index : sp::singleLine(m_sed.points)) {
            lineX.append(m_sed.points[static_cast<std::size_t>(index)].wavelengthUm);
            lineY.append(m_sed.points[static_cast<std::size_t>(index)].fluxJy);
        }
        if (lineX.size() >= 2)
            addSegment(lineX, lineY, QPen(withAlpha(ink, 190), 1.4));
    }

    // ── The bands, coloured by survey ────────────────────────────────────────
    //
    // EVERY point is plotted, in the fit or not, each with its error bar. The
    // ones left out are the alternative counterparts of a band, and a SED that
    // dropped them would hide that there was a choice to make. In the fit:
    // filled. Out of it: hollow and a little faded, in the same colour.
    struct Marker
    {
        double x;
        double y;
        double below;
        double above;
        bool clipped;
    };
    struct FamilyPoints
    {
        std::vector<Marker> used;
        std::vector<Marker> unused;
    };
    std::map<sp::Family, FamilyPoints> families;
    QVector<double> x;
    QVector<double> y;
    QVector<double> ulX;
    QVector<double> ulY;
    for (int row = 0; row < static_cast<int>(m_sed.points.size()); ++row) {
        const visivo::SedPoint &point = m_sed.points[static_cast<std::size_t>(row)];
        FamilyPoints &bucket = families[sp::bandFamily(point.band, point.wavelengthUm)];
        if (point.upperLimit) {
            ulX.append(point.wavelengthUm);
            ulY.append(point.fluxJy);
            m_ulRows.push_back(row);
            continue;
        }
        x.append(point.wavelengthUm);
        y.append(point.fluxJy);
        m_dataRows.push_back(row);
        const double error = point.errorJy > 0.0 ? point.errorJy : 0.0;
        const sp::LowerArm arm = sp::lowerErrorArm(point.fluxJy, error, logAxes, floor);
        (point.use ? bucket.used : bucket.unused)
                .push_back({ point.wavelengthUm, point.fluxJy, arm.length, error, arm.clipped });
    }

    const auto addMarkers = [this](std::vector<Marker> markers, const QCPScatterStyle &style,
                                   const QColor &colour) {
        if (markers.empty())
            return;
        // Error bars are matched to the graph's points by index, and QCustomPlot
        // keeps its points sorted by key: sort them first.
        std::stable_sort(markers.begin(), markers.end(),
                         [](const Marker &a, const Marker &b) { return a.x < b.x; });
        // QCPErrorBars skips a NaN arm. A point with no error gets none (a zero
        // arm still draws its whisker across the marker), and a lower arm cut
        // by the bottom of a log axis is drawn below as a plain line instead.
        const double none = std::numeric_limits<double>::quiet_NaN();
        QVector<double> mx, my, below, above;
        for (const Marker &marker : markers) {
            mx.append(marker.x);
            my.append(marker.y);
            below.append(marker.above > 0.0 && !marker.clipped ? marker.below : none);
            above.append(marker.above > 0.0 ? marker.above : none);
        }

        // The cut arm runs from the point to the bottom of the plot, wherever the
        // user zooms or pans, with no head: an arrow would read as an upper
        // limit. Created before the markers so they paint over it.
        for (const Marker &marker : markers) {
            if (!marker.clipped)
                continue;
            auto *cut = new QCPItemLine(m_plot);
            cut->start->setCoords(marker.x, marker.y);
            cut->end->setTypeX(QCPItemPosition::ptPlotCoords);
            cut->end->setTypeY(QCPItemPosition::ptAxisRectRatio);
            cut->end->setCoords(marker.x, 1.0);
            cut->setPen(QPen(colour, 1.2));
            cut->setSelectable(false);
        }

        auto *graph = m_plot->addGraph();
        graph->setData(mx, my, /*alreadySorted=*/true);
        graph->setLineStyle(QCPGraph::lsNone);
        graph->setScatterStyle(style);
        graph->setSelectable(QCP::stNone);
        graph->removeFromLegend();
        if (std::any_of(above.cbegin(), above.cend(), [](double e) { return e > 0.0; })) {
            auto *bars = new QCPErrorBars(m_plot->xAxis, m_plot->yAxis);
            bars->setDataPlottable(graph);
            bars->setData(below, above);
            bars->setPen(QPen(colour, 1.2));
            bars->setWhiskerWidth(6);
            bars->setSelectable(QCP::stNone);
            bars->removeFromLegend();
        }
    };

    // An upper limit is not a measurement, so it is drawn as one: a bar at the
    // limit and an arrow down from it, a fixed length on screen whatever the
    // axis. Drawn before the detections (a layer paints in creation order), so
    // a marker at a nearby wavelength stays on top and is not hidden by it.
    for (int i = 0; i < ulX.size(); ++i) {
        const visivo::SedPoint &point = m_sed.points[static_cast<std::size_t>(m_ulRows[i])];
        const sp::Rgb rgb = sp::familyColour(sp::bandFamily(point.band, point.wavelengthUm), dark);
        auto *arrow = new QCPItemLine(m_plot);
        arrow->start->setCoords(ulX[i], ulY[i]);
        arrow->end->setType(QCPItemPosition::ptAbsolute);
        arrow->end->setParentAnchor(arrow->start);
        arrow->end->setCoords(0, 22);
        arrow->setPen(QPen(toColour(rgb, point.use ? 1.0 : sp::kUnusedAlpha), 1.4));
        arrow->setHead(QCPLineEnding(QCPLineEnding::esSpikeArrow, 7, 9));
        arrow->setTail(QCPLineEnding(QCPLineEnding::esBar, 8));
        arrow->setSelectable(false);
    }

    std::vector<sp::Family> present;
    for (sp::Family family : sp::familyOrder()) {
        const auto found = families.find(family);
        if (found == families.end())
            continue;
        present.push_back(family);
        const sp::Rgb rgb = sp::familyColour(family, dark);
        const QColor solid = toColour(rgb);
        const QColor faded = toColour(rgb, sp::kUnusedAlpha);
        addMarkers(found->second.unused,
                   QCPScatterStyle(QCPScatterStyle::ssCircle, QPen(faded, 1.7), Qt::NoBrush, 7.5),
                   faded);
        addMarkers(found->second.used, QCPScatterStyle(QCPScatterStyle::ssDisc, solid, solid, 9),
                   solid);
    }

    // The legend: which survey a colour is, then what filled and hollow mean.
    // Empty graphs stand in, since the marker graphs are split in and out of
    // the fit.
    const auto legendEntry = [this](const QString &name, const QCPScatterStyle &style) {
        auto *entry = m_plot->addGraph();
        entry->setName(name);
        entry->setLineStyle(QCPGraph::lsNone);
        entry->setScatterStyle(style);
        entry->setSelectable(QCP::stNone);
    };
    for (sp::Family family : present) {
        const QColor solid = toColour(sp::familyColour(family, dark));
        legendEntry(sp::familyName(family),
                    QCPScatterStyle(QCPScatterStyle::ssDisc, solid, solid, 7));
    }
    if (!x.isEmpty()) {
        legendEntry(u"In the fit"_s, QCPScatterStyle(QCPScatterStyle::ssDisc, ink, ink, 7));
        legendEntry(u"Not in the fit"_s,
                    QCPScatterStyle(QCPScatterStyle::ssCircle, QPen(ink, 1.5), Qt::NoBrush, 7));
    }
    if (!ulX.isEmpty())
        legendEntry(u"Upper limit"_s,
                    QCPScatterStyle(QCPScatterStyle::ssTriangleInverted, ink, ink, 7));

    // What the user clicks and hovers: one invisible graph for the detections
    // and one for the limits, whose data indices map back to table rows through
    // m_dataRows / m_ulRows. Added last, so they sit on top of the markers.
    const auto addHitGraph = [this](const QVector<double> &px, const QVector<double> &py) {
        auto *graph = m_plot->addGraph();
        graph->setData(px, py, /*alreadySorted=*/true);
        graph->setLineStyle(QCPGraph::lsNone);
        graph->setPen(Qt::NoPen);
        // A shape painted with no pen and no brush: QCPGraph's hit test ignores
        // a graph that has neither a line nor a scatter shape.
        graph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, QPen(Qt::NoPen),
                                               QBrush(Qt::NoBrush), 9));
        graph->setSelectable(QCP::stMultipleDataRanges);
        graph->selectionDecorator()->setPen(Qt::NoPen);
        graph->selectionDecorator()->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssNone),
                                                     QCPScatterStyle::spAll);
        graph->removeFromLegend();
        return graph;
    };
    if (!x.isEmpty())
        m_dataGraph = addHitGraph(x, y);
    if (!ulX.isEmpty())
        m_ulGraph = addHitGraph(ulX, ulY);

    syncPlotSelection();
}

void SedWindow::resetRowBranches()
{
    m_rowBranches.clear();
    m_rowBranches.reserve(m_sed.points.size());
    for (int row = 0; row < static_cast<int>(m_sed.points.size()); ++row)
        m_rowBranches.push_back({ row });
    m_displayedBaseline = m_sed.points;
}

void SedWindow::propagateEditsToRawPoints()
{
    // Every edit reaches the pristine branch list, collapsed or not. Tying this
    // to "only while expanded" meant a band unticked in the collapsed view came
    // back ticked the moment the user expanded again — the edit had nowhere to
    // live.
    //
    // Only what the user actually CHANGED is written down, though. A collapsed
    // row's Use is the OR of its branches, so copying it back unconditionally
    // would turn "one branch in, one out" into "both in" on the next expand —
    // a band the user had excluded, silently back in the fit. The baseline is
    // what the row held when the view was built; a row that still matches it
    // has not been edited, and its branches are left alone.
    if (m_rowBranches.size() != m_sed.points.size()
        || m_displayedBaseline.size() != m_sed.points.size()) {
        return;
    }
    for (std::size_t row = 0; row < m_sed.points.size(); ++row) {
        const visivo::SedPoint &point = m_sed.points[row];
        const bool useChanged = point.use != m_displayedBaseline[row].use;
        const bool limitChanged = point.upperLimit != m_displayedBaseline[row].upperLimit;
        if (!useChanged && !limitChanged)
            continue;
        for (int member : m_rowBranches[row]) {
            if (member < 0 || static_cast<std::size_t>(member) >= m_rawPoints.size())
                continue;
            visivo::SedPoint &raw = m_rawPoints[static_cast<std::size_t>(member)];
            if (useChanged)
                raw.use = point.use;
            if (limitChanged)
                raw.upperLimit = point.upperLimit;
        }
        m_displayedBaseline[row] = point;
    }
}

void SedWindow::syncPlotSelection()
{
    // setSelection() emits selectionChanged, not selectionChangedByUser, so
    // this cannot loop back through onPlotSelectionChanged. The flag guards the
    // case anyway: a future connection to the wrong signal would otherwise turn
    // a redraw into an edit of the user's choice.
    m_syncingSelection = true;
    const auto apply = [this](QCPGraph *graph, const std::vector<int> &rows) {
        if (!graph)
            return;
        QCPDataSelection selection;
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const int row = rows[static_cast<std::size_t>(i)];
            if (row >= 0 && static_cast<std::size_t>(row) < m_sed.points.size()
                && m_sed.points[static_cast<std::size_t>(row)].use) {
                selection.addDataRange(QCPDataRange(i, i + 1), /*simplify=*/false);
            }
        }
        selection.simplify();
        graph->setSelection(selection);
    };
    apply(m_dataGraph, m_dataRows);
    apply(m_ulGraph, m_ulRows);
    m_syncingSelection = false;
}

void SedWindow::showPointTooltip(QMouseEvent *event)
{
    if (!event || !m_plot)
        return;
    const QPoint pos = event->pos();

    // Nearest point among the two data families, within a few pixels. selectTest
    // reports the distance AND, through the details, which data index it was —
    // which is what maps a dot back to its row in the table.
    const auto nearest = [this, pos](QCPGraph *graph, const std::vector<int> &rows,
                                     double &bestDist, int &bestRow) {
        if (!graph || graph->dataCount() == 0)
            return;
        QVariant details;
        const double d = graph->selectTest(pos, /*onlySelectable=*/false, &details);
        if (d < 0.0 || d > 12.0 || d >= bestDist)
            return;
        const QCPDataSelection sel = details.value<QCPDataSelection>();
        if (sel.dataRangeCount() == 0)
            return;
        const int index = sel.dataRange(0).begin();
        if (index < 0 || index >= static_cast<int>(rows.size()))
            return;
        bestDist = d;
        bestRow = rows[static_cast<std::size_t>(index)];
    };

    double bestDist = std::numeric_limits<double>::max();
    int row = -1;
    nearest(m_dataGraph, m_dataRows, bestDist, row);
    nearest(m_ulGraph, m_ulRows, bestDist, row);

    if (row < 0 || row >= static_cast<int>(m_sed.points.size())) {
        QToolTip::hideText();
        return;
    }

    const visivo::SedPoint &point = m_sed.points[static_cast<std::size_t>(row)];
    QStringList lines;
    // trimmed(), because a collapsed band whose catalogue gave no designation
    // ends up with just " (+2 branches summed)" — a bold empty line.
    const QString name = !point.label.trimmed().isEmpty() ? point.label.trimmed()
                                                          : point.band.trimmed();
    if (!name.isEmpty())
        lines << u"<b>%1</b>"_s.arg(name.toHtmlEscaped());
    lines << u"λ %1 µm"_s.arg(formatValue(point.wavelengthUm));
    if (point.upperLimit)
        lines << u"flux ≤ %1 Jy (upper limit)"_s.arg(formatValue(point.fluxJy));
    else if (point.errorJy > 0.0)
        lines << u"flux %1 ± %2 Jy"_s.arg(formatValue(point.fluxJy), formatValue(point.errorJy));
    else
        lines << u"flux %1 Jy"_s.arg(formatValue(point.fluxJy));
    if (point.sizeArcsec > 0.0)
        lines << u"size %1″"_s.arg(formatValue(point.sizeArcsec));
    // The one thing the dot itself cannot say, and the reason for hovering.
    lines << (point.use ? u"<i>in the fit</i>"_s : u"<i>not in the fit</i>"_s);

    QToolTip::showText(m_plot->mapToGlobal(pos), lines.join(u"<br>"_s), m_plot);

    // Row 3 of the table is not row 3 of the plot: point the table at the same
    // band so the two views agree about what is being pointed at.
    if (m_bandTable && m_bandTable->selectionModel()) {
        const QModelIndex idx = m_bandTable->model()->index(row, 0);
        if (idx.isValid())
            m_bandTable->setCurrentIndex(idx);
    }
}

void SedWindow::onPlotSelectionChanged()
{
    if (m_syncingSelection)
        return;

    // QCustomPlot's selection semantics are "the selection is whatever you last
    // touched": a click replaces it, and a rubber band that catches one point
    // throws the rest away. Copying that straight onto the fit input meant a
    // stray drag silently dropped every other band, and the plot appeared to
    // empty itself. The gesture is interpreted instead:
    //
    //   click a point   → toggle that band, leaving the others alone
    //   drag over points → add them
    //   click empty space → change nothing
    //
    // which is the promise the table's checkboxes already make, and needs no
    // modifier key to be useful.
    QVector<int> picked;
    const auto pick = [&picked](QCPGraph *graph, const std::vector<int> &rows) {
        if (!graph)
            return;
        const QCPDataSelection selection = graph->selection();
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            if (selection.contains(QCPDataSelection(QCPDataRange(i, i + 1))))
                picked.append(rows[static_cast<std::size_t>(i)]);
        }
    };
    pick(m_dataGraph, m_dataRows);
    pick(m_ulGraph, m_ulRows);

    if (picked.isEmpty()) {
        // Nothing was hit: put the visual state back to what the fit input is,
        // rather than letting an empty selection read as "no bands chosen".
        syncPlotSelection();
        return;
    }

    const auto valid = [this](int row) {
        return row >= 0 && static_cast<std::size_t>(row) < m_sed.points.size();
    };
    if (picked.size() == 1 && valid(picked.first())) {
        visivo::SedPoint &point = m_sed.points[static_cast<std::size_t>(picked.first())];
        point.use = !point.use;
    } else {
        for (int row : picked) {
            if (valid(row))
                m_sed.points[static_cast<std::size_t>(row)].use = true;
        }
    }

    propagateEditsToRawPoints();
    refreshBandTable();
    if (m_sizeArcsec) {
        const double size = visivo::SedBuilder::representativeSizeArcsec(m_sed.points);
        if (size > 0.0)
            m_sizeArcsec->setValue(size);
    }
    markResultsStale();
    updateIdleStatus();
    // Deferred: this slot runs from QCustomPlot's own mouse handling, and
    // replot() deletes and rebuilds every plottable — including the graph whose
    // selection QCP has just changed and may still touch on the way out.
    QTimer::singleShot(0, this, [this]() { replot(); });
}

void SedWindow::plotFit(const BackendSedFit &fit, const QColor &colour)
{
    if (fit.modelWavelengthUm.isEmpty())
        return;
    auto *graph = m_plot->addGraph();
    graph->setData(fit.modelWavelengthUm, fit.modelFluxJy);
    graph->setPen(QPen(colour, 2));
    const QString name = fit.model == u"thick"_s ? u"Optically thick"_s : u"Optically thin"_s;
    // formatValue renders a NaN as an em dash, but "χ²ᵣ = —" reads as a
    // formatting failure; an under-determined fit has a χ² and no χ²ᵣ.
    graph->setName(std::isfinite(fit.chi2Reduced)
                           ? u"%1  (χ²ᵣ = %2)"_s.arg(name, formatValue(fit.chi2Reduced))
                           : u"%1  (χ² = %2, no χ²ᵣ)"_s.arg(name, formatValue(fit.chi2)));
}

void SedWindow::plotModel(const BackendSedModel &model, const QColor &colour)
{
    if (model.wavelengthUm.isEmpty() || model.wavelengthUm.size() != model.fluxJy.size())
        return;
    auto *graph = m_plot->addGraph();
    graph->setData(model.wavelengthUm, model.fluxJy);
    graph->setPen(QPen(colour, 2, Qt::DashLine));
    graph->setName(u"Theoretical model (χ² = %1)"_s.arg(formatValue(model.chi2)));
}

// ── results ───────────────────────────────────────────────────────────────────

void SedWindow::showFitResults()
{
    m_resultTable->setRowCount(0);
    // A new result replaces what the log said about the old one (the photometry
    // changed, the bands unticked at opening): those lines no longer apply.
    m_log->clear();
    QStringList noteHtml;
    QStringList notePlain;
    for (const BackendSedFit &fit : m_fits) {
        const QString modelName = fit.model == u"thick"_s ? u"Thick"_s : u"Thin"_s;
        for (const QString &key : parameterOrder(fit.parameters)) {
            const int row = m_resultTable->rowCount();
            m_resultTable->insertRow(row);
            m_resultTable->setItem(row, 0, readOnlyItem(modelName));
            m_resultTable->setItem(row, 1, readOnlyItem(parameterLabel(key)));
            m_resultTable->setItem(row, 2, readOnlyItem(formatValue(fit.parameters.value(key))));
            QString uncertainty = u"—"_s;
            if (fit.uncertainties.contains(key)) {
                uncertainty = formatValue(fit.uncertainties.value(key));
                // ">" reads as "at least this wide": the Δχ² = 1 region ran
                // off the end of the searched range, so the real interval is
                // wider than the number.
                if (fit.unbounded.contains(key))
                    uncertainty = u"> %1"_s.arg(uncertainty);
            }
            m_resultTable->setItem(row, 3, readOnlyItem(uncertainty));
            if (key == u"luminosity_lsun"_s) {
                m_resultTable->item(row, 1)->setToolTip(
                        u"The fitted greybody integrated over 5–2000 µm. For a protostellar "
                        u"clump this leaves out the warm dust seen at 70 µm and shorter."_s);
            }
        }
        const double observedPlusGreybody =
                visivo::SedBuilder::observedPlusGreybodyLuminosityLsun(
                        m_provenance.observedForLuminosity,
                        std::vector<double>(fit.modelWavelengthUm.cbegin(),
                                            fit.modelWavelengthUm.cend()),
                        std::vector<double>(fit.modelFluxJy.cbegin(), fit.modelFluxJy.cend()),
                        m_provenance.distancePc);
        if (observedPlusGreybody > 0.0) {
            const int lumRow = m_resultTable->rowCount();
            m_resultTable->insertRow(lumRow);
            m_resultTable->setItem(lumRow, 0, readOnlyItem(modelName));
            m_resultTable->setItem(lumRow, 1, readOnlyItem(u"L_bol, observed + greybody (L☉)"_s));
            m_resultTable->item(lumRow, 1)->setToolTip(
                    u"Elia et al. (2017) recipe for a clump with a 70 µm detection: the observed "
                    u"fluxes from 20 to 160 µm joined by a trapezoid in F_ν, plus the greybody "
                    u"beyond 160 µm."_s);
            m_resultTable->setItem(lumRow, 2, readOnlyItem(formatValue(observedPlusGreybody)));
            m_resultTable->setItem(lumRow, 3, readOnlyItem(u"—"_s));
        }
        const int row = m_resultTable->rowCount();
        m_resultTable->insertRow(row);
        m_resultTable->setItem(row, 0, readOnlyItem(modelName));
        m_resultTable->setItem(row, 1, readOnlyItem(u"χ² / χ²ᵣ (dof)"_s));
        m_resultTable->setItem(row, 2, readOnlyItem(u"%1 / %2 (%3)"_s
                                                            .arg(formatValue(fit.chi2),
                                                                 formatValue(fit.chi2Reduced))
                                                            .arg(fit.dof)));
        if (!std::isfinite(fit.chi2Reduced))
            m_resultTable->item(row, 1)->setText(u"χ² (dof) — no reduced χ²"_s);
        m_resultTable->setItem(row, 3, readOnlyItem(u"%1 band(s), %2 UL"_s
                                                            .arg(fit.bandsUsed)
                                                            .arg(fit.bandsUpperLimit)));
        // Notes that belong to the result, not to the log scrolling past below it:
        // one paragraph each, in the label under the table.
        const auto addNote = [&](const QString &title, const QString &text) {
            noteHtml << u"<p style='margin:0 0 4px 0'><b>%1, %2:</b> %3</p>"_s
                                .arg(modelName.toHtmlEscaped(), title.toHtmlEscaped(),
                                     text.toHtmlEscaped());
            notePlain << u"%1, %2: %3"_s.arg(modelName, title, text);
        };
        // The backend words these, once: the same sentence is its warning.
        if (!fit.poorFitNote.isEmpty())
            addNote(u"Poor fit"_s, fit.poorFitNote);
        if (!fit.rangeEdgeNote.isEmpty())
            addNote(u"Range edge"_s, fit.rangeEdgeNote);
    }
    m_resultTable->resizeColumnsToContents();
    // The inputs of this result, from what was sent (m_provenance), not from the fields,
    // which the user may have edited since.
    std::vector<visivo::SedBuilder::SentBand> bands;
    for (const BackendSedPoint &p : m_provenance.points)
        bands.push_back({ p.wavelengthUm, p.upperLimit, p.fluxJy });
    m_fitUsed->setText(
            visivo::SedBuilder::bandsUsedText(bands) + u"\n"_s
            + visivo::SedBuilder::parametersUsedText(
                    m_provenance.model, m_provenance.distancePc, m_provenance.kappaRef,
                    m_provenance.lambdaRefUm, m_provenance.sizeArcsec,
                    m_provenance.colourCorrection));
    m_fitUsed->show();
    m_resultNotes->setText(noteHtml.join(QString()));
    m_resultNotes->setToolTip(notePlain.join(u"\n"_s));
    m_resultNotes->setVisible(!noteHtml.isEmpty());

    for (const BackendSedFit &fit : m_fits) {
        for (const QString &warning : fit.warnings) {
            // Already shown under the table.
            if (warning == fit.poorFitNote || warning == fit.rangeEdgeNote)
                continue;
            m_log->append(u"<b>%1:</b> %2"_s.arg(fit.model, warning.toHtmlEscaped()));
        }
    }
}

void SedWindow::updateIdleStatus()
{
    // An empty status bar under an unfitted SED says nothing about what the
    // window is for. Say what is loaded, and what the next step is.
    //
    // setBusy(false) clears the label, so every completion path — including the
    // failures — has to come back through here, or the window ends up with a
    // blank status line and no explanation.
    if (!m_statusLabel || m_fitWatcher.isRunning() || m_modelWatcher.isRunning())
        return;
    if (m_resultsStale) {
        m_statusLabel->setText(u"Results are out of date — run the fit again"_s);
        return;
    }
    int used = 0;
    int limits = 0;
    double shortest = 0.0;
    double longest = 0.0;
    for (const visivo::SedPoint &point : m_sed.points) {
        if (!point.use)
            continue;
        ++used;
        if (point.upperLimit)
            ++limits;
        if (shortest == 0.0 || point.wavelengthUm < shortest)
            shortest = point.wavelengthUm;
        longest = std::max(longest, point.wavelengthUm);
    }
    QString text = u"%1 band(s) selected"_s.arg(used);
    if (used > 0)
        text += u", %1–%2 µm"_s.arg(QString::number(shortest, 'g', 4),
                                    QString::number(longest, 'g', 4));
    if (limits > 0)
        text += u" (%1 upper limit(s))"_s.arg(limits);
    text += m_fits.isEmpty() ? u" · no fit yet"_s
                             : u" · %1 fit(s) plotted"_s.arg(m_fits.size());
    m_statusLabel->setText(text);
}

void SedWindow::markResultsStale()
{
    ++m_inputRevision;
    if (m_fits.isEmpty() || m_resultsStale)
        return;
    m_resultsStale = true;
    m_log->append(u"<i>The photometry changed after the last fit: the curves and results "
                  u"shown belong to the previous selection. Run the fit again.</i>"_s);
    updateIdleStatus();
}

void SedWindow::setBusy(bool busy, const QString &message)
{
    if (m_fitButton)
        m_fitButton->setEnabled(!busy);
    if (m_modelButton)
        m_modelButton->setEnabled(!busy);
    if (m_statusLabel)
        m_statusLabel->setText(message);
    setCursor(busy ? Qt::BusyCursor : Qt::ArrowCursor);
}

void SedWindow::announceProduct(const BackendSedFit &fit)
{
    QVariantMap params;
    params.insert(u"model"_s, fit.model);
    params.insert(u"distance_pc"_s, m_provenance.distancePc);
    params.insert(u"kappa_ref"_s, m_provenance.kappaRef);
    params.insert(u"lambda_ref_um"_s, m_provenance.lambdaRefUm);
    params.insert(u"colour_correction"_s, m_provenance.colourCorrection);
    params.insert(u"chi2"_s, fit.chi2);
    if (std::isfinite(fit.chi2Reduced))
        params.insert(u"chi2_reduced"_s, fit.chi2Reduced);
    params.insert(u"dof"_s, fit.dof);
    params.insert(u"bands_used"_s, fit.bandsUsed);
    params.insert(u"bands_upper_limit"_s, fit.bandsUpperLimit);
    for (auto it = fit.parameters.constBegin(); it != fit.parameters.constEnd(); ++it)
        params.insert(it.key(), it.value());
    for (auto it = fit.uncertainties.constBegin(); it != fit.uncertainties.constEnd(); ++it)
        params.insert(u"err_%1"_s.arg(it.key()), it.value());
    if (!fit.warnings.isEmpty())
        params.insert(u"warnings"_s, fit.warnings);

    emit fitProduced(u"SED fit (%1) — %2"_s.arg(
                             fit.model,
                             m_sed.sourceLabel.isEmpty() ? u"source"_s : m_sed.sourceLabel),
                     params);
}

// ── export ────────────────────────────────────────────────────────────────────

int SedWindow::provenanceIndexFor(int row) const
{
    // Which entry of the recorded request this row IS, by the branches behind
    // it. Matching on wavelength (and flux) instead cannot tell a branch that
    // was fitted from one that was not, and after a collapse it paired the
    // summed point with one of its own parts.
    if (row < 0 || static_cast<std::size_t>(row) >= m_rowBranches.size())
        return -1;
    const std::vector<int> &members = m_rowBranches[static_cast<std::size_t>(row)];
    for (int i = 0; i < m_provenance.sentBranches.size(); ++i) {
        const QVector<int> &sent = m_provenance.sentBranches[i];
        if (sent.size() != static_cast<int>(members.size()))
            continue;
        bool same = true;
        for (int j = 0; j < sent.size() && same; ++j)
            same = sent[j] == members[static_cast<std::size_t>(j)];
        if (same)
            return i;
    }
    return -1;
}

void SedWindow::exportSed()
{
    const QString path = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile,
            u"Export SED"_s,
            m_sed.sourceLabel.isEmpty() ? u"sed.csv"_s : u"%1_sed.csv"_s.arg(m_sed.sourceLabel),
            u"CSV files (*.csv)"_s);
    if (path.isEmpty())
        return;

    // QSaveFile: a failed or interrupted write leaves the previous file intact
    // rather than a truncated one.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, u"Export SED"_s,
                             u"Could not write %1: %2"_s.arg(path, file.errorString()));
        return;
    }

    QTextStream out(&file);
    out << "# SED";
    if (!m_sed.sourceLabel.isEmpty())
        out << " of " << m_sed.sourceLabel;
    out << "\n";
    if (!m_fits.isEmpty()) {
        // The fit's own settings, not the widgets': the user may have changed
        // them since, and a file that says one thing and holds another is worse
        // than one that says nothing.
        out << "# fitted with: model=" << m_provenance.model
            << " distance_pc=" << m_provenance.distancePc
            << " kappa_ref=" << m_provenance.kappaRef
            << " lambda_ref_um=" << m_provenance.lambdaRefUm
            << " size_arcsec=" << m_provenance.sizeArcsec
            << " colour_correction=" << (m_provenance.colourCorrection ? 1 : 0) << "\n";
        if (m_resultsStale) {
            out << "# NOTE: the photometry below changed after this fit ran; the "
                   "fitted_* columns describe the selection recorded in fit_* instead.\n";
        }
    }
    out << "wavelength_um,flux_jy,error_jy,upper_limit,used,size_arcsec,designation,"
           "catalogue_flux_jy,catalogue_error_jy,size_scale";
    if (!m_fits.isEmpty())
        out << ",fit_flux_jy,fit_error_jy,fit_upper_limit";
    for (const BackendSedFit &fit : m_fits)
        out << ",model_" << fit.model << "_jy";
    out << "\n";

    for (int i = 0; i < static_cast<int>(m_sed.points.size()); ++i) {
        const visivo::SedPoint &point = m_sed.points[static_cast<std::size_t>(i)];
        out << point.wavelengthUm << ',' << point.fluxJy << ',' << point.errorJy << ','
            << (point.upperLimit ? 1 : 0) << ',' << (point.use ? 1 : 0) << ','
            << point.sizeArcsec << ',' << '"' << QString(point.label).replace(u'"', u"\"\""_s)
            << '"' << ',' << point.catalogueFluxJy << ',' << point.catalogueErrorJy << ',';
        // Empty when summed branches were scaled by different factors.
        if (!std::isnan(point.sizeScale))
            out << point.sizeScale;
        // fitted_flux_jy is aligned with the bands that were SENT when the fit
        // ran. Row indices cannot carry that across: collapsing the branches
        // renumbers the rows, so row 2 can be 160 µm before the fit and 250 µm
        // after it, and the export would put the model of one band next to the
        // photometry of another. Match on the wavelength — and, where a band
        // has branches, on the flux as well.
        const int sent = provenanceIndexFor(i);
        if (!m_fits.isEmpty()) {
            if (sent >= 0 && sent < m_provenance.points.size()) {
                const BackendSedPoint &used = m_provenance.points[sent];
                out << ',' << used.fluxJy << ',' << used.errorJy << ','
                    << (used.upperLimit ? 1 : 0);
            } else {
                out << ",,,";
            }
        }
        for (const BackendSedFit &fit : m_fits) {
            if (sent >= 0 && sent < fit.fittedFluxJy.size())
                out << ',' << fit.fittedFluxJy[sent];
            else
                out << ',';
        }
        out << "\n";
    }

    for (const BackendSedFit &fit : m_fits) {
        out << "# fit " << fit.model << ":";
        for (const QString &key : parameterOrder(fit.parameters)) {
            out << ' ' << key << '=' << fit.parameters.value(key);
            if (fit.uncertainties.contains(key))
                out << "+/-" << fit.uncertainties.value(key);
        }
        out << " chi2=" << fit.chi2 << " dof=" << fit.dof;
        if (std::isfinite(fit.chi2Reduced))
            out << " chi2_red=" << fit.chi2Reduced;
        out << "\n";
    }

    out.flush();
    if (!file.commit()) {
        QMessageBox::warning(this, u"Export SED"_s,
                             u"Could not finish writing %1: %2"_s.arg(path, file.errorString()));
        return;
    }
    m_log->append(u"Exported to %1"_s.arg(path.toHtmlEscaped()));
}

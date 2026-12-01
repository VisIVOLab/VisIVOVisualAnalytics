#include "MassFunctionsPanel.h"

#include "qcustomplot.h"
#include "theme/VisivoTheme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDoubleValidator>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
namespace mf = visivo::massfn;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
enum VolumeMode { kBox = 0, kOwn = 1, kNone = 2 };
/// The figure's caption is cut at this many characters a line.
constexpr int kCaptionWidth = 150;

QDoubleSpinBox *newSpin(double min, double max, double value, double step, int decimals,
                        const QString &suffix, QWidget *parent)
{
    auto *spin = new QDoubleSpinBox(parent);
    spin->setRange(min, max);
    spin->setDecimals(decimals);
    spin->setSingleStep(step);
    spin->setValue(value);
    spin->setSuffix(suffix);
    spin->setKeyboardTracking(false);
    return spin;
}

QString plain(double v)
{
    return std::isfinite(v) ? QString::number(v, 'g', 4) : u"unknown"_s;
}

double numberOf(const QLineEdit *edit)
{
    // The validator takes the number as the system locale writes it (10,5): read it the same way.
    const QString text = edit->text().trimmed();
    bool ok = false;
    double v = QLocale().toDouble(text, &ok);
    if (!ok)
        v = text.toDouble(&ok);
    return ok && std::isfinite(v) ? v : kNaN;
}

const mf::Function *functionNamed(const QVector<mf::Function> &all, const QString &name)
{
    for (const mf::Function &f : all)
        if (f.name == name)
            return &f;
    return nullptr;
}

}   // namespace

MassFunctionsPanel::MassFunctionsPanel(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);

    auto *readRow = new QHBoxLayout;
    m_read = new QPushButton(u"Read volume and accretion rates"_s, this);
    m_read->setToolTip(u"Reads the comoving volume of the snapshot's box and the accretion rate "
                       u"(the BHMD block) of every black hole from the snapshot on the backend. "
                       u"Everything else below changes the figure at once."_s);
    QObject::connect(m_read, &QPushButton::clicked, this, &MassFunctionsPanel::readRequested);
    readRow->addWidget(m_read);
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    readRow->addWidget(m_status, 1);
    layout->addLayout(readRow);

    auto *grid = new QGridLayout;
    const auto label = [this](const QString &text) { return new QLabel(text, this); };
    m_volumeMode = new QComboBox(this);
    m_volumeMode->addItem(u"The comoving box"_s, kBox);
    m_volumeMode->addItem(u"A volume of my own"_s, kOwn);
    m_volumeMode->addItem(u"None: counts per dex"_s, kNone);
    m_volumeMode->setCurrentIndex(kNone);
    m_volumeMode->setToolTip(u"What the counts are divided by. The box is the right volume of a "
                             u"full cosmological box. A zoom-in simulates one region at high "
                             u"resolution: its galaxies are not a sample of the box, so give the "
                             u"volume of that region, or look at the counts."_s);
    if (auto *model = qobject_cast<QStandardItemModel *>(m_volumeMode->model()))
        model->item(kBox)->setEnabled(false);   // until the backend has read the box
    m_ownVolume = new QLineEdit(this);
    m_ownVolume->setPlaceholderText(u"comoving Mpc^3 (1e6 is accepted)"_s);
    m_ownVolume->setValidator(new QDoubleValidator(1.0e-6, 1.0e18, 6, m_ownVolume));
    m_convention = new QComboBox(this);
    m_convention->addItem(u"per Mpc³ (h removed)"_s, false);
    m_convention->addItem(u"per (Mpc/h)³"_s, true);
    m_convention->setToolTip(u"The two conventions of h: masses in Msun and volumes in Mpc³ with "
                             u"the snapshot's h divided out, or the density per (Mpc/h)³ (the "
                             u"first divided by h³). Both are in the saved files."_s);
    grid->addWidget(label(u"Volume"_s), 0, 0);
    grid->addWidget(m_volumeMode, 0, 1);
    grid->addWidget(m_ownVolume, 0, 2);
    grid->addWidget(m_convention, 0, 3);

    m_smfWidth = newSpin(0.02, 2.0, 0.2, 0.05, 2, u" dex"_s, this);
    m_smfWidth->setToolTip(u"Width of the bins of log10 M★. Their edges are multiples of it, so "
                           u"two runs share their bins."_s);
    m_minLog = new QLineEdit(this);
    m_minLog->setPlaceholderText(u"none"_s);
    m_minLog->setValidator(new QDoubleValidator(0.0, 20.0, 3, m_minLog));
    m_minLog->setToolTip(u"Leave out the objects below this log10(M★ / Msun): the resolution "
                         u"limit of the run, under which the function is not complete."_s);
    m_baldry = new QCheckBox(u"Baldry+2012"_s, this);
    m_baldry->setToolTip(u"The observed stellar mass function of galaxies at z < 0.06 (Baldry et "
                         u"al. 2012, MNRAS 421, 621: GAMA, double Schechter, Chabrier IMF, "
                         u"h = 0.7), as published and not rescaled to this run."_s);
    grid->addWidget(label(u"Stellar mass function: bins"_s), 1, 0);
    grid->addWidget(m_smfWidth, 1, 1);
    grid->addWidget(label(u"from log M★ ≥"_s), 1, 2);
    grid->addWidget(m_minLog, 1, 3);
    grid->addWidget(m_baldry, 1, 4);

    m_lfWidth = newSpin(0.05, 4.0, 0.5, 0.1, 2, u" dex"_s, this);
    m_lfWidth->setToolTip(u"Width of the bins of log10 L_bol."_s);
    m_efficiency = newSpin(0.001, 0.9, mf::kDefaultEfficiency, 0.01, 3, QString(), this);
    m_efficiency->setToolTip(u"Radiative efficiency ε: L_bol = ε Ṁ c², with Ṁ the accretion rate "
                             u"of the snapshot (BHMD). The default 0.1 is the usual thin-disc "
                             u"value; 1 Msun/yr then radiates 5.7e45 erg/s."_s);
    grid->addWidget(label(u"Black-hole luminosity function: bins"_s), 2, 0);
    grid->addWidget(m_lfWidth, 2, 1);
    grid->addWidget(label(u"radiative efficiency ε"_s), 2, 2);
    grid->addWidget(m_efficiency, 2, 3);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    layout->addLayout(grid);

    m_warning = new QLabel(this);
    m_warning->setWordWrap(true);
    m_warning->setVisible(false);
    m_warning->setStyleSheet(u"color: %1;"_s.arg(QLatin1StringView(VisivoTheme::kWarning())));
    layout->addWidget(m_warning);

    // One figure of two panels, so that the files saved from it show both functions and the
    // definitions as they are on screen. The first panel is the plot's own axis rect.
    m_plot = new QCustomPlot(this);
    m_plot->setMinimumHeight(380);
    m_smfRect = m_plot->axisRect();
    m_lfRect = new QCPAxisRect(m_plot);
    auto *panels = new QCPLayoutGrid;
    m_plot->plotLayout()->take(m_smfRect);
    panels->addElement(0, 0, m_smfRect);
    panels->addElement(0, 1, m_lfRect);
    m_plot->plotLayout()->addElement(0, 0, panels);
    QFont captionFont = m_plot->font();
    captionFont.setPointSizeF(std::max(7.0, captionFont.pointSizeF() - 2.0));
    m_caption = new QCPTextElement(m_plot, QString(), captionFont);
    m_caption->setTextFlags(Qt::AlignLeft | Qt::AlignVCenter);
    m_caption->setVisible(false);   // drawn only while a figure is saved
    // The caption is part of the saved figure only: on screen it would take the room of the
    // two panels, so the dialog shows the same lines in a box under them.
    // The two panels line up whatever their tick labels are.
    auto *group = new QCPMarginGroup(m_plot);
    m_smfRect->setMarginGroup(QCP::msTop | QCP::msBottom, group);
    m_lfRect->setMarginGroup(QCP::msTop | QCP::msBottom, group);
    m_plot->legend->setBorderPen(Qt::NoPen);
    m_plot->legend->setBrush(Qt::NoBrush);
    m_plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    layout->addWidget(m_plot, 1);

    // What the figure says under it, scrolling when long: the plot keeps its height.
    m_defs = new QPlainTextEdit(this);
    m_defs->setReadOnly(true);
    m_defs->setMaximumHeight(110);
    m_defs->setToolTip(u"The definitions that are written under the figure when it is saved, "
                       u"and in the files."_s);
    layout->addWidget(m_defs);

    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    m_note->setMinimumHeight(3 * m_note->fontMetrics().lineSpacing());
    m_note->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(m_note);

    const auto redraw = [this]() { this->update(); };
    QObject::connect(m_volumeMode, &QComboBox::currentIndexChanged, this, redraw);
    QObject::connect(m_convention, &QComboBox::currentIndexChanged, this, redraw);
    QObject::connect(m_smfWidth, &QDoubleSpinBox::valueChanged, this, redraw);
    QObject::connect(m_lfWidth, &QDoubleSpinBox::valueChanged, this, redraw);
    QObject::connect(m_efficiency, &QDoubleSpinBox::valueChanged, this, redraw);
    QObject::connect(m_baldry, &QCheckBox::toggled, this, redraw);
    QObject::connect(m_ownVolume, &QLineEdit::textChanged, this, redraw);
    QObject::connect(m_minLog, &QLineEdit::textChanged, this, redraw);
    this->update();
}

void MassFunctionsPanel::setObjects(const QVector<double> &stellarMassMsun,
                                    const QStringList &objectLines, const QStringList &caveats)
{
    m_logMass = mf::logOf(stellarMassMsun);
    m_objectLines = objectLines;
    m_caveats = caveats;
    m_haveObjects = true;
    this->update();
}

void MassFunctionsPanel::clearObjects()
{
    m_logMass.clear();
    m_objectLines.clear();
    m_caveats.clear();
    m_haveObjects = false;
    this->update();
}

void MassFunctionsPanel::setPopulation(const mf::Population &population)
{
    m_population = population;
    m_havePopulation = population.valid;
    if (auto *model = qobject_cast<QStandardItemModel *>(m_volumeMode->model()))
        model->item(kBox)->setEnabled(m_havePopulation);
    if (m_havePopulation) {
        // A full box is divided by its volume; a zoom-in only counted until the user says in
        // which volume its galaxies are.
        const QSignalBlocker block(m_volumeMode);
        m_volumeMode->setCurrentIndex(population.volume.zoomSuspected ? kNone : kBox);
    }
    this->update();
}

void MassFunctionsPanel::setReading(bool reading, const QString &text)
{
    m_read->setEnabled(!reading);
    m_status->setText(text);
}

void MassFunctionsPanel::setFigureCaption(bool on)
{
    QCPLayout *layout = m_plot->plotLayout();
    // Taken out of the layout an element still paints at its last place: hide it too.
    m_caption->setVisible(on);
    if (on) {
        // The definitions under the panels, one entry a line, cut to the figure's width.
        QStringList caption;
        for (const QString &line : this->definitions())
            caption << mf::wrapText(line, kCaptionWidth);
        m_caption->setText(caption.join(u"\n"_s));
        if (!m_caption->layout()) {
            m_plot->plotLayout()->addElement(1, 0, m_caption);
            m_plot->plotLayout()->setRowStretchFactor(1, 0.001);
        }
    } else if (m_caption->layout()) {
        layout->take(m_caption);
        m_plot->plotLayout()->simplify();
    }
}

bool MassFunctionsPanel::savePng(const QString &path, int width, int height)
{
    this->setFigureCaption(true);
    const bool ok = m_plot->savePng(path, width, height, 1.0, -1);
    this->setFigureCaption(false);
    m_plot->replot();
    return ok;
}

// The page of the saved PDF, in points. At the window's own size the caption under the
// panels would squeeze them into a strip; this page leaves room for both.
constexpr int kPdfWidth = 1000;
constexpr int kPdfHeight = 720;

bool MassFunctionsPanel::savePdf(const QString &path, const QString &title)
{
    this->setFigureCaption(true);
    const bool ok = m_plot->savePdf(path, kPdfWidth, kPdfHeight, QCP::epNoCosmetic, u"VisIVO Visual Analytics"_s, title);
    this->setFigureCaption(false);
    m_plot->replot();
    return ok;
}

void MassFunctionsPanel::setReadAllowed(bool allowed)
{
    m_read->setEnabled(allowed);
}

QCustomPlot *MassFunctionsPanel::plot() const
{
    return m_plot;
}

bool MassFunctionsPanel::hasFunctions() const
{
    return std::any_of(m_functions.cbegin(), m_functions.cend(),
                       [](const mf::Function &f) { return !f.bins.isEmpty(); });
}

double MassFunctionsPanel::chosenVolumeMpc3() const
{
    switch (m_volumeMode->currentData().toInt()) {
    case kBox:
        return m_havePopulation ? m_population.volume.mpc3 : kNaN;
    case kOwn: {
        const double v = numberOf(m_ownVolume);
        return v > 0.0 ? v : kNaN;
    }
    default:
        return kNaN;
    }
}

void MassFunctionsPanel::update()
{
    m_functions.clear();
    const double volume = chosenVolumeMpc3();
    const double h = m_havePopulation ? m_population.volume.h : kNaN;
    if (m_haveObjects)
        m_functions.append(mf::makeFunction(u"SMF"_s, m_logMass, m_smfWidth->value(), volume, h,
                                            numberOf(m_minLog)));
    if (m_havePopulation && m_population.haveBlackHoles)
        m_functions.append(mf::makeFunction(
                u"BHLF"_s, mf::logLuminosities(m_population.ratesMsunYr, m_efficiency->value()),
                m_lfWidth->value(), volume, h));
    // Without a density there is one convention left.
    m_convention->setEnabled(std::isfinite(volume) && std::isfinite(h));
    m_ownVolume->setEnabled(m_volumeMode->currentData().toInt() == kOwn);
    this->draw();
}

QString MassFunctionsPanel::volumeText() const
{
    const mf::Volume &v = m_population.volume;
    switch (m_volumeMode->currentData().toInt()) {
    case kBox:
        return u"volume: the comoving box of the snapshot, %1 Mpc^3 = %2 (Mpc/h)^3, h = %3"_s
                .arg(plain(v.mpc3), plain(v.mpcH3), plain(v.h));
    case kOwn:
        return u"volume: %1 Mpc^3 comoving, given by the user (not the box)"_s
                .arg(plain(chosenVolumeMpc3()));
    default:
        return u"no volume: counts per dex, not a number density"_s;
    }
}

QStringList MassFunctionsPanel::definitions() const
{
    QStringList out = m_objectLines;
    out << this->volumeText();
    if (m_havePopulation) {
        const mf::Volume &v = m_population.volume;
        out << u"units: masses in Msun and volumes in Mpc^3 with h = %1 divided out of the snapshot's "
               u"kpc/h and 1e10 Msun/h; phi_h per (Mpc/h)^3 is phi / h^3"_s.arg(plain(v.h));
        if (v.zoomSuspected)
            out << u"the snapshot has low-resolution particles (%1): a zoom-in, whose box volume is "
                   u"not the volume its galaxies are counted in"_s.arg(v.lowResolution);
        out << v.notes.mid(v.zoomSuspected ? 1 : 0);
    }
    if (const mf::Function *f = functionNamed(m_functions, u"SMF"_s)) {
        out << u"stellar mass function: %1 objects with a stellar mass (%2 without one, %3 below "
               u"the limit), bins of %4 dex in log10 M*/Msun with edges at multiples of the width; "
               u"phi = N / (V dlog M*), error = sqrt(N) / (V dlog M*) (Poisson)"_s
                .arg(f->used).arg(f->dropped).arg(f->belowMinimum).arg(f->width, 0, 'g', 4);
        out << m_caveats;
    }
    if (const mf::Function *f = functionNamed(m_functions, u"BHLF"_s)) {
        out << u"black-hole luminosity function: %1 of the snapshot's %2 black holes accrete; "
               u"every one counts, in or out of any object; L_bol = eps Mdot c^2 with eps = %3 and "
               u"Mdot the snapshot's accretion rate (%4); bins of %5 dex in log10 L_bol/(erg/s); "
               u"phi, error as above"_s
                .arg(f->used).arg(m_population.blackHoles).arg(m_efficiency->value(), 0, 'g', 4)
                .arg(m_population.definition).arg(f->width, 0, 'g', 4);
    }
    if (m_baldry->isChecked())
        out << u"observed: Baldry et al. 2012 (MNRAS 421, 621), GAMA z < 0.06, Chabrier IMF, h = 0.7: "
               u"double Schechter, log M* = 10.66, phi1 = 3.96e-3, alpha1 = -0.35, phi2 = 0.79e-3, "
               u"alpha2 = -1.47 (Mpc^-3 dex^-1), as published, not rescaled to this run"_s;
    return out;
}

QString MassFunctionsPanel::csv() const
{
    return mf::toCsv(m_functions, this->definitions());
}

QByteArray MassFunctionsPanel::fits() const
{
    return mf::toFits(m_functions, this->definitions());
}

void MassFunctionsPanel::drawFunction(const mf::Function &f, QCPAxisRect *rect, const QString &name,
                                      const QColor &colour)
{
    const bool perH = m_convention->currentData().toBool() && m_convention->isEnabled();
    QVector<double> x, y, below, above;
    for (const mf::Bin &b : f.bins) {
        const double phi = perH ? b.phiH : b.phi;
        const double error = perH ? b.phiHError : b.phiError;
        if (b.count <= 0 || !(phi > 0.0))
            continue;   // an empty bin has no point on a logarithmic axis
        x.append(b.logCentre());
        y.append(phi);
        // The lower whisker stops short of zero, which a logarithmic axis cannot draw.
        below.append(std::min(error, 0.99 * phi));
        above.append(error);
    }
    if (x.isEmpty())
        return;
    auto *graph = m_plot->addGraph(rect->axis(QCPAxis::atBottom), rect->axis(QCPAxis::atLeft));
    graph->setName(u"%1 (%2)"_s.arg(name).arg(f.used));
    graph->setPen(QPen(colour, 1.5));
    graph->setLineStyle(QCPGraph::lsLine);
    graph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, colour, 7));
    graph->setData(x, y, true);
    auto *errors = new QCPErrorBars(rect->axis(QCPAxis::atBottom), rect->axis(QCPAxis::atLeft));
    errors->setDataPlottable(graph);
    errors->setData(below, above);
    errors->setPen(QPen(colour, 1.2));
    errors->removeFromLegend();
}

void MassFunctionsPanel::draw()
{
    if (!m_plot)
        return;
    m_plot->clearPlottables();
    m_plot->clearItems();
    const mf::Function *smf = functionNamed(m_functions, u"SMF"_s);
    const mf::Function *lf = functionNamed(m_functions, u"BHLF"_s);
    const double volume = chosenVolumeMpc3();
    const bool density = std::isfinite(volume);
    const bool perH = m_convention->currentData().toBool() && m_convention->isEnabled();

    const QString yLabel = !density ? u"N per dex"_s
            : perH                  ? u"Φ  [(Mpc/h)⁻³ dex⁻¹]"_s
                                    : u"Φ  [Mpc⁻³ dex⁻¹]"_s;
    for (QCPAxisRect *rect : { m_smfRect.data(), m_lfRect.data() }) {
        QCPAxis *y = rect->axis(QCPAxis::atLeft);
        y->setScaleType(QCPAxis::stLogarithmic);
        // A decade or a few between labels, never the ten a short panel cannot hold.
        auto ticker = QSharedPointer<QCPAxisTickerLog>::create();
        ticker->setTickCount(4);
        y->setTicker(ticker);
        y->setNumberFormat(u"eb"_s);
        y->setNumberPrecision(0);
        y->setLabel(yLabel);
        rect->axis(QCPAxis::atBottom)->setTicker(QSharedPointer<QCPAxisTicker>::create());
    }
    m_smfRect->axis(QCPAxis::atBottom)->setLabel(u"log₁₀ M★  [Msun]"_s);
    m_lfRect->axis(QCPAxis::atBottom)->setLabel(u"log₁₀ L_bol  [erg s⁻¹]"_s);

    const QColor primary(QString::fromLatin1(VisivoTheme::kPrimary()));
    const QColor orange(214, 110, 20), green(40, 150, 90);

    // The graphs of the first panel come first (the function, then the observed one), the
    // second panel's after them.
    if (smf)
        this->drawFunction(*smf, m_smfRect, u"stellar mass function"_s, primary);
    const bool haveSmfPoints = m_plot->graphCount() > 0;
    if (m_baldry->isChecked() && haveSmfPoints && density) {
        // Over the run's masses and, always, over the range the observed function is about
        // (a run of a few massive objects must still be read against it).
        const double lo = std::min(smf->bins.first().logLo - 0.4, 8.0);
        const double hi = std::max(smf->bins.last().logHi + 0.4, 12.5);
        // Published per Mpc^3; per (Mpc/h)^3 it is divided by the same h^3 as the run's
        // points (the snapshot's h), so switching units moves both curves together.
        const double hDisplay = std::isfinite(smf->h) && smf->h > 0.0 ? smf->h : mf::kBaldryH;
        const double scale = perH ? 1.0 / std::pow(hDisplay, 3) : 1.0;
        // The Schechter cut-off falls to 1e-300 within the range: the curve stops where it is
        // more than five decades under its own maximum, so the axis can hold it with the run.
        constexpr int kSteps = 120;
        QVector<double> bx, by;
        double top = 0.0;
        for (int i = 0; i <= kSteps; ++i)
            top = std::max(top, mf::baldry2012(lo + (hi - lo) * i / kSteps) * scale);
        for (int i = 0; i <= kSteps; ++i) {
            const double m = lo + (hi - lo) * i / kSteps;
            const double phi = mf::baldry2012(m) * scale;
            if (phi > 1.0e-5 * top) {
                bx.append(m);
                by.append(phi);
            }
        }
        auto *obs = m_plot->addGraph(m_smfRect->axis(QCPAxis::atBottom),
                                     m_smfRect->axis(QCPAxis::atLeft));
        obs->setName(u"Baldry+2012 (z < 0.06)"_s);
        obs->setPen(QPen(green, 2, Qt::DashLine));
        obs->setData(bx, by, true);
    }
    const int firstPanelEnd = m_plot->graphCount();
    if (lf)
        this->drawFunction(*lf, m_lfRect, u"black-hole luminosity function"_s, orange);
    const bool haveLfPoints = m_plot->graphCount() > firstPanelEnd;
    // One legend, in the first panel: the second panel's function is named by its axis.
    for (int i = firstPanelEnd; i < m_plot->graphCount(); ++i)
        m_plot->graph(i)->removeFromLegend();

    // Each panel to its own data, with room round it.
    const auto rescale = [this](QCPAxisRect *rect, int from, int to) {
        // The range of the points themselves: rescaleAxes widens a range of one point by a
        // rule of its own.
        // (The QCPRange constructor puts the smaller value first: set the fields.)
        QCPRange xr;
        xr.lower = std::numeric_limits<double>::max();
        xr.upper = std::numeric_limits<double>::lowest();
        QCPRange yr = xr;
        for (int i = from; i < to; ++i) {
            bool found = false;
            const QCPRange kx = m_plot->graph(i)->getKeyRange(found);
            if (found) {
                xr.lower = std::min(xr.lower, kx.lower);
                xr.upper = std::max(xr.upper, kx.upper);
            }
            const QCPRange vy = m_plot->graph(i)->getValueRange(found, QCP::sdPositive);
            if (found) {
                yr.lower = std::min(yr.lower, vy.lower);
                yr.upper = std::max(yr.upper, vy.upper);
            }
        }
        QCPAxis *x = rect->axis(QCPAxis::atBottom), *y = rect->axis(QCPAxis::atLeft);
        if (xr.lower > xr.upper || yr.lower > yr.upper)
            return;
        const double pad = 0.1 * xr.size() + 0.3;
        x->setRange(xr.lower - pad, xr.upper + pad);
        // At least two decades on the axis, so that one point or one bin is a readable figure.
        double lower = yr.lower, upper = yr.upper;
        if (upper / std::max(lower, 1e-300) < 100.0) {
            const double mid = std::sqrt(lower * upper);
            lower = mid / 10.0;
            upper = mid * 10.0;
        }
        const double f = std::max(std::pow(upper / std::max(lower, 1e-300), 0.15), 1.5);
        y->setRange(lower / f, upper * f);
    };
    if (haveSmfPoints)
        rescale(m_smfRect, 0, firstPanelEnd);
    if (haveLfPoints)
        rescale(m_lfRect, firstPanelEnd, m_plot->graphCount());

    // What is missing, said in the panel that is empty.
    const auto say = [this](QCPAxisRect *rect, const QString &text) {
        auto *item = new QCPItemText(m_plot);
        item->setClipAxisRect(rect);
        item->position->setAxisRect(rect);
        item->position->setType(QCPItemPosition::ptAxisRectRatio);
        item->setPositionAlignment(Qt::AlignCenter);
        item->position->setCoords(0.5, 0.5);
        item->setText(text);
    };
    if (!haveSmfPoints)
        say(m_smfRect, m_haveObjects ? u"no object with a stellar mass"_s
                                     : u"no object table yet:\nchoose the definitions and press Compute"_s);
    if (!haveLfPoints)
        say(m_lfRect, !m_havePopulation ? u"the accretion rates are not read yet"_s
                      : !m_population.haveBlackHoles ? u"the snapshot has no black-hole table to read"_s
                                                     : u"no black hole accretes"_s);
    m_plot->legend->setVisible(haveSmfPoints);

    m_defs->setPlainText(this->definitions().join(u"\n"_s));
    m_plot->replot();
    this->updateTexts(smf, lf);
    emit this->drawn();
}

void MassFunctionsPanel::updateTexts(const mf::Function *smf, const mf::Function *lf)
{
    // The zoom-in warning leads: a density over the wrong volume reads like a result.
    QString warning;
    if (m_havePopulation && m_population.volume.zoomSuspected) {
        const int mode = m_volumeMode->currentData().toInt();
        if (mode == kBox)
            warning = u"This looks like a zoom-in (%1): the box volume is not the volume its galaxies "
                      u"are counted in, so this density is not the density of the Universe. Give "
                      u"the volume of the high-resolution region under \"A volume of my own\", or "
                      u"look at the counts."_s.arg(m_population.volume.lowResolution);
        else if (mode == kNone)
            warning = u"This looks like a zoom-in (%1): its galaxies are not a sample of the box, "
                      u"so the functions are shown as counts per dex. Give the volume of the "
                      u"high-resolution region to see a density."_s.arg(m_population.volume.lowResolution);
    }
    if (m_havePopulation && !m_population.volume.cosmological)
        warning += (warning.isEmpty() ? QString() : u" "_s)
                + u"The coordinates are not comoving: this is not a cosmological run."_s;
    m_warning->setText(warning);
    m_warning->setVisible(!warning.isEmpty());

    QStringList note;
    if (smf)
        note << u"Stellar mass function: %1 objects in %2 bins%3."_s
                        .arg(smf->used).arg(smf->bins.size())
                        .arg(smf->dropped > 0 ? u", %1 more have no stellar mass"_s.arg(smf->dropped)
                                              : QString());
    if (lf)
        note << u"Black holes: %1 of %2 accrete."_s.arg(lf->used).arg(m_population.blackHoles);
    if (m_baldry->isChecked() && !std::isfinite(chosenVolumeMpc3()))
        note << u"The observed function is a density: it needs a volume."_s;
    note << m_caveats;
    m_note->setText(note.join(u" "_s));
}

#include "LteParamBlock.h"

#include "BackendClient.h"
#include "DiagnosticsManager.h"
#include "RegionModel.h"
#include "SessionDatasetEvents.h"
#include "ToolBackgroundRun.h"
#include "ToolRunStrip.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>

using namespace Qt::StringLiterals;
namespace lte = visivo::lte;

namespace {

QLineEdit *numberField(const QString &placeholder, const QString &tip)
{
    auto *e = new QLineEdit;
    e->setPlaceholderText(placeholder);
    e->setToolTip(tip);
    e->setClearButtonEnabled(true);
    // Said to ToolParamBlock::fitControls(): the field is as wide as its longest
    // number, and its placeholder has to fit too (it is short for that reason).
    e->setProperty(ToolParamBlock::kNumberSample, QStringLiteral("-1234.5678"));
    return e;
}

QString kindText(const QString &kind)
{
    if (kind == u"cube"_s)
        return u"cube"_s;
    if (kind == u"image"_s)
        return u"2-D map"_s;
    return kind;
}

/// "name (cube)", the name cut in the middle past 18 characters: what fits a
/// combo box of the Inspector. The shape and the whole name are the tooltip.
QString shortDatasetLabel(const QString &path, const QString &id, const QString &kind)
{
    QString name = QFileInfo(path).fileName();
    if (name.isEmpty())
        name = id;
    constexpr int kKeep = 18;
    if (name.size() > kKeep)
        name = name.left(kKeep / 2) + QChar(0x2026) + name.right(kKeep / 2 - 1);
    return u"%1 (%2)"_s.arg(name, kindText(kind));
}

}   // namespace

QVector<LteParamBlock::RegionChoice>
LteParamBlock::areaRegionChoices(const visivo::regions::RegionList &regions)
{
    QVector<RegionChoice> out;
    for (const visivo::regions::Region &r : regions.regions()) {
        QJsonObject canonical = visivo::regions::toCanonical(r, 0.0);
        if (!lte::isAreaRegion(canonical))
            continue;
        canonical.remove(u"props"_s);
        out.append({ r.name.isEmpty() ? u"Region %1"_s.arg(r.id) : r.name, canonical });
    }
    return out;
}

LteParamBlock::LteParamBlock(const Context &context, QWidget *parent)
    : ToolParamBlock(parent), m_ctx(context)
{
    addNote(u"Optical depth from the ¹³CO/C¹⁸O ratio, excitation temperature, "
            u"opacity-corrected column densities, N(H₂) and mass, in LTE. Cubes are "
            u"integrated over the velocity window. A 2-D map is taken as ∫T dv in K km/s "
            u"(a ¹²CO map as its peak T in K), on the T_A* scale unless η_mb = 1."_s);

    addNote(lte::stepsText());
    addNote(lte::requiredFieldsText());

    addSection(u"Lines"_s);
    m_transition = new QComboBox;
    m_transition->addItem(u"J = 1–0"_s, u"1-0"_s);
    m_transition->addItem(u"J = 3–2"_s, u"3-2"_s);
    m_transition->setPlaceholderText(u"Choose the transition"_s);
    m_transition->setCurrentIndex(-1);
    const lte::LineGuess hostLine = lte::guessLine(m_ctx.hostRestFreqHz);
    if (!hostLine.transition.isEmpty())
        m_transition->setCurrentIndex(m_transition->findData(hostLine.transition));
    addRow(u"Transition"_s, m_transition);
    m_ds13 = new QComboBox;
    m_ds18 = new QComboBox;
    m_ds12 = new QComboBox;
    for (QComboBox *c : { m_ds13.data(), m_ds18.data(), m_ds12.data() }) {
        c->addItem(u"Listing the session's datasets…"_s);
        c->setEnabled(false);
    }
    addRow(u"¹³CO"_s, m_ds13);
    addRow(u"C¹⁸O"_s, m_ds18);
    addRow(u"¹²CO (optional)"_s, m_ds12);
    m_datasetNote = addNote({});

    m_vMin = numberField(u"from"_s, u"Start of the line's window, km/s"_s);
    m_vMax = numberField(u"to"_s, u"End of the line's window, km/s"_s);
    // Two numbers side by side, with no room for a button over their text.
    m_vMin->setClearButtonEnabled(false);
    m_vMax->setClearButtonEnabled(false);
    if (m_ctx.vMinKms && m_ctx.vMaxKms) {
        m_vMin->setText(QString::number(*m_ctx.vMinKms, 'g', 10));
        m_vMax->setText(QString::number(*m_ctx.vMaxKms, 'g', 10));
    }
    addRow(u"Velocity window [km/s]"_s, rangeRow(m_vMin, m_vMax));
    m_windowNote = addNote(
            m_ctx.windowSource.isEmpty()
                    ? u"Needed for cubes: the channels summed into W, and those outside it "
                      u"give the noise."_s
                    : u"From %1. The channels outside it give the noise."_s
                              .arg(m_ctx.windowSource));

    addSection(u"Main-beam efficiency"_s);
    const QString etaTip =
            u"Leave empty to take it from the header: 1 when TEMPSCAL, BUNIT or BTYPE says the "
            u"data are already T_mb, else BEAMEFF/FORWEFF or ETAMB. ETAL is never used: it is "
            u"the rear-spillover efficiency, already in T_A*. A typed value overrides the "
            u"header. CHIMPS (TEMPSCAL = TA*): 0.72, Rigby et al. 2016."_s;
    m_eta13 = numberField(u"from the header"_s, etaTip);
    m_eta18 = numberField(u"from the header"_s, etaTip);
    m_eta12 = numberField(u"from the header"_s, etaTip);
    addRow(u"η_mb ¹³CO"_s, m_eta13);
    addRow(u"η_mb C¹⁸O"_s, m_eta18);
    addRow(u"η_mb ¹²CO"_s, m_eta12);
    m_etaNote = addNote(u"T_mb = T_A*/η_mb. Empty: read from the header. If the header gives "
                        u"none, the run stops and asks for it."_s);

    addSection(u"Abundances and distance"_s);
    m_distance = numberField(u"none"_s,
                             u"Heliocentric distance. With the map's centre it gives R_GC "
                             u"(R₀ = 8.5 kpc); it is needed for the mass."_s);
    addRow(u"Distance [kpc]"_s, m_distance);
    m_rGc = numberField(u"from the distance"_s,
                        u"Galactocentric radius, for X and the abundances relative to H₂."_s);
    addRow(u"R_GC [kpc]"_s, m_rGc);
    m_xRatio = numberField(u"from R_GC gradients"_s,
                           u"X(¹³CO)/X(C¹⁸O) = (¹⁶O/¹⁸O)/(¹²C/¹³C). Without it, both ratios "
                           u"come from the galactocentric gradients at R_GC."_s);
    addRow(u"X(¹³CO)/X(C¹⁸O)"_s, m_xRatio);
    m_gradient = new QComboBox;
    // The names only: the line of each is under the box, where it can wrap.
    m_gradient->addItem(u"Milam et al. 2005"_s, u"milam2005"_s);
    m_gradient->addItem(u"Wilson & Rood 1994"_s, u"wilson_rood1994"_s);
    m_gradient->setToolTip(u"¹⁶O/¹⁸O is always 58.8 R_GC + 37.1 (Wilson & Rood 1994)."_s);
    addRow(u"¹²C/¹³C gradient"_s, m_gradient);
    auto *gradientNote = addNote({});
    const auto showGradient = [this, gradientNote]() {
        gradientNote->setText(m_gradient->currentData().toString() == u"milam2005"_s
                                      ? u"¹²C/¹³C = 6.21 R_GC + 18.71 (Milam et al. 2005)."_s
                                      : u"¹²C/¹³C = 7.5 R_GC + 7.6 (Wilson & Rood 1994)."_s);
    };
    QObject::connect(m_gradient, &QComboBox::currentIndexChanged, this,
                     [showGradient](int) { showGradient(); });
    showGradient();
    m_h2From = new QComboBox;
    m_h2From->addItem(u"C¹⁸O"_s, u"c18o"_s);
    m_h2From->addItem(u"¹³CO"_s, u"13co"_s);
    addRow(u"N(H₂) from"_s, m_h2From);
    m_x12co = numberField(u"8.5e-5"_s,
                          u"X(¹²CO) relative to H₂; the isotopologue's abundance is this over "
                          u"the isotopic ratio at R_GC. Empty: 8.5e-5 (Frerking et al. "
                          u"1982)."_s);
    addRow(u"X(¹²CO)"_s, m_x12co);

    addSection(u"Excitation and noise"_s);
    m_tEx = numberField(u"measured"_s,
                        u"Empty: measured, from the ¹²CO peak (assumed optically thick and "
                        u"filling the beam) if given, else from the ¹³CO peak with τ from the "
                        u"ratio of the peaks (cubes only). A typed value is an assumption."_s);
    addRow(u"Fixed T_ex [K]"_s, m_tEx);
    m_snr = new QDoubleSpinBox;
    m_snr->setRange(0.0, 100.0);
    m_snr->setDecimals(1);
    m_snr->setValue(3.0);
    m_snr->setSuffix(u" σ"_s);
    m_snr->setToolTip(u"A pixel, or a region's mean, is solved only where both W reach this "
                      u"many σ."_s);
    addRow(u"S/N threshold"_s, m_snr);

    addSection(u"Regions"_s);
    m_regionList = new QListWidget;
    m_regionList->setMaximumHeight(110);
    for (const RegionChoice &r : m_ctx.regions) {
        auto *item = new QListWidgetItem(r.name, m_regionList);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
    }
    addWidget(m_regionList);
    m_regionNote = addNote({});

    m_run = new ToolRun(this);
    QPushButton *runBtn = addButton(u"Run"_s, /*primary=*/true);
    attachRun(m_run);
    runBtn->setEnabled(false);   // until the session's datasets are listed
    QObject::connect(runBtn, &QPushButton::clicked, this, &LteParamBlock::run);
    QObject::connect(m_ds13, qOverload<int>(&QComboBox::currentIndexChanged), this,
                     [this](int) { this->refreshRegionsEnabled(); });
    for (QLineEdit *e : { m_eta13.data(), m_eta18.data(), m_eta12.data() })
        QObject::connect(e, &QLineEdit::textEdited, e,
                         [e](const QString &) { e->setStyleSheet(QString()); });

    refreshRegionsEnabled();
    listDatasets();

    // The lists follow the session while the block is open: a dataset opened or closed
    // anywhere is one more or one less to choose from (#885). Hop to the GUI thread, through
    // the application object, as the command's own gate does (LteInputGate).
    m_relist.setSingleShot(true);
    m_relist.setInterval(300);
    QObject::connect(&m_relist, &QTimer::timeout, this, [this]() {
        if (!m_busy && isVisible())
            listDatasets();
    });
    QPointer<LteParamBlock> self(this);
    m_datasetNotices = visivo::SessionDatasetEvents::subscribe([self]() {
        QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self]() {
                    if (self)
                        self->m_relist.start();
                },
                Qt::QueuedConnection);
    });
}

LteParamBlock::~LteParamBlock()
{
    visivo::SessionDatasetEvents::unsubscribe(m_datasetNotices);
}

void LteParamBlock::refreshHostContext(const Context &context)
{
    if (m_busy)
        return;
    QHash<QString, Qt::CheckState> was;
    for (int i = 0; i < m_regionList->count(); ++i)
        was.insert(m_regionList->item(i)->text(), m_regionList->item(i)->checkState());
    m_ctx.regions = context.regions;
    m_regionList->clear();
    for (const RegionChoice &r : m_ctx.regions) {
        auto *item = new QListWidgetItem(r.name, m_regionList);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(was.value(r.name, Qt::Checked));
    }
    if (m_vMin->text().trimmed().isEmpty() && m_vMax->text().trimmed().isEmpty()
        && context.vMinKms && context.vMaxKms) {
        m_vMin->setText(QString::number(*context.vMinKms, 'g', 10));
        m_vMax->setText(QString::number(*context.vMaxKms, 'g', 10));
        m_ctx.windowSource = context.windowSource;
        m_windowNote->setText(u"From %1. The channels outside it give the noise."_s
                                      .arg(context.windowSource));
    }
    refreshRegionsEnabled();
    listDatasets();
}

void LteParamBlock::listDatasets()
{
    const QString url = m_ctx.backendUrl, token = m_ctx.backendToken, session = m_ctx.sessionId;
    const QString hostId = m_ctx.hostDatasetId;
    QPointer<LteParamBlock> self(this);
    visivo::runToolInBackground<BackendSessionDatasetsResult>(
            [url, token, session]() {
                BackendClient c(url, token);
                c.setSessionId(session);
                return c.listSessionDatasets(session);
            },
            [self, hostId](BackendSessionDatasetsResult listing) {
                if (!self)
                    return;
                if (!listing.valid) {
                    self->m_datasetNote->setText(
                            u"Could not list the session's datasets: %1"_s.arg(listing.error));
                    return;
                }
                QVector<DatasetChoice> out;
                QHash<QString, int> byPath;
                int continuum = 0;
                for (const auto &d : listing.datasets) {
                    if (!lte::isInputKind(d.kind))
                        continue;
                    // A continuum map has no line to measure: not offered (issue #863).
                    if (!lte::canHoldLine(d.kind, d.bunit)) {
                        ++continuum;
                        continue;
                    }
                    const QString name = QFileInfo(d.path).fileName();
                    const QString shape = d.kind == u"cube"_s
                            ? u"%1×%2×%3"_s.arg(d.width).arg(d.height).arg(d.depth)
                            : u"%1×%2"_s.arg(d.width).arg(d.height);
                    DatasetChoice c{ d.datasetId, d.kind, d.path,
                                     u"%1  (%2, %3)"_s.arg(name.isEmpty() ? d.datasetId : name,
                                                           kindText(d.kind), shape),
                                     d.etaMbFromHeader };
                    // One row per file: a file opened twice is registered twice.
                    // The host's own id wins, so its regions stay usable.
                    const QString key = lte::inputKey(d.path, d.datasetId);
                    const auto it = byPath.constFind(key);
                    if (it == byPath.cend()) {
                        byPath.insert(key, out.size());
                        out.append(c);
                    } else if (d.datasetId == hostId) {
                        out[it.value()] = c;
                    }
                }
                self->m_leftOutContinuum = continuum;
                self->fillDatasetCombos(out);
            });
}

void LteParamBlock::fillDatasetCombos(const QVector<DatasetChoice> &datasets)
{
    // A second listing (the block shown again) keeps what the user chose; the
    // combos are enabled once the first one has been filled.
    const bool refill = m_ds13->isEnabled();
    m_datasets = datasets;
    const lte::LineGuess hostLine = lte::guessLine(m_ctx.hostRestFreqHz);
    QHash<QString, int> guessed;
    int hostIndex = -1;
    for (int i = 0; i < datasets.size(); ++i) {
        if (datasets.at(i).id == m_ctx.hostDatasetId)
            hostIndex = i;
        const QString species = lte::guessSpecies(QFileInfo(datasets.at(i).path).fileName());
        if (!species.isEmpty() && !guessed.contains(species))
            guessed.insert(species, i);
    }
    // The rest frequency of the window's own data outranks a file name: a
    // moment map named "…13co…" listed first must not take the host's place,
    // or the host's regions would be disabled.
    if (hostIndex >= 0 && !hostLine.species.isEmpty()) {
        for (auto it = guessed.begin(); it != guessed.end();)
            it = it.value() == hostIndex ? guessed.erase(it) : std::next(it);
        guessed.insert(hostLine.species, hostIndex);
    }
    const QString kept13 = m_ds13->currentData().toString();
    const QString kept18 = m_ds18->currentData().toString();
    const QString kept12 = m_ds12->currentData().toString();
    const auto fill = [&](QComboBox *combo, const QString &species, bool optional) {
        QSignalBlocker block(combo);
        combo->clear();
        if (optional)
            combo->addItem(u"None"_s);
        for (const DatasetChoice &d : datasets) {
            // The box shows a short name (a long file name would run out of the
            // Inspector); the whole label is the entry's tooltip.
            combo->addItem(shortDatasetLabel(d.path, d.id, d.kind), d.id);
            combo->setItemData(combo->count() - 1, d.label, Qt::ToolTipRole);
        }
        combo->setEnabled(true);
        const int at = guessed.value(species, -1);
        combo->setCurrentIndex(at >= 0 ? at + (optional ? 1 : 0) : (optional ? 0 : -1));
        if (!optional)
            combo->setPlaceholderText(u"Choose a dataset"_s);
    };
    fill(m_ds13, lte::k13co, false);
    fill(m_ds18, lte::kC18o, false);
    fill(m_ds12, lte::k12co, true);
    if (m_ds13->currentIndex() < 0 && !m_ctx.hostDatasetId.isEmpty()) {
        const int host = m_ds13->findData(m_ctx.hostDatasetId);
        bool hostTaken = false;
        for (QComboBox *c : { m_ds18.data(), m_ds12.data() })
            hostTaken = hostTaken || c->currentData().toString() == m_ctx.hostDatasetId;
        if (host >= 0 && !hostTaken)
            m_ds13->setCurrentIndex(host);
    }
    if (refill) {
        for (auto [combo, id] : { std::pair{ m_ds13.data(), kept13 },
                                  std::pair{ m_ds18.data(), kept18 },
                                  std::pair{ m_ds12.data(), kept12 } }) {
            const int at = combo->findData(id);
            if (at >= 0) {
                QSignalBlocker block(combo);
                combo->setCurrentIndex(at);
            }
        }
    }
    QString note = datasets.isEmpty()
            ? u"No cube or line map is open in this session."_s
            : u"Cubes and line maps (integrated K km/s or peak K) open in this session. C¹⁸O "
              u"and ¹²CO are reprojected onto the ¹³CO grid when their sky grids differ. "
              u"Beams are not matched: smooth to a common resolution first."_s;
    if (m_leftOutContinuum > 0)
        note += u" %1 continuum map(s), in a flux-density unit with no spectral part, are "
                u"not listed."_s.arg(m_leftOutContinuum);
    m_datasetNote->setText(note);
    setRunnable(!datasets.isEmpty() && !m_busy,
                datasets.isEmpty() ? tr("No cube or line map is open in this session.")
                                   : QString());
    refreshRegionsEnabled();
}

void LteParamBlock::refreshRegionsEnabled()
{
    const bool onHostGrid = !m_ctx.hostDatasetId.isEmpty()
            && m_ds13->currentData().toString() == m_ctx.hostDatasetId;
    m_regionList->setEnabled(onHostGrid && !m_ctx.regions.isEmpty());
    if (m_ctx.regions.isEmpty())
        m_regionNote->setText(u"No regions drawn in this window: the results come as maps "
                              u"only. Draw regions on the ¹³CO data for a table per region."_s);
    else if (!onHostGrid)
        m_regionNote->setText(u"Regions are measured on the ¹³CO grid: this window's regions "
                              u"are used when ¹³CO is this window's dataset."_s);
    else
        m_regionNote->setText(u"One row per region, from the region's mean W of each line; "
                              u"σ counts one independent value per beam."_s);
}

LteParamBlock::DatasetChoice LteParamBlock::chosen(QComboBox *combo) const
{
    const QString id = combo->currentData().toString();
    for (const DatasetChoice &d : m_datasets)
        if (d.id == id)
            return d;
    return {};
}

void LteParamBlock::run()
{
    if (m_busy)
        return;
    lte::Inputs in;
    in.transition = m_transition->currentData().toString();
    const DatasetChoice d13 = chosen(m_ds13), d18 = chosen(m_ds18), d12 = chosen(m_ds12);
    in.dataset13co = d13.id;
    in.datasetC18o = d18.id;
    in.dataset12co = d12.id;

    // @p key names the field to validateAll() when its text does not parse, so that the
    // checks that depend on it do not also call it missing.
    struct Field { QLineEdit *edit; std::optional<double> *target; QString name; QString key; };
    const Field fields[] = {
        { m_vMin, &in.vMinKms, u"the velocity window"_s, u"window"_s },
        { m_vMax, &in.vMaxKms, u"the velocity window"_s, u"window"_s },
        { m_eta13, &in.eta13co, u"η_mb ¹³CO"_s, u"eta"_s },
        { m_eta18, &in.etaC18o, u"η_mb C¹⁸O"_s, u"eta"_s },
        { m_eta12, &in.eta12co, u"η_mb ¹²CO"_s, u"eta"_s },
        { m_xRatio, &in.xRatio, u"X(¹³CO)/X(C¹⁸O)"_s, u"xRatio"_s },
        { m_rGc, &in.rGcKpc, u"R_GC"_s, u"rGc"_s },
        { m_distance, &in.distanceKpc, u"the distance"_s, u"distance"_s },
        { m_tEx, &in.tExK, u"T_ex"_s, u"tEx"_s },
        { m_x12co, &in.x12co, u"X(¹²CO)"_s, u"x12co"_s },
    };
    // Every problem is collected and shown together (issue #863), not one per press.
    QStringList problems;
    QLineEdit *firstBad = nullptr;
    for (const Field &f : fields) {
        *f.target = lte::optionalNumber(f.edit->text());
        if (!f.edit->text().trimmed().isEmpty() && !*f.target) {
            const QString text = u"%1 is not a number."_s.arg(f.name);
            if (!problems.contains(text))
                problems << text;
            in.unparsed << f.key;
            if (!firstBad)
                firstBad = f.edit;
        }
    }
    in.carbonGradient = m_gradient->currentData().toString();
    in.h2From = m_h2From->currentData().toString();
    in.snrMin = m_snr->value();

    QStringList regionNames;
    if (m_regionList->isEnabled()) {
        for (int i = 0; i < m_regionList->count() && i < m_ctx.regions.size(); ++i) {
            if (m_regionList->item(i)->checkState() != Qt::Checked)
                continue;
            QJsonObject canonical = m_ctx.regions.at(i).canonical;
            canonical.remove(u"props"_s);
            in.regions.append(canonical);
            regionNames.append(m_ctx.regions.at(i).name);
        }
    }

    if (d13.etaFromHeader == 0)
        in.etaNotInHeader << lte::k13co;
    if (d18.etaFromHeader == 0)
        in.etaNotInHeader << lte::kC18o;
    if (d12.etaFromHeader == 0)
        in.etaNotInHeader << lte::k12co;
    problems << lte::validateAll(in, d13.kind, d18.kind, d12.kind);
    if (!problems.isEmpty()) {
        setStatus(problems.size() == 1 ? problems.first()
                                       : u"%1 things to fix:\n- %2"_s.arg(problems.size())
                                                 .arg(problems.join(u"\n- "_s)),
                  /*error=*/true);
        QStringList needEta;
        for (const QString &s : in.etaNotInHeader) {
            const bool typed = s == lte::k13co ? in.eta13co.has_value()
                    : s == lte::kC18o          ? in.etaC18o.has_value()
                                               : in.eta12co.has_value();
            if (!typed && (s != lte::k12co || (!in.dataset12co.isEmpty() && !in.tExK)))
                needEta << s;
        }
        if (!needEta.isEmpty())
            markEtaRequired(needEta);
        if (firstBad)
            firstBad->setFocus();
        return;
    }
    setStatus({});

    const QJsonObject body = lte::requestBody(in);
    QStringList prov{
        u"VisIVO Visual Analytics: LTE analysis of CO isotopologues (POST /v1/products/lte_co)"_s,
        u"Date: %1"_s.arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate)),
        u"Backend: %1"_s.arg(m_ctx.backendUrl),
        u"13CO: %1"_s.arg(d13.path.isEmpty() ? d13.id : d13.path),
        u"C18O: %1"_s.arg(d18.path.isEmpty() ? d18.id : d18.path),
    };
    if (!d12.id.isEmpty())
        prov << u"12CO: %1"_s.arg(d12.path.isEmpty() ? d12.id : d12.path);
    if (in.vMinKms && in.vMaxKms)
        prov << u"Velocity window: %1 to %2 km/s"_s.arg(*in.vMinKms, 0, 'g', 10)
                        .arg(*in.vMaxKms, 0, 'g', 10);
    if (!regionNames.isEmpty())
        prov << u"Regions: %1"_s.arg(regionNames.join(u"; "_s));
    prov << u"Request: %1"_s.arg(QString::fromUtf8(QJsonDocument(body).toJson(QJsonDocument::Compact)));

    LteRun runInfo;
    runInfo.inputs = in;
    runInfo.regionNames = regionNames;
    runInfo.provenance = prov;
    runInfo.csvBase = d13.path.isEmpty() ? d13.id : QFileInfo(d13.path).completeBaseName();
    runInfo.label13 = d13.label;
    runInfo.labelC18o = d18.label;
    runInfo.label12 = d12.label;

    const QString url = m_ctx.backendUrl, token = m_ctx.backendToken, session = m_ctx.sessionId;
    const int requestId = ++m_requestId;
    setBusy(true);
    // One synchronous request: Cancel stops waiting; the analysis itself runs on to its end
    // on the backend and its answer is dropped.
    QPointer<LteParamBlock> owner(this);
    ToolRun::Options runOptions;
    runOptions.onCancel = [owner]() {
        if (!owner)
            return;
        ++owner->m_requestId;
        owner->setBusy(false);
        emit owner->runEnded();
    };
    const quint64 runId = m_run->begin(u"Computing the LTE analysis"_s, runOptions);

    QPointer<LteParamBlock> self(this);
    visivo::runToolInBackground<BackendLteCoResult>(
            [url, token, session, body]() {
                BackendClient client(url, token);
                client.setSessionId(session);
                return client.lteCo(body);
            },
            [self, requestId, runId, session, runInfo](BackendLteCoResult result) mutable {
                if (!self)
                    return;
                if (requestId != self->m_requestId || !self->m_run->owns(runId))
                    return;
                self->setBusy(false);
                emit self->runEnded();
                if (!result.valid) {
                    self->m_run->finish(runId, ToolRun::End::Failed);   // the status line gives the reason
                    DiagnosticsManager::instance()->publish(
                            DiagnosticsLevel::Error, DiagnosticsCategory::Scientific,
                            u"LteParamBlock"_s, result.error, runInfo.inputs.dataset13co, session,
                            u"lte_co"_s);
                    self->showFailure(result.error);
                    return;
                }
                self->m_run->finish(runId, ToolRun::End::Done);
                runInfo.response = lte::parseResponse(result.payload);
                QStringList used;
                for (const lte::EtaUsed &e : lte::etaResolution(runInfo.response.assumptions)) {
                    used << u"%1 %2 (%3)"_s.arg(
                            e.species == u"all"_s ? u"all lines"_s : lte::speciesLabel(e.species),
                            lte::fmt(e.value, 4), lte::prettySpecies(e.source));
                }
                if (!used.isEmpty())
                    self->m_etaNote->setText(u"Last run used: %1."_s.arg(used.join(u"; "_s)));
                // No pixel solved: every map is NaN. Said here, where the run started, and
                // in the result's warnings, rather than left to maps that look empty (#863).
                if (const QString none = lte::noSignalWarning(runInfo.response); !none.isEmpty()) {
                    self->setStatus(none, /*error=*/true);
                    DiagnosticsManager::instance()->publish(
                            DiagnosticsLevel::Warning, DiagnosticsCategory::Scientific,
                            u"LteParamBlock"_s, none, runInfo.inputs.dataset13co, session,
                            u"lte_co"_s);
                }
                emit self->runFinished(runInfo);
            });
}

void LteParamBlock::showFailure(const QString &error)
{
    const QStringList missing = lte::etaRequiredFor(error);
    if (!missing.isEmpty()) {
        markEtaRequired(missing);
        QStringList names;
        for (const QString &s : missing)
            names << lte::speciesLabel(s);
        setStatus(u"η_mb is required for %1: the header names no main-beam efficiency. Type "
                  u"it under Main-beam efficiency (for CHIMPS ¹³CO and C¹⁸O 3–2, Rigby et al. "
                  u"2016 adopt 0.72), or 1 if the data are already T_mb."_s
                          .arg(names.join(u", "_s)),
                  /*error=*/true);
        return;
    }
    // The backend names its request fields; the block has no noise fields.
    if (error.contains(u"rms_13co"_s)) {
        setStatus(u"Fewer than 10 channels lie outside the velocity window, so the noise "
                  u"cannot be measured: narrow the window, or use a cube with more line-free "
                  u"channels."_s,
                  /*error=*/true);
        return;
    }
    setStatus(lte::prettySpecies(error), /*error=*/true);
}

void LteParamBlock::markEtaRequired(const QStringList &species)
{
    const QHash<QString, QLineEdit *> edits{ { lte::k13co, m_eta13.data() },
                                             { lte::kC18o, m_eta18.data() },
                                             { lte::k12co, m_eta12.data() } };
    for (const QString &s : species) {
        if (QLineEdit *e = edits.value(s)) {
            e->setPlaceholderText(u"required: the header names none"_s);
            e->setStyleSheet(u"QLineEdit { border: 1px solid #d9534f; }"_s);
        }
    }
    if (QLineEdit *first = edits.value(species.value(0)))
        first->setFocus();
}

void LteParamBlock::setBusy(bool busy)
{
    m_busy = busy;
    setRunnable(!busy && !m_datasets.isEmpty(),
                busy ? tr("The LTE analysis is running.") : QString());
    // Everything above the button: the fields, not the notes.
    for (QWidget *w : { static_cast<QWidget *>(m_transition), static_cast<QWidget *>(m_ds13),
                        static_cast<QWidget *>(m_ds18), static_cast<QWidget *>(m_ds12),
                        static_cast<QWidget *>(m_vMin), static_cast<QWidget *>(m_vMax),
                        static_cast<QWidget *>(m_eta13), static_cast<QWidget *>(m_eta18),
                        static_cast<QWidget *>(m_eta12), static_cast<QWidget *>(m_distance),
                        static_cast<QWidget *>(m_rGc), static_cast<QWidget *>(m_xRatio),
                        static_cast<QWidget *>(m_gradient), static_cast<QWidget *>(m_h2From),
                        static_cast<QWidget *>(m_x12co), static_cast<QWidget *>(m_tEx),
                        static_cast<QWidget *>(m_snr) })
        w->setEnabled(!busy);
    if (!busy)
        refreshRegionsEnabled();
    else
        m_regionList->setEnabled(false);
}

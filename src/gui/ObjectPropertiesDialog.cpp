#include "ObjectPropertiesDialog.h"

#include "CatalogueFormat.h"
#include "MassFunctionsPanel.h"
#include "SimulationDiagnosticsDialog.h"
#include "app/BackendTaskFollow.h"
#include "app/TaskQuitDrain.h"

#include "qcustomplot.h"
#include "WindowPlacement.h"
#include "theme/VisivoTheme.h"

#include <QAbstractTableModel>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDoubleValidator>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace op = visivo::objprops;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// Whole numbers in the table: shown without decimals, the others in 5 significant figures.
bool isCountColumn(const QString &name)
{
    return name == u"index"_s || name == u"group"_s || name == u"n_star"_s || name == u"n_gas"_s
           || name == u"n_bh"_s || name == u"bh_id"_s;
}

QString formatValue(const QString &column, double v)
{
    if (!std::isfinite(v))
        return QString::fromUtf8("–");   // not known: an object with no black hole has no mass
    if (column == u"central"_s)
        return v != 0.0 ? u"yes"_s : u"no"_s;
    if (isCountColumn(column))
        return QString::number(v, 'f', 0);
    return QString::number(v, 'g', 5);
}

/// The table of the answer, read from it in place (30 000 groups by 20 columns is no item model).
class ObjectTableModel : public QAbstractTableModel
{
public:
    ObjectTableModel(const op::Result *result, QObject *parent)
        : QAbstractTableModel(parent), m_result(result) {}

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_result->rows);
    }
    int columnCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_result->columns.size());
    }
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.column() >= m_result->columns.size())
            return {};
        const QString &name = m_result->columns[index.column()];
        const QVector<double> &values = m_result->column(name);
        if (index.row() >= values.size())
            return {};
        const double v = values[index.row()];
        if (role == Qt::DisplayRole)
            return formatValue(name, v);
        if (role == Qt::EditRole)
            return v;   // NaN for not known: the proxy sorts it first
        if (role == Qt::TextAlignmentRole)
            return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
        return {};
    }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation != Qt::Horizontal || section < 0 || section >= m_result->columns.size())
            return {};
        const QString &name = m_result->columns[section];
        if (role == Qt::DisplayRole)
            return op::columnLabel(name, m_result->units.value(name));
        if (role == Qt::ToolTipRole) {
            const QString description = m_result->descriptions.value(name);
            return description.isEmpty() ? name : u"%1: %2"_s.arg(name, description);
        }
        return {};
    }

private:
    const op::Result *m_result;
};

/// Sorts by the numbers (not-known values first, ascending or not, so the order is
/// consistent) and keeps the rows that pass the filter.
class ObjectProxy : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setResult(const op::Result *result) { m_result = result; }
    void setFilter(const op::RowFilter &filter)
    {
        m_filter = filter;
        this->invalidateFilter();
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &) const override
    {
        return !m_result || m_filter.matches(*m_result, sourceRow);
    }
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        const double a = left.data(Qt::EditRole).toDouble();
        const double b = right.data(Qt::EditRole).toDouble();
        const bool na = std::isnan(a), nb = std::isnan(b);
        if (na || nb)
            return na && !nb;
        return a < b;
    }

private:
    const op::Result *m_result{ nullptr };
    op::RowFilter m_filter;
};

void setItemEnabled(QComboBox *combo, int index, bool enabled, const QString &why)
{
    auto *model = qobject_cast<QStandardItemModel *>(combo->model());
    if (!model || index < 0 || index >= model->rowCount())
        return;
    QStandardItem *item = model->item(index);
    item->setEnabled(enabled);
    item->setToolTip(enabled ? QString() : why);
}

QString safeName(QString text)
{
    text.replace(QRegularExpression(u"[^A-Za-z0-9._-]+"_s), u"_"_s);
    return text;
}

/// The file a save picker named, with its suffix once (visivo::objprops::withFileSuffix). The
/// picker's own overwrite question was asked about the name as typed: when the suffix added
/// here makes it another file that exists, that one is asked about. Empty: no file, or the
/// user kept the existing one.
QString savePathWithSuffix(QWidget *parent, const QString &picked, const QString &suffix)
{
    const QString path = op::withFileSuffix(picked, suffix);
    if (path.isEmpty() || path == picked || !QFileInfo::exists(path))
        return path;
    const auto answer = QMessageBox::question(
            parent, u"Save"_s, u"%1 already exists. Replace it?"_s.arg(QDir::toNativeSeparators(path)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    return answer == QMessageBox::Yes ? path : QString();
}

QDoubleSpinBox *newSpin(double min, double max, double value, int decimals, const QString &suffix,
                        QWidget *parent)
{
    auto *spin = new QDoubleSpinBox(parent);
    spin->setRange(min, max);
    spin->setDecimals(decimals);
    spin->setValue(value);
    spin->setSuffix(suffix);
    spin->setKeyboardTracking(false);
    return spin;
}

constexpr int kStarType = 4, kGasType = 0, kBhType = 5;

/// Opens on the backend the particle tables of @p open (type -> reference), into @p opened. A
/// type that is not there (no black holes, no SFR) is left out and said in @p notes, but the
/// @p requiredType is the run: its absence, or a table of another backend session than
/// @p session (two tables of two sessions cannot be asked together), is the returned error.
QString openMissing(BackendClient &client, const QHash<int, QString> &open, const QString &session,
                    int requiredType, QHash<int, QString> &opened, QStringList &notes)
{
    for (auto it = open.cbegin(); it != open.cend(); ++it) {
        const BackendCatalogueInfo info =
                client.openCatalogue(it.value(), visivo::catalogueFormatForPath(it.value()));
        const QString what = it.key() == kStarType ? u"stars"_s
                : it.key() == kGasType             ? u"gas"_s
                                                   : u"black holes"_s;
        if (!info.valid) {
            if (it.key() == requiredType)
                return u"The %1 of this snapshot could not be opened on the backend: %2"_s.arg(what,
                                                                                          info.error);
            notes << u"The %1 of this snapshot could not be opened (%2): left out."_s.arg(what, info.error);
        } else if (!info.sessionId.isEmpty() && info.sessionId != session) {
            BackendClient other(client.baseUrl(), client.token());
            other.setSessionId(info.sessionId);
            QString closeError;
            other.closeDataset(info.datasetId, closeError);
            return u"The %1 of this snapshot opened in another backend session than the catalogue: "
                   u"open the snapshot from its own window first."_s.arg(what);
        } else {
            opened.insert(it.key(), info.datasetId);
        }
    }
    return {};
}

}   // namespace

ObjectPropertiesDialog::ObjectPropertiesDialog(const Source &source, SiblingSource openSibling,
                                               QWidget *parent)
    : QDialog(parent), m_source(source), m_siblingSource(std::move(openSibling))
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowTitle(u"Object properties: %1"_s.arg(source.catalogueName));
    this->resize(980, 820);
    m_facts = op::factsOf(source.cataloguePath, source.objectKind, source.snapshot);

    auto *outer = new QVBoxLayout(this);
    // The text and the definitions scroll when the screen is short, so the plot, the table and
    // the Save buttons below stay reachable.
    auto *top = new QWidget(this);
    auto *topLayout = new QVBoxLayout(top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    auto *about = new QLabel(
            u"Stellar, gas and black-hole mass, star formation rate and particle counts of every "
            u"%1 of %2, from the snapshot it was made from. Every choice below is written into "
            u"the answer and the exported files."_s.arg(
                    source.objectKind == u"group"_s ? u"group"_s : u"subhalo"_s,
                    source.catalogueName),
            this);
    about->setWordWrap(true);
    about->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    topLayout->addWidget(about);
    topLayout->addWidget(this->buildDefinitions());
    auto *topScroll = new QScrollArea(this);
    topScroll->setWidget(top);
    topScroll->setWidgetResizable(true);
    topScroll->setFrameShape(QFrame::NoFrame);
    topScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    outer->addWidget(topScroll);

    auto *runRow = new QHBoxLayout;
    m_run = new QPushButton(u"Compute"_s, this);
    m_run->setToolTip(u"Compute the properties of every object with these definitions, over the "
                      u"complete snapshot on the backend."_s);
    QObject::connect(m_run, &QPushButton::clicked, this, [this]() {
        if (const std::optional<Job> job = this->buildJob())
            this->start(*job);
    });
    runRow->addWidget(m_run);
    m_cancel = new QPushButton(u"Cancel"_s, this);
    m_cancel->setVisible(false);
    QObject::connect(m_cancel, &QPushButton::clicked, this, &ObjectPropertiesDialog::cancel);
    runRow->addWidget(m_cancel);
    m_progress = new QProgressBar(this);
    m_progress->setVisible(false);
    runRow->addWidget(m_progress, 1);
    runRow->addStretch(1);
    outer->addLayout(runRow);

    m_summary = new QLabel(this);
    m_summary->setWordWrap(true);
    m_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_summary);

    m_tabs = new QTabWidget(this);
    m_tabs->addTab(this->buildPlotTab(), u"Plot"_s);
    m_tabs->addTab(this->buildTableTab(), u"Table"_s);
    m_tabs->addTab(this->buildFunctionsTab(), u"Functions"_s);
    m_tabs->addTab(this->buildDefinitionsTab(), u"Definitions"_s);
    outer->addWidget(m_tabs, 1);
    QObject::connect(m_tabs, &QTabWidget::currentChanged, this, &ObjectPropertiesDialog::onTabChanged);

    auto *saveRow = new QHBoxLayout;
    m_savePng = new QPushButton(u"Save PNG…"_s, this);
    m_savePdf = new QPushButton(u"Save PDF…"_s, this);
    m_saveCsv = new QPushButton(u"Save CSV…"_s, this);
    m_saveFits = new QPushButton(u"Save FITS…"_s, this);
    m_savePng->setToolTip(u"The figure of the tab on show (the scatter plot, or the two functions) "
                          u"as it is, with its definitions written on it."_s);
    m_savePdf->setToolTip(u"The figure of the tab on show as vectors: the axes and text stay sharp "
                          u"at any size."_s);
    m_saveCsv->setToolTip(u"The object table as the backend writes it, with the definitions and "
                          u"the units on the first lines. The first save asks the backend again "
                          u"for the same run with the file. On the Functions tab: the two "
                          u"functions as they are drawn, one bin a line."_s);
    m_saveFits->setToolTip(u"The object table as a FITS table with the definitions, the cosmology "
                           u"and the units in its header (see Save CSV). On the Functions tab: "
                           u"one table for each function."_s);
    QObject::connect(m_savePng, &QPushButton::clicked, this, &ObjectPropertiesDialog::savePng);
    QObject::connect(m_savePdf, &QPushButton::clicked, this, &ObjectPropertiesDialog::savePdf);
    QObject::connect(m_saveCsv, &QPushButton::clicked, this, [this]() { this->saveTable(u"csv"_s); });
    QObject::connect(m_saveFits, &QPushButton::clicked, this,
                     [this]() { this->saveTable(u"fits"_s); });
    for (QPushButton *b : { m_savePng.data(), m_savePdf.data(), m_saveCsv.data(), m_saveFits.data() })
        saveRow->addWidget(b);
    saveRow->addStretch(1);
    auto *close = new QPushButton(u"Close"_s, this);
    QObject::connect(close, &QPushButton::clicked, this, &QWidget::close);
    saveRow->addWidget(close);
    outer->addLayout(saveRow);

    m_tick = new QTimer(this);
    m_tick->setInterval(1000);
    QObject::connect(m_tick, &QTimer::timeout, this, &ObjectPropertiesDialog::showProgress);

    // Return in a field of the dialog (the table's filter limits, a number of the definitions)
    // must do what that field does, not press Compute: no button is the default one.
    for (QPushButton *b : this->findChildren<QPushButton *>()) {
        b->setAutoDefault(false);
        b->setDefault(false);
    }

    this->updateControls();
    this->setBusy(false);
    m_summary->setText(u"Choose the definitions and press Compute."_s);
}

void ObjectPropertiesDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // Opened once inside the screen it appears on, centred over the catalogue window: the
    // layout's minimum can be taller than a laptop screen.
    if (!m_placed) {
        m_placed = true;
        visivo::placeDialogInScreen(this);
    }
}

ObjectPropertiesDialog::~ObjectPropertiesDialog()
{
    // Closed while a run is out: its worker cancels the task on the backend.
    if (m_control)
        m_control->requestAbort();
    if (m_running && !visivo::TaskQuitDrain::instance().quitting()) {
        // A table the worker opens after this dialog is gone would be nobody's.
        // Async: a finished future would run this at once, on the GUI thread, with blocking calls.
        m_future.then(QtFuture::Launch::Async, [url = m_source.backendUrl, token = m_source.backendToken,
                       session = m_source.sessionId](const Outcome &outcome) {
            BackendClient client(url, token);
            client.setSessionId(session);
            for (const QString &id : outcome.opened) {
                QString error;
                client.closeDataset(id, error);
            }
        });
    }
    this->closeOpened();
    for (auto it = m_borrowed.begin(); it != m_borrowed.end(); ++it)
        this->closeIfLastUser(it.value().drop());
}

// ── The definitions ──────────────────────────────────────────────────────────

QWidget *ObjectPropertiesDialog::buildDefinitions()
{
    auto *box = new QGroupBox(u"Definitions"_s, this);
    auto *grid = new QGridLayout(box);
    const auto label = [box](const QString &text) { return new QLabel(text, box); };

    m_membership = new QComboBox(box);
    m_membership->addItem(u"Within an aperture of the centre"_s, u"aperture"_s);
    m_membership->addItem(u"The particles of the object (its own offsets)"_s, u"members"_s);
    m_membership->addItem(u"The catalogue's own masses"_s, u"catalogue"_s);
    m_membership->setToolTip(
            u"Which particles belong to an object. Aperture: those within a radius of its "
            u"centre. The object's own: the runs of rows the catalogue lists (a Gadget-4 HDF5 "
            u"catalogue, the snapshot sorted by group). The catalogue's own: its per-type masses, "
            u"black-hole mass and SFR, with no pass over the snapshot."_s);
    setItemEnabled(m_membership, 1, !m_facts.legacyFof,
                   u"A legacy FoF catalogue indexes its own list of particle IDs, which the "
                   u"snapshot does not carry."_s);
    grid->addWidget(label(u"Particles of an object"_s), 0, 0);
    grid->addWidget(m_membership, 0, 1, 1, 3);

    m_aperture = newSpin(0.01, 100000.0, 30.0, 2, u" kpc"_s, box);
    m_aperture->setToolTip(u"The radius of the aperture."_s);
    m_apertureUnit = new QComboBox(box);
    m_apertureUnit->addItem(u"physical kpc"_s, u"kpc"_s);
    m_apertureUnit->addItem(u"stellar half-mass radii"_s, u"half_mass_radius"_s);
    m_apertureUnit->setToolTip(u"Physical kpc (h removed, a for a comoving run), or a multiple of "
                               u"each object's stellar half-mass radius."_s);
    m_halfMassSearch = newSpin(1.0, 100000.0, 100.0, 1, u" kpc"_s, box);
    m_halfMassSearch->setToolTip(u"The half-mass radius is measured from the stars within this "
                                 u"distance of the centre."_s);
    grid->addWidget(label(u"Aperture"_s), 1, 0);
    grid->addWidget(m_aperture, 1, 1);
    grid->addWidget(m_apertureUnit, 1, 2);
    grid->addWidget(m_halfMassSearch, 1, 3);

    const op::CentreDefault centreDefault = op::defaultCentre(m_facts);
    m_centre = new QComboBox(box);
    m_centre->addItem(u"The catalogue's centre"_s, u"catalogue"_s);
    m_centre->addItem(u"Potential minimum of the stars"_s, u"potential_minimum"_s);
    m_centre->addItem(u"Shrinking spheres on the stars"_s, u"stellar_centre"_s);
    m_centre->setToolTip(centreDefault.why);
    setItemEnabled(m_centre, 1, m_facts.starPotential,
                   u"The stars of this snapshot carry no potential (the POT block)."_s);
    m_centre->setCurrentIndex(m_centre->findData(centreDefault.centre));
    m_centreSearch = newSpin(0.0, 100000.0, 0.0, 1, u" kpc"_s, box);
    m_centreSearch->setSpecialValueText(u"each object's R_200c"_s);
    m_centreSearch->setToolTip(u"How far from the catalogue's centre the centre is searched. By "
                               u"default each object's R_200c, from its catalogue mass and the "
                               u"snapshot's cosmology."_s);
    grid->addWidget(label(u"Centre"_s), 2, 0);
    grid->addWidget(m_centre, 2, 1, 1, 2);
    grid->addWidget(m_centreSearch, 2, 3);
    m_centreWhy = new QLabel(centreDefault.why, box);
    m_centreWhy->setWordWrap(true);
    m_centreWhy->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    grid->addWidget(m_centreWhy, 3, 1, 1, 3);

    m_bhRule = new QComboBox(box);
    m_bhRule->addItem(u"The most massive within the object"_s, u"most_massive"_s);
    m_bhRule->addItem(u"The closest to the centre"_s, u"closest"_s);
    m_bhRule->addItem(u"The lowest potential"_s, u"lowest_potential"_s);
    m_bhRule->addItem(u"The sum of all within the object"_s, u"sum"_s);
    m_bhRule->setToolTip(u"Which black hole is the object's. The subgrid black-hole mass (BHMA) "
                         u"is used when the snapshot stores it, else the particle mass; the "
                         u"answer says which."_s);
    grid->addWidget(label(u"Black hole"_s), 4, 0);
    grid->addWidget(m_bhRule, 4, 1, 1, 2);
    m_centralsOnly = new QCheckBox(u"Centrals only"_s, box);
    m_centralsOnly->setToolTip(u"The central subhalo of each group (by its rank, else the first "
                               u"listed). The relation is one of central galaxies; untick for "
                               u"the satellites too."_s);
    m_centralsOnly->setChecked(op::defaultRequest(m_facts).centralsOnly);
    m_centralsOnly->setEnabled(m_facts.subhalo);
    if (!m_facts.subhalo)
        m_centralsOnly->setToolTip(u"A group is its own central: this is for a subhalo catalogue."_s);
    grid->addWidget(m_centralsOnly, 4, 3);

    m_minMass = new QLineEdit(u"0"_s, box);
    m_minMass->setValidator(new QDoubleValidator(0.0, 1.0e20, 6, m_minMass));
    m_minMass->setToolTip(u"Keep the objects with at least this stellar mass, in solar masses "
                          u"(1e9 is accepted). 0 keeps every object."_s);
    m_minStars = new QSpinBox(box);
    m_minStars->setRange(0, 100000000);
    m_minStars->setToolTip(u"Keep the objects with at least this many star particles."_s);
    m_mostMassive = new QSpinBox(box);
    m_mostMassive->setRange(0, 100000000);
    m_mostMassive->setSpecialValueText(u"all"_s);
    m_mostMassive->setToolTip(u"Only the N objects of largest catalogue mass, before the minimums."_s);
    grid->addWidget(label(u"Minimum M★ [Msun]"_s), 5, 0);
    grid->addWidget(m_minMass, 5, 1);
    grid->addWidget(label(u"Minimum stars"_s), 5, 2);
    grid->addWidget(m_minStars, 5, 3);
    grid->addWidget(label(u"Largest N objects"_s), 6, 0);
    grid->addWidget(m_mostMassive, 6, 1);

    // 30 half-mass radii is no aperture: the number follows the unit.
    QObject::connect(m_apertureUnit, &QComboBox::currentIndexChanged, this, [this]() {
        m_aperture->setValue(m_apertureUnit->currentData().toString() == u"half_mass_radius"_s
                                     ? 2.0 : 30.0);
    });
    for (QComboBox *c : { m_membership.data(), m_apertureUnit.data(), m_centre.data() })
        QObject::connect(c, &QComboBox::currentIndexChanged, this,
                         [this]() { this->updateControls(); });
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    return box;
}

void ObjectPropertiesDialog::updateControls()
{
    const bool aperture = m_membership->currentData().toString() == u"aperture"_s;
    const bool own = m_membership->currentData().toString() == u"catalogue"_s;
    const bool halfMass = m_apertureUnit->currentData().toString() == u"half_mass_radius"_s;
    m_aperture->setEnabled(aperture);
    m_apertureUnit->setEnabled(aperture);
    m_aperture->setSuffix(halfMass ? u" r_half"_s : u" kpc"_s);
    m_halfMassSearch->setVisible(halfMass && aperture);
    // The catalogue's own masses are about its own centre and its own sum of black holes.
    m_centre->setEnabled(!own);
    m_bhRule->setEnabled(!own);
    m_centreSearch->setEnabled(!own && m_centre->currentData().toString() != u"catalogue"_s);
    m_minStars->setEnabled(true);
}

op::Request ObjectPropertiesDialog::requestFromControls() const
{
    op::Request r;
    r.catalogueDatasetId = m_source.catalogueDatasetId;
    r.membership = m_membership->currentData().toString();
    r.aperture = m_aperture->value();
    r.apertureUnit = m_apertureUnit->currentData().toString();
    r.halfMassSearchKpc = m_halfMassSearch->value();
    r.centre = m_centre->currentData().toString();
    r.centreSearchKpc = m_centreSearch->value() > 0.0 ? m_centreSearch->value() : kNaN;
    r.bhRule = m_bhRule->currentData().toString();
    if (r.membership == u"catalogue"_s) {
        r.centre = u"catalogue"_s;
        r.bhRule = u"sum"_s;
        r.centreSearchKpc = kNaN;
    }
    r.centralsOnly = m_facts.subhalo && m_centralsOnly->isChecked();
    bool ok = false;
    const double mass = m_minMass->text().trimmed().toDouble(&ok);
    r.minStellarMassMsun = ok && std::isfinite(mass) && mass > 0.0 ? mass : 0.0;
    r.minStarParticles = m_minStars->value();
    r.mostMassive = m_mostMassive->value();
    return r;
}

// ── A run ────────────────────────────────────────────────────────────────────

void ObjectPropertiesDialog::resolveType(Job &job, int type)
{
    // The tables of the snapshot: this dialog's own, a window's of the session (held, so that
    // closing it does not delete the table under a run), or opened by the run from the snapshot.
    QString id = m_opened.value(type);
    if (id.isEmpty() && m_siblingSource) {
        id = m_siblingSource(type);
        if (!id.isEmpty())
            this->closeIfLastUser(m_borrowed[type].take(m_source.backendUrl, m_source.sessionId, id));
        else
            id = m_borrowed.value(type).datasetId();
    }
    if (!id.isEmpty())
        job.have.insert(type, id);
    else
        job.open.insert(type, visivo::profiles::siblingReference(m_source.snapshotReference, type));
}

ObjectPropertiesDialog::Job ObjectPropertiesDialog::buildFunctionsJob()
{
    Job job;
    job.functions = true;
    // The black holes give the accretion rates, and the box with them; a snapshot without any
    // gives its box through its stars (or its gas).
    job.referenceType = m_facts.blackHoles ? kBhType : kStarType;
    this->resolveType(job, job.referenceType);
    job.generation = m_generation;
    return job;
}

std::optional<ObjectPropertiesDialog::Job> ObjectPropertiesDialog::buildJob(
        const QString &exportFormat, const QString &exportPath)
{
    Job job;
    // A save asks for the run on show again, not for what the controls say now.
    job.request = exportFormat.isEmpty() ? this->requestFromControls() : m_asked;
    const bool own = job.request.membership == u"catalogue"_s;
    // The gas is read whenever the snapshot has it: without an SFR block the backend still
    // gives the gas mass and count and says there is no rate.
    const bool stars = !own, gas = !own, holes = !own && m_facts.blackHoles;
    if (exportFormat.isEmpty()) {
        const QString why = op::refusal(job.request, m_facts, stars, gas, holes);
        if (!why.isEmpty()) {
            m_summary->setText(why);
            return std::nullopt;
        }
    }
    if (stars)
        this->resolveType(job, kStarType);
    if (gas)
        this->resolveType(job, kGasType);
    if (holes)
        this->resolveType(job, kBhType);
    if (!exportFormat.isEmpty()) {
        // Both files at once: the second save copies the file the first run wrote.
        job.request.exportFormats = { u"csv"_s, u"fits"_s };
        job.request.exportBasename = safeName(u"object_properties_%1"_s.arg(m_source.catalogueName));
        job.exportFormat = exportFormat;
        job.exportPath = exportPath;
        job.generation = m_generation;
    }
    return job;
}

void ObjectPropertiesDialog::start(const Job &job)
{
    if (m_running)
        return;
    const quint64 runId = ++m_runId;
    m_running = true;
    m_runningFunctions = job.functions;
    if (job.exportPath.isEmpty() && !job.functions)
        m_pendingAsked = job.request;
    m_control = std::make_shared<visivo::BackendTaskControl>();
    this->setBusy(true);
    m_elapsed.start();
    m_tick->start();
    if (job.functions)
        m_functions->setReading(true, u"Reading the box and the black holes of the snapshot on the backend…"_s);
    else
        m_summary->setText(job.exportPath.isEmpty()
                                   ? u"Reading the catalogue and the snapshot on the backend…"_s
                                   : u"Computing again to write the file…"_s);

    auto *watcher = new QFutureWatcher<Outcome>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, runId]() {
        watcher->deleteLater();
        const Outcome outcome = watcher->result();
        // A table the run opened is this dialog's whichever answer is shown.
        this->adopt(outcome.opened);
        if (runId != m_runId)
            return;
        this->finishRun();
        this->present(outcome);
    });
    m_future = QtConcurrent::run([url = m_source.backendUrl, token = m_source.backendToken,
                                  session = m_source.sessionId, job, control = m_control]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        Outcome outcome;
        outcome.generation = job.generation;
        op::Request request = job.request;
        // The types the dialog does not have yet are opened where the snapshot is. A type that
        // is not there (no black holes, no SFR) is left out and said; the stars are the run (the
        // table that gives the box, for the functions).
        const QString openError = openMissing(client, job.open, session,
                                    job.functions ? job.referenceType : kStarType, outcome.opened,
                                    outcome.notes);
        if (job.functions) {
            // The box's volume and the black holes' accretion rates: no object table.
            QHash<int, QString> ids = job.have;
            for (auto it = outcome.opened.cbegin(); it != outcome.opened.cend(); ++it)
                ids.insert(it.key(), it.value());
            if (openError.isEmpty()) {
                outcome.population = client.boxPopulationFollowingTask(
                        ids.value(job.referenceType), ids.value(kBhType), control.get());
            } else {
                outcome.population.error = openError;
            }
            outcome.functions = true;
            outcome.generation = job.generation;
            if (control->aborted() || outcome.population.cancelled) {
                for (const QString &id : std::as_const(outcome.opened)) {
                    QString closeError;
                    client.closeDataset(id, closeError);
                }
                outcome.opened.clear();
                outcome.population.cancelled = true;
            }
            return outcome;
        }
        outcome.result.error = openError;
        if (outcome.result.error.isEmpty()) {
            QHash<int, QString> ids = job.have;
            for (auto it = outcome.opened.cbegin(); it != outcome.opened.cend(); ++it)
                ids.insert(it.key(), it.value());
            request.starDatasetId = ids.value(kStarType);
            request.gasDatasetId = ids.value(kGasType);
            request.bhDatasetId = ids.value(kBhType);
            outcome.result = client.objectPropertiesFollowingTask(request, control.get());
        }
        if (control->aborted() || outcome.result.cancelled) {
            // Given up on (Cancel, or the dialog closed): nobody will keep what was opened.
            for (const QString &id : std::as_const(outcome.opened)) {
                QString error;
                client.closeDataset(id, error);
            }
            outcome.opened.clear();
            outcome.result.cancelled = true;
            return outcome;
        }
        if (!job.exportPath.isEmpty()) {
            // A save: the file the backend wrote with this pass goes to the path chosen, here.
            outcome.exportOnly = true;
            outcome.exportPath = job.exportPath;
            if (!outcome.result.valid) {
                outcome.exportError = outcome.result.error;
            } else if (const auto file = outcome.result.exportOf(job.exportFormat)) {
                QString error;
                if (!client.downloadExport(file->filename, job.exportPath, error,
                                           &control->abortRequested)) {
                    outcome.exportError = error.isEmpty()
                            ? u"The file could not be copied from the backend."_s : error;
                    if (control->aborted())
                        outcome.result.cancelled = true;
                }
            } else {
                outcome.exportError = u"The backend wrote no %1."_s.arg(job.exportFormat);
            }
        }
        return outcome;
    });
    watcher->setFuture(m_future);
}

void ObjectPropertiesDialog::finishRun()
{
    m_running = false;
    m_runningFunctions = false;
    m_tick->stop();
    m_progress->setVisible(false);
    m_cancel->setVisible(false);
    this->setBusy(false);
}

void ObjectPropertiesDialog::cancel()
{
    if (!m_running)
        return;
    if (m_control)
        m_control->requestAbort();   // the worker sends DELETE to the task
    // The answer of this run, if one comes, is ignored; the next run waits for the worker.
    const quint64 cancelledRun = ++m_runId;
    m_cancel->setEnabled(false);   // one cancel is enough
    m_tick->stop();                // the progress line must not overwrite "Cancelling"
    if (m_runningFunctions)
        m_functions->setReading(true, u"Cancelling…"_s);
    else
        m_summary->setText(u"Cancelling…"_s);
    // Free again once the worker has returned: its watcher is not the current run's, so the
    // button is re-enabled here when the future finishes.
    auto *waiter = new QFutureWatcher<Outcome>(this);
    QObject::connect(waiter, &QFutureWatcherBase::finished, this, [this, waiter, cancelledRun]() {
        waiter->deleteLater();
        if (!m_running || cancelledRun != m_runId)
            return;
        const bool functions = m_runningFunctions;
        this->finishRun();
        if (functions)
            m_functions->setReading(false, u"Cancelled."_s);
        else
            m_summary->setText(m_hasResult ? u"Cancelled: the table on show is the previous run's."_s
                                           : u"Cancelled."_s);
    });
    waiter->setFuture(m_future);
}

void ObjectPropertiesDialog::showProgress()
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
    if (m_runningFunctions) {
        m_functions->setReading(true, visivo::describeTaskProgress(
                                              u"Reading the box and the black holes"_s,
                                              m_control->currentPhase(), m_elapsed.elapsed(), percent));
        return;
    }
    m_summary->setText(visivo::describeTaskProgress(u"Computing the properties of every object"_s,
                                                    m_control->currentPhase(),
                                                    m_elapsed.elapsed(), percent));
}

void ObjectPropertiesDialog::setBusy(bool busy)
{
    m_run->setEnabled(!busy);
    m_cancel->setVisible(busy);
    if (busy)
        m_cancel->setEnabled(true);
    m_progress->setVisible(busy);
    if (busy)
        m_progress->setRange(0, 0);
    // The Save buttons are of the tab on show: its figure and its table.
    const bool can = !busy && (this->onFunctionsTab() ? m_functions->hasFunctions() : m_hasResult);
    if (m_functions)
        m_functions->setReadAllowed(!busy);
    m_savePng->setEnabled(can);
    m_savePdf->setEnabled(can);
    m_saveCsv->setEnabled(can);
    m_saveFits->setEnabled(can);
}

bool ObjectPropertiesDialog::onFunctionsTab() const
{
    return m_tabs && m_functions && m_tabs->currentWidget() == m_functions;
}

void ObjectPropertiesDialog::adopt(const QHash<int, QString> &opened)
{
    for (auto it = opened.cbegin(); it != opened.cend(); ++it) {
        const QString old = m_opened.value(it.key());
        if (old == it.value())
            continue;
        if (!old.isEmpty())
            SimulationDiagnosticsDialog::closeDatasetInBackground(
                    m_source.backendUrl, m_source.backendToken, m_source.sessionId, old, m_future);
        m_opened.insert(it.key(), it.value());
    }
}

void ObjectPropertiesDialog::closeOpened()
{
    for (const QString &id : std::as_const(m_opened))
        SimulationDiagnosticsDialog::closeDatasetInBackground(
                m_source.backendUrl, m_source.backendToken, m_source.sessionId, id, m_future);
    m_opened.clear();
}

void ObjectPropertiesDialog::closeIfLastUser(const std::optional<visivo::DatasetLease::Ref> &letGo)
{
    // After the worker still reading it has returned.
    if (letGo)
        SimulationDiagnosticsDialog::closeDatasetInBackground(
                letGo->backendUrl, m_source.backendToken, letGo->sessionId, letGo->datasetId,
                m_future);
}

void ObjectPropertiesDialog::present(const Outcome &outcome)
{
    if (outcome.functions) {
        const visivo::massfn::Population &p = outcome.population;
        if (p.cancelled) {
            m_functions->setReading(false, u"Cancelled."_s);
        } else if (!p.valid) {
            m_functions->setReading(false, u"The box and the black holes could not be read: %1"_s.arg(p.error));
        } else {
            QString line = u"Read: %1 Mpc³ comoving"_s.arg(p.volume.mpc3, 0, 'g', 4);
            if (p.haveBlackHoles)
                line += u"; %1 black holes, %2 accreting"_s.arg(p.blackHoles).arg(p.accreting);
            else
                line += u"; no black-hole accretion rates"_s;
            line += u"."_s;
            for (const QString &n : outcome.notes)
                line += u" "_s + n;
            m_functions->setPopulation(p);
            m_functions->setReading(false, line);
        }
        this->setBusy(false);
        return;
    }
    const op::Result &r = outcome.result;
    if (outcome.exportOnly) {
        // The table on show stays; a save only copies a file.
        if (r.cancelled) {
            m_summary->setText(u"Cancelled: the file was not written."_s);
        } else if (!outcome.exportError.isEmpty()) {
            m_summary->setText(u"Not saved: %1"_s.arg(outcome.exportError));
            QMessageBox::warning(this, u"Save object properties"_s, outcome.exportError);
        } else {
            // The exports are of the run on show: the next save copies them again.
            if (outcome.generation == m_generation && r.valid)
                m_result.exports = r.exports;
            m_summary->setText(u"Saved %1."_s.arg(outcome.exportPath));
        }
        return;
    }
    if (r.cancelled) {
        m_summary->setText(u"Cancelled."_s);
        return;
    }
    if (!r.valid) {
        m_summary->setText(u"The properties could not be computed: %1"_s.arg(r.error));
        return;
    }
    m_runNotes = outcome.notes;
    // The model reads the result in place: it goes first.
    m_syncing = true;   // a model change moves the current row: not a pick by the user
    m_proxy->setSourceModel(nullptr);
    m_syncing = false;
    delete m_model.data();
    m_result = r;
    // The definitions the answer was asked with, not what the controls say after an edit.
    m_asked = m_pendingAsked;
    m_hasResult = true;
    ++m_generation;
    m_selectedRow = m_result.rowOf(m_selectedObject);

    QString line = u"%1 %2s listed (of %3 in the catalogue). "_s.arg(m_result.rows)
                   .arg(m_source.objectKind == u"group"_s ? u"group"_s : u"subhalo"_s)
                   .arg(static_cast<qint64>(m_result.catalogue.value(u"objects"_s).toDouble()));
    const double total = m_result.timing.value(u"total_s"_s).toDouble(-1.0);
    if (total >= 0.0)
        line += u"Computed in %1 s. "_s.arg(total, 0, 'f', 1);
    if (!m_result.warnings.isEmpty())
        line += u"Warnings: %1"_s.arg(m_result.warnings.join(u" "_s));
    for (const QString &n : m_runNotes)
        line += u" "_s + n;
    m_summary->setText(line.trimmed());

    this->fillTable();   // also draws the plot
    m_definitions->setPlainText(this->definitionsText());
    this->feedFunctions();
    this->setBusy(false);
    this->selectTableRowOfObject(m_selectedObject);
}

// ── The table ────────────────────────────────────────────────────────────────

QWidget *ObjectPropertiesDialog::buildTableTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *filterRow = new QHBoxLayout;
    filterRow->addWidget(new QLabel(u"Show objects with"_s, page));
    m_filterColumn = new QComboBox(page);
    m_filterColumn->addItem(u"(every object)"_s, QString());
    filterRow->addWidget(m_filterColumn);
    filterRow->addWidget(new QLabel(u"from"_s, page));
    m_filterMin = new QLineEdit(page);
    m_filterMin->setPlaceholderText(u"no lower limit"_s);
    m_filterMin->setValidator(new QDoubleValidator(m_filterMin));
    filterRow->addWidget(m_filterMin);
    filterRow->addWidget(new QLabel(u"to"_s, page));
    m_filterMax = new QLineEdit(page);
    m_filterMax->setPlaceholderText(u"no upper limit"_s);
    m_filterMax->setValidator(new QDoubleValidator(m_filterMax));
    filterRow->addWidget(m_filterMax);
    m_filterCount = new QLabel(page);
    filterRow->addWidget(m_filterCount);
    filterRow->addStretch(1);
    layout->addLayout(filterRow);
    const auto applyLater = [this]() { this->applyFilter(); };
    QObject::connect(m_filterColumn, &QComboBox::currentIndexChanged, this, applyLater);
    QObject::connect(m_filterMin, &QLineEdit::editingFinished, this, applyLater);
    QObject::connect(m_filterMax, &QLineEdit::editingFinished, this, applyLater);

    m_table = new QTableView(page);
    m_proxy = new ObjectProxy(this);
    m_table->setModel(m_proxy);
    m_table->setSortingEnabled(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->setToolTip(u"A result table: click a header to sort. Selecting a row selects the "
                        u"object in the catalogue window; double-click it to frame it there."_s);
    layout->addWidget(m_table, 1);
    QObject::connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
                     [this]() { this->onTableRowChanged(); });
    // A double-click frames the object, as in the window's own table.
    QObject::connect(m_table, &QTableView::doubleClicked, this, [this](const QModelIndex &shown) {
        const qint64 object = m_hasResult ? m_result.indexAt(m_proxy->mapToSource(shown).row()) : -1;
        if (object >= 0)
            emit this->objectActivated(object, /*frame=*/true);
    });
    return page;
}

void ObjectPropertiesDialog::fillTable()
{
    auto *model = new ObjectTableModel(&m_result, this);
    static_cast<ObjectProxy *>(m_proxy.data())->setResult(&m_result);
    m_model = model;
    m_syncing = true;
    m_proxy->setSourceModel(model);
    m_syncing = false;
    // Columns offered to the filter and the plot: what the answer has.
    const QString filterWas = m_filterColumn->currentData().toString();
    m_filterColumn->blockSignals(true);
    m_filterColumn->clear();
    m_filterColumn->addItem(u"(every object)"_s, QString());
    for (const QString &c : std::as_const(m_result.columns))
        if (c != u"index"_s)
            m_filterColumn->addItem(op::columnLabel(c, m_result.units.value(c)), c);
    const int keep = m_filterColumn->findData(filterWas);
    m_filterColumn->setCurrentIndex(keep >= 0 ? keep : 0);
    m_filterColumn->blockSignals(false);

    for (QComboBox *combo : { m_xColumn.data(), m_yColumn.data() }) {
        const QString was = combo->currentData().toString();
        combo->blockSignals(true);
        combo->clear();
        for (const QString &c : std::as_const(m_result.columns))
            if (op::isPlottable(c))
                combo->addItem(op::columnLabel(c, m_result.units.value(c)), c);
        const int back = combo->findData(was);
        if (back >= 0)
            combo->setCurrentIndex(back);
        combo->blockSignals(false);
    }
    // The first answer opens on the preset; a later one keeps the axes the user chose.
    if (m_drawnX.isEmpty())
        this->presetMbhMstar();
    m_table->resizeColumnsToContents();
    this->applyFilter();
}

op::RowFilter ObjectPropertiesDialog::currentFilter() const
{
    op::RowFilter f;
    f.column = m_filterColumn->currentData().toString();
    bool ok = false;
    const double lo = m_filterMin->text().toDouble(&ok);
    if (ok)
        f.min = lo;
    const double hi = m_filterMax->text().toDouble(&ok);
    if (ok)
        f.max = hi;
    return f;
}

void ObjectPropertiesDialog::applyFilter()
{
    if (!m_hasResult)
        return;
    const op::RowFilter f = this->currentFilter();
    // Hiding the current row moves the current index to a neighbour: not a pick by the user.
    m_syncing = true;
    static_cast<ObjectProxy *>(m_proxy.data())->setFilter(f);
    m_syncing = false;
    m_filterCount->setText(u"%1 of %2 objects shown"_s.arg(m_proxy->rowCount()).arg(m_result.rows));
    this->drawPlot(false);
    this->selectTableRowOfObject(m_selectedObject);
}

void ObjectPropertiesDialog::onTableRowChanged()
{
    if (m_syncing || !m_hasResult)
        return;
    const QModelIndex current = m_table->currentIndex();
    if (!current.isValid())
        return;
    const int row = m_proxy->mapToSource(current).row();
    const qint64 object = m_result.indexAt(row);
    if (object < 0)
        return;
    m_selectedObject = object;
    m_selectedRow = row;
    this->drawPlot(true);
    emit this->objectActivated(object, /*frame=*/false);
}

void ObjectPropertiesDialog::selectTableRowOfObject(qint64 catalogueRow)
{
    if (!m_hasResult || !m_table->selectionModel())
        return;
    const int row = m_result.rowOf(catalogueRow);
    m_syncing = true;
    if (row < 0) {
        m_table->clearSelection();
    } else {
        const QModelIndex shown = m_proxy->mapFromSource(m_model->index(row, 0));
        if (shown.isValid()) {
            m_table->selectRow(shown.row());
            m_table->setCurrentIndex(shown);
            // Only brought into view: a row clicked here must not jump under the pointer when
            // the window's echo of the selection comes back.
            m_table->scrollTo(shown, QAbstractItemView::EnsureVisible);
        } else {
            m_table->clearSelection();   // the filter hides it
        }
    }
    m_syncing = false;
}

void ObjectPropertiesDialog::setSelectedObject(qint64 catalogueRow)
{
    // The echo of a pick made here: already marked, no second replot of the plot.
    if (catalogueRow == m_selectedObject
        && (!m_hasResult || m_selectedRow == m_result.rowOf(catalogueRow)))
        return;
    m_selectedObject = catalogueRow;
    if (!m_hasResult)
        return;
    m_selectedRow = m_result.rowOf(catalogueRow);
    this->selectTableRowOfObject(catalogueRow);
    this->drawPlot(true);
}

// ── The plot ─────────────────────────────────────────────────────────────────

QWidget *ObjectPropertiesDialog::buildPlotTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *axes = new QHBoxLayout;
    axes->addWidget(new QLabel(u"x"_s, page));
    m_xColumn = new QComboBox(page);
    axes->addWidget(m_xColumn);
    m_logX = new QCheckBox(u"log"_s, page);
    m_logX->setChecked(true);
    axes->addWidget(m_logX);
    axes->addWidget(new QLabel(u"y"_s, page));
    m_yColumn = new QComboBox(page);
    axes->addWidget(m_yColumn);
    m_logY = new QCheckBox(u"log"_s, page);
    m_logY->setChecked(true);
    axes->addWidget(m_logY);
    auto *preset = new QPushButton(u"M★ – M_BH"_s, page);
    preset->setToolTip(u"The stellar mass against the black-hole mass, both logarithmic: the "
                       u"first check of a calibration of the black-hole feedback."_s);
    axes->addWidget(preset);
    auto *reset = new QPushButton(u"Reset view"_s, page);
    reset->setToolTip(u"Fit the axes to the objects again after zooming or dragging."_s);
    axes->addWidget(reset);
    axes->addStretch(1);
    layout->addLayout(axes);

    auto *relations = new QHBoxLayout;
    relations->addWidget(new QLabel(u"Observed relations:"_s, page));
    const auto &list = op::relations();
    for (int i = 0; i < 2 && i < list.size(); ++i) {
        m_relationBox[i] = new QCheckBox(list[i].name, page);
        m_relationBox[i]->setToolTip(u"%1\n%2\nIntrinsic scatter %3 dex, drawn as the band."_s
                                             .arg(list[i].reference, list[i].note)
                                             .arg(list[i].scatterDex, 0, 'f', 2));
        relations->addWidget(m_relationBox[i]);
        QObject::connect(m_relationBox[i], &QCheckBox::toggled, this,
                         [this]() { this->drawPlot(true); });
    }
    relations->addStretch(1);
    layout->addLayout(relations);
    m_relationNote = new QLabel(page);
    m_relationNote->setWordWrap(true);
    m_relationNote->setMinimumHeight(3 * m_relationNote->fontMetrics().lineSpacing());
    m_relationNote->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_relationNote->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(m_relationNote);

    m_plot = new QCustomPlot(page);
    m_plot->setMinimumHeight(340);
    // The legend in a row of its own under the axis title: inside the axes it covered points.
    m_plot->plotLayout()->addElement(1, 0, m_plot->legend);
    m_plot->plotLayout()->setRowStretchFactor(1, 0.001);
    m_plot->legend->setFillOrder(QCPLayoutGrid::foColumnsFirst);
    m_plot->legend->setBorderPen(Qt::NoPen);
    m_plot->legend->setBrush(Qt::NoBrush);
    m_plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    layout->addWidget(m_plot, 1);
    m_plotNote = new QLabel(page);
    m_plotNote->setWordWrap(true);
    // A wrapped label inside a tab is given one line by the layout and then drawn over the
    // plot above it: it keeps room for its three lines.
    m_plotNote->setMinimumHeight(3 * m_plotNote->fontMetrics().lineSpacing());
    m_plotNote->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(m_plotNote);

    QObject::connect(m_plot, &QCustomPlot::mousePress, this,
                     [this](QMouseEvent *e) { m_pressAt = e->pos(); });
    // A click, not the end of a drag or a zoom, picks the nearest point.
    QObject::connect(m_plot, &QCustomPlot::mouseRelease, this, [this](QMouseEvent *e) {
        if (e->button() == Qt::LeftButton && (e->pos() - m_pressAt).manhattanLength() <= 4)
            // Redrawn after the plot's own handling of this event has finished.
            QTimer::singleShot(0, this, [this, pos = e->pos()]() { this->onPlotClicked(pos); });
    });
    const auto redraw = [this]() { this->drawPlot(false); };
    QObject::connect(m_xColumn, &QComboBox::currentIndexChanged, this, redraw);
    QObject::connect(m_yColumn, &QComboBox::currentIndexChanged, this, redraw);
    QObject::connect(m_logX, &QCheckBox::toggled, this, redraw);
    QObject::connect(m_logY, &QCheckBox::toggled, this, redraw);
    QObject::connect(preset, &QPushButton::clicked, this, [this]() {
        this->presetMbhMstar();
        this->drawPlot(false);
    });
    QObject::connect(reset, &QPushButton::clicked, this, redraw);
    return page;
}

void ObjectPropertiesDialog::presetMbhMstar()
{
    const auto axes = op::presetAxes(m_result);
    if (!axes)
        return;
    const int x = m_xColumn->findData(axes->first), y = m_yColumn->findData(axes->second);
    m_xColumn->blockSignals(true);
    m_yColumn->blockSignals(true);
    if (x >= 0)
        m_xColumn->setCurrentIndex(x);
    if (y >= 0)
        m_yColumn->setCurrentIndex(y);
    m_xColumn->blockSignals(false);
    m_yColumn->blockSignals(false);
    m_logX->blockSignals(true);
    m_logY->blockSignals(true);
    m_logX->setChecked(true);
    m_logY->setChecked(true);
    m_logX->blockSignals(false);
    m_logY->blockSignals(false);
    m_drawnX = axes->first;
}

void ObjectPropertiesDialog::updateRelationChoices()
{
    const bool applies = op::relationApplies(m_xColumn->currentData().toString(),
                                             m_yColumn->currentData().toString());
    for (QCheckBox *box : m_relationBox) {
        if (box)
            box->setEnabled(applies);
    }
    m_relationNote->setText(
            applies ? u"The observed relations are of the bulge mass of galaxies; the stellar "
                      u"mass here is the total of the object within its aperture, which is larger "
                      u"than its bulge, so a disc-dominated object lies to the right of its "
                      u"relation. Read the comparison with that in mind."_s
                    : u"The observed relations are drawn over the stellar mass against a "
                      u"black-hole mass: choose M★ for x and M_BH for y."_s);
}

void ObjectPropertiesDialog::drawPlot(bool keepRange)
{
    if (!m_plot)
        return;
    const QCPRange oldX = m_plot->xAxis->range(), oldY = m_plot->yAxis->range();
    const bool hadRange = keepRange && m_plot->graphCount() > 0;
    m_plot->clearPlottables();
    m_plot->clearItems();
    m_points = {};
    this->updateRelationChoices();
    if (!m_hasResult) {
        m_plot->replot();
        return;
    }
    const QString xName = m_xColumn->currentData().toString();
    const QString yName = m_yColumn->currentData().toString();
    if (xName.isEmpty() || yName.isEmpty()) {
        m_plot->replot();
        return;
    }
    // Another pair of columns is another figure: its range is its own.
    const bool sameAxes = xName == m_drawnX && yName == m_drawnY;
    m_drawnX = xName;
    m_drawnY = yName;
    const bool logX = m_logX->isChecked(), logY = m_logY->isChecked();
    m_points = op::plotPoints(m_result, xName, yName, logX, logY,
                              op::rowsPassing(m_result, this->currentFilter()));

    const QColor primary(QString::fromLatin1(VisivoTheme::kPrimary()));
    auto *objects = m_plot->addGraph();
    objects->setName(u"objects (%1)"_s.arg(m_points.x.size()));
    objects->setLineStyle(QCPGraph::lsNone);
    QColor dot = primary;
    dot.setAlpha(150);
    objects->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, dot, 6));
    objects->setData(m_points.x, m_points.y);

    // The selected object, ringed on top.
    int selectedPoint = -1;
    for (int i = 0; i < m_points.row.size(); ++i)
        if (m_points.row[i] == m_selectedRow) {
            selectedPoint = i;
            break;
        }
    if (selectedPoint >= 0) {
        auto *ring = m_plot->addGraph();
        ring->setLineStyle(QCPGraph::lsNone);
        ring->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, QPen(QColor(220, 50, 40), 2),
                                              QBrush(Qt::NoBrush), 13));
        ring->setData({ m_points.x[selectedPoint] }, { m_points.y[selectedPoint] });
        ring->removeFromLegend();
    }

    m_plot->xAxis->setScaleType(logX ? QCPAxis::stLogarithmic : QCPAxis::stLinear);
    m_plot->yAxis->setScaleType(logY ? QCPAxis::stLogarithmic : QCPAxis::stLinear);
    if (logX)
        m_plot->xAxis->setTicker(QSharedPointer<QCPAxisTickerLog>::create());
    else
        m_plot->xAxis->setTicker(QSharedPointer<QCPAxisTicker>::create());
    if (logY)
        m_plot->yAxis->setTicker(QSharedPointer<QCPAxisTickerLog>::create());
    else
        m_plot->yAxis->setTicker(QSharedPointer<QCPAxisTicker>::create());
    m_plot->xAxis->setLabel(op::columnLabel(xName, m_result.units.value(xName)));
    m_plot->yAxis->setLabel(op::columnLabel(yName, m_result.units.value(yName)));
    if (logX) {
        m_plot->xAxis->setNumberFormat(u"eb"_s);
        m_plot->xAxis->setNumberPrecision(0);
    } else {
        m_plot->xAxis->setNumberFormat(u"gb"_s);
    }
    if (logY) {
        m_plot->yAxis->setNumberFormat(u"eb"_s);
        m_plot->yAxis->setNumberPrecision(0);
    } else {
        m_plot->yAxis->setNumberFormat(u"gb"_s);
    }

    // The observed relations, over the range of the objects, with their scatter as a band.
    QString comparison;
    if (!m_points.x.isEmpty() && op::relationApplies(xName, yName)) {
        const auto [lo, hi] = std::minmax_element(m_points.x.cbegin(), m_points.x.cend());
        const QColor colours[] = { QColor(214, 110, 20), QColor(40, 150, 90) };
        const auto &list = op::relations();
        for (int i = 0; i < 2 && i < list.size(); ++i) {
            if (!m_relationBox[i] || !m_relationBox[i]->isChecked())
                continue;
            const op::Curve curve = op::relationCurve(list[i], *lo, *hi);
            if (curve.x.isEmpty())
                continue;
            auto *low = m_plot->addGraph();
            auto *high = m_plot->addGraph();
            auto *line = m_plot->addGraph();
            low->removeFromLegend();
            high->removeFromLegend();
            QPen faint(colours[i], 1, Qt::DashLine);
            low->setPen(faint);
            high->setPen(faint);
            low->setData(curve.x, curve.low, true);
            high->setData(curve.x, curve.high, true);
            QColor fill = colours[i];
            fill.setAlpha(35);
            high->setChannelFillGraph(low);
            high->setBrush(fill);
            line->setPen(QPen(colours[i], 2));
            line->setName(u"%1 (±%2 dex)"_s.arg(list[i].name).arg(list[i].scatterDex, 0, 'f', 2));
            line->setData(curve.x, curve.y, true);
            const double within = op::fractionWithinScatter(list[i], m_points);
            if (std::isfinite(within))
                comparison += u"%1: %2 % of the plotted objects lie within its scatter. "_s
                                      .arg(list[i].name).arg(100.0 * within, 0, 'f', 0);
        }
    }
    m_plot->legend->setVisible(m_plot->graphCount() > 1 || !m_points.x.isEmpty());

    objects->rescaleAxes();
    for (int i = 1; i < m_plot->graphCount(); ++i)
        m_plot->graph(i)->rescaleAxes(true);
    // Room round the points, as a figure has.
    const auto pad = [](QCPAxis *axis, bool log) {
        QCPRange r = axis->range();
        if (log) {
            const double f = std::pow(r.upper / std::max(r.lower, 1e-300), 0.06);
            axis->setRange(r.lower / std::max(f, 1.05), r.upper * std::max(f, 1.05));
        } else {
            const double d = (r.upper - r.lower) * 0.06;
            axis->setRange(r.lower - d, r.upper + d);
        }
    };
    if (!m_points.x.isEmpty()) {
        pad(m_plot->xAxis, logX);
        pad(m_plot->yAxis, logY);
    }
    if (hadRange && sameAxes) {
        m_plot->xAxis->setRange(oldX);
        m_plot->yAxis->setRange(oldY);
    }

    // What the figure is of, on the figure: it is saved as a PNG or a PDF on its own.
    auto *note = new QCPItemText(m_plot);
    note->position->setType(QCPItemPosition::ptAxisRectRatio);
    note->setPositionAlignment(Qt::AlignTop | Qt::AlignLeft);
    note->position->setCoords(0.02, 0.03);
    note->setTextAlignment(Qt::AlignLeft);
    QFont font = m_plot->font();
    font.setPointSizeF(std::max(7.0, font.pointSizeF() - 1.0));
    note->setFont(font);
    note->setText(this->figureCaption());
    m_plot->replot();

    QString text = u"%1 objects plotted"_s.arg(m_points.x.size());
    if (m_points.dropped > 0)
        text += u"; %1 more cannot be drawn (no value%2)"_s.arg(m_points.dropped)
                        .arg(logX || logY ? u" or not positive on a logarithmic axis"_s : QString());
    text += u". Click a point to select the object in the catalogue window. "_s + comparison;
    m_plotNote->setText(text);
}

void ObjectPropertiesDialog::onPlotClicked(const QPoint &pos)
{
    if (!m_hasResult || m_points.x.isEmpty())
        return;
    QVector<double> px, py;
    px.reserve(m_points.x.size());
    py.reserve(m_points.x.size());
    for (int i = 0; i < m_points.x.size(); ++i) {
        px.append(m_plot->xAxis->coordToPixel(m_points.x[i]));
        py.append(m_plot->yAxis->coordToPixel(m_points.y[i]));
    }
    const int hit = op::nearestPoint(px, py, pos.x(), pos.y(), 8.0);
    if (hit < 0)
        return;
    const int row = m_points.row[hit];
    const qint64 object = m_result.indexAt(row);
    if (object < 0)
        return;
    m_selectedObject = object;
    m_selectedRow = row;
    this->selectTableRowOfObject(object);
    this->drawPlot(true);
    emit this->objectActivated(object, /*frame=*/true);
}

QString ObjectPropertiesDialog::figureCaption() const
{
    // The definitions of the run on show, in a few lines: the figure is read without the dialog.
    QStringList lines;
    const double z = m_result.cosmology.value(u"redshift"_s).toDouble(kNaN);
    QString head = u"%1, %2 %3s"_s.arg(m_source.catalogueName).arg(m_result.rows)
                           .arg(m_source.objectKind == u"group"_s ? u"group"_s : u"subhalo"_s);
    if (std::isfinite(z))
        head += u", z = %1"_s.arg(z, 0, 'g', 4);
    lines << head;
    const op::Request &a = m_asked;
    if (a.membership == u"catalogue"_s) {
        lines << u"masses: the catalogue's own"_s;
    } else {
        QString where = a.membership == u"members"_s
                ? u"masses of the particles of each object"_s
                : u"masses within %1 %2"_s.arg(a.aperture, 0, 'g', 4)
                          .arg(a.apertureUnit == u"kpc"_s ? u"kpc"_s : u"half-mass radii"_s);
        const QString centre = a.centre == u"potential_minimum"_s ? u"potential minimum of the stars"_s
                : a.centre == u"stellar_centre"_s                  ? u"shrinking-sphere centre"_s
                                                                   : u"catalogue's centre"_s;
        if (a.membership == u"aperture"_s)
            where += u" of the "_s + centre;
        lines << where;
        const QString rule = a.bhRule == u"most_massive"_s ? u"most massive black hole"_s
                : a.bhRule == u"closest"_s                  ? u"closest black hole"_s
                : a.bhRule == u"lowest_potential"_s         ? u"lowest-potential black hole"_s
                                                            : u"sum of the black holes"_s;
        lines << rule + (a.centralsOnly ? u"; centrals only"_s : QString());
    }
    return lines.join(u"\n"_s);
}

QString ObjectPropertiesDialog::definitionsText() const
{
    QStringList out;
    const auto addObject = [&out](const QString &title, const QJsonObject &o) {
        out << title;
        for (auto it = o.begin(); it != o.end(); ++it) {
            const QJsonValue &v = it.value();
            if (v.isString())
                out << u"  %1: %2"_s.arg(it.key(), v.toString());
            else if (v.isDouble())
                out << u"  %1: %2"_s.arg(it.key()).arg(v.toDouble(), 0, 'g', 8);
            else if (v.isObject()) {
                const QJsonObject inner = v.toObject();
                QStringList parts;
                for (auto j = inner.begin(); j != inner.end(); ++j)
                    parts << u"%1 = %2"_s.arg(j.key(), j.value().isString()
                                                         ? j.value().toString()
                                                         : QString::number(j.value().toDouble(), 'g', 8));
                out << u"  %1: %2"_s.arg(it.key(), parts.join(u", "_s));
            }
        }
        out << QString();
    };
    addObject(u"What each column is"_s, m_result.definitions);
    addObject(u"Cosmology (the snapshot's own)"_s, m_result.cosmology);
    addObject(u"Provenance"_s, m_result.provenance);
    if (!m_result.warnings.isEmpty())
        out << u"Warnings"_s << m_result.warnings;
    return out.join(u"\n"_s);
}

// ── The mass functions ───────────────────────────────────────────────────────

QWidget *ObjectPropertiesDialog::buildFunctionsTab()
{
    m_functions = new MassFunctionsPanel(this);
    QObject::connect(m_functions, &MassFunctionsPanel::readRequested, this,
                     &ObjectPropertiesDialog::readFunctionInputs);
    // What there is to save follows the figure (a limit that leaves no bin).
    QObject::connect(m_functions, &MassFunctionsPanel::drawn, this,
                     [this]() {
        if (!m_running)   // a run under way has the buttons off anyway
            this->setBusy(false);
    });
    return m_functions;
}

void ObjectPropertiesDialog::readFunctionInputs()
{
    if (m_running || !m_functions)
        return;
    this->start(this->buildFunctionsJob());
}

void ObjectPropertiesDialog::onTabChanged()
{
    // The Save buttons follow the tab; the first look at the functions reads what they need.
    this->setBusy(m_running);
    if (this->onFunctionsTab() && !m_running && !m_functions->hasPopulation()
        && !m_functionsRequested) {
        m_functionsRequested = true;
        this->readFunctionInputs();
    }
}

void ObjectPropertiesDialog::feedFunctions()
{
    if (!m_functions)
        return;
    const QVector<double> &mass = m_result.column(u"stellar_mass_msun"_s);
    if (mass.isEmpty()) {
        m_functions->clearObjects();
        return;
    }
    // What the run left out of the function: it is incomplete by that much, said under it.
    QStringList caveats;
    const op::Request &a = m_asked;
    if (a.mostMassive > 0)
        caveats << u"Only the %1 objects of largest catalogue mass were computed: the function is "
                   u"incomplete below the least massive of them."_s.arg(a.mostMassive);
    if (a.minStellarMassMsun > 0.0)
        caveats << u"Objects below %1 Msun were left out of the run."_s.arg(a.minStellarMassMsun, 0, 'g', 4);
    if (a.minStarParticles > 0)
        caveats << u"Objects with fewer than %1 star particles were left out of the run."_s.arg(a.minStarParticles);
    if (m_source.objectKind == u"group"_s)
        caveats << u"The objects are FoF groups, not galaxies: use a subhalo catalogue for a galaxy "
                   u"function."_s;
    else
        caveats << (a.centralsOnly ? u"Central subhalos only: the satellites are not in the function."_s
                                   : u"Every subhalo is counted, satellites included."_s);
    m_functions->setObjects(mass, this->figureCaption().split(u'\n'), caveats);
}

QWidget *ObjectPropertiesDialog::buildDefinitionsTab()
{
    m_definitions = new QPlainTextEdit(this);
    m_definitions->setReadOnly(true);
    m_definitions->setPlaceholderText(u"The definitions the backend used appear here after a run."_s);
    return m_definitions;
}

// ── Saving ───────────────────────────────────────────────────────────────────

QString ObjectPropertiesDialog::defaultName(const QString &suffix) const
{
    if (this->onFunctionsTab())
        return safeName(u"%1_mass_functions"_s.arg(m_source.catalogueName)) + u"."_s + suffix;
    return safeName(u"%1_%2_%3"_s.arg(m_source.catalogueName,
                                     suffix == u"csv"_s || suffix == u"fits"_s ? u"objects"_s
                                                                              : m_drawnY,
                                     m_drawnX.isEmpty() ? u"table"_s : m_drawnX))
            + u"."_s + suffix;
}

QCustomPlot *ObjectPropertiesDialog::figurePlot(bool functions) const
{
    return functions ? (m_functions ? m_functions->plot() : nullptr) : m_plot.data();
}

void ObjectPropertiesDialog::savePng()
{
    const bool functions = this->onFunctionsTab();
    if (!(functions ? m_functions->hasFunctions() : m_hasResult))
        return;
    // The picker runs the event loop: the catalogue window, and this dialog with it, may be
    // closed meanwhile.
    const QPointer<ObjectPropertiesDialog> self(this);
    // The suffix once, whether the picker added it or the name typed had it already.
    const QString picked = QFileDialog::getSaveFileName(
            this, u"Save the plot"_s, this->defaultName(u"png"_s), u"PNG image (*.png)"_s);
    if (!self)
        return;
    const QString path = savePathWithSuffix(this, picked, u"png"_s);
    if (!self)   // the overwrite question is modal too
        return;
    QCustomPlot *plot = this->figurePlot(functions);
    // The functions' figure has its definitions put under it for the file.
    const bool written = path.isEmpty() || !plot
            || (functions ? m_functions->savePng(path, 1600, 1000)
                          : plot->savePng(path, 1600, 1000, 1.0, -1));
    if (!written)
        QMessageBox::warning(this, u"Save the plot"_s,
                             u"The PNG could not be written to %1."_s.arg(path));
}

void ObjectPropertiesDialog::savePdf()
{
    const bool functions = this->onFunctionsTab();
    if (!(functions ? m_functions->hasFunctions() : m_hasResult))
        return;
    const QPointer<ObjectPropertiesDialog> self(this);
    const QString picked = QFileDialog::getSaveFileName(
            this, u"Save the plot"_s, this->defaultName(u"pdf"_s), u"PDF document (*.pdf)"_s);
    // The picker is modal: the dialog may be gone, and the plot is looked up again.
    if (!self)
        return;
    const QString path = savePathWithSuffix(this, picked, u"pdf"_s);
    if (!self)   // the overwrite question is modal too
        return;
    QCustomPlot *plot = this->figurePlot(functions);
    if (path.isEmpty() || !plot)
        return;
    const bool written = functions
            ? m_functions->savePdf(path, this->windowTitle())
            : plot->savePdf(path, 0, 0, QCP::epNoCosmetic, u"VisIVO Visual Analytics"_s,
                            this->windowTitle());
    if (!written)
        QMessageBox::warning(this, u"Save the plot"_s,
                             u"The PDF could not be written to %1."_s.arg(path));
}

void ObjectPropertiesDialog::saveFunctions(const QString &format)
{
    if (!m_functions || !m_functions->hasFunctions())
        return;
    const bool csv = format == u"csv"_s;
    const QPointer<ObjectPropertiesDialog> self(this);
    const QString picked = QFileDialog::getSaveFileName(
            this, csv ? u"Save the functions as CSV"_s : u"Save the functions as FITS"_s,
            this->defaultName(format), csv ? u"CSV table (*.csv)"_s : u"FITS table (*.fits)"_s);
    if (!self)
        return;
    const QString path = savePathWithSuffix(this, picked, format);
    if (!self || path.isEmpty() || !m_functions)   // the overwrite question is modal too
        return;
    // The functions are on this side: no backend is asked.
    const QByteArray bytes = csv ? m_functions->csv().toUtf8() : m_functions->fits();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        QMessageBox::warning(this, u"Save the functions"_s,
                             u"%1 could not be written: %2"_s.arg(QDir::toNativeSeparators(path),
                                                                   file.errorString()));
        return;
    }
    m_summary->setText(u"Saved %1."_s.arg(path));
}

void ObjectPropertiesDialog::saveTable(const QString &format)
{
    if (this->onFunctionsTab()) {
        this->saveFunctions(format);
        return;
    }
    if (!m_hasResult || m_running)
        return;
    const QString title = format == u"csv"_s ? u"Save the table as CSV"_s
                                             : u"Save the table as FITS"_s;
    const QString filter = format == u"csv"_s ? u"CSV table (*.csv)"_s : u"FITS table (*.fits)"_s;
    // Copied before the picker, which is modal.
    const std::optional<visivo::profiles::PhaseExport> written = m_result.exportOf(format);
    const quint64 generation = m_generation;
    const QPointer<ObjectPropertiesDialog> self(this);
    const QString picked = QFileDialog::getSaveFileName(
            this, title, written ? written->filename : this->defaultName(format), filter);
    // The catalogue window, and this dialog with it, may have been closed meanwhile.
    if (!self)
        return;
    const QString path = savePathWithSuffix(this, picked, format);
    if (!self)   // the overwrite question is modal too
        return;
    if (path.isEmpty() || m_running)
        return;
    if (!written || generation != m_generation) {
        // The run wrote no file: the same request goes out again with the exports.
        if (const std::optional<Job> job = this->buildJob(format, path))
            this->start(*job);
        return;
    }
    // Streamed from the backend's Workspace Exports, so it works for a remote one too.
    auto *watcher = new QFutureWatcher<QString>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this,
                     [this, watcher, path, format, generation]() {
        watcher->deleteLater();
        const QString error = watcher->result();
        if (error.isEmpty()) {
            m_summary->setText(u"Saved %1."_s.arg(path));
        } else if (generation == m_generation && !m_running) {
            // The file may be gone from the Workspace Exports (cleaned, or a backend restart):
            // the same request goes out again with the exports.
            m_result.exports.clear();
            if (const std::optional<Job> job = this->buildJob(format, path))
                this->start(*job);
        } else {
            QMessageBox::warning(this, u"Save object properties"_s, error);
        }
    });
    watcher->setFuture(QtConcurrent::run([url = m_source.backendUrl, token = m_source.backendToken,
                                          session = m_source.sessionId, name = written->filename,
                                          path]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        QString error;
        if (!client.downloadExport(name, path, error))
            return error.isEmpty() ? u"The file could not be copied from the backend."_s : error;
        return QString();
    }));
}

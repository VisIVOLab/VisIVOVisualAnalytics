#include "RunLogPlotDialog.h"
#include "FileSheet.h"

#include "RemoteFileBrowserDialog.h"
#include "XyPlotWidget.h"
#include "app/BackendClient.h"
#include "theme/VisivoTheme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

using namespace Qt::StringLiterals;
namespace rl = visivo::runlog;
namespace xy = visivo::xyplot;

namespace {

constexpr int kIdRole = Qt::UserRole;

QString layoutKey(const QString &path)
{
    return u"runLogs/columns/%1"_s.arg(rl::rememberKey(path));
}

QString layoutWords(const rl::Log &log)
{
    if (log.layoutSource == u"preset"_s)
        return u"the documented layout of the code's %1 log"_s.arg(log.preset);
    if (log.layoutSource == u"header"_s)
        return u"the names in the file's header"_s;
    if (log.layoutSource == u"given"_s)
        return u"the names you gave"_s;
    return u"no names known: col1, col2, ... (use Name columns)"_s;
}

/// The columns of a log as the user may rename them (the derived ones are the backend's).
/// False when the dialog was cancelled; @p useFile is set when the user asked to go back
/// to the layout the file or the code gives.
bool editColumns(QWidget *parent, const rl::Log &log, QVector<rl::UserColumn> *result,
                 bool *useFile)
{
    // On the heap and guarded: exec() runs the event loop, and a parent deleted meanwhile
    // deletes its children, which a stack dialog must not be.
    auto *box = new QDialog(parent);
    const QPointer<QDialog> guard(box);
    QDialog &dialog = *box;
    dialog.setWindowTitle(u"Name the columns of %1"_s.arg(log.name));
    auto *layout = new QVBoxLayout(&dialog);
    auto *about = new QLabel(
            u"Name the columns once; the names are remembered for log files called %1. The "
            u"kind says what is done to the numbers: a time is a scale factor or a code "
            u"time (redshift and cosmic time are added for a cosmological run), a mass or "
            u"a mass rate in code units is converted to Msun or Msun/yr."_s.arg(log.name),
            &dialog);
    about->setWordWrap(true);
    about->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(about);

    QVector<rl::Column> own;
    for (const rl::Column &c : log.columns)
        if (!c.derived)
            own.append(c);
    auto *table = new QTableWidget(own.size(), 3, &dialog);
    table->setHorizontalHeaderLabels({ u"Column"_s, u"Name"_s, u"Kind"_s });
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
    const QVector<std::pair<QString, QString>> kinds = rl::kindChoices();
    for (int i = 0; i < own.size(); ++i) {
        auto *number = new QTableWidgetItem(QString::number(i + 1));
        number->setFlags(Qt::ItemIsEnabled);
        table->setItem(i, 0, number);
        table->setItem(i, 1, new QTableWidgetItem(own[i].name));
        auto *kind = new QComboBox(table);
        int current = 0;
        for (int k = 0; k < kinds.size(); ++k) {
            kind->addItem(kinds[k].second, kinds[k].first);
            if (kinds[k].first == own[i].kind)
                current = k;
        }
        kind->setCurrentIndex(current);
        table->setCellWidget(i, 2, kind);
    }
    // Rows as tall as the combo they hold: a default row clips its text.
    if (!own.isEmpty()) {
        auto *sample = qobject_cast<QComboBox *>(table->cellWidget(0, 2));
        table->verticalHeader()->setDefaultSectionSize(sample->sizeHint().height() + 8);
        for (int i = 0; i < own.size(); ++i)
            table->setRowHeight(i, sample->sizeHint().height() + 8);
    }
    table->resizeColumnsToContents();
    const int rowHeight = own.isEmpty() ? 30 : table->rowHeight(0);
    table->setMinimumHeight(std::min(420, 40 + rowHeight * (int(own.size()) + 1)));
    table->setMinimumWidth(520);
    layout->addWidget(table, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto *reset = buttons->addButton(u"Use the file's own"_s, QDialogButtonBox::ResetRole);
    reset->setToolTip(u"Forget the names given: the header or the documented layout again."_s);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    *useFile = false;
    QObject::connect(reset, &QPushButton::clicked, &dialog, [box, useFile]() {
        *useFile = true;
        box->accept();
    });
    layout->addWidget(buttons);
    const bool accepted = dialog.exec() == QDialog::Accepted;
    if (!guard)
        return false;
    if (!accepted) {
        box->deleteLater();
        return false;
    }
    result->clear();
    for (int i = 0; i < own.size(); ++i) {
        rl::UserColumn c;
        c.name = table->item(i, 1)->text().trimmed();
        if (c.name.isEmpty())
            c.name = u"col%1"_s.arg(i + 1);
        c.kind = qobject_cast<QComboBox *>(table->cellWidget(i, 2))->currentData().toString();
        c.unit = own[i].kind == c.kind ? own[i].unit : QString();
        result->append(c);
    }
    box->deleteLater();
    return true;
}

}   // namespace

RunLogPlotDialog::RunLogPlotDialog(const Source &source, QWidget *parent)
    : QDialog(parent), m_source(source)
{
    setWindowTitle(u"Run Log Plots"_s);
    setAttribute(Qt::WA_DeleteOnClose);
    resize(1180, 760);
    this->buildUi();
}

RunLogPlotDialog::~RunLogPlotDialog() = default;

RunLogPlotDialog *RunLogPlotDialog::showFor(QWidget *parent, const Source &source,
                                            const QString &path)
{
    // One window per backend: a second log goes into it, onto the same plot.
    static QPointer<RunLogPlotDialog> window;
    if (!window || window->m_source.backendUrl != source.backendUrl ||
        window->m_source.backendToken != source.backendToken)
        window = new RunLogPlotDialog(source, parent);
    window->show();
    window->raise();
    window->activateWindow();
    if (!path.isEmpty())
        window->addLog(path);
    return window;
}

void RunLogPlotDialog::buildUi()
{
    auto *outer = new QVBoxLayout(this);
    auto *about = new QLabel(
            u"Plain-text logs a Gadget run writes at every time step (star formation, black "
            u"holes), plotted column against column. The files stay where the backend "
            u"runs, next to the simulation; Follow reads only the lines added since."_s,
            this);
    about->setWordWrap(true);
    about->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    outer->addWidget(about);

    auto *split = new QSplitter(Qt::Horizontal, this);

    // ── Left: the logs, what they are about, following ───────────────────────
    auto *left = new QWidget(split);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(new QLabel(u"Run logs"_s, left));
    m_list = new QListWidget(left);
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setMinimumHeight(110);
    m_list->setToolTip(u"The logs of the plot. Tick one to draw it, untick to hide it; select "
                       u"to name its columns or remove it."_s);
    leftLayout->addWidget(m_list, 1);
    auto *buttons = new QHBoxLayout;
    auto *add = new QPushButton(u"Add…"_s, left);
    add->setToolTip(u"Choose run logs on the backend's machine (sfr.txt, blackholes.txt, "
                    u"or any whitespace-separated log); several runs go on the same plot."_s);
    m_remove = new QPushButton(u"Remove"_s, left);
    m_remove->setToolTip(u"Take the selected logs off the plot and free what was read."_s);
    m_name = new QPushButton(u"Name columns…"_s, left);
    m_name->setToolTip(u"Give the columns of the selected log their names and kinds once; "
                       u"remembered for files of that name."_s);
    buttons->addWidget(add);
    buttons->addWidget(m_remove);
    buttons->addWidget(m_name);
    leftLayout->addLayout(buttons);
    QObject::connect(add, &QPushButton::clicked, this, &RunLogPlotDialog::chooseLogs);
    QObject::connect(m_remove, &QPushButton::clicked, this, &RunLogPlotDialog::removeSelected);
    QObject::connect(m_name, &QPushButton::clicked, this, &RunLogPlotDialog::nameColumns);
    QObject::connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_changing)
            return;
        if (rl::Log *log = this->find(item->data(kIdRole).toULongLong()))
            log->drawn = item->checkState() == Qt::Checked;
        this->refreshChoices();
        this->scheduleRedraw(true);
    });
    QObject::connect(m_list, &QListWidget::itemSelectionChanged, this, [this]() {
        const bool any = !m_list->selectedItems().isEmpty();
        m_remove->setEnabled(any);
        m_name->setEnabled(m_list->selectedItems().size() == 1);
    });
    m_remove->setEnabled(false);
    m_name->setEnabled(false);

    auto *run = new QGroupBox(u"The run"_s, left);
    auto *runLayout = new QVBoxLayout(run);
    auto *paramRow = new QHBoxLayout;
    m_parameters = new QLineEdit(run);
    m_parameters->setPlaceholderText(u"parameter file (empty: the one beside the log)"_s);
    m_parameters->setToolTip(u"The run's parameter file (parameters-usedvalues) gives the units, "
                             u"Omega_0, Omega_Lambda, h and whether the run is comoving. Empty: "
                             u"the one beside the log or a folder up."_s);
    auto *browse = new QPushButton(u"…"_s, run);
    browse->setMaximumWidth(32);
    browse->setToolTip(u"Choose the parameter file on the backend's machine."_s);
    paramRow->addWidget(m_parameters, 1);
    paramRow->addWidget(browse);
    runLayout->addLayout(paramRow);
    auto *timeRow = new QHBoxLayout;
    timeRow->addWidget(new QLabel(u"Time is"_s, run));
    m_timeKind = new QComboBox(run);
    m_timeKind->addItem(u"decided from the run"_s, u"auto"_s);
    m_timeKind->addItem(u"a scale factor (cosmological run)"_s, u"scale_factor"_s);
    m_timeKind->addItem(u"a code time (isolated run)"_s, u"code_time"_s);
    m_timeKind->setToolTip(u"A scale factor gives redshift and cosmic time. Decided from the "
                           u"parameter file's ComovingIntegrationOn; without one, a scale "
                           u"factor when no time is above 1."_s);
    timeRow->addWidget(m_timeKind, 1);
    runLayout->addLayout(timeRow);
    auto *unitRow = new QHBoxLayout;
    unitRow->addWidget(new QLabel(u"Units"_s, run));
    m_units = new QComboBox(run);
    m_units->addItem(u"Msun, Msun/yr, Gyr"_s, true);
    m_units->addItem(u"as the code writes them"_s, false);
    unitRow->addWidget(m_units, 1);
    runLayout->addLayout(unitRow);
    m_cosmology = new QGroupBox(u"Type the cosmology"_s, run);
    m_cosmology->setCheckable(true);
    m_cosmology->setChecked(false);
    m_cosmology->setToolTip(u"Used instead of the parameter file's, for a run whose parameter "
                            u"file is not at hand: it gives the cosmic time of a scale factor."_s);
    auto *cosmoLayout = new QHBoxLayout(m_cosmology);
    auto spin = [this](double value, double lo, double hi, const QString &prefix) {
        auto *s = new QDoubleSpinBox(m_cosmology);
        s->setRange(lo, hi);
        s->setDecimals(4);
        s->setSingleStep(0.01);
        s->setValue(value);
        s->setPrefix(prefix);
        s->setKeyboardTracking(false);
        return s;
    };
    m_omega0 = spin(0.3, 0.001, 5.0, u"Ωm "_s);
    m_omegaLambda = spin(0.7, 0.0, 5.0, u"ΩΛ "_s);
    m_hubble = spin(0.7, 0.1, 2.0, u"h "_s);
    cosmoLayout->addWidget(m_omega0);
    cosmoLayout->addWidget(m_omegaLambda);
    cosmoLayout->addWidget(m_hubble);
    runLayout->addWidget(m_cosmology);
    leftLayout->addWidget(run);
    QObject::connect(browse, &QPushButton::clicked, this, &RunLogPlotDialog::chooseParameterFile);
    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(400);
    QObject::connect(m_reloadTimer, &QTimer::timeout, this, &RunLogPlotDialog::reloadAll);
    QObject::connect(m_parameters, &QLineEdit::editingFinished, m_reloadTimer,
                     qOverload<>(&QTimer::start));
    QObject::connect(m_timeKind, &QComboBox::currentIndexChanged, m_reloadTimer,
                     qOverload<>(&QTimer::start));
    QObject::connect(m_units, &QComboBox::currentIndexChanged, m_reloadTimer,
                     qOverload<>(&QTimer::start));
    QObject::connect(m_cosmology, &QGroupBox::toggled, m_reloadTimer, qOverload<>(&QTimer::start));
    for (QDoubleSpinBox *s : { m_omega0, m_omegaLambda, m_hubble })
        QObject::connect(s, &QDoubleSpinBox::valueChanged, m_reloadTimer,
                         qOverload<>(&QTimer::start));

    auto *followBox = new QGroupBox(u"Follow the run"_s, left);
    auto *followLayout = new QHBoxLayout(followBox);
    m_follow = new QCheckBox(u"Follow, every"_s, followBox);
    m_follow->setToolTip(u"Read the lines the run has added since, at this interval, and "
                         u"extend the plot. A line the code is still writing is waited for."_s);
    m_interval = new QSpinBox(followBox);
    m_interval->setRange(2, 600);
    m_interval->setValue(10);
    m_interval->setSuffix(u" s"_s);
    followLayout->addWidget(m_follow);
    followLayout->addWidget(m_interval);
    followLayout->addStretch(1);
    leftLayout->addWidget(followBox);
    m_followTimer = new QTimer(this);
    QObject::connect(m_followTimer, &QTimer::timeout, this, &RunLogPlotDialog::followTick);
    QObject::connect(m_follow, &QCheckBox::toggled, this, &RunLogPlotDialog::followChanged);
    QObject::connect(m_interval, &QSpinBox::valueChanged, this, &RunLogPlotDialog::followChanged);
    split->addWidget(left);

    // ── Right: what is plotted against what, the plot ────────────────────────
    auto *right = new QWidget(split);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    auto *planRow = new QHBoxLayout;
    planRow->addWidget(new QLabel(u"Plot"_s, right));
    m_plan = new QComboBox(right);
    m_plan->setToolTip(u"Plots offered for the logs whose layout is known (star formation "
                       u"rate against redshift, black-hole mass against time ...)."_s);
    planRow->addWidget(m_plan, 1);
    rightLayout->addLayout(planRow);
    auto *axisRow = new QHBoxLayout;
    axisRow->addWidget(new QLabel(u"x"_s, right));
    m_x = new QComboBox(right);
    axisRow->addWidget(m_x, 1);
    m_logX = new QCheckBox(u"log"_s, right);
    axisRow->addWidget(m_logX);
    axisRow->addWidget(new QLabel(u"Draw as"_s, right));
    m_style = new QComboBox(right);
    m_style->addItem(u"line"_s, int(xy::Style::Line));
    m_style->addItem(u"points"_s, int(xy::Style::Points));
    m_style->addItem(u"line and points"_s, int(xy::Style::LineAndPoints));
    axisRow->addWidget(m_style);
    m_autoscale = new QCheckBox(u"Autoscale"_s, right);
    m_autoscale->setChecked(true);
    m_autoscale->setToolTip(u"Fit the axes to the data at every update. Dragging or zooming "
                            u"the plot turns it off; tick it to fit again."_s);
    axisRow->addWidget(m_autoscale);
    rightLayout->addLayout(axisRow);
    auto *yRow = new QHBoxLayout;
    yRow->addWidget(new QLabel(u"y"_s, right), 0, Qt::AlignTop);
    m_ys = new QListWidget(right);
    // Room for six columns whatever the layout: a log axis must not squeeze it.
    m_ys->setMinimumHeight(6 * m_ys->fontMetrics().height() + 24);
    m_ys->setMaximumHeight(10 * m_ys->fontMetrics().height() + 24);
    m_ys->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_ys->setToolTip(u"Tick one or several columns: they are drawn on the same axes."_s);
    yRow->addWidget(m_ys, 1);
    m_logY = new QCheckBox(u"log"_s, right);
    yRow->addWidget(m_logY, 0, Qt::AlignTop);
    rightLayout->addLayout(yRow);

    m_plot = new XyPlotWidget(right);
    rightLayout->addWidget(m_plot, 1);
    m_status = new QLabel(right);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_status->setMinimumHeight(3 * m_status->fontMetrics().lineSpacing());
    m_status->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    rightLayout->addWidget(m_status);
    split->addWidget(right);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 3);
    outer->addWidget(split, 1);

    auto *bottom = new QHBoxLayout;
    m_savePng = new QPushButton(u"Save PNG…"_s, this);
    m_savePdf = new QPushButton(u"Save PDF…"_s, this);
    m_saveCsv = new QPushButton(u"Save CSV…"_s, this);
    m_saveCsv->setToolTip(u"The plotted columns of every drawn log, with their units."_s);
    for (QPushButton *b : { m_savePng, m_savePdf, m_saveCsv }) {
        b->setEnabled(false);
        bottom->addWidget(b);
    }
    bottom->addStretch(1);
    auto *close = new QPushButton(u"Close"_s, this);
    bottom->addWidget(close);
    outer->addLayout(bottom);
    QObject::connect(m_savePng, &QPushButton::clicked, this, &RunLogPlotDialog::savePng);
    QObject::connect(m_savePdf, &QPushButton::clicked, this, &RunLogPlotDialog::savePdf);
    QObject::connect(m_saveCsv, &QPushButton::clicked, this, &RunLogPlotDialog::saveCsv);
    QObject::connect(close, &QPushButton::clicked, this, &QDialog::close);

    m_redrawTimer = new QTimer(this);
    m_redrawTimer->setSingleShot(true);
    m_redrawTimer->setInterval(0);
    QObject::connect(m_redrawTimer, &QTimer::timeout, this, &RunLogPlotDialog::redraw);

    QObject::connect(m_plan, &QComboBox::activated, this, &RunLogPlotDialog::applyPlan);
    auto custom = [this]() {
        if (m_changing)
            return;
        m_plan->setCurrentIndex(0);
        this->scheduleRedraw(true);
    };
    QObject::connect(m_x, &QComboBox::activated, this, custom);
    QObject::connect(m_ys, &QListWidget::itemChanged, this, custom);
    QObject::connect(m_logX, &QCheckBox::toggled, this, custom);
    QObject::connect(m_logY, &QCheckBox::toggled, this, custom);
    QObject::connect(m_style, &QComboBox::currentIndexChanged, this, [this]() {
        m_plot->setStyle(static_cast<xy::Style>(m_style->currentData().toInt()));
    });
    QObject::connect(m_autoscale, &QCheckBox::toggled, this, [this](bool on) {
        if (on)
            this->scheduleRedraw(true);
    });
    QObject::connect(m_plot, &XyPlotWidget::viewChangedByUser, this, [this]() {
        // The view is the user's now: following keeps the data growing, not the axes moving.
        if (m_autoscale->isChecked()) {
            const QSignalBlocker block(m_autoscale);
            m_autoscale->setChecked(false);
        }
    });
}

// ── The logs ─────────────────────────────────────────────────────────────────

rl::Log *RunLogPlotDialog::find(quint64 id)
{
    for (rl::Log &log : m_logs)
        if (log.id == id)
            return &log;
    return nullptr;
}

void RunLogPlotDialog::addLog(const QString &path)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty())
        return;
    for (const rl::Log &log : std::as_const(m_logs)) {
        if (log.path == trimmed) {
            m_status->setText(u"%1 is already on the plot."_s.arg(log.name));
            return;
        }
    }
    rl::Log log;
    log.id = ++m_nextId;
    log.path = trimmed;
    // The columns named once for a file of this name.
    log.layout = rl::layoutFromJson(QSettings().value(layoutKey(trimmed)).toString());
    m_logs.append(log);
    QStringList paths;
    for (const rl::Log &l : std::as_const(m_logs))
        paths << l.path;
    for (rl::Log &l : m_logs)
        l.name = rl::displayName(l.path, paths);
    auto *item = new QListWidgetItem(m_list);
    item->setData(kIdRole, QVariant::fromValue<quint64>(log.id));
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(Qt::Checked);
    this->updateList();
    this->fetch(log.id);
}

void RunLogPlotDialog::removeSelected()
{
    const QList<QListWidgetItem *> items = m_list->selectedItems();
    for (QListWidgetItem *item : items) {
        const quint64 id = item->data(kIdRole).toULongLong();
        for (int i = 0; i < m_logs.size(); ++i) {
            if (m_logs[i].id == id) {
                // The rows go with it: an answer still on its way finds no log and is dropped.
                m_logs.remove(i);
                break;
            }
        }
        delete m_list->takeItem(m_list->row(item));
    }
    m_logs.squeeze();
    QStringList paths;
    for (const rl::Log &l : std::as_const(m_logs))
        paths << l.path;
    for (rl::Log &l : m_logs)
        l.name = rl::displayName(l.path, paths);
    this->updateList();
    this->refreshChoices();
    this->scheduleRedraw(true);
}

QVector<const rl::Log *> RunLogPlotDialog::drawnLogs() const
{
    QVector<const rl::Log *> out;
    for (const rl::Log &log : m_logs)
        if (log.drawn && log.loaded)
            out.append(&log);
    return out;
}

void RunLogPlotDialog::chooseLogs()
{
    BackendClient client(m_source.backendUrl, m_source.backendToken);
    client.setSessionId(m_source.sessionId);
    // exec() runs the event loop: the window can be closed meanwhile (the browser goes with it).
    const QPointer<RunLogPlotDialog> self(this);
    auto *browser = new RemoteFileBrowserDialog(client.baseUrl(), client.token(), this);
    const QPointer<RemoteFileBrowserDialog> guard(browser);
    browser->setFileTypes({ visivo::FileType::AllFiles }, visivo::FileType::AllFiles,
                          u"run-logs"_s);
    browser->setAllowMultiple(true);
    browser->setPurpose(u"Choose run logs (sfr.txt, blackholes.txt ...)"_s);
    const bool accepted = browser->exec() == QDialog::Accepted;
    if (!self || !guard)
        return;
    const QStringList picked = accepted ? browser->selectedFilePaths() : QStringList();
    browser->deleteLater();
    for (const QString &path : picked)
        this->addLog(path);
}

void RunLogPlotDialog::chooseParameterFile()
{
    BackendClient client(m_source.backendUrl, m_source.backendToken);
    client.setSessionId(m_source.sessionId);
    const QPointer<RunLogPlotDialog> self(this);
    auto *browser = new RemoteFileBrowserDialog(client.baseUrl(), client.token(), this);
    const QPointer<RemoteFileBrowserDialog> guard(browser);
    browser->setFileTypes({ visivo::FileType::AllFiles }, visivo::FileType::AllFiles,
                          u"run-logs"_s);
    browser->setPurpose(u"Choose the run's parameter file (parameters-usedvalues)"_s);
    const bool accepted = browser->exec() == QDialog::Accepted;
    if (!self || !guard)
        return;
    const QString picked = accepted ? browser->selectedFilePath() : QString();
    browser->deleteLater();
    if (picked.isEmpty())
        return;
    m_parameters->setText(picked);
    this->reloadAll();
}

void RunLogPlotDialog::nameColumns()
{
    const QList<QListWidgetItem *> items = m_list->selectedItems();
    if (items.size() != 1)
        return;
    rl::Log *log = this->find(items.first()->data(kIdRole).toULongLong());
    if (!log || !log->loaded || log->columns.isEmpty()) {
        m_status->setText(u"Name the columns once the log has been read and has lines."_s);
        return;
    }
    const quint64 id = log->id;
    // The dialog's own event loop: the log may be removed meanwhile, so it is looked up again.
    const QPointer<RunLogPlotDialog> self(this);
    QVector<rl::UserColumn> named;
    bool useFile = false;
    const bool accepted = editColumns(this, *log, &named, &useFile);
    if (!self || !accepted)
        return;
    log = this->find(id);
    if (!log)
        return;
    log->layout = useFile ? QVector<rl::UserColumn>() : named;
    QSettings settings;
    if (useFile)
        settings.remove(layoutKey(log->path));
    else
        settings.setValue(layoutKey(log->path), rl::layoutToJson(named));
    // The numbers are read again under the new names.
    log->offset = 0;
    log->tentativeStart = -1;
    log->fingerprint.clear();
    ++m_generation;   // a read already on its way was made under the old names
    this->fetch(id);
}

// ── Reading ──────────────────────────────────────────────────────────────────

rl::Request RunLogPlotDialog::requestFor(const rl::Log &log) const
{
    rl::Request r;
    r.path = log.path;
    r.offset = log.nextRead();   // a row taken without its newline is read again
    r.fingerprint = log.fingerprint;
    r.columns = log.layout;
    r.parameterFile = m_parameters->text().trimmed();
    const QString kind = m_timeKind->currentData().toString();
    // What "decided from the run" decided on the first reading is kept for the next ones, so
    // that the lines that come later cannot flip a run from scale factor to code time.
    r.timeKind = kind == u"auto"_s && !log.timeKind.isEmpty() ? log.timeKind : kind;
    if (m_cosmology->isChecked()) {
        r.omega0 = m_omega0->value();
        r.omegaLambda = m_omegaLambda->value();
        r.hubble = m_hubble->value();
    }
    r.physical = m_units->currentData().toBool();
    return r;
}

void RunLogPlotDialog::fetch(quint64 id)
{
    rl::Log *log = this->find(id);
    if (!log || log->busy)
        return;
    log->busy = true;
    const rl::Request request = this->requestFor(*log);
    const quint64 generation = m_generation;
    auto *watcher = new QFutureWatcher<rl::Answer>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this,
                     [this, watcher, id, generation, asked = request.offset]() {
        watcher->deleteLater();
        const rl::Answer answer = watcher->result();
        if (rl::Log *log = this->find(id)) {
            log->busy = false;
            if (generation != m_generation) {
                // The settings changed while it was on its way: asked again from the start.
                this->fetch(id);
                return;
            }
        }
        this->onAnswer(id, asked, answer);
    });
    watcher->setFuture(QtConcurrent::run([url = m_source.backendUrl, token = m_source.backendToken,
                                          session = m_source.sessionId, request]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.runLogRead(request);
    }));
}

void RunLogPlotDialog::onAnswer(quint64 id, qint64 askedOffset, const rl::Answer &answer)
{
    rl::Log *log = this->find(id);
    if (!log)
        return;   // removed while the answer was on its way
    if (!answer.valid) {
        log->failed = true;
        log->error = answer.error.isEmpty() ? u"The log could not be read."_s : answer.error;
        this->updateList();
        m_status->setText(u"%1: %2"_s.arg(log->name, log->error));
        return;
    }
    const QStringList before = [&]() {
        QStringList names;
        for (const rl::Column &c : std::as_const(log->columns))
            names << c.name + u"|"_s + c.axisLabel();
        return names;
    }();
    log->apply(answer, askedOffset);
    QStringList after;
    for (const rl::Column &c : std::as_const(log->columns))
        after << c.name + u"|"_s + c.axisLabel();
    if (before != after)
        this->refreshChoices();
    this->updateList();
    // More waiting than one answer holds: ask again at once.
    if (answer.more)
        this->fetch(id);
    if (before != after || answer.reset || !answer.rows.isEmpty())
        this->scheduleRedraw(before != after || answer.reset || askedOffset == 0);
}

void RunLogPlotDialog::reloadAll()
{
    // Another file, units or cosmology: everything is read again from the start.
    ++m_generation;
    for (rl::Log &log : m_logs) {
        log.offset = 0;
        log.tentativeStart = -1;
        log.fingerprint.clear();
        if (m_timeKind->currentData().toString() == u"auto"_s)
            log.timeKind.clear();
    }
    const QVector<rl::Log> copy = m_logs;
    for (const rl::Log &log : copy)
        this->fetch(log.id);
}

void RunLogPlotDialog::followChanged()
{
    m_followTimer->setInterval(m_interval->value() * 1000);
    if (m_follow->isChecked()) {
        if (!m_followTimer->isActive())
            m_followTimer->start();
        this->followTick();
    } else {
        m_followTimer->stop();
    }
}

void RunLogPlotDialog::followTick()
{
    const QVector<rl::Log> copy = m_logs;
    for (const rl::Log &log : copy)
        if (log.drawn)
            this->fetch(log.id);
}

// ── The choices and the drawing ──────────────────────────────────────────────

QStringList RunLogPlotDialog::checkedColumns() const
{
    QStringList out;
    for (int i = 0; i < m_ys->count(); ++i)
        if (m_ys->item(i)->checkState() == Qt::Checked)
            out << m_ys->item(i)->data(kIdRole).toString();
    return out;
}

void RunLogPlotDialog::refreshChoices()
{
    const QVector<const rl::Log *> logs = this->drawnLogs();
    // The columns the logs have, in the order of the first that has them.
    QVector<rl::Column> columns;
    QStringList names, labels;
    for (const rl::Log *log : logs) {
        for (const rl::Column &c : log->columns) {
            if (!names.contains(c.name)) {
                names << c.name;
                columns.append(c);
            }
            labels << c.name + u"|"_s + c.axisLabel();
        }
    }
    const QString x = m_x->currentData().toString();
    const QStringList ticked = this->checkedColumns();
    const QString signature = labels.join(u'\n');
    if (signature == m_signature && !logs.isEmpty())
        return;
    m_signature = signature;
    m_changing = true;
    m_x->clear();
    m_ys->clear();
    for (const rl::Column &c : std::as_const(columns)) {
        m_x->addItem(c.axisLabel(), c.name);
        auto *item = new QListWidgetItem(c.axisLabel(), m_ys);
        item->setData(kIdRole, c.name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(ticked.contains(c.name) && c.name != x ? Qt::Checked : Qt::Unchecked);
    }
    const int keep = m_x->findData(x);
    m_x->setCurrentIndex(keep >= 0 ? keep : 0);
    // The plots offered for the first log that has a layout the code documents.
    m_plan->clear();
    m_plan->addItem(u"Custom"_s);
    m_plans.clear();
    for (const rl::Log *log : logs) {
        m_plans = rl::plansFor(*log);
        if (!m_plans.isEmpty())
            break;
    }
    for (const rl::Plan &p : std::as_const(m_plans))
        m_plan->addItem(p.title);
    m_changing = false;
    // Nothing chosen yet (or what was chosen is gone): the first plot offered.
    bool anyTicked = false;
    for (const QString &name : this->checkedColumns())
        anyTicked = anyTicked || names.contains(name);
    if (!anyTicked && !m_plans.isEmpty())
        this->applyPlan(1);
}

void RunLogPlotDialog::applyPlan(int index)
{
    if (index < 1 || index > m_plans.size())
        return;
    const rl::Plan &plan = m_plans[index - 1];
    m_changing = true;
    m_plan->setCurrentIndex(index);
    const int x = m_x->findData(plan.x);
    if (x >= 0)
        m_x->setCurrentIndex(x);
    for (int i = 0; i < m_ys->count(); ++i)
        m_ys->item(i)->setCheckState(plan.y.contains(m_ys->item(i)->data(kIdRole).toString())
                                             ? Qt::Checked
                                             : Qt::Unchecked);
    m_logX->setChecked(plan.logX);
    m_logY->setChecked(plan.logY);
    m_changing = false;
    // A new plot is a new view: the axes fit it again.
    {
        const QSignalBlocker block(m_autoscale);
        m_autoscale->setChecked(true);
    }
    this->scheduleRedraw(true);
}

void RunLogPlotDialog::scheduleRedraw(bool rescale)
{
    m_rescaleNext = m_rescaleNext || rescale;
    m_redrawTimer->start();
}

void RunLogPlotDialog::updateList()
{
    m_changing = true;
    for (int i = 0; i < m_list->count(); ++i) {
        QListWidgetItem *item = m_list->item(i);
        const rl::Log *log = this->find(item->data(kIdRole).toULongLong());
        if (!log)
            continue;
        item->setText(u"%1  -  %2"_s.arg(log->name, rl::latestSummary(*log)));
        item->setToolTip(u"%1\nColumns: %2"_s.arg(log->path, log->loaded ? layoutWords(*log)
                                                                            : u"not read yet"_s));
        item->setCheckState(log->drawn ? Qt::Checked : Qt::Unchecked);
    }
    m_changing = false;
}

void RunLogPlotDialog::redraw()
{
    const QVector<const rl::Log *> logs = this->drawnLogs();
    const QString x = m_x->currentData().toString();
    const QStringList ys = this->checkedColumns();
    xy::Axes axes;
    axes.logX = m_logX->isChecked();
    axes.logY = m_logY->isChecked();
    axes.xLabel = rl::xAxisLabel(logs, x);
    axes.yLabel = rl::yAxisLabel(logs, ys);
    axes.reverseX = x == u"redshift"_s;
    QStringList leftOut;
    const QVector<xy::Series> series = rl::series(logs, x, ys, axes.logX, axes.logY, &leftOut);
    const bool rescale = m_rescaleNext || m_autoscale->isChecked();
    m_rescaleNext = false;
    m_plot->setData(series, axes, rescale);
    const bool any = !series.isEmpty();
    for (QPushButton *b : { m_savePng, m_savePdf, m_saveCsv })
        b->setEnabled(any);

    QStringList lines;
    if (m_logs.isEmpty())
        lines << u"Add a run log (Add...) to plot it."_s;
    else if (logs.isEmpty())
        lines << u"Nothing to draw yet: tick a log that has been read."_s;
    else if (ys.isEmpty())
        lines << u"Tick one or more columns to draw against %1."_s.arg(axes.xLabel);
    if (!leftOut.isEmpty())
        lines << u"Not drawn, no column %1: %2."_s.arg(x, leftOut.join(u", "_s));
    QStringList seen;
    for (const rl::Log &log : std::as_const(m_logs)) {
        if (log.failed) {
            lines << u"%1: %2"_s.arg(log.name, log.error);
            continue;
        }
        for (const QString &note : log.notes) {
            const QString text = m_logs.size() > 1 ? u"%1: %2"_s.arg(log.name, note) : note;
            if (!seen.contains(text)) {
                seen << text;
                lines << text;
            }
        }
    }
    m_status->setText(lines.join(u"\n"_s));
}

// ── Saving ───────────────────────────────────────────────────────────────────

QString RunLogPlotDialog::defaultName(const QString &suffix) const
{
    QString name = u"run_log_%1"_s.arg(m_x->currentData().toString());
    const QStringList ys = this->checkedColumns();
    if (!ys.isEmpty())
        name += u"_"_s + ys.first();
    name.replace(QRegularExpression(u"[^A-Za-z0-9._-]+"_s), u"_"_s);
    return name + u"."_s + suffix;
}

void RunLogPlotDialog::savePng()
{
    // The picker runs the event loop: the window may be closed meanwhile.
    const QPointer<RunLogPlotDialog> self(this);
    const QString picked = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile, u"Save the plot"_s,
                                                        this->defaultName(u"png"_s),
                                                        u"PNG image (*.png)"_s);
    if (!self || picked.isEmpty())
        return;
    const QString path = visivo::objprops::withFileSuffix(picked, u"png"_s);
    if (!m_plot->savePng(path))
        QMessageBox::warning(this, u"Save the plot"_s,
                             u"The PNG could not be written to %1."_s.arg(path));
}

void RunLogPlotDialog::savePdf()
{
    const QPointer<RunLogPlotDialog> self(this);
    const QString picked = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile, u"Save the plot"_s,
                                                        this->defaultName(u"pdf"_s),
                                                        u"PDF document (*.pdf)"_s);
    if (!self || picked.isEmpty())
        return;
    const QString path = visivo::objprops::withFileSuffix(picked, u"pdf"_s);
    if (!m_plot->savePdf(path, this->windowTitle()))
        QMessageBox::warning(this, u"Save the plot"_s,
                             u"The PDF could not be written to %1."_s.arg(path));
}

void RunLogPlotDialog::saveCsv()
{
    const QPointer<RunLogPlotDialog> self(this);
    const QString picked = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile, u"Save the plotted columns"_s,
                                                        this->defaultName(u"csv"_s),
                                                        u"CSV table (*.csv)"_s);
    if (!self || picked.isEmpty())
        return;
    const QString path = visivo::objprops::withFileSuffix(picked, u"csv"_s);
    const QString text = rl::toCsv(this->drawnLogs(), m_x->currentData().toString(),
                                   this->checkedColumns());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text) ||
        file.write(text.toUtf8()) < 0)
        QMessageBox::warning(this, u"Save the plotted columns"_s,
                             u"The file %1 could not be written."_s.arg(path));
}

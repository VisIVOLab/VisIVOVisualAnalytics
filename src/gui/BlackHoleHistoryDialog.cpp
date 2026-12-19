#include "BlackHoleHistoryDialog.h"

#include "RemoteFileBrowserDialog.h"
#include "ResultPlotRow.h"
#include "XyPlotWidget.h"
#include "app/TaskQuitDrain.h"

#include "qcustomplot.h"
#include "theme/VisivoTheme.h"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
namespace bh = visivo::bhhistory;

namespace {

/// Black holes drawn together; more would be a tangle.
constexpr int kMostDrawn = 12;
/// Rows of the list shown (the most massive first); the logs may hold many more.
constexpr int kMostListed = 20000;

QColor colourOf(int i)
{
    return XyPlotWidget::curveColour(i);
}

/// A cell that shows text and sorts by a number (the table is sortable by every column).
class NumberItem : public QTableWidgetItem
{
public:
    NumberItem(const QString &text, double value) : QTableWidgetItem(text)
    {
        setData(Qt::UserRole, std::isfinite(value) ? value : -1e300);
    }
    bool operator<(const QTableWidgetItem &other) const override
    {
        return data(Qt::UserRole).toDouble() < other.data(Qt::UserRole).toDouble();
    }
};

QString mass(double v, const QString &unit)
{
    return std::isfinite(v) ? u"%1 %2"_s.arg(v, 0, 'g', 4).arg(unit) : u"-"_s;
}

QString redshiftText(double z)
{
    return std::isfinite(z) ? QString::number(z, 'f', 3) : u"-"_s;
}

}   // namespace

BlackHoleHistoryDialog::BlackHoleHistoryDialog(const Source &source,
                                               const QVector<qint64> &initialIds, QWidget *parent)
    : QDialog(parent), m_source(source), m_wanted(initialIds)
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowTitle(u"Black-hole history"_s);
    this->resize(1120, 860);
    if (m_source.logs.isEmpty())
        m_source.logs = rememberedLogs(m_source.snapshot);
    this->buildUi();
    m_logs->setText(m_source.logs);
    // The logs are read as the window opens: a second open of the same run only looks at what
    // changed on the backend, and the first one is what the user came for.
    QTimer::singleShot(0, this, [this]() { this->readLogs(); });
}

void BlackHoleHistoryDialog::done(int result)
{
    if (property(ResultPlotRow::kHostedProperty).toBool())
        return;
    QDialog::done(result);
}

BlackHoleHistoryDialog::~BlackHoleHistoryDialog()
{
    // Closed while the logs are read: the worker cancels the task on the backend (the index
    // keeps what the earlier passes made).
    if (m_control)
        m_control->requestAbort();
}

QString BlackHoleHistoryDialog::rememberedLogs(const QString &snapshot)
{
    if (snapshot.isEmpty())
        return {};
    return QSettings().value(bh::logsSettingsKey(snapshot)).toString();
}

void BlackHoleHistoryDialog::rememberLogs(const QString &snapshot, const QString &logs)
{
    if (!snapshot.isEmpty() && !logs.isEmpty())
        QSettings().setValue(bh::logsSettingsKey(snapshot), logs);
}

void BlackHoleHistoryDialog::buildUi()
{
    auto *outer = new QVBoxLayout(this);

    auto *about = new QLabel(
            u"The history of each black hole of a Gadget run, from the black-hole logs the run "
            u"writes (one file per MPI task, a line per black hole per step). The logs stay "
            u"where they are; reading them for the first time can take minutes on a large run, "
            u"and the index it keeps makes every later look instant."_s,
            this);
    about->setWordWrap(true);
    about->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    outer->addWidget(about);

    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(u"Logs:"_s, this));
    m_logs = new QLineEdit(this);
    m_logs->setPlaceholderText(u"the blackhole_details folder, on the backend's machine"_s);
    m_logs->setToolTip(u"The folder of black-hole detail files, or one of its files. Empty: the "
                       u"one found beside the snapshot."_s);
    row->addWidget(m_logs, 1);
    m_browse = new QPushButton(u"Choose…"_s, this);
    m_browse->setToolTip(u"Pick the blackhole_details folder, or a file in it: all its task "
                         u"files are read together."_s);
    QObject::connect(m_browse, &QPushButton::clicked, this, &BlackHoleHistoryDialog::chooseLogs);
    row->addWidget(m_browse);
    m_read = new QPushButton(u"Read logs"_s, this);
    m_read->setToolTip(u"Read the logs again: only what the run has written since is read."_s);
    QObject::connect(m_read, &QPushButton::clicked, this, [this]() {
        const QString typed = m_logs->text().trimmed();
        if (typed != m_source.logs)
            m_source.openedFrom.clear();   // another place than the one opened from
        m_source.logs = typed;
        this->readLogs();
    });
    row->addWidget(m_read);
    m_cancel = new QPushButton(u"Cancel"_s, this);
    m_cancel->setVisible(false);
    QObject::connect(m_cancel, &QPushButton::clicked, this, &BlackHoleHistoryDialog::cancelRead);
    row->addWidget(m_cancel);
    outer->addLayout(row);

    m_progress = new QProgressBar(this);
    m_progress->setVisible(false);
    outer->addWidget(m_progress);
    m_scope = new QLabel(this);
    m_scope->setWordWrap(true);
    m_scope->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    m_scope->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_scope->setText(bh::scopeNote(m_source.openedFrom, m_source.logs, 0));
    m_scope->setVisible(!m_scope->text().isEmpty());
    outer->addWidget(m_scope);
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_status);

    auto *split = new QSplitter(Qt::Horizontal, this);

    auto *left = new QWidget(split);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    auto *goRow = new QHBoxLayout;
    m_goTo = new QLineEdit(left);
    m_goTo->setPlaceholderText(u"Black-hole ID…"_s);
    m_goTo->setToolTip(u"Draw the black hole with this ID (Enter), listed or not: the list holds "
                       u"the most massive ones."_s);
    QObject::connect(m_goTo, &QLineEdit::returnPressed, this, [this]() {
        bool ok = false;
        const qint64 id = m_goTo->text().trimmed().toLongLong(&ok);
        if (ok)
            this->showBlackHole(id);
    });
    goRow->addWidget(m_goTo);
    leftLayout->addLayout(goRow);
    m_table = new QTableWidget(0, 6, left);
    m_table->setHorizontalHeaderLabels({ u"ID"_s, u"Steps"_s, u"z first"_s, u"z last"_s,
                                         u"Final mass"_s, u"Fate"_s });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSortingEnabled(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    QObject::connect(m_table, &QTableWidget::itemSelectionChanged, this,
                     &BlackHoleHistoryDialog::queueSeries);
    leftLayout->addWidget(m_table, 1);
    split->addWidget(left);

    auto *right = new QWidget(split);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    auto *axisRow = new QHBoxLayout;
    axisRow->addWidget(new QLabel(u"Against:"_s, right));
    m_xAxis = new QComboBox(right);
    axisRow->addWidget(m_xAxis);
    axisRow->addStretch(1);
    rightLayout->addLayout(axisRow);
    for (QCustomPlot *&plot : m_plots) {
        plot = new QCustomPlot(right);
        plot->setMinimumHeight(150);
        plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
        plot->axisRect()->setRangeDrag(Qt::Horizontal | Qt::Vertical);
        rightLayout->addWidget(plot, 1);
    }
    // The three plots share their x range: zooming one zooms all.
    for (QCustomPlot *plot : m_plots) {
        QObject::connect(plot->xAxis, qOverload<const QCPRange &>(&QCPAxis::rangeChanged), this,
                         [this, plot](const QCPRange &range) {
                             if (m_syncingRange)
                                 return;
                             m_syncingRange = true;
                             for (QCustomPlot *other : m_plots) {
                                 if (other != plot) {
                                     other->xAxis->setRange(range);
                                     other->replot();
                                 }
                             }
                             m_syncingRange = false;
                         });
    }
    QObject::connect(m_xAxis, &QComboBox::currentIndexChanged, this, [this]() { this->draw(); });
    m_mergers = new QLabel(right);
    m_mergers->setWordWrap(true);
    m_mergers->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_mergers->setMinimumHeight(3 * m_mergers->fontMetrics().lineSpacing());
    m_mergers->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    rightLayout->addWidget(m_mergers);
    split->addWidget(right);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 3);
    outer->addWidget(split, 1);

    auto *buttons = new QHBoxLayout;
    m_savePng = new QPushButton(u"Save PNG…"_s, this);
    m_saveCsv = new QPushButton(u"Save CSV…"_s, this);
    m_savePng->setEnabled(false);
    m_saveCsv->setEnabled(false);
    QObject::connect(m_savePng, &QPushButton::clicked, this, &BlackHoleHistoryDialog::savePng);
    QObject::connect(m_saveCsv, &QPushButton::clicked, this, &BlackHoleHistoryDialog::saveCsv);
    buttons->addWidget(m_savePng);
    buttons->addWidget(m_saveCsv);
    buttons->addStretch(1);
    auto *close = new QPushButton(u"Close"_s, this);
    QObject::connect(close, &QPushButton::clicked, this, &QDialog::close);
    buttons->addWidget(close);
    outer->addLayout(buttons);

    m_tick = new QTimer(this);
    m_tick->setInterval(1000);
    QObject::connect(m_tick, &QTimer::timeout, this, &BlackHoleHistoryDialog::showProgress);
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(150);
    QObject::connect(m_debounce, &QTimer::timeout, this, &BlackHoleHistoryDialog::fetchSeries);
}

bh::Request BlackHoleHistoryDialog::request() const
{
    bh::Request r;
    r.source = m_source.logs;
    r.snapshot = m_source.snapshot;
    return r;
}

void BlackHoleHistoryDialog::setBusy(bool busy)
{
    m_read->setEnabled(!busy);
    m_browse->setEnabled(!busy);
    m_cancel->setVisible(busy);
    if (busy)
        m_cancel->setEnabled(true);
    m_progress->setVisible(busy);
    if (busy) {
        m_progress->setRange(0, 0);
        m_historyLoading = false;   // the status line is the reading's from here on
    }
}

void BlackHoleHistoryDialog::chooseLogs()
{
    BackendClient client(m_source.backendUrl, m_source.backendToken);
    client.setSessionId(m_source.sessionId);
    // exec() runs the event loop, and this is also called from a finished-watcher: the window
    // can be closed and deleted meanwhile. The browser is a child of it, so it goes too.
    const QPointer<BlackHoleHistoryDialog> self(this);
    auto *browser = new RemoteFileBrowserDialog(client.baseUrl(), client.token(), this);
    const QPointer<RemoteFileBrowserDialog> guard(browser);
    browser->setFileTypes({ visivo::FileType::AllFiles }, visivo::FileType::AllFiles,
                          u"blackhole-logs"_s);
    browser->setAllowLogFolders(true);
    browser->setPurpose(u"Choose the blackhole_details folder, or a file in it"_s);
    const bool accepted = browser->exec() == QDialog::Accepted;
    if (!self || !guard)
        return;
    const QString picked = accepted ? browser->selectedFilePath() : QString();
    const QString kind = accepted ? browser->selectedDatasetKind() : QString();
    browser->deleteLater();
    if (picked.isEmpty())
        return;
    // All files also lists a CASA or MIRIAD image directory as one pickable dataset; it is no
    // black-hole log, and its parent folder is not either.
    if (visivo::isImageDirectoryKind(kind)) {
        QMessageBox::information(this, u"Black-hole histories"_s,
                                 u"%1 is an image (a CASA or MIRIAD directory), not black-hole "
                                 u"logs. Choose the blackhole_details folder of the run, or one "
                                 u"of the task files in it."_s.arg(QFileInfo(picked).fileName()));
        return;
    }
    // Send what was picked as it is: whether a file stands for its folder is the backend's rule
    // (canonical_source, the one File > Open takes), and the answer's `source` says what it read.
    m_logs->setText(picked);
    m_source.logs = picked;
    m_source.openedFrom = kind.isEmpty() ? picked : QString();
    this->readLogs();
}

void BlackHoleHistoryDialog::readLogs()
{
    if (m_running)
        return;
    if (m_source.logs.isEmpty())
        m_source.logs = m_logs->text().trimmed();
    const quint64 runId = ++m_runId;
    m_running = true;
    m_control = std::make_shared<visivo::BackendTaskControl>();
    this->setBusy(true);
    m_elapsed.start();
    m_tick->start();
    m_status->setText(u"Reading the black-hole logs on the backend…"_s);

    auto *watcher = new QFutureWatcher<bh::Listing>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, runId]() {
        watcher->deleteLater();
        const bh::Listing listing = watcher->result();
        if (runId != m_runId)
            return;
        m_running = false;
        m_tick->stop();
        this->setBusy(false);
        this->showListing(listing);
    });
    m_future = QtConcurrent::run([url = m_source.backendUrl, token = m_source.backendToken,
                                  session = m_source.sessionId, req = this->request(),
                                  control = m_control]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.blackHoleIndexFollowingTask(req, control.get());
    });
    watcher->setFuture(m_future);
}

void BlackHoleHistoryDialog::cancelRead()
{
    if (!m_running)
        return;
    if (m_control)
        m_control->requestAbort();   // the worker sends DELETE to the task
    ++m_runId;                       // its answer, if one comes, is ignored
    m_cancel->setEnabled(false);
    m_status->setText(u"Cancelling…"_s);
    auto *waiter = new QFutureWatcher<bh::Listing>(this);
    QObject::connect(waiter, &QFutureWatcherBase::finished, this, [this, waiter]() {
        waiter->deleteLater();
        m_running = false;
        m_tick->stop();
        this->setBusy(false);
        m_status->setText(m_hasListing ? u"Cancelled: the list on show is the previous one."_s
                                       : u"Cancelled."_s);
    });
    waiter->setFuture(m_future);
}

void BlackHoleHistoryDialog::showProgress()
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
    m_status->setText(visivo::describeTaskProgress(u"Reading the black-hole logs"_s,
                                                   m_control->currentPhase(),
                                                   m_elapsed.elapsed(), percent));
}

void BlackHoleHistoryDialog::showListing(const bh::Listing &listing)
{
    if (!listing.valid) {
        if (listing.cancelled) {
            m_status->setText(u"Cancelled."_s);
            return;
        }
        m_status->setText(listing.error.isEmpty() ? u"The logs could not be read."_s
                                                  : listing.error);
        // No folder known (none remembered, none beside the snapshot): ask once.
        if (!m_askedForLogs && m_source.logs.isEmpty()) {
            m_askedForLogs = true;
            this->chooseLogs();
        }
        return;
    }
    m_listing = listing;
    m_hasListing = true;
    if (!listing.source.isEmpty()) {
        m_source.logs = listing.source;
        m_logs->setText(listing.source);
        rememberLogs(m_source.snapshot, listing.source);
    }
    m_scope->setText(bh::scopeNote(m_source.openedFrom, m_source.logs, listing.files));
    m_scope->setVisible(!m_scope->text().isEmpty());

    const QVector<qint64> keep = m_wanted.isEmpty() ? this->selectedIds() : m_wanted;
    m_table->setSortingEnabled(false);
    m_table->clearContents();
    const int shown = static_cast<int>(std::min<qint64>(listing.rows.size(), kMostListed));
    m_table->setRowCount(shown);
    for (int i = 0; i < shown; ++i) {
        const bh::BlackHole &b = listing.rows[i];
        const auto number = [](double v, int digits, const QString &unit = QString()) {
            const QString text = !std::isfinite(v) ? QStringLiteral("-")
                    : unit.isEmpty()               ? QString::number(v, 'g', digits)
                                                   : mass(v, unit);
            return new NumberItem(text, v);
        };
        auto *id = new QTableWidgetItem;
        id->setData(Qt::DisplayRole, QVariant::fromValue<qlonglong>(b.id));
        auto *steps = new QTableWidgetItem;
        steps->setData(Qt::DisplayRole, QVariant::fromValue<qlonglong>(b.entries));
        QString fate;
        if (b.absorbedBy)
            fate = u"absorbed by %1"_s.arg(b.absorbedBy);
        else if (b.absorbedCount > 0)
            fate = u"absorbed %1"_s.arg(b.absorbedCount);
        if (b.seeded)
            fate = fate.isEmpty() ? u"seeded"_s : u"seeded, "_s + fate;
        m_table->setItem(i, 0, id);
        m_table->setItem(i, 1, steps);
        m_table->setItem(i, 2, number(b.firstRedshift, 4));
        m_table->setItem(i, 3, number(b.lastRedshift, 4));
        m_table->setItem(i, 4, number(b.finalMass, 4, listing.units.massUnit));
        m_table->setItem(i, 5, new QTableWidgetItem(fate));
    }
    m_table->setSortingEnabled(true);
    m_table->resizeColumnsToContents();

    // The x axes the run allows.
    m_xAxis->blockSignals(true);
    const QVariant before = m_xAxis->currentData();
    m_xAxis->clear();
    for (const bh::XAxis x : bh::availableXAxes(listing.units))
        m_xAxis->addItem(bh::xLabel(x, listing.units), static_cast<int>(x));
    const int again = m_xAxis->findData(before);
    m_xAxis->setCurrentIndex(again >= 0 ? again : 0);
    m_xAxis->blockSignals(false);

    QString line = u"%1 black holes from %2 task file(s), %3 steps"_s.arg(listing.blackHoles)
                           .arg(listing.files).arg(listing.growthRows);
    if (listing.blackHoles > shown)
        line += u"; the %1 most massive are listed (type an ID to draw another)"_s.arg(shown);
    if (listing.unparsedLines > 0)
        line += u". %1 black-hole lines did not have the layout this reads and were left out"_s
                        .arg(listing.unparsedLines);
    if (!listing.mergers.isEmpty())
        line += u". %1 black holes were absorbed by another (inferred from the logs)"_s
                        .arg(listing.mergers.size());
    if (listing.stale)
        line += u". The run has written more since: Read logs again to see it"_s;
    line += u"."_s;
    for (const QString &note : listing.units.notes)
        line += u" "_s + note;
    m_status->setText(line);

    this->selectIds(keep);
    this->queueSeries();
}

void BlackHoleHistoryDialog::showBlackHole(qint64 id)
{
    QVector<qint64> ids = this->selectedIds();
    if (!ids.contains(id))
        ids.append(id);
    while (ids.size() > kMostDrawn)
        ids.removeFirst();
    if (!m_hasListing) {
        m_wanted = ids;   // drawn once the logs are read
        return;
    }
    this->selectIds(ids);
    this->queueSeries();
    this->raise();
    this->activateWindow();
}

QVector<qint64> BlackHoleHistoryDialog::selectedIds() const
{
    QVector<qint64> ids;
    for (const QModelIndex &index : m_table->selectionModel()->selectedRows(0))
        ids.append(m_table->item(index.row(), 0)->data(Qt::DisplayRole).toLongLong());
    return ids;
}

void BlackHoleHistoryDialog::selectIds(const QVector<qint64> &ids)
{
    QSignalBlocker block(m_table);
    m_table->clearSelection();
    for (int row = 0; row < m_table->rowCount(); ++row) {
        if (ids.contains(m_table->item(row, 0)->data(Qt::DisplayRole).toLongLong()))
            m_table->selectRow(row);
    }
    // A black hole asked for that the list does not show (it holds the most massive ones) is
    // still drawn: it is what is left of the request after the rows were selected.
    m_wanted.clear();
    const QVector<qint64> shown = this->selectedIds();
    for (const qint64 id : ids) {
        if (!shown.contains(id))
            m_wanted.append(id);
    }
}

void BlackHoleHistoryDialog::queueSeries()
{
    m_debounce->start();
}

void BlackHoleHistoryDialog::fetchSeries()
{
    QVector<qint64> ids = this->selectedIds();
    for (const qint64 id : std::as_const(m_wanted)) {
        if (!ids.contains(id))
            ids.append(id);
    }
    if (ids.size() > kMostDrawn)
        ids.resize(kMostDrawn);
    const quint64 id = ++m_seriesId;   // an answer still on its way is no longer wanted
    if (ids.isEmpty()) {
        m_series = {};
        this->showHistoryProgress(false, 0);
        this->draw();
        return;
    }
    // The rows are selected by now (the table does that itself); this says the plot is on its way.
    this->showHistoryProgress(true, ids.size());
    auto *watcher = new QFutureWatcher<bh::SeriesResult>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, id]() {
        watcher->deleteLater();
        if (id != m_seriesId)
            return;
        this->showHistoryProgress(false, 0);
        this->showSeries(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([url = m_source.backendUrl, token = m_source.backendToken,
                                          session = m_source.sessionId, req = this->request(), ids]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.blackHoleSeries(req, ids);
    }));
}

void BlackHoleHistoryDialog::showHistoryProgress(bool loading, int count)
{
    // While the logs are being read the bar and the status belong to that reading.
    if (!m_read->isEnabled())
        return;
    m_progress->setVisible(loading);
    if (!loading && m_historyLoading)
        m_status->clear();   // the line was ours; an error or a note replaces it right after
    m_historyLoading = loading;
    if (loading) {
        m_progress->setRange(0, 0);
        m_status->setText(count == 1 ? u"Reading the history of the selected black hole..."_s
                                     : u"Reading the histories of %1 black holes..."_s.arg(count));
    }
}

void BlackHoleHistoryDialog::showSeries(const bh::SeriesResult &result)
{
    if (!result.valid) {
        m_status->setText(result.error.isEmpty() ? u"The history could not be read."_s
                                                 : result.error);
        return;
    }
    m_series = result;
    if (!result.missing.isEmpty()) {
        QStringList ids;
        for (const qint64 id : result.missing)
            ids << QString::number(id);
        m_status->setText(u"Not in these logs: %1. Check that the logs are of the run the "
                          u"black hole is from."_s.arg(ids.join(u", "_s)));
    }
    this->draw();
}

void BlackHoleHistoryDialog::draw()
{
    const bool any = !m_series.series.isEmpty();
    m_savePng->setEnabled(any);
    m_saveCsv->setEnabled(any);
    const QVariant axisData = m_xAxis->currentData();
    const bh::XAxis x = axisData.isValid() ? static_cast<bh::XAxis>(axisData.toInt())
                                           : bh::XAxis::ScaleFactor;
    const bh::Units &units = m_series.valid ? m_series.units : m_listing.units;
    const bh::Quantity quantities[3] = { bh::Quantity::Mass, bh::Quantity::AccretionRate,
                                         bh::Quantity::Eddington };
    m_syncingRange = true;
    for (int p = 0; p < 3; ++p) {
        QCustomPlot *plot = m_plots[p];
        plot->clearGraphs();
        plot->clearItems();
        plot->yAxis->setScaleType(QCPAxis::stLogarithmic);
        plot->yAxis->setTicker(QSharedPointer<QCPAxisTickerLog>::create());
        plot->yAxis->setLabel(bh::yLabel(quantities[p], units));
        plot->xAxis->setLabel(p == 2 ? bh::xLabel(x, units) : QString());
        plot->xAxis->setRangeReversed(x == bh::XAxis::Redshift);
        plot->legend->setVisible(false);
        const QString xName = bh::xColumn(x), yName = bh::yColumn(quantities[p]);
        for (int s = 0; s < m_series.series.size(); ++s) {
            const bh::Series &series = m_series.series[s];
            const QVector<double> &xs = series.column(xName);
            const QVector<double> &ys = series.column(yName);
            QVector<double> px, py;
            for (int i = 0; i < std::min(xs.size(), ys.size()); ++i) {
                if (std::isfinite(xs[i]) && bh::plottableOnLog(ys[i])) {
                    px.append(xs[i]);
                    py.append(ys[i]);
                }
            }
            auto *graph = plot->addGraph();
            // Redshift falls as time goes on, so the keys are not ascending: not "already sorted".
            graph->setData(px, py, false);
            graph->setPen(QPen(colourOf(s), 1.6));
            graph->setName(QString::number(series.id));
            // A merger of this black hole: a vertical line at its time, dashed when inferred.
            for (const bh::Merger &m : series.mergers) {
                const double mx = bh::mergerX(m, x);
                if (!std::isfinite(mx))
                    continue;
                auto *line = new QCPItemStraightLine(plot);
                // Vertical over the whole plot, whatever the (log) y range is.
                line->point1->setTypeY(QCPItemPosition::ptAxisRectRatio);
                line->point2->setTypeY(QCPItemPosition::ptAxisRectRatio);
                line->point1->setCoords(mx, 0);
                line->point2->setCoords(mx, 1);
                QPen pen(colourOf(s), 1.0, m.inferred() ? Qt::DashLine : Qt::SolidLine);
                line->setPen(pen);
            }
        }
        plot->legend->setVisible(p == 0 && m_series.series.size() > 1);
        plot->rescaleAxes();
        // A little room round the curves.
        plot->yAxis->scaleRange(1.2);
        plot->xAxis->scaleRange(1.03);
        plot->replot();
    }
    m_syncingRange = false;

    // The mergers in words, with how they are known.
    QStringList lines;
    QSet<QPair<qint64, qint64>> seen;
    for (const bh::Series &series : std::as_const(m_series.series)) {
        for (const bh::Merger &m : series.mergers) {
            const QPair<qint64, qint64> key{ m.absorbedId, m.absorberId };
            if (seen.contains(key))
                continue;
            seen.insert(key);
            lines << u"%1 absorbed by %2 at z = %3 (a = %4), mass %5; %6%7."_s
                             .arg(m.absorbedId).arg(m.absorberId)
                             .arg(redshiftText(m.redshift)).arg(m.time, 0, 'g', 6)
                             .arg(mass(m.absorbedMass, units.massUnit),
                                  m.inferred() ? u"inferred from a mass jump of the other black "
                                                 u"hole at that step (the logs do not say who "
                                                 u"swallowed whom)"_s
                                               : u"recorded in the logs"_s,
                                  std::isfinite(m.separation)
                                          ? u", %1 %2 apart"_s.arg(m.separation, 0, 'g', 3)
                                                    .arg(units.lengthUnit)
                                          : QString());
        }
    }
    QString note;
    for (const bh::Series &series : std::as_const(m_series.series)) {
        if (series.rowsPerPoint > 1)
            note += u"Black hole %1: %2 steps drawn in bins of %3 (last mass, mean accretion "
                    u"rate). "_s.arg(series.id).arg(series.entries).arg(series.rowsPerPoint);
    }
    if (!lines.isEmpty())
        note += u"Mergers (vertical lines, dashed when inferred): "_s + lines.join(u" "_s);
    m_mergers->setText(note);
}

QString BlackHoleHistoryDialog::defaultName(const QString &suffix) const
{
    QString name = u"black_hole_history"_s;
    if (m_series.series.size() == 1)
        name += u"_%1"_s.arg(m_series.series.first().id);
    return name + u"."_s + suffix;
}

void BlackHoleHistoryDialog::savePng()
{
    if (m_series.series.isEmpty())
        return;
    const QPointer<BlackHoleHistoryDialog> self(this);
    const QString picked = QFileDialog::getSaveFileName(this, u"Save the plots"_s,
                                                        this->defaultName(u"png"_s),
                                                        u"PNG image (*.png)"_s);
    if (!self || picked.isEmpty())
        return;
    const QString path = visivo::objprops::withFileSuffix(picked, u"png"_s);
    // The three plots one over the other, as drawn.
    const int w = 1400, h = 480;
    QImage image(w, 3 * h, QImage::Format_ARGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    for (int p = 0; p < 3; ++p)
        painter.drawPixmap(0, p * h, m_plots[p]->toPixmap(w, h));
    painter.end();
    if (!image.save(path))
        QMessageBox::warning(this, u"Save the plots"_s, u"The PNG could not be written to %1."_s.arg(path));
}

void BlackHoleHistoryDialog::saveCsv()
{
    if (m_series.series.isEmpty())
        return;
    const QPointer<BlackHoleHistoryDialog> self(this);
    const QString picked = QFileDialog::getSaveFileName(this, u"Save the histories"_s,
                                                        this->defaultName(u"csv"_s),
                                                        u"CSV table (*.csv)"_s);
    if (!self || picked.isEmpty())
        return;
    const QString path = visivo::objprops::withFileSuffix(picked, u"csv"_s);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, u"Save the histories"_s,
                             u"The file %1 could not be written."_s.arg(path));
        return;
    }
    file.write(bh::toCsv(m_series).toUtf8());
}

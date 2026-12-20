#include "SnapshotCropDialog.h"

#include "ToolRunStrip.h"

#include <QCheckBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

using namespace Qt::StringLiterals;
namespace crop = visivo::crop;

namespace {

/// Where the last copy went: the next one starts there.
QString &lastFolder()
{
    static QString folder;
    return folder;
}

}   // namespace

SnapshotCropDialog::SnapshotCropDialog(Source source, QWidget *parent)
    : QDialog(parent), m_source(std::move(source))
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowTitle(u"Copy Region to This Computer"_s);
    this->resize(560, 620);
    auto *outer = new QVBoxLayout(this);

    m_intro = new QLabel(
            u"Copies the particles of a region of %1 from the machine the backend runs on to "
            u"this computer, as a Gadget HDF5 file with the header, units and particle ids of "
            u"the original, and opens it here. Nothing in the snapshot is changed."_s.arg(
                    m_source.snapshotName),
            this);
    m_intro->setWordWrap(true);
    outer->addWidget(m_intro);

    auto *what = new QGroupBox(u"What to copy"_s, this);
    auto *whatLayout = new QVBoxLayout(what);
    m_region = new QRadioButton(this);
    m_object = new QRadioButton(this);
    whatLayout->addWidget(m_region);
    whatLayout->addWidget(m_object);
    m_sourceNote = new QLabel(this);
    m_sourceNote->setWordWrap(true);
    whatLayout->addWidget(m_sourceNote);
    outer->addWidget(what);

    auto *lists = new QHBoxLayout;
    auto *typeBox = new QGroupBox(u"Particle types"_s, this);
    auto *typeLayout = new QVBoxLayout(typeBox);
    m_types = new QListWidget(this);
    m_types->setToolTip(u"The types that hold particles in the selection; all are copied unless "
                        u"you untick them."_s);
    typeLayout->addWidget(m_types);
    lists->addWidget(typeBox);
    auto *blockBox = new QGroupBox(u"Properties (blocks)"_s, this);
    auto *blockLayout = new QVBoxLayout(blockBox);
    m_blocks = new QListWidget(this);
    m_blocks->setToolTip(u"Positions and ids are always copied (and the mass, where the "
                         u"snapshot gives none for a type). Untick the rest you do not need "
                         u"for a smaller file."_s);
    blockLayout->addWidget(m_blocks);
    lists->addWidget(blockBox);
    outer->addLayout(lists, 1);

    auto *limitRow = new QHBoxLayout;
    limitRow->addWidget(new QLabel(u"Largest copy"_s, this));
    m_limit = new QDoubleSpinBox(this);
    m_limit->setRange(0.1, crop::kMaxLimitGiB);
    m_limit->setDecimals(1);
    m_limit->setSingleStep(0.5);
    m_limit->setSuffix(u" GiB"_s);
    m_limit->setValue(crop::kDefaultLimitGiB);
    m_limit->setToolTip(u"A copy larger than this is refused before anything is written. The "
                        u"file is read into memory on its way here: keep it well under this "
                        u"computer's."_s);
    limitRow->addWidget(m_limit);
    limitRow->addStretch(1);
    outer->addLayout(limitRow);

    m_planLabel = new QLabel(this);
    m_planLabel->setWordWrap(true);
    m_planLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_planLabel);
    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_statusLabel);
    m_openAfter = new QCheckBox(u"Open the copy when it is here"_s, this);
    m_openAfter->setChecked(true);
    outer->addWidget(m_openAfter);

    // The plan and the copy are backend tasks: the strip, with Cancel, goes above the buttons.
    m_run = new ToolRun(this);
    auto *strip = new ToolRunStrip(this);
    strip->attach(m_run);
    outer->addWidget(strip);

    auto *buttons = new QHBoxLayout;
    m_update = new QPushButton(u"Update plan"_s, this);
    m_update->setToolTip(u"Count again what the copy would hold with the choices above."_s);
    m_copyButton = new QPushButton(u"Copy to this computer…"_s, this);
    m_copyButton->setDefault(true);
    auto *close = new QPushButton(u"Close"_s, this);
    buttons->addWidget(m_update);
    buttons->addStretch(1);
    buttons->addWidget(m_copyButton);
    buttons->addWidget(close);
    outer->addLayout(buttons);

    QObject::connect(m_region, &QRadioButton::toggled, this, [this](bool on) {
        if (on)
            this->sourceChanged();
    });
    QObject::connect(m_object, &QRadioButton::toggled, this, [this](bool on) {
        if (on)
            this->sourceChanged();
    });
    QObject::connect(m_update, &QPushButton::clicked, this, &SnapshotCropDialog::runPlan);
    QObject::connect(m_copyButton, &QPushButton::clicked, this, &SnapshotCropDialog::copy);
    QObject::connect(close, &QPushButton::clicked, this, &QDialog::close);
    QObject::connect(m_types, &QListWidget::itemChanged, this,
                     [this](QListWidgetItem *) { this->markPlanStale(); });
    QObject::connect(m_blocks, &QListWidget::itemChanged, this,
                     [this](QListWidgetItem *) { this->markPlanStale(); });
    QObject::connect(m_limit, &QDoubleSpinBox::valueChanged, this,
                     [this](double) { this->markPlanStale(); });
    QObject::connect(&m_watcher, &QFutureWatcher<Outcome>::finished, this, [this]() {
        if (m_copying)
            this->onCopyFinished();
        else
            this->onPlanFinished();
    });

    this->refreshSources();
    // The first plan, once the dialog is up: every type, every block.
    QTimer::singleShot(0, this, &SnapshotCropDialog::runPlan);
}

SnapshotCropDialog::~SnapshotCropDialog()
{
    // A run nobody will collect: the worker sends the DELETE as it sees this.
    if (m_control)
        m_control->requestAbort();
}

int SnapshotCropDialog::spatialFilterCount() const
{
    int count = 0;
    for (const BackendTabularFilter &filter : m_source.filters)
        if (filter.isSpatial())
            ++count;
    return count;
}

std::vector<BackendTabularFilter> SnapshotCropDialog::regionFilters() const
{
    // A scalar predicate would have to exist for every particle type.
    std::vector<BackendTabularFilter> out;
    for (const BackendTabularFilter &filter : m_source.filters)
        if (filter.isSpatial())
            out.push_back(filter);
    return out;
}

crop::Source SnapshotCropDialog::source() const
{
    return m_object->isChecked() ? crop::Source::Object : crop::Source::Region;
}

void SnapshotCropDialog::refreshSources()
{
    const int regions = this->spatialFilterCount();
    const std::optional<crop::Object> object =
            m_source.objectInFocus ? m_source.objectInFocus() : std::nullopt;
    const QString regionWhy = crop::sourceReason(crop::Source::Region, regions, object.has_value());
    const QString objectWhy = crop::sourceReason(crop::Source::Object, regions, object.has_value());
    m_region->setText(u"The box and sphere regions applied in this window (%1)"_s.arg(regions));
    m_object->setText(object ? u"The SubFind object in focus: %1"_s.arg(object->label)
                             : u"The SubFind object in focus"_s);
    m_region->setEnabled(regionWhy.isEmpty());
    m_object->setEnabled(objectWhy.isEmpty());
    // Visible text, not only a tooltip: a native macOS control shows none.
    QStringList notes;
    if (!regionWhy.isEmpty())
        notes << regionWhy;
    if (!objectWhy.isEmpty())
        notes << objectWhy;
    m_sourceNote->setText(notes.join(u" "_s));
    m_sourceNote->setVisible(!notes.isEmpty());
    // Keep the choice made unless it is no longer possible.
    const bool switched = m_region->isChecked() || m_object->isChecked();
    const bool chosenOk = (m_region->isChecked() && regionWhy.isEmpty())
            || (m_object->isChecked() && objectWhy.isEmpty());
    if (!chosenOk) {
        const crop::Source start = crop::defaultSource(object.has_value());
        QRadioButton *pick = start == crop::Source::Object ? m_object.data() : m_region.data();
        if (!pick->isEnabled())
            pick = m_region->isEnabled() ? m_region.data() : m_object.data();
        const QSignalBlocker block(pick);
        pick->setChecked(true);
    }
    const bool any = m_region->isEnabled() || m_object->isEnabled();
    if (!chosenOk && switched) {
        // The selection the plan and the ticks were made for is gone.
        m_types->clear();
        m_blocks->clear();
        m_listsFilled = false;
        if (any)
            QTimer::singleShot(0, this, &SnapshotCropDialog::runPlan);
    }
    m_update->setEnabled(any && !m_running);
    m_copyButton->setEnabled(any && !m_running);
    if (!any)
        m_planLabel->setText(
                u"Apply a box or sphere region in the window, or select a SubFind object, "
                u"then open this again."_s);
}

void SnapshotCropDialog::setFilters(const std::vector<BackendTabularFilter> &filters)
{
    m_source.filters = filters;
    if (m_running)
        return;   // the run under way keeps the region it was asked for
    this->refreshSources();
    if (m_region->isEnabled() || m_object->isEnabled())
        this->sourceChanged();
}

void SnapshotCropDialog::sourceChanged()
{
    // Another selection holds other particle types and blocks.
    m_types->clear();
    m_blocks->clear();
    m_listsFilled = false;
    if (!m_running)
        this->runPlan();
}

crop::Request SnapshotCropDialog::request(bool planOnly) const
{
    crop::Request req;
    req.datasetId = m_source.datasetId;
    req.planOnly = planOnly;
    req.maxBytes = crop::limitBytes(m_limit->value());
    if (this->source() == crop::Source::Object && m_source.objectInFocus)
        req.object = m_source.objectInFocus();
    // Every box ticked is "all": the backend's default, which also follows the
    // snapshot's own list.
    QVector<int> types;
    bool allTypes = true;
    for (int i = 0; i < m_types->count(); ++i) {
        const QListWidgetItem *item = m_types->item(i);
        if (item->checkState() == Qt::Checked)
            types.append(item->data(Qt::UserRole).toInt());
        else
            allTypes = false;
    }
    if (!allTypes)
        req.types = types;
    QStringList blocks;
    bool allBlocks = true;
    for (int i = 0; i < m_blocks->count(); ++i) {
        const QListWidgetItem *item = m_blocks->item(i);
        if (item->checkState() == Qt::Checked)
            blocks << item->data(Qt::UserRole).toString();
        else
            allBlocks = false;
    }
    if (!allBlocks)
        req.blocks = blocks;
    return req;
}

void SnapshotCropDialog::setBusy(bool busy)
{
    m_running = busy;
    m_update->setEnabled(!busy);
    m_copyButton->setEnabled(!busy);
    m_region->setEnabled(!busy && m_region->isEnabled());
    m_object->setEnabled(!busy && m_object->isEnabled());
    if (!busy)
        this->refreshSources();
}

void SnapshotCropDialog::setStatus(const QString &text)
{
    m_statusLabel->setText(text);
}

void SnapshotCropDialog::markPlanStale()
{
    if (m_running || !m_listsFilled)
        return;
    // From the plan as it was shown, so repeated clicks do not stack the note.
    m_planLabel->setText(m_planText + u"\n(Out of date: Update plan counts it again.)"_s);
}

bool SnapshotCropDialog::nothingTicked() const
{
    for (int i = 0; i < m_types->count(); ++i)
        if (m_types->item(i)->checkState() == Qt::Checked)
            return false;
    return m_types->count() > 0;
}

void SnapshotCropDialog::runPlan()
{
    if (m_running || (!m_region->isEnabled() && !m_object->isEnabled()))
        return;
    if (this->nothingTicked()) {
        m_planLabel->setText(u"Tick at least one particle type."_s);
        return;
    }
    const crop::Request req = this->request(true);
    if (this->source() == crop::Source::Object && !req.object) {
        m_planLabel->setText(crop::sourceReason(crop::Source::Object, 0, false));
        return;
    }
    const std::vector<BackendTabularFilter> filters =
            this->source() == crop::Source::Region ? this->regionFilters()
                                                   : std::vector<BackendTabularFilter>{};
    this->setBusy(true);
    m_copying = false;
    this->setStatus(QString());
    m_planText = u"Counting what the copy would hold…"_s;
    m_planLabel->setText(m_planText);
    m_control = std::make_shared<visivo::BackendTaskControl>();
    ToolRun::Options runOptions;
    runOptions.control = m_control;
    m_runId = m_run->begin(u"Counting the particles to copy"_s, runOptions);
    m_watcher.setFuture(QtConcurrent::run(
            [source = m_source, req, filters, control = m_control]() {
                BackendClient client(source.backendUrl, source.backendToken);
                client.setSessionId(source.sessionId);
                Outcome outcome;
                outcome.result = client.snapshotCropFollowingTask(req, filters, control.get());
                outcome.cancelled = outcome.result.cancelled || control->aborted();
                return outcome;
            }));
}

void SnapshotCropDialog::fillLists(const crop::Plan &plan)
{
    const QSignalBlocker typesBlock(m_types);
    const QSignalBlocker blocksBlock(m_blocks);
    m_types->clear();
    m_blocks->clear();
    for (const crop::TypePlan &t : plan.types) {
        const QString name = t.name.isEmpty() ? u"type %1"_s.arg(t.type) : t.name;
        auto *item = new QListWidgetItem(
                u"%1: %2 of %3 particles (%4)"_s.arg(name, crop::rowsText(t.rows),
                                                      crop::rowsText(t.sourceRows),
                                                      visivo::formatBytes(t.bytes)),
                m_types);
        item->setData(Qt::UserRole, t.type);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
    }
    for (const QString &block : crop::planBlocks(plan)) {
        auto *item = new QListWidgetItem(block, m_blocks);
        item->setData(Qt::UserRole, block);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        // The backend keeps these whatever is asked.
        if (block == u"POS"_s || block == u"ID"_s)
            item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
    }
    m_listsFilled = true;
}

void SnapshotCropDialog::onPlanFinished()
{
    const Outcome outcome = m_watcher.result();
    const bool stopped = outcome.cancelled;
    m_control.reset();
    this->setBusy(false);
    if (stopped) {
        m_run->finish(m_runId, ToolRun::End::Cancelled, tr("Cancelled: nothing was counted."));
        m_planLabel->setText(u"Cancelled: nothing was counted."_s);
        return;
    }
    const crop::Result &result = outcome.result;
    // A refusal for size still carries the plan: the figures are what the user needs.
    m_run->finish(m_runId, !result.valid && !result.tooLarge() ? ToolRun::End::Failed
                                                              : ToolRun::End::Done);
    if (!result.valid && !result.tooLarge()) {
        m_planText = crop::refusalText(result);
        m_planLabel->setText(m_planText);
        m_copyButton->setEnabled(false);
        return;
    }
    if (!m_listsFilled)
        this->fillLists(result.plan);
    // A plan-only request answers valid with exceeds_limit set; a run answers too_large.
    const bool tooLarge = result.tooLarge() || result.plan.exceedsLimit;
    QString text = crop::planSummary(result.plan);
    if (tooLarge) {
        crop::Result refused = result;
        refused.errorCode = u"too_large"_s;
        text += u"\n"_s + crop::refusalText(refused);
    }
    m_planText = text;
    m_planLabel->setText(text);
    m_copyButton->setEnabled(result.plan.rows > 0 && !tooLarge);
}

void SnapshotCropDialog::copy()
{
    if (m_running)
        return;
    if (this->nothingTicked()) {
        this->setStatus(u"Tick at least one particle type."_s);
        return;
    }
    const crop::Request req = this->request(false);
    if (this->source() == crop::Source::Object && !req.object) {
        m_planLabel->setText(crop::sourceReason(crop::Source::Object, 0, false));
        return;
    }
    if (m_folder.isEmpty())
        m_folder = lastFolder().isEmpty()
                ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                : lastFolder();
    const QString folder = QFileDialog::getExistingDirectory(
            this, u"Where to put the copy on this computer"_s, m_folder);
    // The folder dialog runs its own event loop: a plan may have started meanwhile.
    if (folder.isEmpty() || m_running)
        return;
    m_folder = folder;
    lastFolder() = folder;

    const std::vector<BackendTabularFilter> filters =
            this->source() == crop::Source::Region ? this->regionFilters()
                                                   : std::vector<BackendTabularFilter>{};
    this->setBusy(true);
    m_copying = true;
    this->setStatus(u"Copying…"_s);
    m_control = std::make_shared<visivo::BackendTaskControl>();
    ToolRun::Options runOptions;
    runOptions.control = m_control;
    m_runId = m_run->begin(u"Copying the region"_s, runOptions);
    m_watcher.setFuture(QtConcurrent::run(
            [source = m_source, req, filters, folder, control = m_control]() {
                BackendClient client(source.backendUrl, source.backendToken);
                client.setSessionId(source.sessionId);
                Outcome outcome;
                outcome.result = client.snapshotCropFollowingTask(req, filters, control.get());
                outcome.cancelled = outcome.result.cancelled || control->aborted();
                bool downloaded = false;
                // A cancel can arrive after the backend wrote the file: it is
                // not downloaded then, but it is removed all the same.
                if (!outcome.cancelled && outcome.result.written()) {
                    // A copy never replaces a file already there.
                    const QDir dir(folder);
                    const QString name = crop::uniqueFileName(
                            outcome.result.workspaceFilename,
                            [&dir](const QString &candidate) { return dir.exists(candidate); });
                    const QString localPath = dir.absoluteFilePath(name);
                    QString error;
                    if (client.downloadExport(outcome.result.workspaceFilename, localPath, error,
                                              &control->abortRequested)) {
                        downloaded = true;
                        outcome.localPath = localPath;
                    } else {
                        outcome.cancelled = control->aborted();
                        outcome.downloadError = error.isEmpty()
                                ? u"The file could not be copied from the backend."_s
                                : error;
                    }
                }
                // The backend's workspace is not left holding a copy of what is
                // here now, nor of what the user cancelled.
                if (crop::deleteWorkspaceFile(outcome.result, outcome.cancelled, downloaded))
                    (void)client.deleteExport(outcome.result.workspaceFilename);
                return outcome;
            }));
}

void SnapshotCropDialog::onCopyFinished()
{
    const Outcome outcome = m_watcher.result();
    const bool stopped = outcome.cancelled;
    m_control.reset();
    m_copying = false;
    this->setBusy(false);
    if (stopped) {
        m_run->finish(m_runId, ToolRun::End::Cancelled, tr("Cancelled: nothing was copied."));
        this->setStatus(u"Cancelled: nothing was copied."_s);
        return;
    }
    const crop::Result &result = outcome.result;
    m_run->finish(m_runId, result.written() && outcome.downloadError.isEmpty()
                                   ? ToolRun::End::Done
                                   : ToolRun::End::Failed);
    if (!result.written()) {
        const QString text = crop::refusalText(result);
        this->setStatus(text);
        if (result.tooLarge()) {
            m_planText = crop::planSummary(result.plan);
            m_planLabel->setText(m_planText);
            m_copyButton->setEnabled(false);
        }
        return;
    }
    if (!outcome.downloadError.isEmpty()) {
        this->setStatus(u"The copy was written on the backend (%1 in its Workspace Exports) but "
                        u"could not be brought here: %2"_s.arg(result.workspaceFilename,
                                                               outcome.downloadError));
        return;
    }
    this->setStatus(u"Copied %1 particles (%2) to %3."_s.arg(
            crop::rowsText(result.plan.rows), visivo::formatBytes(result.bytesWritten),
            QDir::toNativeSeparators(outcome.localPath)));
    emit copyReady(outcome.localPath, m_openAfter->isChecked());
}

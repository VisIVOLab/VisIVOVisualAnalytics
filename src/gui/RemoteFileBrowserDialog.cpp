#include "RemoteFileBrowserDialog.h"

#include "BackendLocality.h"
#include "app/TypedPath.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSplitter>
#include <QStyle>
#include <QTextEdit>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
constexpr int PathRole = Qt::UserRole + 1;
constexpr int TypeRole = Qt::UserRole + 2;
constexpr int SizeRole = Qt::UserRole + 3;
constexpr int ModifiedRole = Qt::UserRole + 4;
constexpr int IsFitsRole = Qt::UserRole + 5;
constexpr int DatasetRole = Qt::UserRole + 6;   // "casa" / "miriad": a directory that is one image
QString g_lastVisitedRemoteDirectory;

class RemoteFileTreeItem : public QTreeWidgetItem
{
public:
    using QTreeWidgetItem::QTreeWidgetItem;

    bool operator<(const QTreeWidgetItem &other) const override
    {
        const auto thisType = this->data(0, TypeRole).toString();
        const auto otherType = other.data(0, TypeRole).toString();
        const bool thisDir = thisType == u"directory"_s;
        const bool otherDir = otherType == u"directory"_s;
        if (thisDir != otherDir) {
            return thisDir;
        }

        const int column = this->treeWidget() ? this->treeWidget()->sortColumn() : 0;
        switch (column) {
        case 1:
            return this->data(0, SizeRole).toLongLong() < other.data(0, SizeRole).toLongLong();
        case 2:
            return this->data(0, ModifiedRole).toString() < other.data(0, ModifiedRole).toString();
        case 0:
        default:
            return this->text(0).localeAwareCompare(other.text(0)) < 0;
        }
    }
};
}

RemoteFileBrowserDialog::RemoteFileBrowserDialog(const QString &backendUrl,
                                                 const QString &backendToken,
                                                 QWidget *parent)
    : QDialog(parent),
      client(std::make_unique<BackendClient>(backendUrl, backendToken)),
      backendName(visivo::backendDisplayName(backendUrl)),
      pathEdit(new QLineEdit(this)),
      entriesTree(new QTreeWidget(this)),
      openButton(new QPushButton(u"Open"_s, this)),
      typeCombo(new QComboBox(this)),   // a VIEW filter: the backend classifies by content
      sortCombo(new QComboBox(this)),
      nameValue(new QLabel(this)),
      pathValue(new QLabel(this)),
      typeValue(new QLabel(this)),
      sizeValue(new QLabel(this)),
      modifiedValue(new QLabel(this)),
      previewCaption(new QLabel(u"Preview"_s, this)),
      headerView(new QTextEdit(this))
{
    this->setPurpose(u"Open Dataset"_s);
    this->resize(980, 620);

    auto *layout = new QVBoxLayout(this);
    auto *pathRow = new QHBoxLayout;
    auto *homeButton = new QPushButton(u"Home"_s, this);
    auto *upButton = new QPushButton(u"Up"_s, this);
    auto *refreshButton = new QPushButton(u"Refresh"_s, this);
    auto *goButton = new QPushButton(u"Go"_s, this);

    pathRow->addWidget(new QLabel(u"Path"_s, this));
    pathRow->addWidget(this->pathEdit, 1);
    pathRow->addWidget(goButton);
    pathRow->addWidget(homeButton);
    pathRow->addWidget(upButton);
    pathRow->addWidget(refreshButton);
    layout->addLayout(pathRow);

    auto *optionsRow = new QHBoxLayout;
    this->sortCombo->addItem(u"Name"_s);
    this->sortCombo->addItem(u"Size"_s);
    this->sortCombo->addItem(u"Modified"_s);
    optionsRow->addStretch(1);
    optionsRow->addWidget(new QLabel(u"Sort by"_s, this));
    optionsRow->addWidget(this->sortCombo);
    layout->addLayout(optionsRow);

    auto *splitter = new QSplitter(this);
    splitter->setHandleWidth(10);
    splitter->setChildrenCollapsible(false);
    layout->addWidget(splitter, 1);

    auto *browserPane = new QWidget(splitter);
    auto *browserLayout = new QVBoxLayout(browserPane);
    browserLayout->setContentsMargins(0, 0, 6, 0);
    this->entriesTree->setColumnCount(3);
    this->entriesTree->setHeaderLabels({ u"Name"_s, u"Size"_s, u"Modified"_s });
    this->entriesTree->setAlternatingRowColors(true);
    this->entriesTree->setRootIsDecorated(false);
    this->entriesTree->setSortingEnabled(true);
    this->entriesTree->sortByColumn(0, Qt::AscendingOrder);
    this->entriesTree->header()->setStretchLastSection(false);
    this->entriesTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    this->entriesTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    this->entriesTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    browserLayout->addWidget(this->entriesTree);

    auto *detailsPane = new QWidget(splitter);
    detailsPane->setMaximumWidth(420);
    detailsPane->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    auto *detailsLayout = new QVBoxLayout(detailsPane);
    detailsLayout->setContentsMargins(6, 0, 0, 0);
    auto *detailsTitle = new QLabel(u"Details"_s, detailsPane);
    auto *detailsForm = new QFormLayout;
    detailsForm->setContentsMargins(0, 0, 0, 0);
    detailsForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    detailsForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);
    detailsForm->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    this->nameValue->setWordWrap(true);
    this->pathValue->setWordWrap(true);
    this->nameValue->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    this->pathValue->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    this->nameValue->setMinimumWidth(180);
    this->pathValue->setMinimumWidth(180);
    this->pathValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->headerView->setReadOnly(true);
    this->headerView->setLineWrapMode(QTextEdit::NoWrap);
    // Monospace, for header cards and table columns to line up. Through the
    // style sheet as well: the application's sheet would override setFont.
    this->headerView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    this->headerView->setStyleSheet(
            u"QTextEdit { font-family: 'JetBrains Mono', 'SF Mono', Menlo, Consolas, monospace; }"_s);
    this->previewCaption->setWordWrap(true);

    detailsForm->addRow(u"Name"_s, this->nameValue);
    detailsForm->addRow(u"Path"_s, this->pathValue);
    detailsForm->addRow(u"Type"_s, this->typeValue);
    detailsForm->addRow(u"Size"_s, this->sizeValue);
    detailsForm->addRow(u"Modified"_s, this->modifiedValue);
    detailsLayout->addWidget(detailsTitle);
    detailsLayout->addLayout(detailsForm);
    detailsLayout->addWidget(this->previewCaption);
    detailsLayout->addWidget(this->headerView, 1);
    splitter->setStretchFactor(0, 5);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({ 640, 320 });

    // The type drop-down sits beside Cancel and Open, where the native open
    // dialogs put theirs: it is the last thing looked at before choosing.
    auto *bottomRow = new QHBoxLayout;
    auto *typeLabel = new QLabel(u"File type"_s, this);
    typeLabel->setBuddy(this->typeCombo);
    this->typeCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    bottomRow->addWidget(typeLabel);
    bottomRow->addWidget(this->typeCombo);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->addButton(this->openButton, QDialogButtonBox::AcceptRole);
    bottomRow->addWidget(buttons, 1);
    layout->addLayout(bottomRow);

    this->openButton->setEnabled(false);
    this->clearDetails();

    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    QObject::connect(this->openButton, &QPushButton::clicked, this, [this]() {
        if (!this->selectedPath.isEmpty()) {
            this->accept();
        }
    });
    QObject::connect(goButton, &QPushButton::clicked, this,
                     [this]() { this->loadPath(this->pathEdit->text()); });
    // Enter on a path to a file opens it; Go only lists or selects (issue #723).
    QObject::connect(this->pathEdit, &QLineEdit::returnPressed, this,
                     [this]() { this->loadPath(this->pathEdit->text(), true); });
    this->pathEdit->installEventFilter(this);
    QObject::connect(refreshButton, &QPushButton::clicked, this,
                     [this]() { this->loadPath(this->currentDirectory); });
    QObject::connect(homeButton, &QPushButton::clicked, this, [this]() { this->loadPath({}); });
    QObject::connect(upButton, &QPushButton::clicked, this, [this]() {
        const QDir dir(this->pathEdit->text());
        this->loadPath(dir.absoluteFilePath(u".."_s));
    });
    QObject::connect(this->typeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        // Only the user's choices land here (setFileTypes blocks the
        // combo's signals), so only those are remembered.
        if (!this->rememberKey.isEmpty()) {
            QSettings settings;
            settings.setValue(u"FileBrowser/lastType/%1"_s.arg(this->rememberKey),
                              QString(visivo::fileTypeInfo(this->currentFileType()).key));
        }
        this->refreshEntriesView();
    });
    QObject::connect(this->sortCombo, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->refreshEntriesView(); });
    QObject::connect(this->entriesTree, &QTreeWidget::currentItemChanged, this,
                     [this](QTreeWidgetItem *current) {
                         this->updateSelectionState();
                         if (!current) {
                             this->clearDetails();
                             return;
                         }

                         BackendFileEntry entry;
                         entry.name = current->text(0);
                         entry.path = current->data(0, PathRole).toString();
                         entry.type = current->data(0, TypeRole).toString();
                         entry.size = current->data(0, SizeRole).toLongLong();
                         entry.modifiedTime = current->data(0, ModifiedRole).toString();
                         entry.isFits = current->data(0, IsFitsRole).toBool();
                         entry.dataset = current->data(0, DatasetRole).toString();
                         this->updateDetails(&entry);
                     });
    // A Ctrl/Shift pick changes the selection without moving the current row.
    QObject::connect(this->entriesTree, &QTreeWidget::itemSelectionChanged, this, [this]() {
        if (this->allowMultiple)
            this->updateSelectionState();
    });
    QObject::connect(this->entriesTree, &QTreeWidget::itemDoubleClicked, this,
                     [this](QTreeWidgetItem *item) {
                         if (!item) {
                             return;
                         }

                         const QString itemType = item->data(0, TypeRole).toString();
                         const QString itemPath = item->data(0, PathRole).toString();
                         // A CASA image or MIRIAD dataset is a directory that is one
                         // image: opened, not walked into (#495).
                         if (itemType == u"directory"_s && !this->isSelectable(item)) {
                             this->loadPath(itemPath);
                             return;
                         }

                         if (this->isSelectable(item)) {
                             this->selectedPath = itemPath;
                             this->selectedPaths = QStringList{ itemPath };
                             this->accept();
                         }
                     });
    QObject::connect(&this->previewWatcher, &QFutureWatcher<visivo::FilePreview>::finished, this,
                     [this]() {
                         this->previewInFlight = false;
                         const bool current = this->previewWatcher.property("serial").toULongLong()
                                 == this->previewSerial;
                         // The latest selection waited behind this one: its turn.
                         if (this->pendingPreview) {
                             const auto [entry, serial] = *this->pendingPreview;
                             this->pendingPreview.reset();
                             if (serial == this->previewSerial) {
                                 this->startPreview(entry, serial);
                                 return;
                             }
                         }
                         // A reply for an earlier selection: dropped.
                         if (current)
                             this->showPreview(this->previewWatcher.result());
                     });

    this->pathEdit->setClearButtonEnabled(true);
    this->pathEdit->setPlaceholderText(u"Enter a path on the backend"_s);
    this->setFileTypes(visivo::openableFileTypes(), visivo::FileType::AllSupported);
    this->loadPath(g_lastVisitedRemoteDirectory);
}

RemoteFileBrowserDialog::~RemoteFileBrowserDialog() = default;

QString RemoteFileBrowserDialog::selectedFilePath() const
{
    return this->selectedPath;
}

QString RemoteFileBrowserDialog::selectedDatasetKind() const
{
    for (const auto &entry : this->currentEntries) {
        if (entry.path == this->selectedPath)
            return entry.type == u"directory"_s ? entry.dataset : QString();
    }
    return QString();
}

void RemoteFileBrowserDialog::setAllowLogFolders(bool allow)
{
    this->allowLogFolders = allow;
}

void RemoteFileBrowserDialog::setAllowMultiple(bool allow)
{
    this->allowMultiple = allow;
    this->entriesTree->setSelectionMode(allow ? QAbstractItemView::ExtendedSelection
                                              : QAbstractItemView::SingleSelection);
    this->updateSelectionState();
}

QStringList RemoteFileBrowserDialog::selectedFilePaths() const
{
    if (this->allowMultiple)
        return this->selectedPaths;
    return this->selectedPath.isEmpty() ? QStringList{} : QStringList{ this->selectedPath };
}

bool RemoteFileBrowserDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == this->pathEdit && event->type() == QEvent::FocusIn) {
        // After the click that gave the focus has placed its cursor.
        QTimer::singleShot(0, this->pathEdit, &QLineEdit::selectAll);
    }
    return QDialog::eventFilter(watched, event);
}

void RemoteFileBrowserDialog::loadPath(const QString &typed, bool openFile)
{
    const QString path = visivo::cleanedTypedPath(typed);
    auto result = this->client->listFiles(path);
    QString pickName;
    if (!result.valid && !path.isEmpty()) {
        // The backend answers "Directory not found" for a file as for a missing folder:
        // a path to a file lists the folder it is in and picks it there (issue #723).
        const visivo::TypedPath parts = visivo::splitTypedPath(path);
        if (!parts.directory.isEmpty() && !parts.name.isEmpty()) {
            const auto parent = this->client->listFiles(parts.directory);
            const bool there = parent.valid
                    && std::any_of(parent.entries.cbegin(), parent.entries.cend(),
                                   [&parts](const BackendFileEntry &e) {
                                       return e.name == parts.name;
                                   });
            if (there) {
                result = parent;
                pickName = parts.name;
            }
        }
    }
    if (!result.valid) {
        QMessageBox::warning(this, u"Cannot list folder"_s,
                             result.error.isEmpty() ? u"Could not list the folder."_s
                                                    : result.error);
        return;
    }

    this->selectedPath.clear();
    this->currentDirectory = result.currentPath;
    g_lastVisitedRemoteDirectory = result.currentPath;
    this->currentEntries = result.entries;
    this->pathEdit->setText(result.currentPath);
    this->refreshEntriesView();
    if (!pickName.isEmpty())
        this->pickEntry(pickName, openFile);
}

void RemoteFileBrowserDialog::pickEntry(const QString &name, bool open)
{
    const auto find = [this, &name]() -> QTreeWidgetItem * {
        for (int i = 0; i < this->entriesTree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = this->entriesTree->topLevelItem(i);
            if (item->text(0) == name)
                return item;
        }
        return nullptr;
    };
    QTreeWidgetItem *item = find();
    if (!item) {
        // Not in the group on show (a snapshot file under "FITS images"): the typed
        // name is what the user wants, so show every file.
        const int all = this->typeCombo->findData(static_cast<int>(visivo::FileType::AllFiles));
        if (all >= 0)
            this->typeCombo->setCurrentIndex(all);
        item = find();
    }
    if (!item)
        return;
    this->entriesTree->setCurrentItem(item);
    this->entriesTree->scrollToItem(item);
    if (this->allowMultiple)
        item->setSelected(true);
    this->updateSelectionState();
    if (open && this->isSelectable(item)) {
        this->selectedPath = item->data(0, PathRole).toString();
        this->selectedPaths = QStringList{ this->selectedPath };
        this->accept();
    }
}

void RemoteFileBrowserDialog::populateEntries()
{
    this->entriesTree->clear();

    const QIcon folderIcon = this->style()->standardIcon(QStyle::SP_DirIcon);
    const QIcon fitsIcon = this->style()->standardIcon(QStyle::SP_FileIcon);
    const QIcon fileIcon = this->style()->standardIcon(QStyle::SP_FileLinkIcon);

    std::vector<BackendFileEntry> visibleEntries;
    visibleEntries.reserve(this->currentEntries.size());
    for (const auto &entry : this->currentEntries) {
        if (this->isListed(entry))
            visibleEntries.push_back(entry);
    }

    const int sortIndex = this->sortCombo->currentIndex();
    std::stable_sort(visibleEntries.begin(), visibleEntries.end(),
                     [sortIndex](const BackendFileEntry &lhs, const BackendFileEntry &rhs) {
                         const bool lhsDir = lhs.type == u"directory"_s;
                         const bool rhsDir = rhs.type == u"directory"_s;
                         if (lhsDir != rhsDir) {
                             return lhsDir;
                         }

                         switch (sortIndex) {
                         case 1:
                             if (lhs.size != rhs.size) {
                                 return lhs.size < rhs.size;
                             }
                             break;
                         case 2:
                             if (lhs.modifiedTime != rhs.modifiedTime) {
                                 return lhs.modifiedTime < rhs.modifiedTime;
                             }
                             break;
                         case 0:
                         default:
                             break;
                         }

                         return lhs.name.localeAwareCompare(rhs.name) < 0;
                     });

    for (const auto &entry : visibleEntries) {
        auto *item = new RemoteFileTreeItem(this->entriesTree);
        item->setText(0, entry.name);
        item->setText(1, entry.type == u"directory"_s ? QString() : this->humanReadableSize(entry.size));
        item->setText(2, entry.modifiedTime);
        item->setData(0, PathRole, entry.path);
        item->setData(0, TypeRole, entry.type);
        item->setData(0, SizeRole, entry.size);
        item->setData(0, ModifiedRole, entry.modifiedTime);
        item->setData(0, IsFitsRole, entry.isFits);
        item->setData(0, DatasetRole, entry.dataset);
        // Only an image directory is converted to FITS on open; a run's black-hole logs
        // folder (#729) opens as it is.
        if (visivo::isImageDirectoryKind(entry.dataset))
            BackendClient::rememberDatasetDirectory(entry.path);
        // A CASA/MIRIAD image directory shows as the one file it opens as; a run's log folder
        // stays a folder (it is one: the task files are its content).
        item->setIcon(0, visivo::isImageDirectoryKind(entry.dataset) ? fitsIcon
                         : entry.type == u"directory"_s ? folderIcon
                                                         : (entry.isFits ? fitsIcon : fileIcon));
    }

    this->entriesTree->sortItems(this->sortCombo->currentIndex(), Qt::AscendingOrder);
}

void RemoteFileBrowserDialog::requestPreview(const BackendFileEntry &entry)
{
    this->previewCaption->setText(u"Preview"_s);
    this->headerView->setPlainText(u"Loading preview…"_s);
    const quint64 serial = ++this->previewSerial;
    // One request out at a time: arrowing down a slow remote listing must not
    // queue a request per row ahead of the one wanted (they block a pool
    // thread each). The latest selection waits; earlier waiting ones go.
    if (this->previewInFlight) {
        this->pendingPreview = std::make_pair(entry, serial);
        return;
    }
    this->startPreview(entry, serial);
}

void RemoteFileBrowserDialog::startPreview(const BackendFileEntry &entry, quint64 serial)
{
    this->previewInFlight = true;
    this->previewWatcher.setProperty("serial", QVariant::fromValue(serial));

    // A client of its own in the worker, not the dialog's: the dialog can be
    // closed while the request is out, and the worker must not outlive what it
    // uses.
    const QString url = this->client->baseUrl();
    const QString token = this->client->token();
    const QString path = entry.path;
    const bool isFits = entry.isFits;
    const bool isFolder = entry.type == u"directory"_s;
    this->previewWatcher.setFuture(QtConcurrent::run([url, token, path, isFits, isFolder]() {
        const BackendClient worker(url, token);
        visivo::FilePreview preview = worker.filePreview(path);
        switch (visivo::previewFallback(preview.routeMissing, isFolder, isFits)) {
        case visivo::PreviewFallback::None:
            return preview;
        case visivo::PreviewFallback::Folder:
            return visivo::folderPlaceholder(path);
        case visivo::PreviewFallback::Unsupported:
            return visivo::unsupportedOnOldBackend(path);
        case visivo::PreviewFallback::FitsHeader:
            break;
        }
        // An older backend: it can still show a FITS header.
        const BackendFileHeaderResult header = worker.fileHeader(path);
        if (!header.valid) {
            visivo::FilePreview failed;
            failed.path = path;
            failed.error = header.error.isEmpty() ? u"Could not load the FITS header."_s
                                                  : header.error;
            return failed;
        }
        return visivo::previewFromHeaderCards(path, header.cards);
    }));
}

void RemoteFileBrowserDialog::showPreview(const visivo::FilePreview &preview)
{
    if (!preview.valid) {
        this->previewCaption->setText(u"Preview"_s);
        this->headerView->setPlainText(preview.error.isEmpty() ? u"No preview available."_s
                                                               : preview.error);
        return;
    }
    this->previewCaption->setText(visivo::filePreviewCaption(preview));
    this->headerView->setPlainText(visivo::filePreviewBody(preview));
}

void RemoteFileBrowserDialog::clearDetails()
{
    this->nameValue->clear();
    this->pathValue->clear();
    this->typeValue->clear();
    this->sizeValue->clear();
    this->modifiedValue->clear();
    // Whatever preview is still out describes a selection that is gone.
    ++this->previewSerial;
    this->previewCaption->setText(u"Preview"_s);
    this->headerView->setPlainText(u"Select a file to preview its details."_s);
}

void RemoteFileBrowserDialog::updateDetails(const BackendFileEntry *entry)
{
    if (!entry) {
        this->clearDetails();
        return;
    }

    this->nameValue->setText(entry->name);
    this->pathValue->setText(entry->path);
    this->typeValue->setText(!entry->dataset.isEmpty()
                                     ? (entry->dataset == u"casa"_s ? u"CASA image (directory)"_s
                                        : entry->dataset == u"bh_details"_s
                                                ? u"Black-hole logs of a run (folder of task files, read together)"_s
                                                : u"MIRIAD image (directory)"_s)
                                     : entry->type == u"directory"_s ? u"Directory"_s
                                     : (entry->isFits ? u"FITS file"_s : u"File"_s));
    this->sizeValue->setText(entry->type == u"directory"_s ? u"_"_s : this->humanReadableSize(entry->size));
    this->modifiedValue->setText(entry->modifiedTime);

    // Folders too: the backend lists what is in them.
    this->requestPreview(*entry);
}

bool RemoteFileBrowserDialog::isSelectable(const QTreeWidgetItem *item) const
{
    if (!item)
        return false;
    // A CASA image or MIRIAD dataset: a directory the backend opens as one image,
    // pickable under the groups that list it (the others walk into it as a folder).
    if (const QString dataset = item->data(0, DatasetRole).toString(); !dataset.isEmpty()) {
        // A run's black-hole logs folder is a dataset only for the callers that asked (#729);
        // for the others it is a folder to walk into.
        if (dataset == u"bh_details"_s && !this->allowLogFolders)
            return false;
        return item->data(0, TypeRole).toString() == u"directory"_s
                && visivo::fileTypeMatchesEntry(item->text(0), false, this->currentFileType(),
                                                dataset);
    }
    if (item->data(0, TypeRole).toString() != u"file"_s)
        return false;
    // Whatever file is listed can be picked. Enabling Open for only some of
    // the files on show meant a catalogue, a .speck or a VisIVO Binary Table
    // could be seen in the list and not opened, with no explanation: the
    // button simply stayed grey. Under All files that is any file, and the
    // backend classifies it afterwards and says so when it cannot.
    return visivo::fileTypeMatchesEntry(item->text(0), item->data(0, IsFitsRole).toBool(),
                                        this->currentFileType());
}

bool RemoteFileBrowserDialog::isListed(const BackendFileEntry &entry) const
{
    const visivo::FileType type = this->currentFileType();
    // Folders are always there to walk into; hidden ones (.git, .cache) only
    // under All files, as the native dialogs do.
    if (entry.type == u"directory"_s)
        return type == visivo::FileType::AllFiles || !visivo::isHiddenFileName(entry.name);
    return visivo::fileTypeMatchesEntry(entry.name, entry.isFits, type);
}

visivo::FileType RemoteFileBrowserDialog::currentFileType() const
{
    const QVariant data = this->typeCombo->currentData();
    return data.isValid() ? static_cast<visivo::FileType>(data.toInt())
                          : visivo::FileType::AllFiles;
}

void RemoteFileBrowserDialog::updateSelectionState()
{
    const auto *item = this->entriesTree->currentItem();
    const bool selectable = this->isSelectable(item);
    this->selectedPath = selectable ? item->data(0, PathRole).toString() : QString();
    this->selectedPaths.clear();
    if (this->allowMultiple) {
        // Exactly what is highlighted, top to bottom: the current row is not
        // part of it once it is deselected (Ctrl-click on the last one), and
        // folders and unlisted rows are left out.
        for (int i = 0; i < this->entriesTree->topLevelItemCount(); ++i) {
            const auto *row = this->entriesTree->topLevelItem(i);
            if (row->isSelected() && this->isSelectable(row))
                this->selectedPaths << row->data(0, PathRole).toString();
        }
        const bool currentPicked = selectable && item->isSelected();
        this->selectedPath = currentPicked          ? item->data(0, PathRole).toString()
                           : !selectedPaths.isEmpty() ? selectedPaths.first()
                                                      : QString();
        this->openButton->setEnabled(!this->selectedPaths.isEmpty());
        return;
    }
    this->openButton->setEnabled(selectable);
}

void RemoteFileBrowserDialog::setFileTypes(const QList<visivo::FileType> &offered,
                                           visivo::FileType preferred,
                                           const QString &rememberKey)
{
    this->rememberKey = rememberKey;
    QString remembered;
    if (!rememberKey.isEmpty()) {
        QSettings settings;
        remembered = settings.value(u"FileBrowser/lastType/%1"_s.arg(rememberKey)).toString();
    }
    const QList<visivo::FileType> types = visivo::offeredFileTypes(offered);
    const visivo::FileType initial = visivo::initialFileType(types, preferred, remembered);

    {
        const QSignalBlocker blocker(this->typeCombo);
        this->typeCombo->clear();
        for (const visivo::FileType type : types) {
            this->typeCombo->addItem(visivo::fileTypeDisplayLabel(type), static_cast<int>(type));
            // The catch-all's patterns are too many for the drop-down itself.
            QStringList patterns = visivo::fileTypeSuffixes(type);
            for (const QString &prefix : visivo::fileTypePrefixes(type))
                patterns.append(prefix + u'*');   // a Gadget snapshot's names (#31)
            if (!patterns.isEmpty()) {
                this->typeCombo->setItemData(this->typeCombo->count() - 1,
                                             patterns.join(u' '), Qt::ToolTipRole);
            }
        }
        this->typeCombo->setCurrentIndex(this->typeCombo->findData(static_cast<int>(initial)));
    }
    this->refreshEntriesView();
}

void RemoteFileBrowserDialog::setMainOpenFileTypes()
{
    this->setFileTypes(visivo::openableFileTypes(), visivo::FileType::AllSupported);
    this->allowLogFolders = true;   // the one dialog meant to open anything, a run's logs too
}

void RemoteFileBrowserDialog::setPurpose(const QString &purpose)
{
    this->setWindowTitle(u"%1 — Backend: %2"_s.arg(purpose, this->backendName));
}

void RemoteFileBrowserDialog::refreshEntriesView()
{
    this->populateEntries();
    // QTreeWidget::clear() drops the current item without currentItemChanged,
    // so the details pane would keep describing a file no longer selected,
    // and Open would stay enabled for it.
    this->clearDetails();
    this->updateSelectionState();
}

QString RemoteFileBrowserDialog::humanReadableSize(qint64 size) const
{
    static const QStringList units = { u"B"_s, u"KB"_s, u"MB"_s, u"GB"_s, u"TB"_s };
    double value = static_cast<double>(size);
    int unitIndex = 0;
    while (value >= 1024.0 && unitIndex < units.size() - 1) {
        value /= 1024.0;
        ++unitIndex;
    }

    return QStringLiteral("%1 %2").arg(value, 0, 'f', unitIndex == 0 ? 0 : 1).arg(units[unitIndex]);
}

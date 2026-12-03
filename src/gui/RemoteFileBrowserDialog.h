#ifndef RemoteFileBrowserDialog_h
#define RemoteFileBrowserDialog_h

#include "app/BackendClient.h"
#include "app/SupportedFormats.h"

#include <QDialog>
#include <QFutureWatcher>
#include <QList>

#include <memory>
#include <optional>
#include <utility>
#include <vector>

class QComboBox;
class QLineEdit;
class QPushButton;
class QTextEdit;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;

class RemoteFileBrowserDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RemoteFileBrowserDialog(const QString &backendUrl, const QString &backendToken = QString(),
                                     QWidget *parent = nullptr);
    ~RemoteFileBrowserDialog() override;

    QString selectedFilePath() const;
    /// The backend's `dataset` kind of the pick when it is a directory listed as one dataset
    /// ("casa", "miriad", "bh_details"); empty for a file.
    QString selectedDatasetKind() const;

    /// Let a run's black-hole logs folder (kind "bh_details") be picked as one dataset. Off by
    /// default, so a caller that wants files (regions, catalogues, ...) never gets a folder
    /// back; File > Open and the black-hole history window turn it on.
    void setAllowLogFolders(bool allow);

    /// Let the user pick several files (Ctrl/Shift-click): selectedFilePaths()
    /// then lists every selected file in the order shown, selectedFilePath()
    /// the one the details pane describes. Off by default.
    void setAllowMultiple(bool allow);
    QStringList selectedFilePaths() const;

    /// The kinds of file the type drop-down offers (All files is always added),
    /// the one it starts on, and the name under which the user's last choice
    /// for this kind of open is remembered (empty: not remembered). Without a
    /// call the dialog offers every kind and starts on All supported files.
    void setFileTypes(const QList<visivo::FileType> &offered, visivo::FileType preferred,
                      const QString &rememberKey = QString());

    /// The types of the main *Open…* (File menu, Data Hub, command palette,
    /// ⌘O): every kind, starting on All supported files each time. Unlike
    /// the single-purpose opens, it does not remember the last choice: a type
    /// picked once to find one file would otherwise hide every other kind the
    /// next time, in the one dialog meant to open anything.
    void setMainOpenFileTypes();

    /// What the user is choosing a file for ("Open Catalogue"): the title,
    /// followed by the backend whose files are listed. "Open Dataset" by default.
    void setPurpose(const QString &purpose);

protected:
    /// The path box selects its text when it is entered, so typing or pasting a path
    /// replaces the one shown instead of landing in the middle of it (issue #723).
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Lists @p path. A path that is a file, not a folder (typed or pasted), lists its
    /// folder and picks the file; with @p openFile (Enter) it is opened at once.
    void loadPath(const QString &path, bool openFile = false);
    void populateEntries();
    /// Picks the row called @p name (switching to All files when the group on show
    /// hides it); @p open accepts the dialog on it when it can be opened.
    void pickEntry(const QString &name, bool open);
    /// Ask the backend for the start of @p entry (any kind of file); the
    /// reply lands only if the same file is still selected.
    void requestPreview(const BackendFileEntry &entry);
    /// Sends @p entry's request now (requestPreview queues it behind the one
    /// out: at most one request in flight, and only the latest waiting).
    void startPreview(const BackendFileEntry &entry, quint64 serial);
    void showPreview(const visivo::FilePreview &preview);
    void clearDetails();
    void updateDetails(const BackendFileEntry *entry);
    void updateSelectionState();
    /// Can this row be opened: a file listed under the chosen type.
    bool isSelectable(const QTreeWidgetItem *item) const;
    /// Whether an entry is listed under the chosen type: folders always (bar
    /// hidden ones), files by name (SupportedFormats.h).
    bool isListed(const BackendFileEntry &entry) const;
    visivo::FileType currentFileType() const;
    QString humanReadableSize(qint64 size) const;
    void refreshEntriesView();

    std::unique_ptr<BackendClient> client;
    QString backendName;
    QString rememberKey;
    QLineEdit *pathEdit;
    QTreeWidget *entriesTree;
    QPushButton *openButton;
    QComboBox *typeCombo;
    QComboBox *sortCombo;
    QLabel *nameValue;
    QLabel *pathValue;
    QLabel *typeValue;
    QLabel *sizeValue;
    QLabel *modifiedValue;
    QLabel *previewCaption;
    QTextEdit *headerView;
    QFutureWatcher<visivo::FilePreview> previewWatcher;
    /// Bumped by every request and by every change of selection, so a reply
    /// for a file no longer selected (or selected again since) is dropped.
    quint64 previewSerial{ 0 };
    bool previewInFlight{ false };
    std::optional<std::pair<BackendFileEntry, quint64>> pendingPreview;
    QString selectedPath;
    QStringList selectedPaths;   ///< every selectable row picked (multi-select only)
    bool allowMultiple{ false };
    bool allowLogFolders{ false };   ///< a bh_details folder is pickable (setAllowLogFolders)
    QString currentDirectory;
    std::vector<BackendFileEntry> currentEntries;
};

#endif

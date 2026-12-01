#ifndef DiagnosticsWindow_h
#define DiagnosticsWindow_h

#include <QSortFilterProxyModel>
#include <QString>
#include <QWidget>

#include <functional>

class QCheckBox;
class QLabel;
class QComboBox;
class QPushButton;
class QTableView;

class DiagnosticsModel;
struct DiagnosticEntry;

class DiagnosticsFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit DiagnosticsFilterModel(QObject *parent = nullptr);

    void setLevelFilter(const QString &level);
    void setCategoryFilter(const QString &category);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QString m_levelFilter;
    QString m_categoryFilter;
};

class DiagnosticsWindow : public QWidget
{
    Q_OBJECT

public:
    explicit DiagnosticsWindow(QWidget *parent = nullptr, Qt::WindowFlags flags = Qt::Window);

    /// Show the global diagnostics window. Lazily constructs a process-wide
    /// singleton so any window (MainWindow, vtkWindowCube, vtkWindowImage,
    /// …) can call this without owning its own instance. Returns the
    /// singleton pointer for callers that want to position it.
    static DiagnosticsWindow *showSingleton();

    /// The backend and session the dataset count is read from.
    struct BackendContext
    {
        QString url, token, sessionId;
    };
    /// Where the window finds the backend whose open datasets it counts (the
    /// one the last dataset was opened on); none until the application sets it.
    static void setBackendContextProvider(std::function<BackendContext()> provider);

private slots:
    void copySelectedMessages();
    /// Counts the datasets open on the backend and the ones the client holds,
    /// to see that removing and closing frees them (#683).
    void refreshDatasetCount();

private:
    DiagnosticsModel *m_model;
    DiagnosticsFilterModel *m_filterModel;
    QTableView *m_tableView;
    QComboBox *m_levelCombo;
    QComboBox *m_categoryCombo;
    QCheckBox *m_autoScrollCheck;
    QPushButton *m_copyButton;
    QPushButton *m_clearButton;
    QLabel *m_datasetCountLabel;
    QPushButton *m_datasetCountButton;
};

#endif

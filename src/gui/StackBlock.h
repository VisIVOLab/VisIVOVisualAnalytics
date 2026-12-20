#ifndef StackBlock_h
#define StackBlock_h

// StackBlock.h
// The parameters of Stack Cubes, in the right Inspector (issue #685): the cubes of
// the session to combine, what comes out (a 1-D spectrum, or one cube, issue
// #1007), the combination and its weights, with Stack at the bottom. It replaces
// the Stack window. It holds no computation: the cube window lists the session's
// datasets into it, reads request() when Stack is pressed and runs it.

#include "SpectralToolParams.h"
#include "ToolParamBlock.h"

#include <QPointer>
#include <QStringList>
#include <QVector>

#include <optional>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;

class StackBlock : public ToolParamBlock
{
    Q_OBJECT
public:
    struct Request
    {
        QStringList datasetIds;
        QStringList paths;  ///< the files of datasetIds, in the same order (empty when unknown)
        QString method;     ///< "mean" | "median" | "weighted_mean"
        QString weightBy;   ///< "uniform" | "rms" | "peak"
        visivo::spectral::StackOutput output{ visivo::spectral::StackOutput::Spectrum };
    };

    /// @p currentId is the window's own dataset, checked when the list arrives.
    explicit StackBlock(const QString &currentId, QWidget *parent = nullptr);

    /// The session's datasets. Cubes of another shape than the reference one are
    /// listed greyed with the reason; what was checked stays checked.
    void setDatasets(const QVector<visivo::spectral::StackEntry> &entries);
    /// The list could not be had (the backend said @p error).
    void setListError(const QString &error);
    /// Stack is greyed while a run is in flight.
    void setBusy(bool busy);
    /// The parameters as set, or nothing with the reason shown in the block.
    std::optional<Request> request();

signals:
    void stackRequested();
    /// The user asked for the session's cubes again (one may have been opened
    /// since the block was).
    void refreshRequested();

private:
    int checkedCount() const;
    void updateSelection();
    void updateOutput();   ///< the button's name and the notes follow the output

    QVector<visivo::spectral::StackEntry> m_entries;   ///< the session's cubes, as listed

    QString m_currentId;
    bool m_busy{ false };
    QPointer<QListWidget> m_list;
    QPointer<QLabel> m_selection;
    QPointer<QComboBox> m_output;
    QPointer<QLabel> m_outputNote;
    QPointer<QComboBox> m_method;
    QPointer<QComboBox> m_weightBy;
    QPointer<QPushButton> m_stack;
};

#endif   // StackBlock_h

#ifndef BaselineBlock_h
#define BaselineBlock_h

// BaselineBlock.h
// The parameters of the spectral baseline subtraction, in the right Inspector
// (issue #685): the fit, its order and the line-free channels, with Subtract
// Baseline at the bottom. It replaces the Baseline Subtraction window. It holds
// no computation: the cube window reads request() when the button is pressed and
// runs it, so a run outlives the block and the window.

#include "ToolParamBlock.h"

#include <QPair>
#include <QPointer>
#include <QVector>

#include <optional>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

class BaselineBlock : public ToolParamBlock
{
    Q_OBJECT
public:
    struct Request
    {
        QString method;                      ///< "polynomial" | "median"
        int polyOrder{ 1 };
        QVector<QPair<int, int>> lineFree;   ///< 0-based, inclusive
    };

    explicit BaselineBlock(int depth, QWidget *parent = nullptr);

    /// The parameters as set, or nothing with the reason shown in the block.
    /// The line-free channels are required: a baseline fitted on every channel
    /// absorbs the line.
    std::optional<Request> request();
    /// The button is greyed while a subtraction is in flight.
    void setBusy(bool busy);
    /// The last run left a cube in Workspace Exports at @p path: show Open beside
    /// Subtract Baseline. An empty path hides it again (a new run, or a failed one).
    void setResultCube(const QString &path);

signals:
    void subtractRequested();
    /// Open the cube of the last run in a new cube window.
    void openRequested();

private:
    void updateOrderEnabled();

    int m_depth;
    QPointer<QComboBox> m_method;
    QPointer<QSpinBox> m_order;
    QPointer<QLineEdit> m_lineFree;
    QPointer<QPushButton> m_open;
};

#endif   // BaselineBlock_h

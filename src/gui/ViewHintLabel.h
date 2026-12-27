#ifndef ViewHintLabel_h
#define ViewHintLabel_h

// ViewHintLabel.h
// The prompt over a view while a tool waits for the pointer ("drag a line on the image ·
// Esc cancels"): a small amber label standing just above the view's plot, clear of its axes,
// that lets every mouse event through. The words come from the table in ViewerModeState.h;
// this class only places and styles them, the same way in the cube and the image windows.

#include <QLabel>
#include <QMargins>
#include <QPointer>

#include <functional>

class ViewHintLabel : public QLabel
{
    Q_OBJECT
public:
    explicit ViewHintLabel(QWidget *parent = nullptr);

    /// Show @p text over @p host (the view widget), following its size. Moves the label there
    /// from the view it was on. @p margins says where the view's plot is, as insets from its
    /// edges: sideways the hint stays inside, clear of the axis labels and the colour bars
    /// beside them (#1070); it stands above the plot (visivo::toolHintTop).
    void showOn(QWidget *host, const QString &text, std::function<QMargins()> margins = {});
    /// Place the label again: the plot moved inside a view that kept its size.
    void place();
    /// Put the prompt away.
    void clearHint();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPointer<QWidget> m_host;
    std::function<QMargins()> m_margins;
};

#endif   // ViewHintLabel_h

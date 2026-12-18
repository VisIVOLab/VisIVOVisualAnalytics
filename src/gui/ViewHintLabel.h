#ifndef ViewHintLabel_h
#define ViewHintLabel_h

// ViewHintLabel.h
// The prompt over a view while a tool waits for the pointer ("drag a line on the image ·
// Esc cancels"): the cube window's counterpart of the 2-D window's text over the image. It is
// a small label standing at the top of the view it is shown on, in the 2-D prompt's colour,
// that lets every mouse event through. The words come from the same table as the 2-D one
// (ViewerModeState.h); this class only places and styles them.

#include <QLabel>
#include <QPointer>

class ViewHintLabel : public QLabel
{
    Q_OBJECT
public:
    explicit ViewHintLabel(QWidget *parent = nullptr);

    /// Show @p text at the top of @p host (the view widget), following its size. Moves the
    /// label there from the view it was on.
    void showOn(QWidget *host, const QString &text);
    /// Put the prompt away.
    void clearHint();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void place();

    QPointer<QWidget> m_host;
};

#endif   // ViewHintLabel_h

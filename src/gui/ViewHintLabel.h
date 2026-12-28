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
    /// edges: left to the y axis, top to the picture, right to the room of the colour bar. The
    /// hint stays inside sideways and stands above the picture, on one line, in smaller letters,
    /// as @p shortText or elided when the room there is small (visivo::placeToolHint, #1093).
    /// Without @p margins (the 3-D view) it stands wrapped at the top. It is never cut inside a
    /// word: elided at a word's end, or left empty when not even one word fits.
    void showOn(QWidget *host, const QString &text, std::function<QMargins()> margins = {},
                const QString &shortText = {});
    /// Place the label again: the plot moved inside a view that kept its size.
    void place();
    /// Put the prompt away.
    void clearHint();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// The letters' size, in the label's own style sheet: the app's sheet sets a font size for
    /// every widget, which wins over setFont().
    void setLetterSize(int px);
    /// No room for a single word: nothing is written until a resize brings room.
    void writeNothing();

    QPointer<QWidget> m_host;
    std::function<QMargins()> m_margins;
    QString m_text;   ///< the words as given: the label's own may be shortened or elided
    QString m_short;
};

#endif   // ViewHintLabel_h

#include "ViewHintLabel.h"

#include <QEvent>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
// Gap to the top and sides of the view, in px.
constexpr int kMargin = 8;
}   // namespace

ViewHintLabel::ViewHintLabel(QWidget *parent)
    : QLabel(parent)
{
    // The same amber as the 2-D prompt, on a dim plate so it reads over bright data too.
    setStyleSheet(u"QLabel { color: rgb(255, 217, 26); font-weight: bold;"
                  u" background-color: rgba(0, 0, 0, 150); border-radius: 4px; }"_s);
    setContentsMargins(10, 3, 10, 3);   // not a style-sheet padding: heightForWidth counts these
    setAlignment(Qt::AlignCenter);
    setWordWrap(true);
    setAttribute(Qt::WA_TransparentForMouseEvents);   // the tool needs every click through it
    hide();
}

void ViewHintLabel::showOn(QWidget *host, const QString &text)
{
    if (!host || text.isEmpty()) {
        clearHint();
        return;
    }
    if (m_host != host) {
        if (m_host)
            m_host->removeEventFilter(this);
        m_host = host;
        setParent(host);
        host->installEventFilter(this);
    }
    setText(text);
    place();
    show();
    raise();
}

void ViewHintLabel::clearHint()
{
    hide();
}

bool ViewHintLabel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_host && event->type() == QEvent::Resize && isVisible())
        place();
    return QLabel::eventFilter(watched, event);
}

void ViewHintLabel::place()
{
    if (!m_host)
        return;
    // As wide as its words, up to the view's width; two lines when it is narrower.
    const int room = std::max(40, m_host->width() - 2 * kMargin);
    setMaximumWidth(room);
    const QMargins m = contentsMargins();
    const int wanted = fontMetrics().horizontalAdvance(text()) + m.left() + m.right() + 4;
    const int w = std::min(room, wanted);
    resize(w, std::max(heightForWidth(w), fontMetrics().lineSpacing() + m.top() + m.bottom()));
    move((m_host->width() - width()) / 2, kMargin);
}

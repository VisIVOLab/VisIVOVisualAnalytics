#include "ViewHintLabel.h"

#include <QEvent>
#include <QGraphicsDropShadowEffect>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
// Gap to the sides of the view, in px; the top gap is 3% of its height, where the 2-D prompt
// (a VTK text actor at 0.97 of the viewport) starts.
constexpr int kMargin = 8;
constexpr double kTopFraction = 0.03;
}   // namespace

ViewHintLabel::ViewHintLabel(QWidget *parent)
    : QLabel(parent)
{
    // The look of the 2-D window's prompt: bold amber (1, 0.85, 0.1) with a shadow and no plate,
    // 14 px, in the app's Lato. It is a widget over the view, not a VTK actor, because the 3-D
    // view can be a streamed picture (WebRTC) that no renderer of ours draws into.
    setStyleSheet(u"QLabel { color: rgb(255, 217, 26); background: transparent; }"_s);
    QFont f = font();
    f.setBold(true);
    f.setPixelSize(14);
    setFont(f);
    auto *shadow = new QGraphicsDropShadowEffect(this);
    shadow->setColor(Qt::black);
    shadow->setOffset(1, 1);
    shadow->setBlurRadius(3);   // what the 2-D window relies on to read over bright data
    setGraphicsEffect(shadow);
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
    const int wanted = fontMetrics().horizontalAdvance(text()) + 6;   // room for the shadow
    const int w = std::min(room, wanted);
    resize(w, std::max(heightForWidth(w), fontMetrics().lineSpacing() + 2));
    move((m_host->width() - width()) / 2, int(m_host->height() * kTopFraction));
}

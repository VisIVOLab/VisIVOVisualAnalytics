#include "ViewHintLabel.h"

#include "ViewerModeState.h"

#include <QEvent>
#include <QGraphicsDropShadowEffect>
#include <QTimer>

#include <algorithm>
#include <limits>
#include <vector>

using namespace Qt::StringLiterals;

namespace {
// Gap to the sides of the view, in px.
constexpr int kMargin = 8;
// The letters of the prompt, and the sizes a view too small for them steps down to (px).
constexpr int kPixelSizes[] = { 13, 12, 11 };
// Added to the words' width and height: room for the shadow.
constexpr int kShadowWidth = 6;
constexpr int kShadowHeight = 2;

// Wrapping breaks only between words: a word wider than the label would lose both its ends.
bool everyWordFits(const QString &text, const QFontMetrics &fm, int width)
{
    for (const QString &word : text.split(u' ', Qt::SkipEmptyParts))
        if (fm.horizontalAdvance(word) > width)
            return false;
    return true;
}
}   // namespace

ViewHintLabel::ViewHintLabel(QWidget *parent)
    : QLabel(parent)
{
    // The look of the 2-D window's prompt: bold amber (1, 0.85, 0.1) with a shadow and no plate,
    // 13 px, in the app's Lato. It is a widget over the view, not a VTK actor, because the 3-D
    // view can be a streamed picture (WebRTC) that no renderer of ours draws into.
    setLetterSize(kPixelSizes[0]);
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

void ViewHintLabel::showOn(QWidget *host, const QString &text, std::function<QMargins()> margins,
                           const QString &shortText)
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
    m_margins = std::move(margins);
    m_text = text;
    m_short = shortText;
    place();
    show();
    raise();
}

void ViewHintLabel::clearHint()
{
    hide();
}

void ViewHintLabel::setLetterSize(int px)
{
    const QString sheet = u"QLabel { color: rgb(255, 217, 26); background: transparent; "
                          "font-size: %1px; font-weight: bold; }"_s.arg(px);
    if (styleSheet() != sheet)
        setStyleSheet(sheet);
    ensurePolished();
}

void ViewHintLabel::writeNothing()
{
    // Not hidden: a shown hint is placed again when its view is resized.
    setText(QString());
    resize(0, 0);
}

bool ViewHintLabel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_host && event->type() == QEvent::Resize && isVisible()) {
        place();
        // The plot is laid out after the view has its new size.
        QTimer::singleShot(0, this, &ViewHintLabel::place);
    }
    return QLabel::eventFilter(watched, event);
}

void ViewHintLabel::place()
{
    if (!m_host)
        return;
    const QMargins plot = m_margins ? m_margins() : QMargins();
    int left = plot.left() + kMargin;
    int room = m_host->width() - left - plot.right() - kMargin;
    if (room < 40) {   // no plot to speak of: the whole view, still left of the colour bar
        left = kMargin;
        room = std::max(0, m_host->width() - plot.right() - 2 * kMargin);
    }

    // The full words in the normal size, as wide as they are up to the plot's width, on more
    // lines when it is narrower.
    setLetterSize(kPixelSizes[0]);
    setWordWrap(true);
    setText(m_text);
    setMaximumWidth(room);
    const QFontMetrics full = fontMetrics();
    int w = std::min(room, full.horizontalAdvance(m_text) + kShadowWidth);
    const bool wraps = everyWordFits(m_text, full, w - kShadowWidth);
    const int wrapped = std::max(heightForWidth(w), full.lineSpacing() + kShadowHeight);
    if (!m_margins) {   // no picture to keep clear of (the 3-D view)
        if (!wraps) {
            writeNothing();
            return;
        }
        resize(w, wrapped);
        move(left + (room - width()) / 2, 0);
        return;
    }

    // One line each, best first: the full words, then the short ones, in shrinking letters.
    QFont f = font();
    const auto measured = [&f](int px) {
        f.setPixelSize(px);
        return QFontMetrics(f);
    };
    std::vector<visivo::ToolHintLine> lines;
    std::vector<std::pair<QString, int>> ways;
    for (const QString &words : { m_text, m_short }) {
        if (words.isEmpty())
            continue;
        for (const int px : kPixelSizes) {
            const QFontMetrics fm = measured(px);
            lines.push_back({ fm.horizontalAdvance(words) + kShadowWidth,
                              fm.lineSpacing() + kShadowHeight });
            ways.emplace_back(words, px);
        }
    }
    const visivo::ToolHintPlace at = visivo::placeToolHint(
            plot.top(), room, wraps ? wrapped : std::numeric_limits<int>::max(), lines);
    if (at.line >= 0) {
        const auto &[words, px] = ways[static_cast<std::size_t>(at.line)];
        const QFontMetrics fm = measured(px);
        const QString shown = at.elided
                ? visivo::elideAtWords(words, room - kShadowWidth,
                                       [&fm](const QString &t) { return fm.horizontalAdvance(t); })
                : words;
        if (shown.isEmpty()) {
            writeNothing();
            return;
        }
        setLetterSize(px);
        setWordWrap(false);
        setText(shown);
        w = std::min(room, fm.horizontalAdvance(shown) + kShadowWidth);
    }
    resize(w, at.height);
    move(left + (room - width()) / 2, at.top);
}

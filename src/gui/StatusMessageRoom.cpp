#include "StatusMessageRoom.h"
#include "ReadoutLabel.h"

#include <QEvent>
#include <QHash>
#include <QLabel>
#include <QProgressBar>
#include <QSizeGrip>
#include <QStatusBar>
#include <QWidget>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace visivo {

namespace {
constexpr int kMessageMargin = 24;   // the bar's own indent either side of the text
constexpr int kWidgetSlack = 6;      // the layout's spacing between two widgets
constexpr int kBarMargin = 8;        // the bar's own margins
} // namespace

StatusMessageRoom::StatusMessageRoom(QStatusBar *bar) : QObject(bar), m_bar(bar)
{
    setObjectName(u"visivoStatusMessageRoom"_s);
    QObject::connect(bar, &QStatusBar::messageChanged, this,
                     [this](const QString &) { onMessage(); });
    bar->installEventFilter(this);   // resized, or a widget changed its size: fit again
}

StatusMessageRoom *StatusMessageRoom::attach(QStatusBar *bar)
{
    if (!bar)
        return nullptr;
    // By name, as a QObject: the class has no meta-object of its own for
    // qobject_cast, and only this file makes objects of that name.
    QObject *found = bar->findChild<QObject *>(u"visivoStatusMessageRoom"_s,
                                               Qt::FindDirectChildrenOnly);
    return found ? static_cast<StatusMessageRoom *>(found) : new StatusMessageRoom(bar);
}

void StatusMessageRoom::yieldToMessages(QWidget *w)
{
    if (w && !m_yielding.contains(w))
        m_yielding.append(w);
}

void StatusMessageRoom::keepRoom(ReadoutLabel *readout)
{
    m_readout = readout;
    // The window may be narrower than the bar's widgets are wide: fit() makes them fit.
    if (m_bar)
        m_bar->setMinimumWidth(1);
    fit();
}

void StatusMessageRoom::givesWay(QWidget *w, int rank)
{
    addEntry(w, rank, false);
}

void StatusMessageRoom::shrinks(ReadoutLabel *label, int rank)
{
    addEntry(label, rank, true);
}

void StatusMessageRoom::addEntry(QWidget *w, int rank, bool shrink)
{
    if (!w || !m_bar)
        return;
    m_bar->setMinimumWidth(1);
    auto at = std::find_if(m_entries.begin(), m_entries.end(),
                           [rank](const Entry &e) { return e.rank > rank; });
    m_entries.insert(at, Entry{ w, rank, shrink });
    fit();
}

void StatusMessageRoom::fit()
{
    // While a message shows the bar is onMessage()'s: widgets it folded would look like
    // free room here, and the squeezed ones would come back over the message.
    if (!m_bar || !m_bar->currentMessage().isEmpty())
        return;

    const auto *readout = static_cast<ReadoutLabel *>(m_readout.data());
    QList<QWidget *> shown = m_bar->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
    shown.removeIf([](QWidget *w) {
        return w->isHidden() || w->isWindow() || qobject_cast<QSizeGrip *>(w);
    });
    QHash<QWidget *, bool> elastic;   // managed here; true: it leaves fields out
    for (const Entry &e : std::as_const(m_entries))
        if (e.widget)
            elastic[e.widget] = elastic.value(e.widget) || e.shrink;

    QHash<QWidget *, int> natural, allowed;
    int total = kBarMargin;
    for (QWidget *w : std::as_const(shown)) {
        const int hint = w->sizeHint().width();
        // A managed widget's limits are ours, so only its hint counts; another keeps its own.
        const int width = w == m_readout.data() ? readout->keptWidth()
                : elastic.contains(w)           ? hint
                : qBound(w->minimumWidth(), hint, w->maximumWidth());
        natural[w] = allowed[w] = width;
        total += width + kWidgetSlack;
    }

    // The bar's size grip stands at the right end of the same row.
    for (const QSizeGrip *grip : m_bar->findChildren<QSizeGrip *>(Qt::FindDirectChildrenOnly))
        if (!grip->isHidden())
            total += grip->sizeHint().width() + kWidgetSlack;

    // By rank, the lowest first, until the rest fits. A rank that only squeezes goes whole (a
    // label cut in the middle reads as a fault); what that frees beyond the need goes back to
    // the last ranks that fit in it.
    int deficit = total - m_bar->width();
    QList<QList<QWidget *>> squeezed;
    for (qsizetype i = 0; i < m_entries.size() && deficit > 0;) {
        const int rank = m_entries.at(i).rank;
        QList<QWidget *> gone;
        for (; i < m_entries.size() && m_entries.at(i).rank == rank; ++i) {
            QWidget *w = m_entries.at(i).widget;
            if (!w || !allowed.value(w))
                continue;
            if (m_entries.at(i).shrink) {
                const auto *label = static_cast<const ReadoutLabel *>(w);
                const int width = std::min(label->widthWithin(allowed[w] - deficit), allowed[w]);
                deficit -= allowed[w] - width;
                allowed[w] = width;
            } else {
                deficit -= allowed[w];
                allowed[w] = 0;
                gone << w;
            }
        }
        if (!gone.isEmpty())
            squeezed << gone;
    }
    for (auto it = squeezed.crbegin(); it != squeezed.crend(); ++it) {
        int width = 0;
        for (QWidget *w : *it)
            width += natural[w];
        if (deficit + width > 0)
            continue;
        deficit += width;
        for (QWidget *w : *it)
            allowed[w] = natural[w];
    }

    for (auto it = elastic.cbegin(); it != elastic.cend(); ++it) {
        QWidget *w = it.key();
        if (!allowed.contains(w))
            continue;   // hidden by the window: its limits are set when it shows
        if (it.value()) {
            // Fixed, so the layout does not take from it what the readout can spare.
            w->setFixedWidth(allowed[w]);
        } else {
            w->setMaximumWidth(allowed[w] < natural[w] ? allowed[w] : QWIDGETSIZE_MAX);
        }
    }
}

int StatusMessageRoom::roomWanted(int textWidth, int barWidth)
{
    return std::min(textWidth + kMessageMargin, barWidth * 3 / 5);
}

void StatusMessageRoom::fold(QWidget *w)
{
    m_ours = true;
    w->hide();
    m_ours = false;
    w->installEventFilter(this);
    m_folded.append(w);
}

void StatusMessageRoom::restore()
{
    const QList<QPointer<QWidget>> folded = std::exchange(m_folded, {});
    for (const QPointer<QWidget> &w : folded) {
        if (!w)
            continue;
        w->removeEventFilter(this);
        // The window may have hidden it for its own reasons while it was folded
        // (an emptied label); an unseen hide() of an already hidden widget
        // makes no event, so an empty label stays folded.
        const auto *label = qobject_cast<QLabel *>(w);
        if (w->isHidden() && w->parentWidget() == m_bar && !(label && label->text().isEmpty())) {
            m_ours = true;
            w->show();
            m_ours = false;
        }
    }
}

bool StatusMessageRoom::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_bar) {
        if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)
            fit();
        return false;
    }
    // A show or hide that is not ours: the window has taken the widget back.
    if (!m_ours && (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)) {
        watched->removeEventFilter(this);
        m_folded.removeAll(qobject_cast<QWidget *>(watched));
    }
    return false;
}

void StatusMessageRoom::onMessage()
{
    // A new message replaces the old: start from the bar as the window left it.
    restore();
    // The bar's current message, not the signal's argument: BusyStatus puts its
    // own line up from inside messageChanged(""), and the two signals can reach
    // us in either order.
    if (!m_bar)
        return;
    const QString message = m_bar->currentMessage();
    if (message.isEmpty()) {
        fit();
        return;
    }

    // The permanent widgets, left to right. The bar keeps them in a nested
    // layout, so they are found as its children and ordered by where they sit;
    // the normal widgets are already hidden by the bar while a message shows.
    QList<QWidget *> shown = m_bar->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
    shown.removeIf([](QWidget *w) { return w->isHidden() || qobject_cast<QSizeGrip *>(w); });
    std::stable_sort(shown.begin(), shown.end(),
                     [](QWidget *a, QWidget *b) { return a->x() < b->x(); });
    QList<QWidget *> crowd;
    for (QWidget *w : std::as_const(shown)) {
        if (m_yielding.contains(w)) {
            fold(w);
        } else {
            crowd.append(w);
        }
    }

    const int barWidth = m_bar->width();
    const int wanted =
            roomWanted(m_bar->fontMetrics().horizontalAdvance(message), barWidth);
    const auto width = [](const QWidget *w) {
        return std::min(w->sizeHint().width(), w->maximumWidth());
    };
    int taken = 0;
    for (QWidget *w : std::as_const(crowd))
        taken += width(w) + kWidgetSlack;

    // Leftmost first: those are the readouts that come and go; the status rail
    // on the right is what the user keeps an eye on.
    for (QWidget *w : std::as_const(crowd)) {
        if (taken + wanted <= barWidth)
            break;
        // The busy bar is the window's own to show and hide (BusyStatus).
        if (qobject_cast<QProgressBar *>(w))
            continue;
        taken -= width(w) + kWidgetSlack;
        fold(w);
    }
}

} // namespace visivo

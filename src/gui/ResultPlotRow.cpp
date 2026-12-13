#include "ResultPlotRow.h"

#include "PaneGrid.h"
#include "ResultPlotRowModel.h"
#include "SpectrumRowModel.h"

#include <QAction>
#include <QCloseEvent>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;
namespace sr = visivo::spectrumrow;

namespace {

/// A plot popped out of the row: its own window with a slim bar to dock it back. Closing the
/// window closes the plot (the window is deleted with it, and so is the plot as its child).
class FloatingPlotWindow : public QWidget
{
public:
    FloatingPlotWindow(QWidget *parent, const QString &title, std::function<void()> dockIt)
        : QWidget(parent, Qt::Window)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(title);
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);
        auto *bar = new QWidget(this);
        auto *h = new QHBoxLayout(bar);
        h->setContentsMargins(8, 2, 8, 2);
        h->addStretch(1);
        auto *dock = new QToolButton(bar);
        dock->setText(u"Dock in the window"_s);
        dock->setToolTip(u"Put this plot back as a tab under the image"_s);
        dock->setCursor(Qt::PointingHandCursor);
        QObject::connect(dock, &QToolButton::clicked, this, [dockIt]() { dockIt(); });
        h->addWidget(dock);
        v->addWidget(bar);
        m_body = new QVBoxLayout();
        m_body->setContentsMargins(0, 0, 0, 0);
        v->addLayout(m_body, 1);
    }
    QVBoxLayout *body() const { return m_body; }

private:
    QVBoxLayout *m_body{ nullptr };
};

}   // namespace

ResultPlotRow::ResultPlotRow(QSplitter *outer, QWidget *floatParent)
    : QObject(floatParent), m_outer(outer), m_floatParent(floatParent), m_minHeight(sr::kMinRowHeight)
{
    m_frame = new QFrame();
    m_frame->setObjectName(u"paneFrame"_s);
    auto *v = new QVBoxLayout(m_frame);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);

    // The chrome every pane has (cube window's spectrum row, image panels): the same header.
    const PaneGrid::HeaderParts parts = PaneGrid::makeHeader(m_frame, /*withDetach=*/true);
    parts.maxBtn->hide();   // the plots are read beside the image: no maximised row
    m_detachBtn = parts.detachBtn;
    m_detachBtn->setToolTip(u"Pop the selected plot out to a window"_s);
    m_titleBtn = parts.titleBtn;
    m_titleBtn->setText(u"Plots ▾"_s);
    auto *menu = new QMenu(m_titleBtn);
    m_titleBtn->setMenu(menu);
    QObject::connect(menu, &QMenu::aboutToShow, this, [this, menu]() {
        menu->clear();
        for (const Entry &e : std::as_const(m_entries)) {
            if (!e.plot)
                continue;
            QAction *a = menu->addAction(e.window ? e.title + u" (window)"_s : e.title);
            QPointer<QWidget> plot = e.plot;
            QObject::connect(a, &QAction::triggered, this, [this, plot]() {
                if (plot)
                    this->raisePlot(plot);
            });
        }
        menu->addSeparator();
        QObject::connect(menu->addAction(u"Close all plots"_s), &QAction::triggered, this,
                         [this]() { this->closeAll(); });
    });
    PaneGrid::styleChrome(m_frame, parts.dot, parts.header, /*active=*/false);
    m_header = parts.header;
    v->addWidget(parts.header);

    m_tabs = new QTabWidget(m_frame);
    m_tabs->setDocumentMode(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tabs->tabBar()->installEventFilter(this);
    v->addWidget(m_tabs, 1);

    // The row is never shorter than the tab on show needs to stay readable.
    QObject::connect(m_tabs, &QTabWidget::currentChanged, this,
                     [this]() { this->updateMinimumHeight(); });
    QObject::connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int i) {
        if (QWidget *plot = m_tabs->widget(i))
            this->closePlot(plot);
    });
    QObject::connect(m_detachBtn, &QToolButton::clicked, this, [this]() {
        if (QWidget *plot = m_tabs->currentWidget())
            this->detach(plot);
    });
    QObject::connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this,
                     [this](const QPoint &pos) {
        const int i = m_tabs->tabBar()->tabAt(pos);
        QWidget *plot = i >= 0 ? m_tabs->widget(i) : nullptr;
        if (!plot)
            return;
        QMenu menu;
        QObject::connect(menu.addAction(u"Pop out to a window"_s), &QAction::triggered, this,
                         [this, plot]() { this->detach(plot); });
        QObject::connect(menu.addAction(u"Close"_s), &QAction::triggered, this,
                         [this, plot]() { this->closePlot(plot); });
        menu.exec(m_tabs->tabBar()->mapToGlobal(pos));
    });

    m_frame->setMinimumHeight(sr::kMinRowHeight);
    m_outer->addWidget(m_frame);
    m_outer->setStretchFactor(m_outer->indexOf(m_frame), 0);
    m_outer->setCollapsible(m_outer->indexOf(m_frame), false);
    m_frame->hide();

    // The height is the user's: a drag of the divider is remembered, a resize of the window
    // keeps the share (the image takes the rest).
    QObject::connect(m_outer, &QSplitter::splitterMoved, this, [this]() {
        if (m_applyingHeight || !m_frame || m_frame->isHidden())
            return;
        const QList<int> sz = m_outer->sizes();
        if (sz.size() != 2)
            return;
        m_fraction = sr::fractionAfterDrag(sz[1], sz[0] + sz[1], m_fraction);
    });
    m_outer->installEventFilter(this);
}

ResultPlotRow::~ResultPlotRow() = default;

QWidget *ResultPlotRow::frame() const
{
    return m_frame;
}

ResultPlotRow::Entry *ResultPlotRow::find(const QWidget *plot)
{
    for (Entry &e : m_entries)
        if (e.plot == plot)
            return &e;
    return nullptr;
}

const ResultPlotRow::Entry *ResultPlotRow::find(const QWidget *plot) const
{
    for (const Entry &e : m_entries)
        if (e.plot == plot)
            return &e;
    return nullptr;
}

QStringList ResultPlotRow::openTitles() const
{
    QStringList titles;
    for (const Entry &e : m_entries)
        if (e.plot)
            titles << e.title;
    return titles;
}

int ResultPlotRow::count() const
{
    int n = 0;
    for (const Entry &e : m_entries)
        if (e.plot)
            ++n;
    return n;
}

bool ResultPlotRow::contains(const QWidget *plot) const
{
    return plot && find(plot) != nullptr;
}

bool ResultPlotRow::isFloating(const QWidget *plot) const
{
    const Entry *e = find(plot);
    return e && e->window;
}

QWidget *ResultPlotRow::plotForKey(const QString &key) const
{
    if (key.isEmpty())
        return nullptr;
    for (const Entry &e : m_entries)
        if (e.plot && e.key == key)
            return e.plot;
    return nullptr;
}

void ResultPlotRow::addPlot(QWidget *plot, const QString &title, const QString &key)
{
    if (!plot || !m_tabs)
        return;
    if (QWidget *old = plotForKey(key); old && old != plot)
        this->closePlot(old);
    if (const auto parked = m_parked.constFind(key); parked != m_parked.cend() && parked->plot != plot)
        this->dropParked(key);   // a new plot of the subject replaces the one put away
    if (contains(plot))
        return;

    // The plot was a window of its own: it is a page now, shown by the row. It is deleted when
    // closed (the tab's ✕, the window's close box), which frees whatever it holds.
    plot->setWindowFlags(Qt::Widget);
    plot->setAttribute(Qt::WA_DeleteOnClose);
    plot->setProperty(kHostedProperty, true);

    Entry e;
    e.plot = plot;
    e.key = key;
    e.title = visivo::resultrow::uniqueTitle(openTitles(), title);
    m_entries.push_back(e);
    QObject::connect(plot, &QObject::destroyed, this, [this]() {
        QTimer::singleShot(0, this, [this]() { this->purge(); });
    });

    const int index = m_tabs->addTab(plot, e.title);
    m_tabs->setCurrentIndex(index);
    plot->installEventFilter(this);   // its minimum height can change (a layout request)
    plot->show();
    this->syncChrome();
    emit countChanged(count());
}

void ResultPlotRow::raisePlot(QWidget *plot)
{
    Entry *e = find(plot);
    if (!e)
        return;
    if (e->window) {
        e->window->show();
        e->window->raise();
        e->window->activateWindow();
        return;
    }
    m_tabs->setCurrentWidget(plot);
}

void ResultPlotRow::setPlotTitle(QWidget *plot, const QString &title)
{
    Entry *e = find(plot);
    if (!e)
        return;
    QStringList others;
    for (const Entry &o : std::as_const(m_entries))
        if (o.plot && o.plot != plot)
            others << o.title;
    e->title = visivo::resultrow::uniqueTitle(others, title);
    if (e->window)
        e->window->setWindowTitle(e->title);
    else if (const int i = m_tabs->indexOf(plot); i >= 0)
        m_tabs->setTabText(i, e->title);
}

void ResultPlotRow::closePlot(QWidget *plot)
{
    Entry *e = find(plot);
    if (!e)
        return;
    const QPointer<QWidget> window = e->window;
    const int tab = m_tabs->indexOf(plot);
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries.at(i).plot == plot) {
            m_entries.removeAt(i);
            break;
        }
    if (tab >= 0)
        m_tabs->removeTab(tab);
    plot->hide();
    // The plot's own close (WA_DeleteOnClose) deletes it; the floating window goes with it.
    plot->close();
    plot->deleteLater();
    if (window) {
        window->hide();
        window->deleteLater();
    }
    this->syncChrome();
    emit countChanged(count());
}

void ResultPlotRow::closeKey(const QString &key)
{
    if (QWidget *plot = plotForKey(key))
        this->closePlot(plot);
    this->dropParked(key);
}

void ResultPlotRow::dropParked(const QString &key)
{
    const Parked parked = m_parked.take(key);
    if (parked.plot)
        parked.plot->deleteLater();
}

bool ResultPlotRow::parkKey(const QString &key)
{
    QWidget *plot = plotForKey(key);
    if (!plot || key.isEmpty())
        return false;
    this->dropParked(key);
    this->dock(plot);   // out of its floating window first, which would take it along
    const Entry *e = find(plot);
    Parked parked;
    parked.plot = plot;
    parked.title = e ? e->title : QString();
    const int tab = m_tabs->indexOf(plot);
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries.at(i).plot == plot) {
            m_entries.removeAt(i);
            break;
        }
    if (tab >= 0)
        m_tabs->removeTab(tab);
    plot->hide();
    plot->setParent(m_frame);   // a hidden child of the row: it goes with the row
    plot->hide();
    m_parked.insert(key, parked);
    this->syncChrome();
    emit countChanged(count());
    return true;
}

bool ResultPlotRow::restoreKey(const QString &key)
{
    const auto it = m_parked.constFind(key);
    if (it == m_parked.cend())
        return false;
    const Parked parked = it.value();
    m_parked.erase(m_parked.find(key));
    if (!parked.plot)
        return false;
    this->addPlot(parked.plot, parked.title, key);
    return true;
}

void ResultPlotRow::closeAll()
{
    QList<QPointer<QWidget>> all;
    for (const Entry &e : std::as_const(m_entries))
        all << e.plot;
    for (const QPointer<QWidget> &p : std::as_const(all))
        if (p)
            this->closePlot(p);
    for (const QString &key : m_parked.keys())
        this->dropParked(key);
}

void ResultPlotRow::detach(QWidget *plot)
{
    Entry *e = find(plot);
    if (!e || e->window)
        return;
    const QSize size = plot->size();
    const int tab = m_tabs->indexOf(plot);
    if (tab >= 0)
        m_tabs->removeTab(tab);
    QPointer<QWidget> keep(plot);
    auto *win = new FloatingPlotWindow(m_floatParent, e->title, [this, keep]() {
        if (keep)
            this->dock(keep);
    });
    win->body()->addWidget(plot);
    win->resize(std::max(640, size.width()), std::max(380, size.height() + 30));
    if (!m_floatGeometry.isEmpty())
        win->restoreGeometry(m_floatGeometry);
    e->window = win;
    plot->show();
    win->show();
    win->raise();
    this->syncChrome();
}

void ResultPlotRow::dock(QWidget *plot)
{
    Entry *e = find(plot);
    if (!e || !e->window)
        return;
    const QPointer<QWidget> window = e->window;
    m_floatGeometry = window->saveGeometry();
    e->window = nullptr;
    // Reparenting into the tab takes it out of the window first, so deleting the window
    // does not delete the plot.
    const int index = m_tabs->addTab(plot, e->title);
    m_tabs->setCurrentIndex(index);
    plot->show();
    if (window) {
        window->hide();
        window->deleteLater();
    }
    this->syncChrome();
}

void ResultPlotRow::purge()
{
    bool changed = false;
    for (int i = m_entries.size() - 1; i >= 0; --i) {
        if (m_entries.at(i).plot)
            continue;
        if (m_entries.at(i).window)
            m_entries.at(i).window->deleteLater();
        m_entries.removeAt(i);
        changed = true;
    }
    if (changed) {
        this->syncChrome();
        emit countChanged(count());
    }
}

void ResultPlotRow::syncChrome()
{
    if (!m_frame || !m_tabs)
        return;
    const bool wasHidden = m_frame->isHidden();
    const bool show = m_tabs->count() > 0;
    m_frame->setVisible(show);
    if (m_detachBtn)
        m_detachBtn->setEnabled(show);
    if (show)
        this->updateMinimumHeight();
    if (show && wasHidden) {
        // The splitter is laid out a moment later when the row has just been shown.
        QTimer::singleShot(0, this, [this]() { this->applyHeight(); });
    }
}

void ResultPlotRow::updateMinimumHeight(bool onlyIfChanged)
{
    if (!m_frame || !m_tabs || !m_header)
        return;
    // The common floor, or the tab's own: the row's bar, the tab strip and the margins around
    // them, plus the least the plot widget says it can be drawn in (its controls and a readable
    // plot). Only the tab on show counts, so closing a tall one lets the row shrink again.
    int need = sr::kMinRowHeight;
    if (const QWidget *page = m_tabs->currentWidget()) {
        const int chrome = m_header->sizeHint().height() + m_tabs->tabBar()->sizeHint().height()
                + 6;
        need = std::max(need, chrome + page->minimumSizeHint().height());
    }
    if (need == m_minHeight && onlyIfChanged)
        return;
    if (need != m_minHeight) {
        m_minHeight = need;
        m_frame->setMinimumHeight(need);
    }
    this->applyHeight();
}

void ResultPlotRow::applyHeight()
{
    if (!m_outer || !m_frame || m_frame->isHidden() || m_applyingHeight)
        return;
    const QList<int> sz = m_outer->sizes();
    if (sz.size() != 2)
        return;
    const int total = sz[0] + sz[1];
    const int height = sr::rowHeightFor(total, m_fraction, m_minHeight);
    if (height <= 0 || height == sz[1])
        return;
    m_applyingHeight = true;
    m_outer->setSizes({ total - height, height });
    m_applyingHeight = false;
}

bool ResultPlotRow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_outer.data() && event->type() == QEvent::Resize) {
        QTimer::singleShot(0, this, [this]() { this->applyHeight(); });
    } else if (event->type() == QEvent::LayoutRequest && m_tabs
               && watched == m_tabs->currentWidget()) {
        // The page's own controls changed what it needs: the row follows (a no-op when the
        // number is the same, so the height the user chose is left alone).
        QTimer::singleShot(0, this, [this]() { this->updateMinimumHeight(/*onlyIfChanged=*/true); });
    } else if (m_tabs && watched == m_tabs->tabBar() && event->type() == QEvent::MouseButtonDblClick) {
        auto *me = static_cast<QMouseEvent *>(event);
        const int i = m_tabs->tabBar()->tabAt(me->pos());
        // A double-click on a tab's close button is two clicks on it, not a pop-out.
        const QWidget *closeButton = i >= 0 ? m_tabs->tabBar()->tabButton(i, QTabBar::RightSide)
                                            : nullptr;
        if (i >= 0 && !(closeButton && closeButton->geometry().contains(me->pos()))) {
            if (QWidget *plot = m_tabs->widget(i)) {
                QTimer::singleShot(0, this, [this, plot = QPointer<QWidget>(plot)]() {
                    if (plot)
                        this->detach(plot);
                });
                return true;
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

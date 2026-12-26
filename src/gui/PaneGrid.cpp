#include "PaneGrid.h"

#include "FoldSlot.h"
#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QSplitter>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

PaneGrid::PaneGrid(QSplitter *mainSplitter, QWidget *window, QObject *parent)
    : QObject(parent)
    , m_main(mainSplitter)
    , m_window(window)
{
}

PaneGrid::~PaneGrid()
{
    if (m_pressActivates)
        qApp->removeEventFilter(this);
}

namespace {

/// A pane's title: it gives way last, eliding (whole in the tooltip) rather than being cut.
class PaneTitleButton : public QToolButton
{
public:
    explicit PaneTitleButton(QWidget *parent) : QToolButton(parent)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    QSize minimumSizeHint() const override
    {
        const QSize full = sizeHint();
        return { std::min(full.width(), fontMetrics().horizontalAdvance(u"Mmm\u2026"_s)),
                 full.height() };
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionToolButton option;
        initStyleOption(&option);
        const int full = sizeHint().width();
        if (width() < full) {
            const int textRoom = width() - (full - fontMetrics().horizontalAdvance(option.text));
            option.text = fontMetrics().elidedText(option.text, Qt::ElideRight,
                                                   std::max(0, textRoom));
        }
        painter.drawComplexControl(QStyle::CC_ToolButton, option);
    }

    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::ToolTip && width() < sizeHint().width()) {
            const QString tip = toolTip().isEmpty() ? text() : text() + u'\n' + toolTip();
            QToolTip::showText(static_cast<QHelpEvent *>(e)->globalPos(), tip, this);
            return true;
        }
        return QToolButton::event(e);
    }
};

/// The width a header row needs with the slots of @p folded folded; @p tight counts the
/// title at what it can be elided to, and @p leftOut (the folded qualifier) at nothing.
int headerRowWidth(const QLayout *row, const QList<FoldSlot *> &folded, bool tight,
                   const QWidget *leftOut)
{
    int width = 0;
    int widgets = 0;
    for (int i = 0; i < row->count(); ++i) {
        QLayoutItem *item = row->itemAt(i);
        QWidget *w = item->widget();
        if (!w) {
            if (item->spacerItem())
                width += item->spacerItem()->sizeHint().width();
            continue;
        }
        int wanted = 0;
        if (auto *slot = dynamic_cast<FoldSlot *>(w)) {
            if (slot->contentHidden() || (folded.contains(slot) && !slot->dropDown()))
                continue;
            wanted = folded.contains(slot) ? slot->dropDown()->sizeHint().width()
                                           : FoldSlot::naturalWidth(slot->content());
        } else if (w->isHidden() && w->testAttribute(Qt::WA_WState_ExplicitShowHide)) {
            continue;
        } else if (w->layout()) {
            wanted = headerRowWidth(w->layout(), folded, tight, leftOut);
        } else if (w == leftOut) {
            wanted = 0;
        } else if (tight && dynamic_cast<PaneTitleButton *>(w)) {
            wanted = w->minimumSizeHint().width();
        } else if (qobject_cast<QLabel *>(w)) {
            wanted = w->sizeHint().width();   // whole, also while it is collapsed
        } else {
            wanted = FoldSlot::naturalWidth(w);
        }
        width += std::max(0, wanted);
        ++widgets;
    }
    const QMargins m = row->contentsMargins();
    return m.left() + m.right() + width + std::max(0, widgets - 1) * std::max(0, row->spacing());
}

/// Folds a pane header as it narrows, so that no word in it is cut: the qualifier goes
/// first, then a segmented toggle (Auto / Local / Remote) becomes a drop-down. The qualifier
/// is collapsed to no width rather than hidden: Qt passes a hidden label's new text to nobody.
class HeaderFit : public QObject
{
public:
    HeaderFit(QWidget *header, QLabel *qualifier)
        : QObject(header), m_header(header), m_qualifier(qualifier)
    {
        header->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest
            || event->type() == QEvent::Show)
            fit();
        return false;
    }

private:
    void fit()
    {
        const QLayout *row = m_header->layout();
        if (!row || m_fitting)
            return;
        m_fitting = true;
        QList<FoldSlot *> foldSlots;
        const QList<QWidget *> children = m_header->findChildren<QWidget *>();
        for (QWidget *child : children)
            if (auto *slot = dynamic_cast<FoldSlot *>(child)) {
                // One the window has taken out of the row stays as the window left it.
                const QLayout *host = slot->parentWidget()->layout();
                if (host && host->indexOf(slot) >= 0)
                    foldSlots.append(slot);
            }
        QList<FoldSlot *> folded;
        const QWidget *leftOut = nullptr;
        const auto fits = [&]() {
            return headerRowWidth(row, folded, false, leftOut) <= m_header->width();
        };
        if (!fits() && m_qualifier->sizeHint().width() > 0)
            leftOut = m_qualifier;
        for (FoldSlot *slot : std::as_const(foldSlots)) {
            if (fits())
                break;
            if (slot->canFold())
                folded.append(slot);
        }
        for (FoldSlot *slot : std::as_const(foldSlots))
            if (folded.contains(slot) != slot->isFolded())
                slot->setFolded(folded.contains(slot));
        m_qualifier->setMaximumWidth(leftOut ? 0 : QWIDGETSIZE_MAX);
        m_header->setToolTip(leftOut ? m_qualifier->text() : QString());
        // In a layout, the pane may get as narrow as the folded header and no narrower; a
        // header placed by hand (the image window's panels) keeps the size it is given.
        const QWidget *parent = m_header->parentWidget();
        if (parent && parent->layout() && parent->layout()->indexOf(m_header) >= 0) {
            QList<FoldSlot *> all;
            for (FoldSlot *slot : std::as_const(foldSlots))
                if (slot->canFold())
                    all.append(slot);
            const int least = headerRowWidth(row, all, true, m_qualifier);
            if (m_header->minimumWidth() != least)
                m_header->setMinimumWidth(least);
        }
        m_fitting = false;
    }

    QWidget *m_header;
    QLabel *m_qualifier;
    bool m_fitting{ false };
};

}   // namespace

QWidget *PaneGrid::foldable(QWidget *content)
{
    return new FoldSlot(content, []() {}, nullptr);
}

PaneGrid::HeaderParts PaneGrid::makeHeader(QWidget *parent, bool withDetach)
{
    const QLatin1StringView fg(VisivoTheme::kOnSurface());
    const QLatin1StringView fgMuted(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView pri(VisivoTheme::kPrimary());

    HeaderParts out;
    auto *hdr = new QWidget(parent);
    hdr->setObjectName(u"paneHeader"_s);
    hdr->setFixedHeight(kHeaderHeight);
    auto *h = new QHBoxLayout(hdr);
    h->setContentsMargins(10, 0, 6, 0);
    h->setSpacing(8);

    auto *dot = new QLabel(u"●"_s, hdr);
    dot->setStyleSheet(QStringLiteral("font-size:9px; color:%1;").arg(pri));
    h->addWidget(dot);

    auto *title = new PaneTitleButton(hdr);   // plain text at 1 pane, dropdown at more
    title->setToolButtonStyle(Qt::ToolButtonTextOnly);
    title->setPopupMode(QToolButton::InstantPopup);
    title->setCursor(Qt::PointingHandCursor);
    title->setStyleSheet(QStringLiteral(
            "QToolButton{background:transparent;border:none;color:%1;font-family:'Lato';"
            "font-size:11px;font-weight:700;} QToolButton::menu-indicator{image:none;}")
                                 .arg(fg));
    h->addWidget(title);

    auto *qual = new QLabel(QString(), hdr);
    qual->setStyleSheet(QStringLiteral("color:%1; font-family:'JetBrains Mono','SF Mono',"
                                       "monospace; font-size:10px;").arg(fgMuted));
    h->addWidget(qual);

    // Per-view control slot (the view's own buttons get re-hosted here).
    auto *ctrlHost = new QWidget(hdr);
    auto *ctrl = new QHBoxLayout(ctrlHost);
    ctrl->setContentsMargins(0, 0, 0, 0);
    ctrl->setSpacing(6);
    h->addWidget(ctrlHost);

    h->addStretch(1);

    const QString buttonStyle = QStringLiteral("QToolButton{background:transparent;border:none;"
                                               "color:%1;font-size:13px;}QToolButton:hover{color:%2;}")
                                        .arg(fgMuted, pri);
    auto *maxBtn = new QToolButton(hdr);
    maxBtn->setText(u"⤢"_s);
    maxBtn->setCursor(Qt::PointingHandCursor);
    maxBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    maxBtn->setToolTip(u"Maximize pane"_s);
    maxBtn->setStyleSheet(buttonStyle);
    h->addWidget(maxBtn);

    QToolButton *detachBtn = nullptr;
    if (withDetach) {
        detachBtn = new QToolButton(hdr);
        detachBtn->setText(u"⤴"_s);
        detachBtn->setCursor(Qt::PointingHandCursor);
        detachBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        detachBtn->setToolTip(u"Pop out to a window"_s);
        detachBtn->setStyleSheet(buttonStyle);
        h->addWidget(detachBtn);
    }

    new HeaderFit(hdr, qual);
    out.header = hdr;
    out.dot = dot;
    out.titleBtn = title;
    out.qualifier = qual;
    out.controls = ctrl;
    out.maxBtn = maxBtn;
    out.detachBtn = detachBtn;
    return out;
}

void PaneGrid::build(bool installColumns)
{
    if (!m_main || m_slots[0].frame)
        return;

    for (int i = 0; i < visivo::panes::kSlots; ++i) {
        auto *frame = new QFrame();
        frame->setObjectName(u"paneFrame"_s);
        auto *v = new QVBoxLayout(frame);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);

        const HeaderParts parts = makeHeader(frame);
        // The window decides what a maximise means for its views.
        QObject::connect(parts.maxBtn, &QToolButton::clicked, this,
                         [this, i]() { emit maximiseToggled(i); });
        // Pop-out: detach this pane into its own window (for a second screen). Re-attach with
        // the same button, the window close, or the placeholder's Bring back.
        QObject::connect(parts.detachBtn, &QToolButton::clicked, this, [this, i]() {
            if (isDetached(i))
                dock(i);
            else
                detach(i);
        });
        v->addWidget(parts.header);

        auto *viewHost = new QWidget(frame);
        auto *vhl = new QHBoxLayout(viewHost);
        vhl->setContentsMargins(0, 0, 0, 0);
        vhl->setSpacing(0);
        v->addWidget(viewHost, 1);

        parts.header->installEventFilter(this);

        Slot &s = m_slots[i];
        s.frame = frame;
        s.header = parts.header;
        s.dot = parts.dot;
        s.titleBtn = parts.titleBtn;
        s.qualifier = parts.qualifier;
        s.viewHost = viewHost;
        s.viewHostLayout = vhl;
        s.controls = parts.controls;
        s.maxBtn = parts.maxBtn;
        s.detachBtn = parts.detachBtn;
    }

    if (installColumns)
        this->installColumns();
}

void PaneGrid::installColumns()
{
    if (!m_main || m_left || !m_slots[0].frame)
        return;
    // Nested columns: left = slot0/slot2, right = slot1/slot3.
    m_left = new QSplitter(Qt::Vertical);
    m_left->setChildrenCollapsible(false);
    m_left->addWidget(m_slots[0].frame);
    m_left->addWidget(m_slots[2].frame);
    m_left->setStretchFactor(0, 1);
    m_left->setStretchFactor(1, 1);
    m_right = new QSplitter(Qt::Vertical);
    m_right->setChildrenCollapsible(false);
    m_right->addWidget(m_slots[1].frame);
    m_right->addWidget(m_slots[3].frame);
    m_right->setStretchFactor(0, 1);
    m_right->setStretchFactor(1, 1);
    m_main->addWidget(m_left);
    m_main->addWidget(m_right);
    m_main->setStretchFactor(0, 1);
    m_main->setStretchFactor(1, 1);
}

void PaneGrid::buildRow(QSplitter *outer)
{
    if (!outer || m_row.frame)
        return;
    auto *frame = new QFrame();
    frame->setObjectName(u"paneFrame"_s);
    auto *v = new QVBoxLayout(frame);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    const HeaderParts parts = makeHeader(frame, /*withDetach=*/true);
    QObject::connect(parts.maxBtn, &QToolButton::clicked, this, [this]() { emit rowMaximiseToggled(); });
    // The same pop-out as a pane's (#1025): to a window, and back with the same button.
    QObject::connect(parts.detachBtn, &QToolButton::clicked, this, [this]() {
        if (rowDetached())
            dockRow();
        else
            detachRow();
    });
    // A row is shut with its own button: it has no slot to be emptied from.
    auto *close = new QToolButton(parts.header);
    close->setText(u"✕"_s);
    close->setCursor(Qt::PointingHandCursor);
    close->setToolButtonStyle(Qt::ToolButtonTextOnly);
    close->setToolTip(u"Close the spectrum row (the spectra stay in Session Data)"_s);
    close->setStyleSheet(parts.maxBtn->styleSheet());
    parts.header->layout()->addWidget(close);
    QObject::connect(close, &QToolButton::clicked, this, [this]() { emit rowCloseRequested(); });
    v->addWidget(parts.header);

    auto *viewHost = new QWidget(frame);
    auto *vhl = new QHBoxLayout(viewHost);
    vhl->setContentsMargins(0, 0, 0, 0);
    vhl->setSpacing(0);
    v->addWidget(viewHost, 1);
    parts.header->installEventFilter(this);

    m_row.frame = frame;
    m_row.header = parts.header;
    m_row.dot = parts.dot;
    m_row.titleBtn = parts.titleBtn;
    m_row.qualifier = parts.qualifier;
    m_row.viewHost = viewHost;
    m_row.viewHostLayout = vhl;
    m_row.controls = parts.controls;
    m_row.maxBtn = parts.maxBtn;
    m_row.detachBtn = parts.detachBtn;
    m_rowClose = close;
    m_rowOuter = outer;

    outer->addWidget(frame);
    // The row does not stretch with the window (the panes take the difference); the window
    // re-applies the share the user left it at.
    outer->setStretchFactor(outer->indexOf(frame), 0);
    outer->setCollapsible(outer->indexOf(frame), false);
    frame->hide();
    styleRow(false);
}

void PaneGrid::setRowVisible(bool visible)
{
    if (!m_row.frame)
        return;
    if (!visible) {
        // A row that is shut is shut where it belongs: out of its window first.
        dockRow();
        if (m_state.rowMaximised)
            setRowMaximised(false);
    }
    m_row.frame->setVisible(visible);
}

void PaneGrid::styleRow(bool active)
{
    styleChrome(m_row.frame, m_row.dot, m_row.header, active);
}

void PaneGrid::setRowMaximised(bool on)
{
    if (!m_row.frame || on == m_state.rowMaximised || (on && !m_state.canMaximiseRow()))
        return;
    m_state.rowMaximised = on;
    if (m_main)
        m_main->setVisible(!on);
    if (m_row.maxBtn) {
        m_row.maxBtn->setText(on ? u"⤡"_s : u"⤢"_s);
        m_row.maxBtn->setToolTip(on ? u"Restore layout"_s : u"Maximize pane"_s);
    }
}

void PaneGrid::addHeaderWidget(int slot, QWidget *w)
{
    if (slot < 0 || slot >= visivo::panes::kSlots || !w || !m_slots[slot].header)
        return;
    auto *h = qobject_cast<QHBoxLayout *>(m_slots[slot].header->layout());
    if (!h)
        return;
    const int at = m_slots[slot].maxBtn ? h->indexOf(m_slots[slot].maxBtn) : -1;
    w->setParent(m_slots[slot].header);
    h->insertWidget(at >= 0 ? at : h->count(), w);
}

QWidget *PaneGrid::makeDetachPlaceholder(const QString &titleText, std::function<void()> bringBack)
{
    // Occupies the grid slot while the pane lives in its own window — SAME chrome as a pane
    // (paneFrame border + dark body + a header bar with the title) so it reads as the
    // slot's own cell, not naked text. The caller copies the frame's size behaviour so
    // the splitter never re-flows.
    const QLatin1StringView ink(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView fg(VisivoTheme::kOnSurface());
    auto *ph = new QFrame();
    ph->setObjectName(u"paneFrame"_s);
    ph->setStyleSheet(u"QFrame#paneFrame{border:1px solid #1E2427;}"_s);
    auto *v = new QVBoxLayout(ph);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);

    // Header bar (matches a pane header's height + dot + title).
    auto *hdr = new QWidget(ph);
    hdr->setObjectName(u"paneHeader"_s);
    hdr->setFixedHeight(kHeaderHeight);
    auto *h = new QHBoxLayout(hdr);
    h->setContentsMargins(10, 0, 6, 0);
    h->setSpacing(8);
    auto *dot = new QLabel(u"○"_s, hdr);
    dot->setStyleSheet(u"font-size:9px; color:#3A4247;"_s);
    h->addWidget(dot);
    auto *title = new QLabel(titleText + u" · detached"_s, hdr);
    title->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;"
                                        "font-weight:700;").arg(fg));
    h->addWidget(title);
    h->addStretch(1);
    v->addWidget(hdr);

    // Body: dark canvas + centred Bring back.
    auto *body = new QWidget(ph);
    body->setStyleSheet(u"background:#000004;"_s);
    auto *bv = new QVBoxLayout(body);
    bv->addStretch(1);
    auto *sub = new QLabel(u"Open in its own window"_s, body);
    sub->setAlignment(Qt::AlignCenter);
    sub->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;").arg(ink));
    bv->addWidget(sub);
    auto *row = new QHBoxLayout();
    row->addStretch(1);
    auto *btn = new QPushButton(u"Bring back"_s, body);
    btn->setCursor(Qt::PointingHandCursor);
    QObject::connect(btn, &QPushButton::clicked, this, [bringBack]() { bringBack(); });
    row->addWidget(btn);
    row->addStretch(1);
    bv->addSpacing(8);
    bv->addLayout(row);
    bv->addStretch(1);
    v->addWidget(body, 1);
    return ph;
}

bool PaneGrid::detachFrame(Slot &s, QSplitter *col, QSplitter *also, const QString &placeholderTitle,
                           const QString &windowTitle, const QString &objectName,
                           std::function<void()> bringBack)
{
    if (!s.frame || !col)
        return false;
    const int idx = col->indexOf(s.frame);
    if (idx < 0)
        return false;

    const QSize inGrid = s.frame->size();   // before it leaves its cell
    // Snapshot BOTH splitters' pixel sizes — QSplitter re-negotiates when a widget is
    // swapped, so re-apply them right after the swap.
    const QList<int> colSizes = col->sizes();
    const QList<int> alsoSizes = also ? also->sizes() : QList<int>{};

    // The placeholder must occupy EXACTLY the frame's cell: same sizePolicy + minimumSize +
    // stretch so the splitter gives it the frame's extent, nothing more.
    QWidget *ph = makeDetachPlaceholder(placeholderTitle, std::move(bringBack));
    ph->setSizePolicy(s.frame->sizePolicy());
    ph->setMinimumSize(s.frame->minimumSize());
    ph->setMaximumSize(s.frame->maximumSize());
    s.placeholder = ph;
    const int stretch = (&s == &m_row) ? 0 : 1;   // the row does not stretch, the panes do
    QWidget *taken = col->replaceWidget(idx, ph);   // == s.frame
    col->setStretchFactor(idx, stretch);
    col->setCollapsible(idx, false);
    if (col->count() == colSizes.size())
        col->setSizes(colSizes);
    if (also && !alsoSizes.isEmpty() && also->count() == alsoSizes.size())
        also->setSizes(alsoSizes);

    // The frame (header + view, WITH its active border) moves to a bare top-level window —
    // no toolbar, no menu; the docks stay in the main window. A child of the owner window
    // (Qt::Window), so it is destroyed with it (no orphan on close).
    auto *win = new QWidget(m_window, Qt::Window);
    win->setObjectName(objectName);
    win->setWindowTitle(windowTitle);
    win->setAttribute(Qt::WA_DeleteOnClose, false);
    auto *wl = new QVBoxLayout(win);
    wl->setContentsMargins(0, 0, 0, 0);
    if (taken)
        wl->addWidget(taken);
    if (s.frame)
        s.frame->show();
    s.detachedWindow = win;
    win->installEventFilter(this);   // Close → dock
    const QScreen *screen = m_window ? m_window->screen() : nullptr;
    win->resize(visivo::panes::popOutSize(inGrid, screen ? screen->availableGeometry().size() : QSize()));
    // Reopen where the user last left this window (session memory).
    if (!s.detachedGeometry.isEmpty())
        win->restoreGeometry(s.detachedGeometry);
    win->show();
    win->raise();

    if (s.detachBtn) {
        s.detachBtn->setText(u"⤵"_s);
        s.detachBtn->setToolTip(u"Dock back into the grid"_s);
    }
    return true;
}

void PaneGrid::dockFrame(Slot &s, QSplitter *col, QSplitter *also)
{
    // Snapshot both splitters' sizes so the dock is pixel-identical to before the detach.
    const QList<int> colSizes = col->sizes();
    const QList<int> alsoSizes = also ? also->sizes() : QList<int>{};
    const int idx = s.placeholder ? col->indexOf(s.placeholder) : -1;
    if (s.frame && idx >= 0) {
        const int stretch = (&s == &m_row) ? 0 : 1;   // the row does not stretch, the panes do
        QWidget *oldPh = col->replaceWidget(idx, s.frame);
        col->setStretchFactor(idx, stretch);
        col->setCollapsible(idx, false);
        if (oldPh)
            oldPh->deleteLater();
        s.placeholder = nullptr;
    } else if (s.frame) {
        col->addWidget(s.frame);   // fallback: append
        if (s.placeholder) {
            s.placeholder->setParent(nullptr);
            s.placeholder->deleteLater();
            s.placeholder = nullptr;
        }
    }
    if (col->count() == colSizes.size())
        col->setSizes(colSizes);
    if (also && !alsoSizes.isEmpty() && also->count() == alsoSizes.size())
        also->setSizes(alsoSizes);
    QWidget *win = s.detachedWindow;
    s.detachedWindow = nullptr;   // null BEFORE deleting → dock is idempotent
    if (win) {
        s.detachedGeometry = win->saveGeometry();   // remember for a re-detach
        win->removeEventFilter(this);
        win->hide();
        win->deleteLater();
    }
    if (s.detachBtn) {
        s.detachBtn->setText(u"⤴"_s);
        s.detachBtn->setToolTip(u"Pop out to a window"_s);
    }
}

bool PaneGrid::detach(int slot)
{
    // Refused while out already, and while maximised: maximise + detach don't compose.
    if (!m_state.canDetach(slot) || !m_slots[slot].frame)
        return false;
    const QString name = m_title ? m_title(slot) : QStringLiteral("Pane %1").arg(slot + 1);
    if (!detachFrame(m_slots[slot], columnOf(slot), m_main, QStringLiteral("Pane %1").arg(slot + 1), name,
                     u"detachedPane"_s, [this, slot]() { dock(slot); }))
        return false;
    m_state.detach(slot);
    emit paneDetached(slot);
    return true;
}

bool PaneGrid::dock(int slot)
{
    if (!m_state.isDetached(slot))
        return false;
    QSplitter *col = columnOf(slot);
    if (!col)
        return false;
    dockFrame(m_slots[slot], col, m_main);
    m_state.dock(slot);
    emit paneDocked(slot);
    return true;
}

bool PaneGrid::detachRow()
{
    if (!m_state.canDetachRow() || !m_row.frame || !m_rowOuter || m_row.frame->isHidden())
        return false;   // a shut row has nothing to pop out
    // The row is never one of the slots: its container is the outer splitter alone.
    if (!detachFrame(m_row, m_rowOuter, nullptr, m_rowTitle, m_rowTitle, u"detachedRow"_s,
                     [this]() { dockRow(); }))
        return false;
    m_state.detachRow();
    // Maximising a row that is in a window has nothing to fill.
    if (m_row.maxBtn)
        m_row.maxBtn->setEnabled(false);
    emit rowDetachedChanged(true);
    return true;
}

bool PaneGrid::dockRow()
{
    if (!m_state.rowDetached || !m_rowOuter)
        return false;
    dockFrame(m_row, m_rowOuter, nullptr);
    m_state.dockRow();
    if (m_row.maxBtn)
        m_row.maxBtn->setEnabled(true);
    emit rowDetachedChanged(false);
    return true;
}

void PaneGrid::showOnly(int slot)
{
    if (slot < 0 || slot >= visivo::panes::kSlots || !m_slots[slot].frame || !m_left || !m_right)
        return;
    // Show ONLY this slot's frame + its column; the sibling column collapses so the
    // QSplitter gives the survivor the full width, and hiding the sibling frame gives
    // it the full height. No view is parked or re-rendered — pure visibility toggle.
    for (int i = 0; i < visivo::panes::kSlots; ++i)
        if (m_slots[i].frame)
            m_slots[i].frame->setVisible(i == slot);
    const bool inLeft = visivo::panes::inLeftColumn(slot);
    m_left->setVisible(inLeft);
    m_right->setVisible(!inLeft);
    if (m_slots[slot].maxBtn) {
        m_slots[slot].maxBtn->setText(u"⤡"_s);
        m_slots[slot].maxBtn->setToolTip(u"Restore layout"_s);
    }
    m_state.maximise();
}

void PaneGrid::resetMaximiseButtons()
{
    for (auto &s : m_slots)
        if (s.maxBtn) {
            s.maxBtn->setText(u"⤢"_s);
            s.maxBtn->setToolTip(u"Maximize pane"_s);
        }
    m_state.restore();
}

void PaneGrid::applyVisibility(const std::array<bool, visivo::panes::kSlots> &visible)
{
    for (int i = 0; i < visivo::panes::kSlots; ++i)
        if (m_slots[i].frame)
            m_slots[i].frame->setVisible(visible[i]);
    if (m_left)
        m_left->setVisible(visible[0] || visible[2]);
    if (m_right)
        m_right->setVisible(visible[1] || visible[3]);
}

void PaneGrid::equaliseSplits(int panes, bool stacked)
{
    // Equal ratio values suffice; QSplitter scales them to the real pixel extent.
    constexpr int kEq = 1 << 20;
    const QList<int> half{ kEq, kEq };
    if (panes == 4) {
        if (m_main)
            m_main->setSizes(half);
        if (m_left)
            m_left->setSizes(half);
        if (m_right)
            m_right->setSizes(half);
    } else if (panes == 2) {
        if (stacked) {
            if (m_left)
                m_left->setSizes(half);
        } else if (m_main) {
            m_main->setSizes(half);
        }
    }
}

void PaneGrid::styleChrome(QFrame *frame, QLabel *dot, QWidget *header, bool active, bool armed,
                           const QColor &headerBase)
{
    // The active-pane distinction must be VISIBLE: brand-blue border + a filled dot; every
    // other pane gets a near-flush border and a dim dot, so "controls act here" reads
    // straight off the pane.
    static constexpr QLatin1StringView kInactiveBorder("#1E2427");
    static constexpr QLatin1StringView kInactiveDot("#3A4247");
    const QLatin1StringView pri(VisivoTheme::kPrimary());
    const QLatin1StringView warn(VisivoTheme::kWarning());
    // The frame's border and padding together are 2 px in every state (the armed border is 2 px
    // thick, the others 1 px + 1 px of padding), and the frames' layouts add no margin of their
    // own: the content keeps the 2 px inset it had beside a 1 px border and a 1 px margin, and
    // arming a tool never moves or resizes what the frame holds (#980).
    if (frame)
        frame->setStyleSheet(
                armed ? QStringLiteral("QFrame#paneFrame { border: 2px solid %1; padding: 0px; }").arg(warn)
                      : QStringLiteral("QFrame#paneFrame { border: 1px solid %1; padding: 1px; }")
                                .arg(active ? pri : kInactiveBorder));
    if (dot)
        dot->setStyleSheet(
                QStringLiteral("font-size:9px; color:%1;").arg(active ? pri : kInactiveDot));
    // The active pane's header row carries an 8% primary wash.
    if (!header)
        return;
    if (headerBase.isValid()) {
        // Over something that is not the window's background: the wash is mixed in, so the
        // header stays opaque.
        QColor fill = headerBase;
        if (active) {
            const QColor wash(4, 138, 191);
            fill = QColor::fromRgbF(fill.redF() * 0.92 + wash.redF() * 0.08,
                                    fill.greenF() * 0.92 + wash.greenF() * 0.08,
                                    fill.blueF() * 0.92 + wash.blueF() * 0.08);
        }
        header->setStyleSheet(
                QStringLiteral("QWidget#paneHeader { background: %1; }").arg(fill.name()));
        return;
    }
    header->setStyleSheet(
            active ? QStringLiteral("QWidget#paneHeader { background: rgba(4,138,191,0.08); }")
                   : QStringLiteral("QWidget#paneHeader { background: transparent; }"));
}

void PaneGrid::styleSlot(int slot, bool active, bool armed)
{
    if (slot < 0 || slot >= visivo::panes::kSlots)
        return;
    const Slot &s = m_slots[slot];
    styleChrome(s.frame, s.dot, s.header, active, armed);
}

void PaneGrid::setPressActivates(bool on)
{
    if (on == m_pressActivates)
        return;
    m_pressActivates = on;
    if (on)
        qApp->installEventFilter(this);
    else
        qApp->removeEventFilter(this);
}

bool PaneGrid::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type et = event->type();
    if (m_pressActivates && et == QEvent::MouseButtonPress && watched->isWidgetType()) {
        const auto *w = static_cast<const QWidget *>(watched);
        for (int i = 0; i < visivo::panes::kSlots; ++i)
            if (m_slots[i].frame && m_slots[i].frame->isAncestorOf(w)) {
                emit headerPressed(i);
                break;
            }
        return false;
    }
    // Closing a popped-out window docks the pane into its grid slot (never destroys it).
    if (et == QEvent::Close) {
        for (int i = 0; i < visivo::panes::kSlots; ++i)
            if (m_slots[i].detachedWindow && watched == m_slots[i].detachedWindow) {
                dock(i);
                return true;   // handled: the frame was reparented out first
            }
    }
    if (et == QEvent::Close && m_row.detachedWindow && watched == m_row.detachedWindow) {
        dockRow();
        return true;
    }
    if (et == QEvent::MouseButtonPress && m_row.header && watched == m_row.header) {
        emit rowPressed();
        return QObject::eventFilter(watched, event);
    }
    if (et == QEvent::MouseButtonPress && !m_pressActivates) {
        for (int i = 0; i < visivo::panes::kSlots; ++i)
            if (m_slots[i].header && watched == m_slots[i].header) {
                emit headerPressed(i);
                break;
            }
    }
    // Double-click a pane header toggles pop-out.
    if (et == QEvent::MouseButtonDblClick) {
        if (m_row.header && watched == m_row.header) {
            if (rowDetached())
                dockRow();
            else
                detachRow();
            return true;
        }
        for (int i = 0; i < visivo::panes::kSlots; ++i)
            if (m_slots[i].header && watched == m_slots[i].header) {
                if (isDetached(i))
                    dock(i);
                else
                    detach(i);
                return true;
            }
    }
    return QObject::eventFilter(watched, event);
}

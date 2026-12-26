#include "PaneToolbar.h"

#include "PaneLayoutModel.h"
#include "theme/SegmentedToggle.h"
#include "theme/VisivoTheme.h"

#include <QAbstractButton>
#include <QAction>
#include <QColor>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>

#include <functional>

using namespace Qt::StringLiterals;

namespace {
/// What a control takes in the strip: a set minimum (the cube's cursor readout), nothing
/// for a text that may be elided away, else its own size.
int naturalWidth(const QWidget *w)
{
    int width = w->minimumWidth();
    if (width <= 0)
        width = w->minimumSizeHint().width() == 0 ? 0 : w->sizeHint().width();
    return std::min(width, w->maximumWidth());
}

// A disabled chip or button fades towards the background in either theme (the
// dark-only greys read as more prominent than the enabled text on a light toolbar).
QString disabledText()
{
    return QString::fromLatin1(VisivoTheme::isDark() ? "#3A4247" : "#B4BFCC");
}
QString disabledBorder()
{
    return QString::fromLatin1(VisivoTheme::isDark() ? "#2A3237"
                                                     : VisivoTheme::kOutlineVariant());
}
} // namespace

// One foldable control of the strip. Folding hides a box around the control, never the
// control itself, so what the window showed or hid (the region shapes, Linked) is kept.
class FoldSlot : public QWidget
{
public:
    FoldSlot(QWidget *content, std::function<void()> changed, QWidget *parent)
        : QWidget(parent), m_content(content), m_changed(std::move(changed))
    {
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        m_box = new QWidget(this);
        auto *boxLayout = new QHBoxLayout(m_box);
        boxLayout->setContentsMargins(0, 0, 0, 0);
        boxLayout->addWidget(content);
        layout->addWidget(m_box);
        if (auto *toggle = qobject_cast<SegmentedToggle *>(content))
            addDropDown(toggle, layout);
        content->installEventFilter(this);
        apply();
    }

    QWidget *content() const { return m_content; }
    QToolButton *dropDown() const { return m_dropDown; }
    bool isFolded() const { return m_folded; }
    /// The window's own choice, which folding leaves alone.
    bool contentHidden() const
    {
        return !m_content
                || (m_content->isHidden()
                    && m_content->testAttribute(Qt::WA_WState_ExplicitShowHide));
    }
    /// Only what has another place to go: a menu entry, a drop-down, or a text to leave out.
    bool canFold() const
    {
        if (contentHidden() || naturalWidth(m_content) <= 0)
            return false;
        if (m_dropDown)
            return naturalWidth(m_content) > m_dropDown->sizeHint().width();
        return qobject_cast<QAbstractButton *>(m_content.data())
                || qobject_cast<QLabel *>(m_content.data());
    }

    void setFolded(bool folded)
    {
        m_folded = folded;
        apply();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_content
            && (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)) {
            apply();
            m_changed();
        }
        return false;
    }

private:
    void addDropDown(SegmentedToggle *toggle, QHBoxLayout *layout)
    {
        m_dropDown = new QToolButton(this);
        m_dropDown->setPopupMode(QToolButton::InstantPopup);
        m_dropDown->setCursor(Qt::PointingHandCursor);
        // The selected segment's look: what is armed stays on screen when folded.
        m_dropDown->setStyleSheet(QStringLiteral(
                "QToolButton{background:%1;color:%2;border:none;border-radius:4px;"
                "font-size:11px;font-weight:600;padding:3px 8px;}"
                "QToolButton::menu-indicator{image:none;width:0;}")
                                          .arg(QLatin1StringView(VisivoTheme::kPrimary()),
                                               QLatin1StringView(VisivoTheme::kOnPrimary())));
        auto *menu = new QMenu(m_dropDown);
        menu->setToolTipsVisible(true);
        m_dropDown->setMenu(menu);
        QObject::connect(menu, &QMenu::aboutToShow, menu, [menu, toggle]() {
            menu->clear();
            for (QAbstractButton *segment : toggle->buttons()) {
                QAction *a = menu->addAction(segment->text());
                a->setToolTip(segment->toolTip());
                a->setCheckable(true);
                a->setChecked(segment->isChecked());
                a->setEnabled(segment->isEnabled());
                QObject::connect(a, &QAction::triggered, segment, [segment]() { segment->click(); });
            }
        });
        const auto read = [this, toggle]() {
            const QList<QAbstractButton *> segments = toggle->buttons();
            const int i = toggle->currentIndex();
            const bool chosen = i >= 0 && i < segments.size();
            m_dropDown->setText((chosen ? segments[i]->text() + u' ' : QString()) + QChar(0x25BE));
            m_dropDown->setToolTip(chosen ? segments[i]->toolTip() : QString());
            m_changed();
        };
        QObject::connect(toggle, &SegmentedToggle::looksChanged, this, read);
        layout->addWidget(m_dropDown);
        const QList<QAbstractButton *> segments = toggle->buttons();
        const int i = toggle->currentIndex();
        if (i >= 0 && i < segments.size())
            m_dropDown->setText(segments[i]->text() + u' ' + QChar(0x25BE));
        m_dropDown->hide();
    }

    void apply()
    {
        m_box->setVisible(!m_folded);
        if (m_dropDown)
            m_dropDown->setVisible(m_folded);
        setVisible(!contentHidden() && (!m_folded || m_dropDown));
    }

    QPointer<QWidget> m_content;
    std::function<void()> m_changed;
    QWidget *m_box{ nullptr };
    QToolButton *m_dropDown{ nullptr };
    bool m_folded{ false };
};

PaneToolbar::PaneToolbar(QWidget *parent)
    : QWidget(parent)
{
    const QLatin1StringView fgMuted(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView pri(VisivoTheme::kPrimary());

    setObjectName(u"paneToolbar"_s);
    setFixedHeight(30);
    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(8, 0, 8, 0);
    m_layout->setSpacing(8);

    m_countToggle = new SegmentedToggle(this);
    const QColor glyph{ QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()) };
    m_countToggle->addItem(VisivoTheme::renderThemeIcon(u":/icons/pane_1.svg"_s, 14, &glyph),
                           u"One pane"_s);
    m_countToggle->addItem(VisivoTheme::renderThemeIcon(u":/icons/pane_2.svg"_s, 14, &glyph),
                           u"Two panes"_s);
    m_countToggle->addItem(VisivoTheme::renderThemeIcon(u":/icons/pane_4.svg"_s, 14, &glyph),
                           u"Four panes"_s);
    m_countToggle->setCurrentIndex(0);   // spec §3.1 default: 1 pane
    m_countToggle->setMaximumWidth(108);
    connect(m_countToggle, &SegmentedToggle::currentIndexChanged, this,
            [this](int i) { emit paneCountRequested(i == 0 ? 1 : (i == 1 ? 2 : 4)); });
    // A second click on the "2" glyph flips the split direction (an explicit override of
    // the width heuristic, which is the default, not a cage).
    connect(m_countToggle, &SegmentedToggle::segmentClicked, this, [this](int idx) {
        if (idx == 1 && m_panes == 2)
            emit splitFlipRequested();
        // The "1" of a maximised pane is already the segment shown: no index change reports it.
        else if (visivo::panes::clickLeavesMaximise(m_maximised, idx))
            emit paneCountRequested(1);
    });
    m_layout->addWidget(m_countToggle);

    // The View-menu twin of that second click, so the switch can be found without
    // knowing the click exists. Parented to the strip, so it lives as long as it does.
    m_stackAction = new QAction(u"Stack Two Panes"_s, this);
    m_stackAction->setCheckable(true);
    m_stackAction->setToolTip(u"Two panes one above the other instead of side by side. "
                              u"The choice is kept."_s);
    connect(m_stackAction, &QAction::triggered, this, [this]() {
        if (m_panes == 2)
            emit splitFlipRequested();
    });
    setLayoutState(1, false);   // the first tooltip and icon state, as a window will set it

    m_linked = new QToolButton(this);
    m_linked->setText(u" Linked"_s);
    m_linked->setCheckable(true);
    m_linked->setCursor(Qt::PointingHandCursor);
    m_linked->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_linked->setIcon(QIcon(VisivoTheme::renderThemeIcon(u":/icons/rail_viz.svg"_s, 13, &glyph)));
    m_linked->setStyleSheet(
            QStringLiteral("QToolButton{background:transparent;border:1px solid %1;border-radius:5px;"
                           "color:%2;font-size:11px;padding:2px 8px;}"
                           "QToolButton:checked{color:%3;border-color:%3;}"
                           "QToolButton:disabled{color:%2;}")
                    .arg(QLatin1StringView(VisivoTheme::kOutline()), fgMuted, pri));
    m_linkedSlot = makeSlot(m_linked);
    m_layout->addWidget(m_linkedSlot);
    m_layout->addStretch(1);
    m_stretch = m_layout->itemAt(m_layout->count() - 1);
}

FoldSlot *PaneToolbar::makeSlot(QWidget *content)
{
    return new FoldSlot(content, [this]() { refold(); }, this);
}

void PaneToolbar::addWindowWidget(QWidget *w)
{
    if (!w)
        return;
    m_windowSlots.append(makeSlot(w));
    m_layout->insertWidget(1 + m_windowWidgets, m_windowSlots.last());
    ++m_windowWidgets;
    refold();
}

QToolButton *PaneToolbar::addChip(const Chip &chip)
{
    const QLatin1StringView fgMuted(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView pri(VisivoTheme::kPrimary());

    auto *c = new QToolButton(this);
    c->setText(chip.text);
    c->setToolTip(chip.toolTip);
    c->setCheckable(true);
    c->setChecked(chip.checked);
    c->setCursor(Qt::PointingHandCursor);
    c->setToolButtonStyle(Qt::ToolButtonTextOnly);
    // Pill affordance: a bordered chip that clearly reads as a toggle. Off = muted text +
    // faint outline; on = accent text/border + a faint tint; hover brightens the outline;
    // disabled (Linked off / nothing to link) greys out.
    c->setStyleSheet(QStringLiteral(
            "QToolButton{background:transparent;border:1px solid %1;border-radius:4px;"
            "font-family:'JetBrains Mono','SF Mono',monospace;font-size:10px;"
            "padding:1px 6px;color:%2;}"
            "QToolButton:checked{color:%3;border-color:%3;background:rgba(120,170,187,0.14);}"
            "QToolButton:hover:enabled{border-color:%3;}"
            "QToolButton:disabled{color:%4;border-color:%5;background:transparent;}")
                             .arg(QLatin1StringView(VisivoTheme::kOutline()), fgMuted, pri,
                                  disabledText(), disabledBorder()));
    if (chip.onToggled)
        connect(c, &QToolButton::toggled, this, chip.onToggled);
    // After Linked and the chips before it, before the stretch; each chip is followed by
    // a 4 px gap (on top of the layout's own spacing).
    const int at = 2 + m_windowWidgets + m_chipItems;
    m_actionSlots.append(makeSlot(c));
    m_layout->insertWidget(at, m_actionSlots.last());
    m_layout->insertSpacing(at + 1, 4);
    m_chipItems += 2;
    m_chips.append(c);
    refold();
    return c;
}

QToolButton *PaneToolbar::addActionButton(const QString &text, const QString &toolTip,
                                          std::function<void()> onClicked)
{
    const QLatin1StringView fgMuted(VisivoTheme::kOnSurfaceVariant());
    const QLatin1StringView pri(VisivoTheme::kPrimary());

    auto *b = new QToolButton(this);
    b->setText(text);
    b->setToolTip(toolTip);
    b->setCursor(Qt::PointingHandCursor);
    b->setToolButtonStyle(Qt::ToolButtonTextOnly);
    // The chips' outline without their on/off tint: it reads as something to press.
    b->setStyleSheet(QStringLiteral(
            "QToolButton{background:transparent;border:1px solid %1;border-radius:4px;"
            "font-size:10px;padding:1px 6px;color:%2;}"
            "QToolButton:hover:enabled{border-color:%3;color:%3;}"
            "QToolButton:disabled{color:%4;border-color:%5;background:transparent;}")
                             .arg(QLatin1StringView(VisivoTheme::kOutline()), fgMuted, pri,
                                  disabledText(), disabledBorder()));
    if (onClicked)
        connect(b, &QToolButton::clicked, this, [onClicked]() { onClicked(); });
    // After the chips, before the stretch, with the same 4 px gap.
    const int at = 2 + m_windowWidgets + m_chipItems + m_actionItems;
    m_actionSlots.append(makeSlot(b));
    m_layout->insertWidget(at, m_actionSlots.last());
    m_layout->insertSpacing(at + 1, 4);
    m_actionItems += 2;
    refold();
    return b;
}

void PaneToolbar::addActionWidget(QWidget *w)
{
    if (!w)
        return;
    const int at = 2 + m_windowWidgets + m_chipItems + m_actionItems;
    m_actionSlots.append(makeSlot(w));
    m_layout->insertWidget(at, m_actionSlots.last());
    m_layout->insertSpacing(at + 1, 4);
    m_actionItems += 2;
    refold();
}

void PaneToolbar::setReadoutWidget(QWidget *w)
{
    if (!w)
        return;
    m_readoutSlot = makeSlot(w);
    w->show();
    m_layout->addWidget(m_readoutSlot);
    refold();
}

void PaneToolbar::setLayoutState(int panes, bool stacked)
{
    m_maximised = false;
    showLayout(panes, stacked);
}

void PaneToolbar::setMaximised(bool stacked)
{
    m_maximised = true;
    showLayout(visivo::panes::shownCount(m_panes, true), stacked);
}

void PaneToolbar::showLayout(int panes, bool stacked)
{
    m_panes = visivo::panes::normalisedCount(panes);
    m_stacked = stacked;
    const QSignalBlocker block(m_countToggle);
    m_countToggle->setCurrentIndex(m_panes == 1 ? 0 : (m_panes == 2 ? 1 : 2));
    // The "2" glyph shows the split direction (two rows vs two columns) and the tooltip
    // says what a second click does: the switch is otherwise invisible. The direction is
    // the remembered one, so it reads the same at one or four panes.
    const QColor glyph{ QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()) };
    m_countToggle->setItemIcon(
            1, VisivoTheme::renderThemeIcon(
                       stacked ? u":/icons/pane_2_rows.svg"_s : u":/icons/pane_2.svg"_s, 14, &glyph));
    m_countToggle->setItemToolTip(
            1, stacked ? u"Two panes, stacked: click again to put them side by side"_s
                       : u"Two panes, side by side: click again to stack them"_s);
    if (m_stackAction) {
        const QSignalBlocker blockAction(m_stackAction);
        m_stackAction->setChecked(stacked);
        m_stackAction->setEnabled(m_panes == 2);
    }
}

void PaneToolbar::setStackedSource(std::function<bool()> source)
{
    m_stackedSource = std::move(source);
}

QList<FoldSlot *> PaneToolbar::foldOrder() const
{
    QList<FoldSlot *> order;
    for (auto it = m_actionSlots.crbegin(); it != m_actionSlots.crend(); ++it)
        order << *it;
    for (auto it = m_windowSlots.crbegin(); it != m_windowSlots.crend(); ++it)
        order << *it;
    if (m_readoutSlot)
        order << m_readoutSlot;
    order << m_linkedSlot;
    return order;
}

int PaneToolbar::widthWith(const QList<FoldSlot *> &folded) const
{
    int width = 0;
    int widgets = 0;
    bool menu = false;
    for (int i = 0; i < m_layout->count(); ++i) {
        QLayoutItem *item = m_layout->itemAt(i);
        QWidget *w = item->widget();
        if (!w) {
            width += item->spacerItem()->sizeHint().width();
            continue;
        }
        if (w == m_more)
            continue;
        if (w == m_countToggle) {
            width += naturalWidth(w);
        } else {
            auto *slot = static_cast<FoldSlot *>(w);
            if (slot->contentHidden())
                continue;
            if (!folded.contains(slot)) {
                width += naturalWidth(slot->content());
            } else if (slot->dropDown()) {
                width += slot->dropDown()->sizeHint().width();
            } else {
                menu = menu || qobject_cast<QAbstractButton *>(slot->content());
                continue;
            }
        }
        ++widgets;
    }
    if (menu) {
        // Before the button exists, about what a one-glyph button takes.
        width += m_more ? m_more->sizeHint().width() : 28;
        ++widgets;
    }
    const QMargins m = m_layout->contentsMargins();
    return m.left() + m.right() + width + std::max(0, widgets - 1) * m_layout->spacing();
}

void PaneToolbar::refold()
{
    if (m_folding || !m_stretch)
        return;
    m_folding = true;
    const QList<FoldSlot *> order = foldOrder();
    QList<FoldSlot *> folded;
    for (FoldSlot *slot : order) {
        if (widthWith(folded) <= width())
            break;
        if (slot->canFold())
            folded << slot;
    }
    bool menu = false;
    for (FoldSlot *slot : order) {
        const bool fold = folded.contains(slot);
        menu = menu || (fold && !slot->dropDown() && qobject_cast<QAbstractButton *>(slot->content()));
        if (fold != slot->isFolded())
            slot->setFolded(fold);
    }
    if (menu && !m_more) {
        m_more = new QToolButton(this);
        m_more->setText(QString(QChar(0x22EF)));
        m_more->setToolTip(u"More controls of this strip"_s);
        m_more->setPopupMode(QToolButton::InstantPopup);
        m_more->setCursor(Qt::PointingHandCursor);
        m_more->setStyleSheet(QStringLiteral(
                "QToolButton{background:transparent;border:1px solid %1;border-radius:4px;"
                "color:%2;padding:1px 6px;}"
                "QToolButton::menu-indicator{image:none;width:0;}")
                                      .arg(QLatin1StringView(VisivoTheme::kOutline()),
                                           QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
        m_moreMenu = new QMenu(m_more);
        m_moreMenu->setToolTipsVisible(true);
        m_more->setMenu(m_moreMenu);
        connect(m_moreMenu, &QMenu::aboutToShow, this, &PaneToolbar::fillMoreMenu);
        int stretch = 0;
        while (stretch < m_layout->count() && m_layout->itemAt(stretch) != m_stretch)
            ++stretch;
        m_layout->insertWidget(stretch, m_more);
    }
    if (m_more)
        m_more->setVisible(menu);
    m_folding = false;
}

void PaneToolbar::fillMoreMenu()
{
    m_moreMenu->clear();
    for (int i = 0; i < m_layout->count(); ++i) {
        QWidget *w = m_layout->itemAt(i)->widget();
        if (!w || w == m_countToggle || w == m_more)
            continue;
        auto *slot = static_cast<FoldSlot *>(w);
        auto *button = qobject_cast<QAbstractButton *>(slot->content());
        if (!slot->isFolded() || !button || slot->contentHidden())
            continue;
        QAction *a = m_moreMenu->addAction(button->text().trimmed());
        a->setToolTip(button->toolTip());
        a->setCheckable(button->isCheckable());
        a->setChecked(button->isChecked());
        a->setEnabled(button->isEnabled());
        connect(a, &QAction::triggered, button, [button]() { button->click(); });
    }
}

QSize PaneToolbar::sizeHint() const
{
    return { widthWith({}), QWidget::sizeHint().height() };
}

QSize PaneToolbar::minimumSizeHint() const
{
    QList<FoldSlot *> all;
    for (FoldSlot *slot : foldOrder())
        if (slot->canFold())
            all << slot;
    return { widthWith(all), QWidget::minimumSizeHint().height() };
}

bool PaneToolbar::event(QEvent *event)
{
    // A control changed its size (the readout's text, "Ruler" becoming "Angle").
    if (event->type() == QEvent::LayoutRequest)
        refold();
    return QWidget::event(event);
}

void PaneToolbar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    refold();
    if (!m_stackedSource || m_sourceQueued)
        return;
    // After the event loop turn: the pane area the window measures is laid out with the
    // strip, and may not have its new width yet while this event is delivered.
    m_sourceQueued = true;
    QTimer::singleShot(0, this, [this]() {
        m_sourceQueued = false;
        if (!m_stackedSource || m_panes == 2)
            return;
        const bool stacked = m_stackedSource();
        if (stacked != m_stacked)
            showLayout(m_panes, stacked);   // keeps a maximised pane's "1"
    });
}

void PaneToolbar::setLinkAvailable(bool hasTargets, bool linkedOn)
{
    m_linked->setEnabled(hasTargets);
    const bool chips = visivo::panes::linkChipsEnabled(hasTargets, linkedOn);
    for (QToolButton *c : std::as_const(m_chips))
        c->setEnabled(chips);
}

void PaneToolbar::setChipChecked(QToolButton *chip, bool checked)
{
    if (!chip)
        return;
    const QSignalBlocker block(chip);
    chip->setChecked(checked);
}

int PaneToolbar::itemCount() const
{
    return m_layout->count();
}

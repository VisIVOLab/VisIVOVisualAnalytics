#include "RenderHintChip.h"

#include "CubeRenderHint.h"
#include "theme/VisivoTheme.h"

#include <QAction>
#include <QBoxLayout>
#include <QMenu>

using namespace Qt::StringLiterals;

namespace {
// A progress sentence ("Loading cube into backend GPU memory...") is longer than
// a header has room for: the chip shows the start of it, the tooltip all of it.
constexpr int kMaxTextWidth = 260;
}

RenderHintChip::RenderHintChip(QWidget *parent) : QToolButton(parent)
{
    setObjectName(u"renderHintChip"_s);
    setCursor(Qt::PointingHandCursor);
    setToolButtonStyle(Qt::ToolButtonTextOnly);
    // A neutral outlined pill, like the Linked chips in the toolbar: this is a
    // note, not an alarm.
    setStyleSheet(u"QToolButton#renderHintChip{background:transparent;border:1px solid %1;"
                  u"border-radius:4px;font-size:10px;padding:1px 6px;color:%2;}"
                  u"QToolButton#renderHintChip:hover{border-color:%3;color:%3;}"_s
                          .arg(QLatin1StringView(VisivoTheme::kOutline()),
                               QLatin1StringView(VisivoTheme::kOnSurfaceVariant()),
                               QLatin1StringView(VisivoTheme::kPrimary())));
    setVisible(false);

    m_menu = new QMenu(this);
    m_menu->setToolTipsVisible(true);
    m_actions[0] = addOffer(OfferLoadFull, u"Load full resolution"_s,
                            u"Fetch the whole cube and render it on this machine's GPU, as the "
                            u"full grid rather than a decimated proxy."_s);
    m_actions[1] = addOffer(OfferRemote, u"Switch to Remote"_s,
                            u"Render the cube on the backend GPU and stream frames here."_s);
    m_actions[2] = addOffer(OfferReconnect, u"Reconnect"_s,
                            u"Connect to the backend's view of this cube again, or ask for a "
                            u"new one if it is gone."_s);
    m_actions[3] = addOffer(OfferLocal, u"Switch to Local"_s,
                            u"Render on this machine; the backend's view is kept for a quick "
                            u"return."_s);
    m_hideSeparator = m_menu->addSeparator();
    m_actions[4] = addOffer(OfferHide, u"Hide this hint for this cube"_s,
                            u"Stop suggesting this for this cube."_s);

    connect(this, &QToolButton::clicked, this, &RenderHintChip::showMenu);
}

QAction *RenderHintChip::addOffer(Offer offer, const QString &text, const QString &tip)
{
    QAction *a = m_menu->addAction(text);
    a->setToolTip(tip);
    connect(a, &QAction::triggered, this, [this, offer]() { emit offerChosen(offer); });
    return a;
}

void RenderHintChip::setHint(const QString &text, const QString &tooltip, Offers offers)
{
    m_active = true;
    m_fullText = text;
    m_hasOffers = offers != OfferNone;
    for (int i = 0; i < 5; ++i)
        m_actions[i]->setVisible(offers.testFlag(static_cast<Offer>(1 << i)));
    m_hideSeparator->setVisible(offers.testFlag(OfferHide) && offers != OfferHide);
    const QString shown = fontMetrics().elidedText(text, Qt::ElideRight, kMaxTextWidth);
    setText(m_hasOffers ? shown + u" ▾"_s : shown);   // a small arrow: there is a menu
    // Wrapped: one long line ran to the screen's width.
    setToolTip(CubeRenderHint::tooltipHtml(tooltip.isEmpty() ? text : tooltip));
    setCursor(m_hasOffers ? Qt::PointingHandCursor : Qt::ArrowCursor);
    syncVisibility();
}

void RenderHintChip::clearHint()
{
    m_active = false;
    m_fullText.clear();
    syncVisibility();
}

void RenderHintChip::setLocalText(const QString &text)
{
    m_actions[3]->setText(text);
}

void RenderHintChip::hostIn(QBoxLayout *layout)
{
    if (!layout)
        return;
    if (layout->indexOf(this) < 0 || parentWidget() != layout->parentWidget()) {
        setParent(layout->parentWidget());
        layout->insertWidget(0, this);
    }
    m_hosted = true;
    syncVisibility();
}

void RenderHintChip::unhost(QWidget *owner)
{
    m_hosted = false;
    setParent(owner);
    syncVisibility();
}

void RenderHintChip::syncVisibility()
{
    // A widget with no pane header to sit in must not be shown: setVisible(true)
    // on a parentless widget opens a window.
    setVisible(m_active && m_hosted);
}

void RenderHintChip::showMenu()
{
    if (!m_hasOffers)
        return;
    m_menu->popup(mapToGlobal(QPoint(0, height())));
}

#ifndef RENDERHINTCHIP_H
#define RENDERHINTCHIP_H

// RenderHintChip: the one small affordance in the 3-D pane header that says
// what the view is doing about rendering when it is not simply "drawn": a
// preview with the full grid held back, a switch to Remote under way, a place
// in the backend's queue, a stream that stopped. It replaces the amber banners
// that used to sit over the 3-D view. A click opens a menu of what the user
// can do about it; the sentence behind the chip is in its tooltip. Hidden
// whenever there is nothing to say, which is the normal case, Remote included
// (the Auto / Local / Remote switch beside it already says Remote).

#include <QFlags>
#include <QString>
#include <QToolButton>

class QAction;
class QBoxLayout;
class QMenu;

class RenderHintChip : public QToolButton
{
    Q_OBJECT
public:
    enum Offer {
        OfferNone = 0,
        OfferLoadFull = 1 << 0,     ///< fetch the whole cube and render it here
        OfferRemote = 1 << 1,       ///< switch to Remote rendering
        OfferReconnect = 1 << 2,    ///< ask for the stream again
        OfferLocal = 1 << 3,        ///< back to Local (or leave the queue)
        OfferHide = 1 << 4,         ///< stop suggesting this for this cube
    };
    Q_DECLARE_FLAGS(Offers, Offer)

    explicit RenderHintChip(QWidget *parent = nullptr);

    /// Shows @p text (cut to fit; whole in the tooltip when @p tooltip is empty)
    /// with the given actions in its menu.
    void setHint(const QString &text, const QString &tooltip, Offers offers);
    /// Nothing to say: the chip goes away.
    void clearHint();
    bool hasHint() const { return m_active; }
    /// The label of the "back to Local" entry ("Give up place" while queued).
    void setLocalText(const QString &text);

    /// Puts the chip in a pane header's controls row, left of what is there.
    /// Until it is hosted it stays hidden: it has no window of its own.
    void hostIn(QBoxLayout *layout);
    /// The 3-D view is no longer in that header: the chip leaves it, hidden, to
    /// @p owner (which keeps it alive until another header takes it).
    void unhost(QWidget *owner);

signals:
    void offerChosen(RenderHintChip::Offer offer);

private:
    void syncVisibility();
    void showMenu();
    QAction *addOffer(Offer offer, const QString &text, const QString &tip);

    QMenu *m_menu{ nullptr };
    QAction *m_actions[5]{};
    QAction *m_hideSeparator{ nullptr };
    bool m_active{ false };
    bool m_hosted{ false };
    QString m_fullText;
    bool m_hasOffers{ false };
};
Q_DECLARE_OPERATORS_FOR_FLAGS(RenderHintChip::Offers)

#endif // RENDERHINTCHIP_H

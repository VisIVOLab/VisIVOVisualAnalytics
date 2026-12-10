#ifndef FIELD_CARD_LIST_VIEW_H
#define FIELD_CARD_LIST_VIEW_H
// FieldCardListView.h
// The list of the cube window's field cards (#825). A QListView that says when a drag it
// started is over, whether the card was dropped or the drag was cancelled: a press on a card
// selects it only on release (selecting builds the section again and would delete the list under
// the press), and a drag has no release, so the window needs this to select the card dragged.

#include <QListView>
#include <QPointer>

#include <functional>

class FieldCardListView : public QListView
{
public:
    using QListView::QListView;

    /// The drag this list started has ended (dropped on a card position, or cancelled). The
    /// list is not deleted inside this call: the window defers what it does with it.
    std::function<void()> onDragFinished;

protected:
    void startDrag(Qt::DropActions supportedActions) override
    {
        const QPointer<FieldCardListView> self(this);
        QListView::startDrag(supportedActions);   // returns when the drag is over
        if (self && onDragFinished)
            onDragFinished();
    }
};

#endif   // FIELD_CARD_LIST_VIEW_H

#ifndef FIELD_CARD_MODEL_H
#define FIELD_CARD_MODEL_H
// FieldCardModel.h
// The fields of a simulation view as the rows of a card list (#825): this window's
// own variable first, then the ones added with Add Field. The cards are the image
// window's layer cards (LayerCardDelegate); this model answers the roles of
// LayerCardRoles.h from a plain list of rows the window refreshes, so the card
// logic is the same code and the rows are testable without a window.
//
// QtCore only. No Q_OBJECT: it has no signals of its own, and a ticked box or a drag that
// reordered the cards is reported through a callback, as the window's other small models do.
//
// Drag to reorder follows the image window's layer list (LayerListModel): a move announced as
// a move (beginMoveRows), so the view keeps its selection on the card dragged and persistent
// indexes follow the cards, not the rows. The order is the compositing order.

#include "LayerCardRoles.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QDataStream>
#include <QIODevice>
#include <QList>
#include <QMimeData>
#include <QString>
#include <QStringList>

#include <functional>

namespace visivo::fields {

/// One card. @c scale is a LutScale::Mode as an int (this header stays free of VTK).
struct FieldCard
{
    QString name;
    bool shown{ true };
    QString colourMap;
    int scale{ 0 };
    double opacity{ 1.0 };
    bool removable{ true };   ///< false for this window's own variable
    QString tag;              ///< "main" on this window's own variable
    bool movable{ false };    ///< may be dragged to another place; a card that is not keeps its row
};

/// Whether the card at @p from may go in front of row @p to (an insert-before position, the one
/// a drop gives, 0..size) with every card that is not movable still on its own row afterwards.
/// A pane's own variable is such a card: it is the first layer by design (the saved layout lists
/// only the fields added after it), so nothing is dropped above it.
inline bool canMoveCard(const QList<FieldCard> &cards, int from, int to)
{
    const int n = int(cards.size());
    if (from < 0 || from >= n || to < 0 || to > n || !cards[from].movable)
        return false;
    if (to == from || to == from + 1)
        return false;   // the card's own place
    QList<FieldCard> after = cards;
    after.move(from, from < to ? to - 1 : to);
    for (int i = 0; i < n; ++i)
        if (!cards[i].movable && after[i].name != cards[i].name)
            return false;
    return true;
}

class FieldCardModel : public QAbstractListModel
{
public:
    explicit FieldCardModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    /// A card's box was clicked: the window shows or hides that field.
    std::function<void(const QString &name, bool on)> onShownChanged;

    /// A drag moved a card: @p names is every card's name in the new order (the window puts its
    /// own list in that order), @p moved the card dragged.
    std::function<void(const QStringList &names, const QString &moved)> onOrderChanged;

    /// All rows at once (the list is a few cards; a reset is cheap). The view keeps
    /// no selection across it: the window selects the card it wants after.
    void setCards(const QList<FieldCard> &cards)
    {
        beginResetModel();
        m_cards = cards;
        endResetModel();
    }
    /// The rows changed in place (a colour map, a stretch): no reset, the selection stays.
    void updateCards(const QList<FieldCard> &cards)
    {
        if (cards.size() != m_cards.size()) {
            setCards(cards);
            return;
        }
        m_cards = cards;
        if (!m_cards.isEmpty())
            emit dataChanged(index(0), index(int(m_cards.size()) - 1));
    }
    const QList<FieldCard> &cards() const { return m_cards; }
    int rowOf(const QString &name) const
    {
        for (int i = 0; i < m_cards.size(); ++i)
            if (m_cards[i].name == name)
                return i;
        return -1;
    }
    QString nameAt(int row) const
    {
        return row >= 0 && row < m_cards.size() ? m_cards[row].name : QString();
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_cards.size());
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= m_cards.size())
            return {};
        const FieldCard &c = m_cards[index.row()];
        switch (role) {
        case Qt::DisplayRole:
        case Qt::ToolTipRole:
            return c.name;
        case Qt::CheckStateRole:
            return c.shown ? Qt::Checked : Qt::Unchecked;
        case visivo::layercard::ColourMap:
            return c.colourMap;
        case visivo::layercard::Scale:
            return c.scale;
        case visivo::layercard::Opacity:
            return c.opacity;
        case visivo::layercard::Tag:
            return c.tag;
        case visivo::layercard::Removable:
            return c.removable;
        default:
            // BlendTick is left unanswered: nothing here is blended.
            return {};
        }
    }

    bool setData(const QModelIndex &index, const QVariant &value, int role) override
    {
        if (role != Qt::CheckStateRole || !index.isValid() || index.row() >= m_cards.size())
            return false;
        const bool on = value.value<Qt::CheckState>() == Qt::Checked;
        FieldCard &c = m_cards[index.row()];
        if (c.shown == on)
            return true;
        c.shown = on;
        emit dataChanged(index, index, { Qt::CheckStateRole });
        if (onShownChanged)
            onShownChanged(c.name, on);
        return true;
    }

    Qt::ItemFlags flags(const QModelIndex &index) const override
    {
        if (!index.isValid())
            return anyMovable() ? Qt::ItemIsDropEnabled : Qt::NoItemFlags;
        Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        if (index.row() < m_cards.size() && m_cards[index.row()].movable)
            f |= Qt::ItemIsDragEnabled;
        return f;
    }

    /// Card @p from goes in front of row @p to (insert-before, as a drop gives it). The rows move
    /// in place: a persistent index and the view's selection stay on the same card. False, and
    /// nothing changed, when canMoveCard refuses.
    bool moveCard(int from, int to)
    {
        if (!canMoveCard(m_cards, from, to))
            return false;
        if (!beginMoveRows(QModelIndex(), from, from, QModelIndex(), to))
            return false;
        const int row = from < to ? to - 1 : to;
        m_cards.move(from, row);
        endMoveRows();
        if (onOrderChanged) {
            QStringList names;
            for (const FieldCard &c : m_cards)
                names << c.name;
            onOrderChanged(names, m_cards[row].name);
        }
        return true;
    }

    Qt::DropActions supportedDropActions() const override { return Qt::MoveAction; }
    QStringList mimeTypes() const override { return { mimeType() }; }
    QMimeData *mimeData(const QModelIndexList &indexes) const override
    {
        if (indexes.isEmpty())
            return nullptr;
        auto *data = new QMimeData;
        QByteArray bytes;
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream << indexes.front().row();
        data->setData(mimeType(), bytes);
        return data;
    }
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                         const QModelIndex &parent) const override
    {
        Q_UNUSED(column);
        if (action != Qt::MoveAction)
            return false;
        int from = -1;
        int to = -1;
        return dropRows(data, row, parent, &from, &to) && canMoveCard(m_cards, from, to);
    }
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                      const QModelIndex &parent) override
    {
        if (!canDropMimeData(data, action, row, column, parent))
            return false;
        int from = -1;
        int to = -1;
        dropRows(data, row, parent, &from, &to);
        return moveCard(from, to);
    }

private:
    static QString mimeType() { return QStringLiteral("application/x-visivo-fieldcard"); }
    bool anyMovable() const
    {
        for (const FieldCard &c : m_cards)
            if (c.movable)
                return true;
        return false;
    }
    /// The card dragged and the insert-before row of a drop: between two cards, the row Qt gives;
    /// on a card, in front of it; in the empty space, the end of the list.
    bool dropRows(const QMimeData *data, int row, const QModelIndex &parent, int *from, int *to) const
    {
        if (!data || !data->hasFormat(mimeType()))
            return false;
        QByteArray bytes = data->data(mimeType());
        QDataStream stream(&bytes, QIODevice::ReadOnly);
        stream >> *from;
        *to = row >= 0 ? row : (parent.isValid() ? parent.row() : int(m_cards.size()));
        return *from >= 0 && *from < m_cards.size();
    }

    QList<FieldCard> m_cards;
};

}   // namespace visivo::fields

#endif   // FIELD_CARD_MODEL_H

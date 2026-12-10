#ifndef FIELD_CARD_MODEL_H
#define FIELD_CARD_MODEL_H
// FieldCardModel.h
// The fields of a simulation view as the rows of a card list (#825): this window's
// own variable first, then the ones added with Add Field. The cards are the image
// window's layer cards (LayerCardDelegate); this model answers the roles of
// LayerCardRoles.h from a plain list of rows the window refreshes, so the card
// logic is the same code and the rows are testable without a window.
//
// QtCore only. No Q_OBJECT: it has no signals of its own, and a ticked box is
// reported through a callback, as the window's other small models do.

#include "LayerCardRoles.h"

#include <QAbstractListModel>
#include <QList>
#include <QString>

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
};

class FieldCardModel : public QAbstractListModel
{
public:
    explicit FieldCardModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    /// A card's box was clicked: the window shows or hides that field.
    std::function<void(const QString &name, bool on)> onShownChanged;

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
        return index.isValid() ? (Qt::ItemIsEnabled | Qt::ItemIsSelectable) : Qt::NoItemFlags;
    }

private:
    QList<FieldCard> m_cards;
};

}   // namespace visivo::fields

#endif   // FIELD_CARD_MODEL_H

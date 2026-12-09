#include "RgbToolBlock.h"

#include "LayerBlend.h"

#include <QAbstractItemModel>
#include <QCloseEvent>
#include <QListWidget>
#include <QModelIndex>
#include <QPersistentModelIndex>
#include <QPushButton>

#include <cmath>

using namespace Qt::StringLiterals;

namespace {
// Each item keeps a persistent index into the layer list: it moves with its
// layer when others are removed, and goes invalid when the layer does.
constexpr int kIndexRole = Qt::UserRole;
}   // namespace

RgbToolBlock::RgbToolBlock(QAbstractItemModel *layers, std::function<double(int)> wavelengthOf,
                           const QSet<int> &alreadyTicked, QWidget *parent)
    : ToolParamBlock(parent), m_layers(layers)
{
    addSection(u"Layers"_s);
    addNote(u"Tick the images to combine and drag them into order: the top one is red, then "
            u"green and blue (with more, red through blue by hue). When the headers give a "
            u"wavelength the list starts sorted with the longest on top. The blend is additive; "
            u"each layer's range and stretch are set on its own card."_s);

    m_list = new QListWidget(this);
    m_list->setMinimumHeight(120);
    // The order is the colour assignment: rows can be dragged.
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setDefaultDropAction(Qt::MoveAction);
    addWidget(m_list);

    std::vector<double> wavelengths;
    for (int row = 0; row < m_layers->rowCount(); ++row)
        wavelengths.push_back(wavelengthOf ? wavelengthOf(row) : std::nan(""));
    for (int row : visivo::blend::rgbRowOrder(wavelengths))
        addRow(row, alreadyTicked.isEmpty() || alreadyTicked.contains(row));

    QPushButton *apply = addButton(u"Apply"_s, /*primary=*/true);
    QPushButton *addImage = addButton(u"Add image file…"_s);
    apply->setToolTip(u"Give each ticked layer its colour, in list order, and add them up."_s);
    connect(apply, &QPushButton::clicked, this, [this]() {
        std::vector<int> chosen, left;
        rows(&chosen, &left);
        if (chosen.size() < 2) {
            setStatus(u"Tick at least two images."_s, /*error=*/true);
            return;
        }
        setStatus(QString());
        emit applyRequested(chosen, left);
    });
    connect(addImage, &QPushButton::clicked, this, &RgbToolBlock::addImageRequested);

    connect(m_layers, &QAbstractItemModel::rowsInserted, this, &RgbToolBlock::onRowsInserted);
    connect(m_layers, &QAbstractItemModel::rowsRemoved, this, &RgbToolBlock::onRowsRemoved);
    connect(m_layers, &QAbstractItemModel::dataChanged, this, &RgbToolBlock::onDataChanged);
    // The master layer is replaced by a model reset (a preview giving way to the
    // full image): every persistent index goes invalid with it.
    connect(m_layers, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
        m_rowsBeforeReset.clear();
        for (int i = 0; i < m_list->count(); ++i)
            m_rowsBeforeReset.push_back(rowOf(m_list->item(i)));
    });
    connect(m_layers, &QAbstractItemModel::modelReset, this, &RgbToolBlock::onModelReset);
}

void RgbToolBlock::onModelReset()
{
    // The layers are the same ones in the same rows: keep the user's order and
    // ticks and point each item at its row again. A reset that changed the row
    // count has no such correspondence, so the list starts over, all ticked.
    const bool sameRows = m_layers->rowCount() == static_cast<int>(m_rowsBeforeReset.size())
            && static_cast<int>(m_rowsBeforeReset.size()) == m_list->count();
    if (!sameRows) {
        m_list->clear();
        for (int row = 0; row < m_layers->rowCount(); ++row)
            addRow(row, true);
        return;
    }
    for (int i = 0; i < m_list->count(); ++i) {
        const int row = m_rowsBeforeReset[static_cast<std::size_t>(i)];
        QListWidgetItem *item = m_list->item(i);
        item->setData(kIndexRole, QVariant::fromValue(QPersistentModelIndex(m_layers->index(row, 0))));
        item->setText(m_layers->index(row, 0).data(Qt::DisplayRole).toString());
    }
}

void RgbToolBlock::closeEvent(QCloseEvent *event)
{
    ToolParamBlock::closeEvent(event);
    // In the Inspector the block is only hidden, never closed.
    if (isWindow())
        emit windowClosed();
}

void RgbToolBlock::addRow(int row, bool ticked)
{
    const QModelIndex index = m_layers->index(row, 0);
    auto *item = new QListWidgetItem(index.data(Qt::DisplayRole).toString(), m_list);
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(ticked ? Qt::Checked : Qt::Unchecked);
    item->setData(kIndexRole, QVariant::fromValue(QPersistentModelIndex(index)));
}

int RgbToolBlock::rowOf(const QListWidgetItem *item)
{
    const auto index = item->data(kIndexRole).value<QPersistentModelIndex>();
    return index.isValid() ? index.row() : -1;
}

void RgbToolBlock::rows(std::vector<int> *chosen, std::vector<int> *left) const
{
    for (int i = 0; i < m_list->count(); ++i) {
        const QListWidgetItem *item = m_list->item(i);
        const int row = rowOf(item);
        if (row < 0)
            continue;
        (item->checkState() == Qt::Checked ? chosen : left)->push_back(row);
    }
}

void RgbToolBlock::onRowsInserted(const QModelIndex &, int first, int last)
{
    // A layer added while the tool is open joins ticked: the user added it to use it.
    for (int row = first; row <= last; ++row)
        addRow(row, true);
}

void RgbToolBlock::onRowsRemoved()
{
    for (int i = m_list->count() - 1; i >= 0; --i) {
        if (rowOf(m_list->item(i)) < 0)
            delete m_list->takeItem(i);
    }
}

void RgbToolBlock::onDataChanged(const QModelIndex &top, const QModelIndex &bottom)
{
    // A layer renamed on its card; the other roles (visibility, opacity) are not shown here.
    for (int i = 0; i < m_list->count(); ++i) {
        QListWidgetItem *item = m_list->item(i);
        const int row = rowOf(item);
        if (row < top.row() || row > bottom.row())
            continue;
        const QString name = m_layers->index(row, 0).data(Qt::DisplayRole).toString();
        if (item->text() != name)
            item->setText(name);
    }
}

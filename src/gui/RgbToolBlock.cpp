#include "RgbToolBlock.h"

#include "LayerBlend.h"

#include <QAbstractItemModel>
#include <QCloseEvent>
#include <QListWidget>
#include <QModelIndex>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QPushButton>

#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace {
// Each item keeps a persistent index into the layer list: it moves with its
// layer when others are removed, and goes invalid when the layer does.
constexpr int kIndexRole = Qt::UserRole;
}   // namespace

RgbToolBlock::RgbToolBlock(QAbstractItemModel *layers, std::function<double(int)> wavelengthOf,
                           std::function<bool(int)> tickedAtStart, QWidget *parent)
    : ToolParamBlock(parent),
      m_layers(layers),
      m_wavelengthOf(std::move(wavelengthOf)),
      m_tickedAtStart(std::move(tickedAtStart))
{
    addSection(u"Layers"_s);
    addNote(u"Gives each ticked image a hue, so that N images get N hues from red (the longest "
            u"wavelength) to blue, and the Blend adds them up. Tick the images and drag them "
            u"into order: the top one is red, then green and blue (with more, red through "
            u"blue by hue). Images that do not overlap the base start unticked. When the "
            u"headers give a wavelength the list is sorted with the longest on top, until you "
            u"drag a row yourself. Each layer's range and stretch are set on its own card."_s);

    m_list = new QListWidget(this);
    m_list->setMinimumHeight(120);
    // The order is the colour assignment: rows can be dragged.
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setDefaultDropAction(Qt::MoveAction);
    addWidget(m_list);

    // A drag is the user taking the order over; the sort below moves items with
    // take/insert, which the list does not report as a move.
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this, [this]() { m_userOrdered = true; });
    fillFromLayers();

    QPushButton *apply = addButton(u"Apply"_s, /*primary=*/true);
    apply->setToolTip(u"Give each ticked layer its hue, in list order; the Blend adds them up."_s);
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

    // Last, once the list follows the layers: the lookup may wait for a header,
    // and a layer added meanwhile is then not missed (the sort stands down if
    // the list changed under it, and the insertion queues its own).
    sortByWavelength();
}

void RgbToolBlock::fillFromLayers()
{
    for (int row = 0; row < m_layers->rowCount(); ++row)
        addRow(row, !m_tickedAtStart || m_tickedAtStart(row));
}

void RgbToolBlock::queueSort()
{
    // Never inside the model's own signal: the lookup can read a file header and
    // wait in a nested event loop, and the window is still in the middle of
    // adding the layer (its image is not on the stack yet). One sort for any
    // number of insertions; it is dropped if the user has taken the order over.
    if (m_sortQueued)
        return;
    m_sortQueued = true;
    QMetaObject::invokeMethod(
            this,
            [this]() {
                m_sortQueued = false;
                if (!m_userOrdered)
                    sortByWavelength();
            },
            Qt::QueuedConnection);
}

void RgbToolBlock::queueTickCheck()
{
    if (!m_tickedAtStart || m_tickCheckQueued)
        return;
    m_tickCheckQueued = true;
    QMetaObject::invokeMethod(
            this,
            [this]() {
                m_tickCheckQueued = false;
                const QList<QPersistentModelIndex> indices = std::exchange(m_ticksToCheck, {});
                for (const QPersistentModelIndex &index : indices) {
                    if (!index.isValid())
                        continue;
                    // Only the tick we gave is revisited: a row the user has since unticked
                    // stays as they left it, and a layer that now says it overlaps stays ticked.
                    for (int i = 0; i < m_list->count(); ++i) {
                        QListWidgetItem *item = m_list->item(i);
                        if (rowOf(item) == index.row() && item->checkState() == Qt::Checked
                            && !m_tickedAtStart(index.row()))
                            item->setCheckState(Qt::Unchecked);
                    }
                }
            },
            Qt::QueuedConnection);
}

void RgbToolBlock::sortByWavelength()
{
    if (!m_wavelengthOf || m_list->count() < 2)
        return;
    // The lookup may read a file header, which waits in a nested event loop: the
    // tool can be switched off meanwhile (the block is deleted) or the list can
    // change. So the rows are read first, nothing of the block is touched while
    // waiting, and the sort is dropped if the list is not the one that was read.
    std::vector<int> listRows;
    for (int i = 0; i < m_list->count(); ++i)
        listRows.push_back(rowOf(m_list->item(i)));
    const QPointer<RgbToolBlock> self(this);
    const auto lookup = m_wavelengthOf;   // a copy: the block may go while it runs
    std::vector<double> wavelengths;
    for (const int row : listRows) {
        wavelengths.push_back(row >= 0 ? lookup(row) : std::nan(""));
        if (!self)
            return;
    }
    if (m_list->count() != static_cast<int>(listRows.size()))
        return;
    for (int i = 0; i < m_list->count(); ++i)
        if (rowOf(m_list->item(i)) != listRows[static_cast<std::size_t>(i)])
            return;
    // By list position: rgbRowOrder keeps the order as it is unless every layer
    // has a wavelength (it is then the sorted permutation of the positions).
    const std::vector<int> order = visivo::blend::rgbRowOrder(wavelengths);
    QList<QListWidgetItem *> items;
    for (int i = m_list->count() - 1; i >= 0; --i)
        items.prepend(m_list->takeItem(i));
    for (int position : order)
        m_list->addItem(items.at(position));
}

void RgbToolBlock::onModelReset()
{
    // The layers are the same ones in the same rows: keep the user's order and
    // ticks and point each item at its row again. A reset that changed the row
    // count has no such correspondence, so the list starts over.
    const bool sameRows = m_layers->rowCount() == static_cast<int>(m_rowsBeforeReset.size())
            && static_cast<int>(m_rowsBeforeReset.size()) == m_list->count();
    if (!sameRows) {
        m_list->clear();
        m_userOrdered = false;
        fillFromLayers();
        queueSort();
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
    // A layer added while the tool is open joins ticked, unless it is known not to overlap
    // the base: the user added it to use it. The window has not placed it yet (its image
    // is not on the stack), so the predicate may only say "cannot tell"; it is asked again
    // once the event loop is back.
    for (int row = first; row <= last; ++row) {
        addRow(row, !m_tickedAtStart || m_tickedAtStart(row));
        m_ticksToCheck.push_back(QPersistentModelIndex(m_layers->index(row, 0)));
    }
    queueTickCheck();
    // At its place by wavelength while the order is still the automatic one;
    // at the end once the user has dragged (their order is not rebuilt).
    if (!m_userOrdered)
        queueSort();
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

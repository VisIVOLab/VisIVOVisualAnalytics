#include "LayerListModel.h"
#include "app/DatasetName.h"
#include "app/LayerSelection.h"
#include "app/SessionRemoval.h"
#include "ImageLayerSet.h"
#include "ImageLayerLoadTask.h"

#include <QDataStream>
#include <QFileInfo>
#include <QIODevice>
#include <QMimeData>
#include <QSize>

LayerListModel::LayerListModel(const std::string &filepath, QObject *parent)
    : QAbstractListModel(parent), layerSet(std::make_unique<ImageLayerSet>(filepath)),
      layerMimeType("application/x-image-layer")
{
}

LayerListModel::LayerListModel(const ImageLayerLoadResult &masterResult, QObject *parent)
    : QAbstractListModel(parent), layerSet(std::make_unique<ImageLayerSet>(masterResult)),
      layerMimeType("application/x-image-layer")
{
}

vtkImageSlice *LayerListModel::getMasterLayerActor() const
{
    return this->layerSet->masterLayerActor();
}

int LayerListModel::getMasterIndex() const
{
    return this->layerSet->masterIndex();
}

LayerListModel::~LayerListModel() = default;

vtkImageSlice *LayerListModel::addLayer(const std::string &filepath)
{
    const int newRow = this->rowCount();
    this->beginInsertRows(QModelIndex(), newRow, newRow);
    auto actor = this->layerSet->addLayer(filepath);
    this->endInsertRows();
    return actor;
}

vtkImageSlice *LayerListModel::addLayer(const ImageLayerLoadResult &result)
{
    const int newRow = this->rowCount();
    this->beginInsertRows(QModelIndex(), newRow, newRow);
    auto actor = this->layerSet->addLayer(result);
    this->endInsertRows();
    return actor;
}

vtkImageSlice *LayerListModel::replaceMasterLayer(const ImageLayerLoadResult &result)
{
    this->beginResetModel();
    auto actor = this->layerSet->replaceMasterLayer(result);
    this->endResetModel();
    return actor;
}

vtkImageSlice *LayerListModel::updateMasterLayer(const ImageLayerLoadResult &result)
{
    this->beginResetModel();
    auto actor = this->layerSet->updateMasterLayer(result);
    this->endResetModel();
    return actor;
}

bool LayerListModel::removeLayer(int row)
{
    if (row < 0 || row >= this->rowCount() || row == this->getMasterIndex()) {
        return false;
    }

    this->beginRemoveRows(QModelIndex(), row, row);
    const bool removed = this->layerSet->removeLayer(row);
    if (removed) {
        // The names are keyed by row: those below the removed one move up.
        m_rows.afterRemoval(row);
    }
    this->endRemoveRows();
    return removed;
}

float LayerListModel::getPixelValue(int index, int x, int y) const
{
    return this->layerSet->pixelValue(index, x, y);
}

vtkImageData *LayerListModel::getImageData(int index) const
{
    return this->layerSet->imageData(index);
}

vtkLookupTable *LayerListModel::getLookupTable(int index) const
{
    return this->layerSet->lookupTable(index);
}

double LayerListModel::getLayerOpacity(int index) const
{
    return this->layerSet->layerOpacity(index);
}

void LayerListModel::setLayerOpacity(int index, double opacity)
{
    if (index < 0 || index >= this->rowCount()) {
        return;
    }

    this->layerSet->setLayerOpacity(index, opacity);
    emit this->dataChanged(this->index(index), this->index(index));
}

bool LayerListModel::usingLogScale(int index) const
{
    return this->layerSet->usingLogScale(index);
}

void LayerListModel::setLogScale(int index, bool flag)
{
    if (index < 0 || index >= this->rowCount()) {
        return;
    }

    this->layerSet->setLogScale(index, flag);
    emit this->dataChanged(this->index(index), this->index(index));
}

LutScale::Mode LayerListModel::scaleMode(int index) const
{
    return this->layerSet->scaleMode(index);
}

double LayerListModel::scaleGamma(int index) const
{
    return this->layerSet->scaleGamma(index);
}

void LayerListModel::setScaleMode(int index, LutScale::Mode mode, double gamma)
{
    if (index < 0 || index >= this->rowCount()) {
        return;
    }

    this->layerSet->setScaleMode(index, mode, gamma);
    emit this->dataChanged(this->index(index), this->index(index));
}

LayerValueUnit LayerListModel::valueUnit(int index) const
{
    return this->layerSet->valueUnit(index);
}

bool LayerListModel::rescaleValues(int index, const LayerValueUnit &now)
{
    if (index < 0 || index >= this->rowCount()) {
        return false;
    }
    if (!this->layerSet->rescaleValues(index, now)) {
        return false;
    }
    emit this->dataChanged(this->index(index), this->index(index));
    return true;
}

std::string LayerListModel::getColorMapName(int index) const
{
    return this->layerSet->colorMapName(index);
}

void LayerListModel::setColorMap(int index, const std::string &name)
{
    if (index < 0 || index >= this->rowCount()) {
        return;
    }

    this->layerSet->setColorMap(index, name);
    emit this->dataChanged(this->index(index), this->index(index));
}

QString LayerListModel::layerFilepath(int index) const
{
    if (index < 0 || index >= this->rowCount()) {
        return QString();
    }
    return QString::fromStdString(this->layerSet->filepath(index));
}

int LayerListModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }

    return this->layerSet->size();
}

QVariant LayerListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) {
        return QVariant();
    }

    switch (role) {
    case Qt::DisplayRole: {
        if (m_rows.names.contains(index.row()))
            return m_rows.names.value(index.row());
        const auto full = QString::fromStdString(this->layerSet->filepath(index.row()));
        // The sender's name for a copy another application sent over SAMP.
        return visivo::datasetDisplayName(full);
    }
    case Qt::ToolTipRole: {
        if (m_rows.names.contains(index.row()))
            return m_rows.names.value(index.row());
        return QString::fromStdString(this->layerSet->filepath(index.row()));
    }
    case Qt::CheckStateRole: {
        const bool visible = this->m_shownVisibility ? this->m_shownVisibility(index.row())
                                                     : this->layerSet->isVisible(index.row());
        return visible ? Qt::Checked : Qt::Unchecked;
    }
    case BlendTickRole: {
        return m_rows.ticks.contains(index.row());
    }
    // What the layer card draws on its second row (LayerCardRoles.h).
    case visivo::layercard::ColourMap:
        return QString::fromStdString(this->getColorMapName(index.row()));
    case visivo::layercard::Scale:
        return static_cast<int>(this->scaleMode(index.row()));
    case visivo::layercard::Opacity:
        return this->getLayerOpacity(index.row());
    case visivo::layercard::Tag:
        return index.row() == this->getMasterIndex() ? QStringLiteral("base") : QString();
    case visivo::layercard::Removable:
        return false;   // image layers are removed from Session Data
    case visivo::layercard::CompareSide:
        if (!m_compareSides)
            return QVariant();
        return index.row() == m_sideFirstRow ? 1 : index.row() == m_sideSecondRow ? 2 : 0;
    case visivo::layercard::CompareSideNames:
        return m_sideNames;
    case Qt::SizeHintRole: {
        return QSize(-1, 36);
    }
    default: {
        return QVariant();
    }
    }
}

vtkImageSlice *LayerListModel::getLayerActor(int index) const
{
    return this->layerSet->layerActor(index);
}

void LayerListModel::setLayerDisplayName(int row, const QString &name)
{
    if (row < 0 || row >= this->rowCount())
        return;
    if (name.isEmpty())
        m_rows.names.remove(row);
    else
        m_rows.names.insert(row, name);
    emit this->dataChanged(this->index(row), this->index(row),
                           { Qt::DisplayRole, Qt::ToolTipRole });
}

bool LayerListModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!this->checkIndex(index)) {
        return false;
    }

    if (role == Qt::CheckStateRole) {
        this->layerSet->setVisible(index.row(), value.toBool());
        emit this->dataChanged(index, index, { role });
        return true;
    }
    if (role == BlendTickRole) {
        this->setBlendTicked(index.row(), value.toBool());
        return true;
    }
    if (role == visivo::layercard::CompareSide) {
        emit this->compareSideRequested(index.row(), value.toInt());
        return true;
    }

    return false;
}

void LayerListModel::setBlendTicked(int row, bool ticked)
{
    if (row < 0 || row >= this->rowCount() || m_rows.ticks.contains(row) == ticked) {
        return;
    }
    if (ticked)
        m_rows.ticks.insert(row);
    else
        m_rows.ticks.remove(row);
    emit this->dataChanged(this->index(row), this->index(row), { BlendTickRole });
}

void LayerListModel::clearBlendTicks()
{
    if (m_rows.ticks.isEmpty()) {
        return;
    }
    m_rows.ticks.clear();
    if (this->rowCount() > 0) {
        emit this->dataChanged(this->index(0), this->index(this->rowCount() - 1), { BlendTickRole });
    }
}

void LayerListModel::setCompareSides(int firstRow, int secondRow, const QString &names)
{
    if (m_compareSides && m_sideFirstRow == firstRow && m_sideSecondRow == secondRow
        && m_sideNames == names)
        return;
    m_compareSides = true;
    m_sideFirstRow = firstRow;
    m_sideSecondRow = secondRow;
    m_sideNames = names;
    if (this->rowCount() > 0)
        emit this->dataChanged(this->index(0), this->index(this->rowCount() - 1),
                               { visivo::layercard::CompareSide, visivo::layercard::CompareSideNames });
}

void LayerListModel::clearCompareSides()
{
    if (!m_compareSides)
        return;
    m_compareSides = false;
    m_sideFirstRow = m_sideSecondRow = -1;
    if (this->rowCount() > 0)
        emit this->dataChanged(this->index(0), this->index(this->rowCount() - 1),
                               { visivo::layercard::CompareSide });
}

QList<bool> LayerListModel::visibility() const
{
    QList<bool> visible;
    for (int row = 0; row < this->rowCount(); ++row) {
        visible.append(this->layerSet->isVisible(row));
    }
    return visible;
}

void LayerListModel::applyVisibility(const QList<bool> &visible)
{
    bool any = false;
    for (int row = 0; row < this->rowCount() && row < visible.size(); ++row) {
        if (this->layerSet->isVisible(row) != visible.at(row)) {
            this->layerSet->setVisible(row, visible.at(row));
            any = true;
        }
    }
    if (any) {
        emit this->dataChanged(this->index(0), this->index(this->rowCount() - 1),
                               { Qt::CheckStateRole });
    }
}

void LayerListModel::setShownVisibility(ShownVisibility shown)
{
    this->m_shownVisibility = std::move(shown);
    if (this->rowCount() > 0) {
        emit this->dataChanged(this->index(0), this->index(this->rowCount() - 1),
                               { Qt::CheckStateRole });
    }
}

Qt::ItemFlags LayerListModel::flags(const QModelIndex &index) const
{
    auto defaults = QAbstractListModel::flags(index);
    if (index.isValid()) {
        return defaults | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled;
    }

    return defaults | Qt::ItemIsDropEnabled;
}

Qt::DropActions LayerListModel::supportedDropActions() const
{
    return Qt::MoveAction;
}

QStringList LayerListModel::mimeTypes() const
{
    return { this->layerMimeType };
}

QMimeData *LayerListModel::mimeData(const QModelIndexList &indexes) const
{
    if (indexes.isEmpty()) {
        return nullptr;
    }

    auto mimeData = new QMimeData;
    QByteArray encodedData;
    QDataStream stream(&encodedData, QIODevice::WriteOnly);
    stream << indexes.front().row();
    mimeData->setData(this->layerMimeType, encodedData);
    return mimeData;
}

bool LayerListModel::canDropMimeData(const QMimeData *data, Qt::DropAction action, int row,
                                     int column, const QModelIndex &parent)
{
    Q_UNUSED(action);
    Q_UNUSED(row);
    Q_UNUSED(column);
    Q_UNUSED(parent);

    return data && data->hasFormat(this->layerMimeType);
}

bool LayerListModel::dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                                  const QModelIndex &parent)
{
    Q_UNUSED(column);

    if (!this->canDropMimeData(data, action, row, column, parent)) {
        return false;
    }

    if (action == Qt::IgnoreAction) {
        return true;
    }

    int destinationRow = row;
    if (destinationRow < 0) {
        destinationRow = parent.isValid() ? parent.row() : this->rowCount();
    }

    QByteArray encodedData = data->data(this->layerMimeType);
    QDataStream stream(&encodedData, QIODevice::ReadOnly);
    int sourceRow = -1;
    stream >> sourceRow;

    if (sourceRow < 0 || sourceRow >= this->rowCount()) {
        return false;
    }

    // A move, announced as a move. This used to reset the model, which had two
    // costs: a reset emits neither dataChanged nor rowsMoved, so the view that
    // renders on dataChanged never repainted — the new stacking order only
    // appeared when something else provoked a render, such as clicking on the
    // VTK widget — and a reset invalidates every persistent index, so the
    // selection fell back to the first layer and the Layer Settings panel
    // stopped describing the layer the user had just dragged.
    //
    // beginMoveRows' destination is an insert-before position, which is exactly
    // what dropMimeData is handed, so the two conventions agree. It rejects a
    // move onto the row's own position; ImageLayerSet::moveLayer rejects the
    // same case, and the check here keeps the two from disagreeing.
    if (destinationRow >= sourceRow && destinationRow <= sourceRow + 1) {
        return false;
    }
    if (!this->beginMoveRows(QModelIndex(), sourceRow, sourceRow, QModelIndex(),
                             destinationRow)) {
        return false;
    }
    const bool moved = this->layerSet->moveLayer(sourceRow, destinationRow);
    if (moved) {
        // The ticks and the names follow their layers, not their rows: a name left
        // on its row would label whichever layer lands there (#879).
        const int insertIndex = sourceRow < destinationRow ? destinationRow - 1 : destinationRow;
        m_rows.afterMove(sourceRow, insertIndex);
    }
    this->endMoveRows();

    if (!moved) {
        // Unreachable unless the two validations drift apart. If they ever do,
        // the view has been told about a move that did not happen, and a stale
        // view is worse than a slow one: resynchronise it from scratch.
        this->beginResetModel();
        this->endResetModel();
        return false;
    }

    return true;
}

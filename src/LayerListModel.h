#ifndef LayerListModel_h
#define LayerListModel_h

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include <functional>
#include <memory>
#include <string>

#include "LayerCardRoles.h"
#include "app/LayerSelection.h"
#include "LayerValueUnit.h"
#include "LutScale.h"

struct ImageLayerLoadResult;

class ImageLayerSet;
class vtkImageData;
class vtkImageSlice;
class vtkLookupTable;

/**
 * Layer List Model used in vtkWindowImage
 */
class LayerListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    /// Role of the "Blend" tick of a layer (bool): whether the layer is in the
    /// set that Additive Blend, RGB Composite and Blink act on (#577). Apart
    /// from Qt::CheckStateRole, which is visibility.
    static constexpr int BlendTickRole = visivo::layercard::BlendTick;

    /**
   * Layer List Model used in vtkWindowImage
   * @param filepath FITS absolute path for the Master Layer
   */
    explicit LayerListModel(const std::string &filepath, QObject *parent = nullptr);
    explicit LayerListModel(const ImageLayerLoadResult &masterResult, QObject *parent = nullptr);
    ~LayerListModel() override;

    /**
   * @return Master layer's vtkImageSlice
   */
    vtkImageSlice *getMasterLayerActor() const;

    /**
   * @return index of the Master Layer
   */
    int getMasterIndex() const;

    /**
   * Add a new Layer to the model
   * @param filepath FITS absolute filepath
   * @return the vtkImageSlice of the added layer
   */
    vtkImageSlice *addLayer(const std::string &filepath);
    vtkImageSlice *addLayer(const ImageLayerLoadResult &result);
    vtkImageSlice *replaceMasterLayer(const ImageLayerLoadResult &result);
    vtkImageSlice *updateMasterLayer(const ImageLayerLoadResult &result);

    /**
   * Remove a layer from the model and free its image. The master layer cannot
   * be removed. The row names the user gave to the layers below it move up with
   * them.
   * @param row layer row
   * @return false for the master layer or a row out of range
   */
    bool removeLayer(int row);

    /**
   * @param index inside the model
   * @param x pixel coordinate
   * @param y pixel coordinate
   * @return pixel valye
   */
    float getPixelValue(int index, int x, int y) const;

    /**
   * @param index
   * @return vtkImageData associated to the layer
   */
    vtkImageData *getImageData(int index) const;

    /**
   * @param index
   * @return vtkLookupTable associated to the layer
   */
    vtkLookupTable *getLookupTable(int index) const;

    /**
   * @param index layer row
   * @return the file the layer was loaded from (empty for a row out of range)
   */
    QString layerFilepath(int index) const;

    /**
   * @param index
   * @return layer's opacity [0, 1]
   */
    double getLayerOpacity(int index) const;

    /**
   * Set the Layer Opacity
   * @param index
   * @param opacity value in [0, 1]
   */
    void setLayerOpacity(int index, double opacity);

    /**
   * @param index
   * @return true if vtkLookupTable is using Log scaling
   */
    bool usingLogScale(int index) const;

    /**
   * Set vtkLookupTable log scale flag
   * @param index
   * @param flag
   */
    void setLogScale(int index, bool flag);

    /**
   * @param index
   * @return the colour-scale stretch applied to this layer's LUT
   */
    LutScale::Mode scaleMode(int index) const;

    /**
   * @param index
   * @return the Power-stretch exponent (γ) tracked for this layer
   */
    double scaleGamma(int index) const;

    /**
   * Apply a colour-scale stretch (Linear/Log/Sqrt/Square/Power) to a layer.
   * @param index
   * @param mode stretch mode
   * @param gamma exponent for the Power mode (ignored otherwise)
   */
    void setScaleMode(int index, LutScale::Mode mode, double gamma);

    /**
   * @param index layer row
   * @return the unit the layer's values are held in (issue #882); the file's own when it was
   *         never changed
   */
    LayerValueUnit valueUnit(int index) const;

    /**
   * Show a layer in another brightness unit: its values and colour range times @p factor.
   * @param index layer row
   * @param factor new scale over the old one
   * @param now the unit it holds from here on
   */
    void rescaleValues(int index, double factor, const LayerValueUnit &now);

    /**
   * @param index
   * @return Color map used by vtkLookupTable
   */
    std::string getColorMapName(int index) const;

    /**
   * Set layer's color map
   * @param index
   * @param name Color map name
   */
    void setColorMap(int index, const std::string &name);

    /**
     * Override the display name shown in the layer list for @p row.
     * Passing an empty string removes the override (reverts to filename).
     */
    void setLayerDisplayName(int row, const QString &name);

    vtkImageSlice *getLayerActor(int index) const;

    /// The rows ticked for Blend, as the user left them (may name a row that
    /// no longer exists only for the instant of a removal).
    QSet<int> blendTicked() const { return m_rows.ticks; }
    void setBlendTicked(int row, bool ticked);
    void clearBlendTicks();

    /// The two layers of a Swipe, shown as L / R (or T / B) chips on their cards
    /// (issue #860). @p names is two letters. A click on a chip is not applied here:
    /// the model says so with compareSideRequested() and the window moves the layer.
    void setCompareSides(int firstRow, int secondRow, const QString &names);
    void clearCompareSides();

    /// Which layers are on, one entry per row.
    QList<bool> visibility() const;
    /// Show exactly these layers (one entry per row) and tell the views once:
    /// Step and Blink change every layer at a time, and one change per layer
    /// would be one render per layer.
    void applyVisibility(const QList<bool> &visible);

    /// What the visibility boxes show, when it is not what the actors do: the
    /// additive composite hides every layer actor, and the boxes then keep
    /// showing the user's own choice. @p shown answers for a row; empty = the
    /// actors. Clicks toggle what is shown, so the box follows the user's intent.
    using ShownVisibility = std::function<bool(int row)>;
    void setShownVisibility(ShownVisibility shown);

    // Basic functionality:
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    // Editable:
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    // Drag and Drop
    Qt::DropActions supportedDropActions() const override;
    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                         const QModelIndex &parent);
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                      const QModelIndex &parent) override;

signals:
    /// A side chip of a layer card was clicked: @p side 1 is the first layer of the
    /// pair (L or T), 2 the second (R or B).
    void compareSideRequested(int row, int side);

private:
    std::unique_ptr<ImageLayerSet> layerSet;
    QString layerMimeType;
    visivo::layersel::RowState m_rows;          ///< names (row → label) and Blend ticks, by row
    ShownVisibility m_shownVisibility;
    bool m_compareSides{ false };               ///< a Swipe is on: the cards show side chips
    int m_sideFirstRow{ -1 };
    int m_sideSecondRow{ -1 };
    QString m_sideNames;
};

#endif

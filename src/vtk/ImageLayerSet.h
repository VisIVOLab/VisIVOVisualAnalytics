#ifndef ImageLayerSet_h
#define ImageLayerSet_h

#include <memory>
#include <string>
#include <vector>

#include "LayerValueUnit.h"
#include "LutScale.h"

struct ImageLayerLoadResult;

class ImageLayer;
class vtkImageData;
class vtkImageSlice;
class vtkLookupTable;

class ImageLayerSet
{
public:
    explicit ImageLayerSet(const std::string &masterFilepath);
    explicit ImageLayerSet(const ImageLayerLoadResult &masterResult);
    ~ImageLayerSet();

    int size() const;
    int masterIndex() const;

    vtkImageSlice *masterLayerActor() const;
    vtkImageSlice *layerActor(int index) const;

    float pixelValue(int index, int x, int y) const;
    vtkImageData *imageData(int index) const;
    vtkLookupTable *lookupTable(int index) const;

    double layerOpacity(int index) const;
    void setLayerOpacity(int index, double opacity);

    bool usingLogScale(int index) const;
    void setLogScale(int index, bool flag);

    LutScale::Mode scaleMode(int index) const;
    double scaleGamma(int index) const;
    void setScaleMode(int index, LutScale::Mode mode, double gamma);

    /// The unit the layer's values are held in, and a change of it (ImageLayer::rescaleValues);
    /// the file's own for a row out of range.
    LayerValueUnit valueUnit(int index) const;
    void rescaleValues(int index, double factor, const LayerValueUnit &now);

    std::string colorMapName(int index) const;
    void setColorMap(int index, const std::string &name);

    std::string filepath(int index) const;
    bool isVisible(int index) const;
    void setVisible(int index, bool visible);

    vtkImageSlice *addLayer(const std::string &filepath);
    vtkImageSlice *addLayer(const ImageLayerLoadResult &result);
    vtkImageSlice *replaceMasterLayer(const ImageLayerLoadResult &result);
    vtkImageSlice *updateMasterLayer(const ImageLayerLoadResult &result);
    bool moveLayer(int sourceIndex, int destinationRow);
    /// Drop a layer and free its image. The master layer cannot go: every other
    /// layer is aligned to it. False for the master or an index out of range.
    bool removeLayer(int index);

private:
    std::string masterFilepath;
    int masterIdx;
    std::vector<std::unique_ptr<ImageLayer>> layers;

    bool isValidIndex(int index) const;
    void registerLayerToMaster(ImageLayer &layer);
    void refreshLayerNumbers();
};

#endif

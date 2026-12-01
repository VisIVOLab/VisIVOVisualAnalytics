#ifndef ImageLayerController_h
#define ImageLayerController_h

#include <string>

class LayerListModel;
class vtkImageStack;
class LutColourBar;

class ImageLayerController
{
public:
    struct LayerViewState
    {
        std::string colorMapName;
        bool usingLogScale;
        int opacityPercent;
        bool valid;
    };

    ImageLayerController(LayerListModel &layers, vtkImageStack *stack, LutColourBar *colourBar);

    void setCurrentColorMap(int index, const std::string &name);
    void setCurrentLogScale(int index, bool enabled);
    void setCurrentOpacity(int index, double opacity);

    LayerViewState layerViewState(int index) const;
    void activateLayer(int index);
    /// The layer the colour bar shows (the one activateLayer last took).
    int activeLayer() const { return this->active; }

private:
    LayerListModel &layers;
    vtkImageStack *stack;
    LutColourBar *colourBar;
    int active{ 0 };

    bool isValidIndex(int index) const;
};

#endif

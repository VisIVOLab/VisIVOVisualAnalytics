#ifndef CuttingPlaneColours_h
#define CuttingPlaneColours_h

// CuttingPlaneColours.h
// What textures the 3-D view's cutting plane: always the cube's current channel. The 2-D slice
// may show a map as its background (issue #1094), and then its table is the map's: the plane
// keeps the channel's own, copied before the map's look went on.

#include "vtk/LutScale.h"

#include <vtkAlgorithmOutput.h>
#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkSmartPointer.h>

#include <algorithm>

/// Reverses a table's colour ramp in place (range and stretch unchanged).
inline void invertTable(vtkLookupTable *lut)
{
    for (vtkIdType i = 0, j = lut->GetNumberOfTableValues() - 1; i < j; ++i, --j) {
        double a[4], b[4];
        lut->GetTableValue(i, a);
        lut->GetTableValue(j, b);
        lut->SetTableValue(i, b);
        lut->SetTableValue(j, a);
    }
}

/// A channel's own range on its table (``lo``..``hi``), as a new channel sets it when the range
/// is not locked. Under a log stretch the low end comes from the pixels: the channel's minimum is
/// negative wherever there is noise. A channel with no positive value keeps the floor in force.
inline void followChannelRange(vtkLookupTable *lut, LutScale::Mode mode, vtkImageData *image,
                               double lo, double hi)
{
    if (mode == LutScale::Mode::Log) {
        const double floorValue = LutScale::sampledPositiveFloor(image);
        lo = floorValue > 0.0 ? floorValue : lut->GetTableRange()[0];
        hi = std::max(hi, lo * (1.0 + 1e-6));
    }
    LutScale::setRange(lut, mode, lo, hi);
}

class CuttingPlaneColours
{
public:
    /// The slice's table, which colours the plane while the slice shows the channel.
    void setSliceTable(vtkLookupTable *slice)
    {
        m_slice = slice;
        this->followSlice();
    }
    /// The channel on the plane (a placeholder before the first one).
    void setChannel(vtkImageData *image) { m_colors->SetInputData(image); }
    /// Before a map's look goes on the slice's table: the plane keeps what that table held.
    void keepChannelLook()
    {
        m_channel->DeepCopy(m_slice);
        m_colors->SetLookupTable(m_channel);
    }
    /// The slice shows the channel again: one table for both.
    void followSlice() { m_colors->SetLookupTable(m_slice); }

    /// The table the plane is coloured by.
    vtkLookupTable *table() const
    {
        return vtkLookupTable::SafeDownCast(m_colors->GetLookupTable());
    }
    vtkAlgorithmOutput *outputPort() { return m_colors->GetOutputPort(); }

private:
    vtkNew<vtkImageMapToColors> m_colors;
    vtkNew<vtkLookupTable> m_channel;
    vtkSmartPointer<vtkLookupTable> m_slice;
};

#endif // CuttingPlaneColours_h

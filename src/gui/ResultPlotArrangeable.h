#pragma once
// ResultPlotArrangeable.h
// What a result tab with several plots in it (the row and the column profile of an image) says to
// the result row, so that ONE side-by-side / stacked switch of the row arranges every such tab
// (#883). A tab with one plot does not implement it and gets no switch.

class ResultPlotArrangeable
{
public:
    virtual ~ResultPlotArrangeable() = default;
    /// True while the tab draws more than one plot (a profile of a path has one).
    virtual bool hasSeveralPlots() const = 0;
    /// One above the other (true) or side by side (false).
    virtual void setPlotsStacked(bool stacked) = 0;
};

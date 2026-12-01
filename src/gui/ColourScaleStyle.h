#pragma once

// ColourScaleStyle.h
// The colour bar of the QCustomPlot views (PV diagram, channel maps, the phase
// diagram) in the look of the one colour bar every other viewer draws
// (VolumeColorbar, issue #682): the same strip width, the same type, five
// labelled ticks and the quantity with its unit as the title. The scale stays in
// its own cell of the plot's layout, beside the data, so it is never over it.

#include "ColourBarLayout.h"
#include "VolumeColorbar.h"

#include "qcustomplot/qcustomplot.h"

#include <QString>

namespace visivo {

inline void styleColourScale(QCPColorScale *scale, const QString &title)
{
    if (!scale)
        return;
    const QFont font = VolumeColorbar::barFont();
    scale->setBarWidth(colourbar::kSwatchWidth);
    QCPAxis *axis = scale->axis();
    axis->setTickLabelFont(font);
    axis->setLabelFont(font);
    axis->setTickLength(0, colourbar::kTickLength);
    axis->setSubTickLength(0, 0);
    axis->setTickLabelPadding(colourbar::kTickLength);
    axis->ticker()->setTickCount(5);   // five labelled values, as the bar everywhere
    axis->setLabel(title);
}

} // namespace visivo

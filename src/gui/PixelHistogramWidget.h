#pragma once
// PixelHistogramWidget.h
// The pixel histogram of the image and cube windows: a bar chart of the displayed values with
// two markers, Low and High, that are the colour range. The markers are dragged on the plot
// and the colour range follows while they move. One widget for both windows (the cube's slice
// histogram was a copy of the image's); the rules are in HistogramModel.h.
//
// The widget owns a sorted sample of the values (up to ~500 000 doubles) and nothing else: it
// is deleted with its tab or window, which frees the sample.

#include "HistogramModel.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QWidget>

#include <vector>

class vtkImageData;
class QCPBars;
class QCPItemLine;
class QCPItemText;
class QCheckBox;
class QCustomPlot;
class QLabel;

class PixelHistogramWidget : public QWidget
{
    Q_OBJECT
public:
    /// @p sorted: the finite values, ascending (at least two different ones). @p unit: the
    /// unit the values are shown in (empty: none). @p low / @p high: the colour range now.
    PixelHistogramWidget(std::vector<double> sorted, const QString &unit, double low, double high,
                         QWidget *parent = nullptr);

    /// The finite values of @p image, sorted ascending: every pixel up to about half a million,
    /// a regular sub-sample beyond (the stride used is written to @p stride when given). The
    /// one sampling both windows hand to the widget.
    static std::vector<double> sampleOf(vtkImageData *image, int *stride = nullptr);

    /// Another sample (the displayed unit changed, a new slice): the plot is redrawn, the
    /// markers keep @p low / @p high. The old sample is freed.
    void setSample(std::vector<double> sorted, const QString &unit, double low, double high);
    /// The colour range was changed elsewhere (the colour-map editor): the markers follow.
    /// Ignored while a marker is being dragged.
    void setMarkers(double low, double high);
    /// The range the colour map really has now. A logarithmic stretch cannot start at or
    /// below zero: it floors the low end. The markers keep the value the user dragged them to;
    /// where the map differs, a dotted line and the label say so.
    void setApplied(double low, double high);
    /// One line above the plot (what the sample is); empty hides it.
    void setInfoText(const QString &text);

    double low() const { return m_range.low; }
    double high() const { return m_range.high; }
    bool dragging() const { return m_dragging != visivo::histogram::Marker::None; }

signals:
    /// The user moved a marker: the colour range is now [low, high]. @p finished: the button
    /// went up (the signal while dragging is throttled; the last one is never skipped).
    void rangeEdited(double low, double high, bool finished);

protected:
    /// Label widths are measured against the plot's width: place them again when it changes.
    void resizeEvent(QResizeEvent *event) override;

private:
    void rebin();
    void placeMarkers();
    void emitRange(bool finished);
    bool sampleUsable() const;

    QPointer<QCustomPlot> m_plot;
    QPointer<QCPBars> m_bars;
    QPointer<QCPItemLine> m_lowLine, m_highLine;
    QPointer<QCPItemText> m_lowLabel, m_highLabel;
    QPointer<QCPItemLine> m_lowApplied, m_highApplied;
    QPointer<QCheckBox> m_robust, m_log;
    QPointer<QLabel> m_rangeLabel, m_info;

    std::vector<double> m_values;
    QString m_unit;
    double m_dataMin{ 0.0 }, m_dataMax{ 0.0 };
    double m_robustMin{ 0.0 }, m_robustMax{ 0.0 };
    bool m_robustUsable{ false };
    visivo::histogram::Bins m_bins;
    visivo::histogram::Range m_range;
    visivo::histogram::Marker m_dragging{ visivo::histogram::Marker::None };
    int m_pressPx{ 0 };               ///< where the pointer went down (plot px)
    bool m_pastThreshold{ false };    ///< it has moved far enough since to take the marker along
    bool m_moved{ false };   ///< the marker under the pointer changed value since the press
    QElapsedTimer m_throttle;
    visivo::histogram::Range m_lastEmitted;
    visivo::histogram::Range m_applied;
    bool m_hasApplied{ false };
};

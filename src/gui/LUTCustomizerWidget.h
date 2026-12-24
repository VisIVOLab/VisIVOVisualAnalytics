#ifndef LUTCustomizerWidget_h
#define LUTCustomizerWidget_h

#include <vtkSmartPointer.h>

#include <QWidget>

#include <optional>
#include <vector>

#include "LutHistogram.h"
#include "LutLogFloor.h"
#include "LutScale.h"

class QAbstractButton;
class QCPAbstractItem;
class QCPItemStraightLine;
class QCPItemText;
class QDoubleSpinBox;
class QLabel;
class vtkImageData;
class vtkLookupTable;

QT_BEGIN_NAMESPACE
namespace Ui {
class LUTCustomizerWidget;
}
QT_END_NAMESPACE

// The colour map editor: histogram with the Min / Max lines, the colour map, the
// scale (Linear / Log / Sqrt / Square / Power) and its exponent. ONE editor,
// hosted two ways: LUTCustomizerDialog (the floating window) and the colour map
// panel under a viewer. A host binds it to a layer with init() and rebinds it
// when the selected layer changes.
class LUTCustomizerWidget : public QWidget
{
    Q_OBJECT

public:
    explicit LUTCustomizerWidget(QWidget *parent = nullptr);
    ~LUTCustomizerWidget() override;

    void init(vtkImageData *dataset, vtkLookupTable *lut);
    // Variant that seeds the colour-scale mode + gamma from the owning layer so
    // the editor reopens showing the stretch currently applied.
    void init(vtkImageData *dataset, vtkLookupTable *lut, LutScale::Mode mode, double gamma);
    // Variant for a layer with no voxels here (a 3-D view drawn only on the
    // backend): plots the backend's histogram, or says it is loading.
    void init(const visivo::LutHistogram &histogram, vtkLookupTable *lut, LutScale::Mode mode,
              double gamma);
    // The backend's counts changed while the editor is open on them: replaces
    // the plotted counts and the axis. A Min, Max, map or scale the user has
    // not touched since init() follows the layer (its range may be what just
    // became known); one they changed or are typing stays theirs.
    void setHistogram(const visivo::LutHistogram &histogram, LutScale::Mode mode, double gamma);
    bool showsBackendHistogram() const { return m_backendHist.has_value(); }

    /// The unit named beside Min and Max: that of the values of what it is bound
    /// to (empty: none).
    void setValueUnit(const QString &unit);

    LutScale::Mode scaleMode() const { return m_scaleMode; }
    double scaleGamma() const { return m_gamma; }

    // The shape the colour map panel gives it, set once right after
    // construction: the layer is edited as the controls change (no Apply), the
    // plot sits beside the controls (a panel under a view is wide and short,
    // the floating window narrow and tall), and an "Open in window" button.
    void setPanelMode();
    bool liveApply() const { return m_live; }

    /// Whether Min or Max was typed, dragged or reset since the last apply (or since the
    /// editor was bound). Read by the host from its lutUpdated slot, to tell a range the
    /// user chose from a colour map or scale edit that only rewrote the same table.
    bool rangeEdited() const { return m_rangeEdited; }

    /// What happened to one end of the range since the last apply: nothing, a value typed or
    /// dragged, or the end put back on the data's own extreme (the reset button). Lets a host
    /// keep an end it calls "auto" until the user really sets it.
    enum class RangeEnd { Untouched, Typed, Reset };
    RangeEnd minEnd() const { return m_minEnd; }
    RangeEnd maxEnd() const { return m_maxEnd; }

    /// A host with an end of its own range that follows the data ("auto", as the simulation
    /// fields have) answers a typed Min above Max, or Max below Min, by moving the other end:
    /// the editor then emits lutUpdated with rangeCrossed() true, the typed values in
    /// requestedMin()/requestedMax(), and the table untouched. Without it (the default: a
    /// layer's range is only what is set) a crossed range is refused with a note and the two
    /// fields marked. Two ends both typed in the same edit and crossing are refused either way.
    void setHostMovesCrossedEnd(bool on) { m_hostMovesCrossedEnd = on; }
    bool rangeCrossed() const { return m_rangeCrossed; }
    double requestedMin() const { return m_requested[0]; }
    double requestedMax() const { return m_requested[1]; }
    /// Called by the host from its lutUpdated slot, when rangeCrossed(): it cannot move the other
    /// end (the user fixed it earlier). The edit is not applied, \a why goes to the note line and
    /// the fields are marked, as for a range the editor refuses itself.
    void refuseCrossedRange(const QString &why)
    {
        m_crossedRefusal = why;
    }

    /// Shows the table's range in the Min and Max fields: the host changed it after the edit
    /// (it moved an end, floored a Log range, or the layer's plane changed). With
    /// \a onlyUntouched an end the user has typed or dragged and not applied keeps their value.
    void showLutRange(bool onlyUntouched = false);

    /// Let go of the image and the table (the layer they belonged to is gone) and
    /// disable the controls until the next init().
    void unbind();

signals:
    void lutUpdated();
    // The Close button was pressed; the host decides what closing means.
    void closeRequested();
    // "Open in window" in the panel: the host swaps the panel for the dialog.
    void popOutRequested();

private slots:
    void resetMin();
    void resetMax();

    void pickReferenceLine(QMouseEvent *event);
    void moveReferenceLine(QMouseEvent *event);
    void deselectReferenceLine();
    void updateReferenceLines();

    void updateLut();
    /// The note line says why the range was not applied, and the two fields are marked;
    /// cleared (the usual hint back) by the next range that is applied or the next binding.
    void showRangeProblem(const QString &why);
    void clearRangeProblem();
    void buttonClicked(QAbstractButton *btn);
    void changeAxisScaling(bool logarithmic);
    void changeScaleMode(int index);

private:
    Ui::LUTCustomizerWidget *ui;
    QCPItemStraightLine *refLineMin;
    QCPItemStraightLine *refLineMax;
    QCPItemStraightLine *selectedLine;
    /// The Min or Max line within a few pixels of plot x \a px, or none.
    QCPItemStraightLine *referenceLineAt(int px) const;
    QDoubleSpinBox *gammaSpin = nullptr;
    QLabel *gammaLabel = nullptr;
    QLabel *m_hint = nullptr;
    QCPItemText *m_plotNote = nullptr;
    std::optional<visivo::LutHistogram> m_backendHist;   ///< set: no dataset, these counts

    vtkSmartPointer<vtkImageData> dataset;
    vtkSmartPointer<vtkLookupTable> lut;
    double datasetRange[2];
    // What init() put in the controls, to tell later whether the user changed them.
    double m_shownRange[2] = { 0.0, 0.0 };
    QString m_shownMap;
    int m_shownMode = 0;
    double m_shownGamma = 2.0;
    LutScale::Mode m_scaleMode = LutScale::Mode::Linear;
    double m_gamma = 2.0;
    bool m_live = false;
    bool m_initialising = false;   ///< init() is filling the controls: not an edit
    bool m_rangeEdited = false;    ///< see rangeEdited()
    RangeEnd m_minEnd = RangeEnd::Untouched;   ///< see minEnd()
    RangeEnd m_maxEnd = RangeEnd::Untouched;
    bool m_hostMovesCrossedEnd = false;   ///< see setHostMovesCrossedEnd()
    bool m_rangeCrossed = false;
    QString m_crossedRefusal;   ///< set by the host during a crossed emit: see refuseCrossedRange()
    double m_requested[2] = { 0.0, 0.0 };
    QString m_defaultHint;
    bool m_lineDragged = false;    ///< a Min/Max line moved since the last release
    visivo::LutLogFloor m_logFloor;   ///< the Min the Log scale's floor replaced

    void setLiveApply();
    void setWideLayout();
    void setupPlot();
    void bindLut(vtkLookupTable *lut, LutScale::Mode mode, double gamma);
    void plotHistogram();
    void drawHistogram(const std::vector<double> &bins, double minValue, double maxValue);
    void drawHistogramNote(const QString &text);
    double positiveFloor() const;
};

#endif

#ifndef LUTCustomizerDialog_h
#define LUTCustomizerDialog_h

#include <QDialog>

#include "LUTCustomizerWidget.h"

class vtkImageData;
class vtkLookupTable;

// The colour map editor in its own floating window. The editor itself is
// LUTCustomizerWidget, which the colour map panel hosts as well; this class is
// the window around it and keeps the API every caller already uses.
class LUTCustomizerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LUTCustomizerDialog(QWidget *parent = nullptr);

    void init(vtkImageData *dataset, vtkLookupTable *lut)
    {
        m_editor->init(dataset, lut);
    }
    // Variant that seeds the colour-scale mode + gamma from the owning layer so
    // the dialog reopens showing the stretch currently applied.
    void init(vtkImageData *dataset, vtkLookupTable *lut, LutScale::Mode mode, double gamma)
    {
        m_editor->init(dataset, lut, mode, gamma);
    }

    LutScale::Mode scaleMode() const { return m_editor->scaleMode(); }
    double scaleGamma() const { return m_editor->scaleGamma(); }
    LUTCustomizerWidget *editor() const { return m_editor; }

signals:
    void lutUpdated();

private:
    LUTCustomizerWidget *m_editor;
};

#endif

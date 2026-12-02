#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <vtkSmartPointer.h>

#include <functional>
#include <utility>

#include "LutScale.h"
#include "VolumeColorbar.h"

class QWidget;
class vtkCallbackCommand;
class vtkObject;
class vtkScalarsToColors;

/// Keeps a VolumeColorbar in step with a VTK lookup table (issue #682): the one
/// colour bar that replaces every viewer's vtkScalarBarActor, so a 2-D image, a
/// map, a point set and a volume show the same bar. It reads the table's colours
/// and range and writes the bar's colours and ticks (the same scale rule as the
/// 3-D bar, LutScale), and follows the table: a change to it (range, colour
/// map, scale) rebuilds the bar once, on the next turn of the event loop.
class LutColourBar : public QObject
{
    Q_OBJECT

public:
    /// The bar is a child of `host`, which is a ColourBarColumn for the views
    /// that reserve a strip, or the render widget whose gutter holds the bar.
    LutColourBar(QWidget *host, QObject *parent = nullptr);
    ~LutColourBar() override;

    VolumeColorbar *bar() const { return m_bar; }

    /// The table the bar shows; null shows nothing.
    void setLookupTable(vtkScalarsToColors *lut);
    /// The scale the table's colours are laid on (LutScale); Linear by default.
    /// Asked at every rebuild, so a window can hand over its current choice.
    void setScale(std::function<std::pair<LutScale::Mode, double>()> scale);
    /// Above the bar: the quantity and its unit.
    void setTitle(const QString &title);
    /// Under the title (the bar's note line).
    void setNote(const QString &note);
    /// Shown or not; a hidden bar takes no room in its column.
    void setShown(bool shown);
    bool isShown() const { return m_shown; }

    /// Rebuilds the bar now, from the table's present state.
    void refresh();
    /// Rebuilds it only when the table changed since the last time (a layout
    /// that measures the bar asks first, so it never reads a stale width).
    void ensureCurrent();

private:
    void scheduleRefresh();
    static void onModified(vtkObject *caller, unsigned long event, void *client, void *data);

    QPointer<VolumeColorbar> m_bar;
    vtkSmartPointer<vtkScalarsToColors> m_lut;
    vtkSmartPointer<vtkCallbackCommand> m_observer;
    unsigned long m_observerTag{ 0 };
    std::function<std::pair<LutScale::Mode, double>()> m_scale;
    QString m_title;
    QString m_note;
    bool m_shown{ true };
    bool m_pending{ false };
    unsigned long m_seenMTime{ 0 };
};

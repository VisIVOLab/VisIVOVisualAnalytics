#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <vtkSmartPointer.h>

#include <array>
#include <functional>
#include <optional>
#include <utility>

#include "LutScale.h"
#include "VolumeColorbar.h"

class QWidget;
class vtkCallbackCommand;
class vtkObject;
class vtkRenderWindow;
class vtkRenderer;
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

    /// For a 2-D view whose bars stand in the gutter of its render widget @p host: keeps the
    /// column of all the bars shown on it clear of what @p renderer draws, zoomed or not
    /// (CubeGeom::addColumnPlate, #1080). Call it once, before the view adds its axis labels.
    static void keepDataClear(QWidget *host, vtkRenderWindow *window, vtkRenderer *renderer);
    /// A movie frame of such a view, as it stands on screen: what @p renderer draws, in the
    /// view's own shape and layout (the axis labels and titles are laid out in its pixels,
    /// #1086), with the bars shown on @p host painted over their column (they are widgets, not
    /// part of the render), fitted into @p frame on the view's background. A frame larger than
    /// the view is rendered at that size, not enlarged (renderexport::renderMagnified, which
    /// @p pixelScale is for). Null, with @p error, if the view cannot be read back.
    static QImage frameWithBars(vtkRenderWindow *window, vtkRenderer *renderer, QWidget *host,
                                const QSize &frame, QString *error = nullptr,
                                const std::function<void(double)> &pixelScale = {});

    /// Writes @p lut's colours and ticks, laid on its scale, into @p bar. What every bar here
    /// shows; also for a bar that follows a table only at times (the 3-D cutting plane's).
    static void showTable(VolumeColorbar &bar, vtkScalarsToColors *lut, LutScale::Mode mode,
                          double gamma, const std::array<float, 3> &gain = { 1.f, 1.f, 1.f });

    /// The table the bar shows; null shows nothing.
    void setLookupTable(vtkScalarsToColors *lut);
    /// The scale the table's colours are laid on (LutScale); Linear by default.
    /// Asked at every rebuild, so a window can hand over its current choice.
    void setScale(std::function<std::pair<LutScale::Mode, double>()> scale);
    /// The range the bar's labels may take over everything the table will show (the whole
    /// cube, for a slice bar), asked at every rebuild. The bar keeps room for the widest label
    /// of that range, so its width does not follow the channel on screen and the picture
    /// beside it does not change size (#841).
    void setLabelHull(std::function<std::optional<std::pair<double, double>>()> hull);
    /// Several ranges the table will take in turn (the image window's layers), asked at every
    /// rebuild: the bar keeps room for the widest label of any of them, so stepping from one to
    /// another does not change its width (#855). Counts on top of a label hull, if one is set.
    void setLabelRanges(std::function<QList<std::pair<double, double>>()> ranges);
    /// The bar keeps the widest labels it has shown, until its quantity or scale changes: for a
    /// bar whose whole range is not known (a pane's variable), and on top of a hull for the
    /// rare channel whose range is so narrow that its labels need more digits than the hull's.
    void setKeepWidestLabels(bool on);
    /// A factor on each colour channel of the table's colours (default 1): the bar of a
    /// layer in the Blend shows the colours the picture adds, after its hue balance.
    void setChannelGain(const std::array<float, 3> &gain);
    /// Above the bar: the quantity and its unit.
    void setTitle(const QString &title);
    /// Under the title (the bar's note line).
    void setNote(const QString &note);
    /// The bar keeps its note when it goes slim (the unit line of a Blend channel, #948).
    void setSlimNote(bool on);
    /// The untruncated title when `setTitle` got a shortened one, and the file it names
    /// (VolumeColorbar::Look::fullTitle, fileName).
    void setFullTitle(const QString &title, const QString &fileName = QString());
    /// Shown or not; a hidden bar takes no room in its column.
    void setShown(bool shown);
    bool isShown() const { return m_shown; }

    /// Rebuilds the bar now, from the table's present state.
    void refresh();
    /// Rebuilds it only when the table changed since the last time (a layout
    /// that measures the bar asks first, so it never reads a stale width).
    void ensureCurrent();

signals:
    /// The bar was rebuilt from the table (a view of the same colours follows it).
    void refreshed();

private:
    void scheduleRefresh();
    static void onModified(vtkObject *caller, unsigned long event, void *client, void *data);

    QPointer<VolumeColorbar> m_bar;
    vtkSmartPointer<vtkScalarsToColors> m_lut;
    vtkSmartPointer<vtkCallbackCommand> m_observer;
    unsigned long m_observerTag{ 0 };
    std::function<std::pair<LutScale::Mode, double>()> m_scale;
    std::function<std::optional<std::pair<double, double>>()> m_hull;
    std::function<QList<std::pair<double, double>>()> m_ranges;
    std::array<float, 3> m_gain{ 1.f, 1.f, 1.f };
    bool m_keepWidest{ false };
    QString m_keptLabel;                      ///< the widest label shown (m_keepWidest)
    LutScale::Mode m_keptMode{ LutScale::Mode::Linear };
    QString m_title;
    QString m_fullTitle;
    QString m_fileName;
    QString m_note;
    bool m_slimNote{ false };
    bool m_shown{ true };
    bool m_pending{ false };
    unsigned long m_seenMTime{ 0 };
};

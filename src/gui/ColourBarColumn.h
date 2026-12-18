#pragma once

#include <QColor>
#include <QPointer>
#include <QElapsedTimer>
#include <QPair>
#include <QVector>
#include <QWidget>

#include <functional>
#include <optional>

#include "ColourBarLayout.h"
#include "VolumeColorbar.h"

class QPainter;
class QStackedWidget;
class QTimer;

/// A widget other than a VolumeColorbar that stands in the strip (the isosurface legend). The
/// strip counts it in its width and asks it to place itself, left of the bars, whenever a bar
/// or the pane changes.
class ColourBarStripItem
{
public:
    virtual ~ColourBarStripItem() = default;
    /// From the strip's right edge to this item's right edge, as placeInStrip last set it.
    virtual int stripRightOffset() const = 0;
    /// Works out the item's size and place from the bars now in the strip and the pane's width;
    /// never re-fits the strip (the strip is asking).
    virtual void placeInStrip() = 0;
};

/// The strip beside a view that holds its colour bars (issue #682): the bars
/// are never drawn over the data. The view and the column sit side by side in
/// a host (ColourBarColumn::wrap), so the data viewport is narrower by the
/// column, locally, on a streamed frame and in a ray-traced image alike. The
/// column is as wide as the bars in it (VolumeColorbar, IsoLegend: attach them
/// to the column; the bars stand side by side from its right edge, an IsoLegend left of them) and has no width
/// at all when none is shown. Its background is the view's, so the strip reads
/// as part of the picture; a saved picture adds the same strip (see
/// renderexport::Annotations::columnWidth).
class ColourBarColumn : public QWidget
{
    Q_OBJECT

public:
    /// The furthest reach of the VolumeColorbars shown on `host` from the stack's right edge
    /// (their widths and gaps), not counting any ColourBarStripItem; 0 with none.
    static int barsReach(const QWidget *host);
    /// Whether a bar shown on `host` is slim (a narrow pane): the strip then keeps tighter gaps.
    static bool anySlim(const QWidget *host);

    explicit ColourBarColumn(QWidget *parent = nullptr);

    /// Puts a column to the right of `content`: a host holding both takes
    /// `content`'s place in its parent's layout or splitter (a parent with
    /// neither leaves the host to the caller, who adds it). Returns the column;
    /// its parent is the host.
    static ColourBarColumn *wrap(QWidget *content);

    /// Stands the bars side by side by itself, in the order they were added: the
    /// first at the right edge. For a strip whose bars are all its own (the
    /// vector field's); the cube places its fields' bars itself.
    void setAutoStack(bool on) { m_autoStack = on; }

    /// With auto-stacking, keeps the strip within `share` of the host's width (0: no limit): the
    /// bars go slim, then stand in two or three rows one above the other (colourbar::planStack),
    /// so many bars never crowd the picture out (#881, #883). The strip follows the host's size.
    void setMaxShare(double share);

    /// The column keeps the widest form its bars have taken while one is shown (#855), so a view
    /// beside it does not move by a few pixels when the labels change width (the image window
    /// steps through layers whose ranges differ by orders of magnitude). Off by default.
    void setKeepWidest(bool on) { m_keepWidest = on; }

    /// The background of the view the column stands beside.
    void setBackground(const QColor &colour);
    QColor background() const { return m_background; }

    /// The furthest reach of the bars shown on `host` from the stack's right edge (their widths
    /// and gaps); 0 with none.
    static int stackReach(const QWidget *host);
    /// The same reach from what the bars' looks take (VolumeColorbar::widthFor), the figure the
    /// 2-D gutter is made of, not from their geometry, which lags a bar not placed yet.
    static int plotReach(const QWidget *host);
    /// What the bars draw right of the picture in a 2-D pane: the gap to the colour strip and the
    /// stack up to where its labels end (the padding inside the first and the last widget is not
    /// drawn), the pane's right margin not counted; 0 with none. The figure the plot block's
    /// margins are made of.
    static int plotSideExtent(const QWidget *host);
    /// Where the stack's right edge stands in a 2-D `host`, as its distance from the host's right
    /// edge (logical pixels); none puts it back at the column margin. The pane sets it so the
    /// bars stand a fixed gap from the picture, the plot block being centred (#846).
    static void setRightInset(QWidget *host, std::optional<int> pixels);
    static std::optional<int> rightInsetOf(const QWidget *host);
    /// Stands the bars of a 2-D `host` `paneWidth` wide (logical pixels) the gap right of its
    /// picture, which ends at `imageRight`, measured to the colour strip as drawn (the widget
    /// starts a padding earlier): sets the right inset (none for no bars).
    static void standBesidePicture(QWidget *host, double paneWidth, double imageRight);

    /// Like wrap(), but the column is an overlay on `content`, which keeps the host's whole
    /// width and the mouse (#846): the column lets every mouse event through and paints an
    /// opaque plate, in its background colour, only under its bars. It stands right of the box's
    /// framed area (visivo::colourbar::bar3dColumnX) and moves to the pane's edge when the data
    /// reaches it (setDataRightProvider). For the 3-D views.
    static ColourBarColumn *wrapOverlay(QWidget *content);
    /// A control that stands over the bottom of the host, across the column's width too (the 3-D
    /// view's channel strip, #980): the column keeps it above itself whenever it moves or changes
    /// mode, so the strip is never cut where the column begins.
    void keepStripOnTop(QWidget *strip);
    bool isOverlay() const { return m_overlay; }
    /// An overlay whose bars stand beside the view for now (no room to move aside, or a page with
    /// no camera to read), not over it.
    bool isBeside() const { return m_beside; }
    /// The projected right edge of the data in the host's pixels (nothing when the view's camera
    /// is not known: the bars then keep the position they have). Asked by updateAside().
    void setDataRightProvider(std::function<std::optional<double>()> provider);
    /// Reads the camera of one page for setDataRightProvider: `stack` holds the pages of the 3-D
    /// view, `page` is the stack's widget (not necessarily the render widget inside it) whose
    /// camera `dataRight` knows, `view` the widget whose size the projection is made for, and
    /// `dataRight` the data's projected right edge in a view of that size. Called once per page
    /// that has a readable camera (the local one, the streamed one); the page on show answers.
    /// Any other page: the bars keep the position they have.
    void followCamera(QStackedWidget *stack, QWidget *page, QWidget *view,
                      std::function<std::optional<double>(int, int)> dataRight);
    /// Pages of `stack` that have no camera the client can read (a ray-traced picture, a
    /// streamed page whose camera cannot be had): the bars stand BESIDE the view there, so they
    /// never cover data that cannot be seen to move. `noCamera` is asked with the page on show;
    /// refreshMode() says it may answer differently now.
    void keepBesideOn(QStackedWidget *stack, std::function<bool(QWidget *)> noCamera);
    /// Re-decide beside / over and the aside position (a camera or the answer of keepBesideOn
    /// changed).
    void refreshMode();
    /// Keeps the plate in the colour of the page on screen: `backgroundOf(page)` is asked now and
    /// whenever the stack changes page.
    void followPageBackground(QStackedWidget *stack, std::function<QColor(QWidget *page)> backgroundOf);
    /// Decides again whether the bars stand aside (with hysteresis) and places them; a window
    /// calls it after each frame of the 3-D view.
    void updateAside();

    /// The width the colour bars shown on `host` need beside the data: their
    /// furthest reach from the right edge, the gap to the data and the margin; 0
    /// with none. A column is `host` itself; a 2-D view keeps this much gutter.
    static int widthNeeded(const QWidget *host);
    /// The width the bars shown on a 2-D `host` take in their full form, whatever
    /// form they are in now (a narrow pane may have made them slim); 0 with none.
    static int roomIfFull(const QWidget *host);
    /// What fitToPane decided for a 2-D pane.
    struct PaneFit
    {
        visivo::colourbar::BarFit fit = visivo::colourbar::BarFit::Full;
        /// The pane's gutter is to be replaced by `left` and `right` (logical
        /// pixels): the standard gutter would have squeezed the bars.
        bool override = false;
        double left = 0.0;
        double right = 0.0;
    };
    /// Fits the bars of `host`, a pane `paneWidth` wide whose standard gutter is
    /// `standardRight` for the bars, to its width (logical pixels): the full bars
    /// when they fit, else (the Y axis labels having their room first, see
    /// colourbar::planPaneGutter) slim ones, else none, with a hint in the pane's
    /// corner. A bar is never drawn over the data. `axisWanted` is the axis
    /// column the pane would like.
    static PaneFit fitToPane(QWidget *host, double paneWidth, double axisWanted,
                             double standardRight);
    /// Levels every VolumeColorbar on `host` with `span` (top, height); none
    /// puts them back to their default. The host keeps the span, so a bar made
    /// afterwards (a field added to the pane) is as tall as the others.
    static void setSpanOnAll(QWidget *host, std::optional<QPair<int, int>> span);
    /// The span set by setSpanOnAll on `host`, none if it has none.
    static std::optional<QPair<int, int>> spanOf(const QWidget *host);
    /// Keeps the bars of `host` (with no span) `pixels` clear of its bottom edge:
    /// a control laid along the bottom of the view and its strip (the 3-D view's
    /// channel slider) never covers a bar or its caption.
    static void setBottomReserve(QWidget *host, int pixels);
    static int bottomReserveOf(const QWidget *host);

    /// The bars of a strip as they are now, to draw them elsewhere: a saved
    /// picture and the frames of a movie carry the same strip (#682).
    struct Snapshot
    {
        QVector<QPair<VolumeColorbar::Look, int>> bars;   ///< (look, offset from the right)
        int width = 0;                                    ///< the strip's width, 0 for none
        QColor background;
        /// Where the bars sit vertically (top, height) when they are levelled with
        /// the data; none for the default.
        std::optional<QPair<int, int>> span;
    };
    Snapshot snapshot() const;
    /// Paints `snapshot` as the strip of size `strip` (logical pixels); the
    /// painter's origin is the strip's top left.
    static void paint(QPainter &painter, const QSize &strip, const Snapshot &snapshot);

    /// The width the bars in the column need now; 0 with none.
    int reservedWidth() const { return m_width; }

    /// Fits the column to its bars; called when a bar is shown, hidden or
    /// resized.
    void refit();

signals:
    void reservedWidthChanged(int pixels);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;
    void childEvent(QChildEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QColor m_background{ 0, 0, 4 };   // #000004, the scientific colour maps' black
    int m_width{ 0 };
    bool m_keepWidest{ false };
    bool m_autoStack{ false };
    double m_maxShare{ 0.0 };   ///< setMaxShare
    bool m_stacking{ false };
    bool m_overlay{ false };
    QPointer<QWidget> m_topStrip;   ///< keepStripOnTop
    void raiseTopStrip();
    bool m_aside{ false };
    /// An overlay column that stands beside the view for now: for lack of room, or for want of a
    /// camera to read.
    bool m_beside{ false };
    bool m_besideByRoom{ false };   ///< the room's own verdict, with its hysteresis
    struct CameraPage
    {
        QPointer<QWidget> page;
        QPointer<QWidget> view;
        std::function<std::optional<double>(int, int)> dataRight;
    };
    QVector<CameraPage> m_cameraPages;
    QPointer<QStackedWidget> m_cameraStack;
    QPointer<QStackedWidget> m_noCameraStack;
    std::function<bool(QWidget *)> m_noCamera;
    QTimer *m_poll{ nullptr };       ///< looks at the camera now and then (setDataRightProvider)
    QElapsedTimer m_logClock;
    bool m_lastNone{ false };
    double m_lastRight{ 0.0 };   ///< the data's right edge as last logged (log throttle)
    std::function<std::optional<double>()> m_dataRight;
    bool m_placingItems{ false };
    void placeItems();   ///< asks each ColourBarStripItem to place itself
    void stackWithinShare(const QList<VolumeColorbar *> &bars);
    void placeOverlay();
    /// Overlay or beside the view, by the host's shape (visivo::colourbar::bar3dBesideView).
    void updateMode();
};

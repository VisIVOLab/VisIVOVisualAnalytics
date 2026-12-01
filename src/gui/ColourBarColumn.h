#pragma once

#include <QColor>
#include <QPair>
#include <QVector>
#include <QWidget>

#include <optional>

#include "VolumeColorbar.h"

class QPainter;

/// The strip beside a view that holds its colour bars (issue #682): the bars
/// are never drawn over the data. The view and the column sit side by side in
/// a host (ColourBarColumn::wrap), so the data viewport is narrower by the
/// column, locally, on a streamed frame and in a ray-traced image alike. The
/// column is as wide as the bars in it (VolumeColorbar, IsoLegend: attach them
/// to the column; they stand side by side from its right edge) and has no width
/// at all when none is shown. Its background is the view's, so the strip reads
/// as part of the picture; a saved picture adds the same strip (see
/// renderexport::Annotations::columnWidth).
class ColourBarColumn : public QWidget
{
    Q_OBJECT

public:
    /// A widget other than a VolumeColorbar that stands in the strip sets this
    /// property to true (setProperty), and is placed by its own code.
    static constexpr const char *kColourBarItem = "colourBarItem";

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

    /// The background of the view the column stands beside.
    void setBackground(const QColor &colour);
    QColor background() const { return m_background; }

    /// The width the colour bars shown on `host` need beside the data: their
    /// furthest reach from the right edge, the gap to the data and the margin; 0
    /// with none. A column is `host` itself; a 2-D view keeps this much gutter.
    static int widthNeeded(const QWidget *host);
    /// Stops drawing the bars of `host` that do not fit in a gutter of
    /// `gutterPx` (logical pixels): a bar is never drawn over the data.
    static void fitToGutter(QWidget *host, double gutterPx);
    /// Levels every VolumeColorbar on `host` with `span` (top, height); none
    /// puts them back to their default.
    static void setSpanOnAll(QWidget *host, std::optional<QPair<int, int>> span);

    /// The bars of a strip as they are now, to draw them elsewhere: a saved
    /// picture and the frames of a movie carry the same strip (#682).
    struct Snapshot
    {
        QVector<QPair<VolumeColorbar::Look, int>> bars;   ///< (look, offset from the right)
        int width = 0;                                    ///< the strip's width, 0 for none
        QColor background;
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
    bool m_autoStack{ false };
    bool m_stacking{ false };
};

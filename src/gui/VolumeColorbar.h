#pragma once

#include "ColourBarLayout.h"

#include <QColor>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>
#include <optional>

class QFontMetrics;

/// THE colour bar of every viewer (issues #83, #682): the colour map over its
/// Min..Max on the view's scale, its values, a title with the unit, and the
/// threshold below which a volume is transparent (that part of the bar is
/// dimmed; its value is written under the bar, also when it lies outside
/// Min..Max). It is never drawn over the data: the host it is attached to is
/// the reserved strip beside the data, a ColourBarColumn for the 3-D views, the
/// gutter the 2-D views keep right of the image (setVerticalSpan then levels it
/// with the image). Several bars stand side by side (setRightOffset). It lets
/// the mouse through.
///
/// Positions along the bar are fractions of the scale, 0 at the bottom: the
/// host computes them (vtkWindowCube::volumeScalePosition), so the bar reads
/// the same on a linear, log or power scale.
///
/// The ray-traced views draw their bar with the same look (paint), so the bar
/// does not change when the style does.
class VolumeColorbar : public QWidget
{
    Q_OBJECT

public:
    /// What a bar shows.
    struct Look
    {
        QVector<QColor> colours;                 ///< from the bottom of the bar to its top
        QVector<QPair<double, QString>> ticks;   ///< labelled values: (position, text)
        QString title;
        QString note;   ///< under the title: what the picture is (issue #603)
        std::optional<double> threshold;
        QString thresholdCaption;
        /// A label text the bar keeps room for beside its colour strip even when its own
        /// labels are narrower, so its width does not follow the range of the channel on
        /// screen and the picture beside it does not change size (#841).
        QString labelReserve;
        /// The slim bar of a pane too narrow for the full one: no title or caption, the ticks
        /// that fit its height (three on a short bar), a short name and, with slimNote, the
        /// unit, tighter padding (ColourBarLayout.h).
        bool slim = false;
        /// A plot's bar (PV diagram, channel maps): only as wide as its own text needs, with no
        /// caption band, because the space beside a plot is scarce and the bar is levelled with
        /// the plot. A pane's bar is not snug: every pane gives its bar the same width and the
        /// same caption band, so the strips stand alike (#993).
        bool snug = false;
        /// A slim bar keeps its note (the unit of a Blend channel, whose title is dropped with
        /// the rest): without it, many layers leave bars that say nothing of what they show (#948).
        bool slimNote = false;
        /// The whole of the title when `title` was shortened to fit (a layer's file name,
        /// elided); empty when `title` is it. The slim name is made from this (#959).
        QString fullTitle;
        /// The file the title names, when it differs from `fullTitle` (a layer's cutout file):
        /// the second line of the slim bar's tooltip.
        QString fileName;
        /// The short name a slim bar keeps above its note: the title without what the strip's
        /// other bars' titles share (colourbar::slimNames, set by ColourBarColumn); empty for
        /// none. The whole title is the bar's tooltip while it is slim.
        QString slimName;
        /// The note broken into short rows (colourbar::kSlimCaptionPx), one sentence per row
        /// first, so a bar whose caption is long still fits a narrow view (#734). A look with
        /// no bar wraps through `slim`, as it did (captionOnly).
        bool noteWrapped = false;
        /// The background the bar is drawn on (its strip's); the ink is light on
        /// a dark one and dark on a light one. Invalid reads as dark.
        QColor background;
        /// Rows kept for the title, the note and the threshold caption even when
        /// this bar has none, so the bars of one strip have the same strip of
        /// colour, top and bottom, whatever each writes around it (shareRows).
        bool reserveTitle = false;
        bool reserveNote = false;
        int reserveTitleRows = 0;     ///< the most rows any bar of the strip writes its title in
        int reserveNoteRows = 0;      ///< ... its note in
        bool reserveCaption = false;
        int reserveCaptionRows = 0;   ///< ... its threshold caption in (#846)
        /// A look with no colours but a note: the view has no bar to draw (a single
        /// colour) yet still says how its particles are drawn (#732). Only the note is
        /// written, one row per sentence (colourbar::captionRows), in the same strip;
        /// slim, those rows are wrapped to colourbar::kSlimCaptionPx (captionLines).
        bool captionOnly() const { return colours.isEmpty() && !note.isEmpty(); }
        /// Something to put in the strip: a bar, or a caption alone.
        bool drawn() const { return !colours.isEmpty() || captionOnly(); }
    };

    explicit VolumeColorbar(QWidget *parent = nullptr);
    ~VolumeColorbar() override;

    /// Moves the bar onto `host` (the 3-D view now shown) and re-places it.
    void attachTo(QWidget *host);

    /// All of it at once: a bar fed from another source (the ray-traced view's
    /// overlay, raytraceBarLook).
    void setLook(const Look &look);
    /// The colours from the bottom of the bar to its top.
    void setColours(const QVector<QColor> &colours);
    /// Colours and ticks of a scale in one go: \a valueAt takes a position along
    /// the bar (0 bottom, 1 top) to a value, \a colourAt a value to RGB (0..1).
    /// 256 colours and five labelled ticks, as every 3-D bar shows.
    void setFromScale(const std::function<double(double)> &valueAt,
                      const std::function<void(double, double *)> &colourAt);
    /// Labelled values: (position, text).
    void setTicks(const QVector<QPair<double, QString>> &ticks);
    /// The label text whose width the bar keeps for its tick labels (Look::labelReserve).
    void setLabelReserve(const QString &text);
    /// Above the bar: the quantity (a field name, a unit); empty for none.
    void setTitle(const QString &title);
    /// A slim bar still writes its note (Look::slimNote).
    void setSlimNote(bool on);
    /// The untruncated title and the file it names (Look::fullTitle, Look::fileName).
    void setFullTitle(const QString &title, const QString &fileName = QString());
    /// The short name a slim bar writes (Look::slimName); the slim bar's width follows.
    void setSlimName(const QString &name);
    /// Under the title: whether the picture is a visual smoothing or an SPH
    /// reconstruction (ParticleSplatDefaults); empty for none.
    void setNote(const QString &note);
    /// Where the threshold sits (clamped to the bar) and its caption under the
    /// bar; none hides both.
    void setThreshold(std::optional<double> position, const QString &caption = {});

    /// Moves the bar left by \a pixels from the right edge, so the bars of
    /// several fields (issue #525) stand side by side.
    void setRightOffset(int pixels);

    /// Which bar this is among all made, in the order they were made: a strip that
    /// stacks its bars by itself keeps that order (raise() reorders the children).
    quint64 serial() const { return m_serial; }
    /// The bar's distance from the host's right edge, margin not counted.
    int rightOffset() const { return m_rightOffset; }
    /// The slim form (see Look::slim); the bar's width follows.
    void setSlim(bool slim);
    /// The note in short rows (see Look::noteWrapped); the bar's width follows.
    void setNoteWrapped(bool wrapped);
    /// A bar that would reach into the data (its gutter was squeezed in a narrow
    /// pane) is not drawn rather than drawn over it.
    void setCramped(bool cramped);
    bool isCramped() const { return m_cramped; }
    /// Where the bar sits vertically in its host, (top, height) in pixels; none
    /// is 10 % to 90 % of the host's height. The 2-D views level it with the image.
    void setVerticalSpan(std::optional<QPair<int, int>> topAndHeight);

    /// What the bar shows now (a saved picture draws the same bar).
    Look look() const { return m_look; }
    /// The width a bar showing `look` takes in a column.
    static int widthFor(const QFontMetrics &fm, const Look &look);
    /// The rows a caption-only look writes: one per sentence, wrapped when slim.
    static QStringList captionLines(const QFontMetrics &fm, const Look &look);
    /// The rows a bar's note is written in: one sentence per row, each wrapped at the width the
    /// bar's own strip and labels take (colourbar::textLimitPx), so a long description does not
    /// widen the column (#846); shorter still when Look::noteWrapped.
    static QStringList noteLines(const QFontMetrics &fm, const Look &look);
    /// The slim bar's name row: Look::slimName on one row, shortened in the middle past
    /// colourbar::kSlimCaptionPx; empty for none (#959).
    static QString slimNameRow(const QFontMetrics &fm, const Look &look);
    /// The rows of the title, wrapped like the note.
    static QStringList titleLines(const QFontMetrics &fm, const Look &look);
    /// The rows the widest threshold caption takes at this bar's width: the band every full bar
    /// keeps under its strip, empty or not (#993).
    static int reservedCaptionRows(const QFontMetrics &fm, const Look &look);
    /// The rows of the threshold caption, wrapped like the note.
    static QStringList thresholdLines(const QFontMetrics &fm, const Look &look);
    /// The width in pixels the tick labels of `look` need (its reserve included).
    static int labelsWidth(const QFontMetrics &fm, const Look &look);
    /// How `look` stands beside a view `viewWidth` wide, so that its strip takes no more than a
    /// quarter of it (colourbar::stripForm): whole, its caption wrapped, the slim bar, or not at
    /// all. The live strip and a saved still or frame ask the same.
    static visivo::colourbar::StripForm stripFormFor(const QFontMetrics &fm, const Look &look,
                                                     double viewWidth);
    /// `look` in `form` (not Hidden): the flags that make its strip that wide.
    static Look inForm(Look look, visivo::colourbar::StripForm form);
    /// Makes the bars of one strip share their geometry: each keeps a row where any
    /// of them has a title, a note or a caption. The colour strips then start and
    /// end together.
    static void shareRows(const QVector<Look *> &looks, const QFontMetrics &fm);
    /// The one ink of the labels, ticks and outline on `background`.
    static QColor inkFor(const QColor &background);
    /// The bar's font: the one face and size every bar uses, on screen and in a saved
    /// picture. Set outright (not the widget's font(), which the application style
    /// sheet overrides), so a bar looks the same wherever it is drawn (#682).
    static QFont barFont();
    /// Where a bar showing `look` sits in a view of `host` size: at the host's right edge, in the
    /// band every pane shares (visivo::colourbar::paneBarSpan) unless `span` says otherwise.
    static QRect placement(const QSize &host, const QFontMetrics &fm, const Look &look,
                           int rightOffset = 0,
                           std::optional<QPair<int, int>> span = std::nullopt,
                           int bottomReserve = 0);
    /// Draws `look` into `rect` (as placed by placement).
    static void paint(QPainter &painter, const QRect &rect, const QFontMetrics &fm,
                      const Look &look);

    /// Puts the bar where its host's span and bottom reserve say (the host changed one of them).
    void reposition();

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *obj, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    /// Repaints this bar and the others of its strip: their rows follow each other's text.
    void refresh();
    void refreshSiblings();
    /// A slim bar with a short name in a side column shows the whole title as its tooltip, and
    /// takes the mouse for it (the bars are otherwise transparent to it); every other bar is
    /// left as it was.
    void updateToolTip();
    bool m_tooltipTakesMouse{ false };   ///< updateToolTip() cleared the bar's mouse transparency

    Look m_look;
    int m_rightOffset{ 0 };
    std::optional<QPair<int, int>> m_span;
    quint64 m_serial{ 0 };
    bool m_cramped{ false };
};

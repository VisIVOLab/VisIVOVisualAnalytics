#ifndef PvDiagramWidget_h
#define PvDiagramWidget_h

#include <QVector>
#include <QWidget>

#include "ContourSettings.h"
#include "LutScale.h"

#include <limits>
#include <memory>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QFrame;
class QScrollArea;
class QToolButton;
class FlowLayout;
class QCPAbstractItem;
class QCustomPlot;
class QCPColorMap;
class PlotColourBar;
class QCPCurve;
class QCPTextElement;
class ContourLayer;
class vtkImageData;

class PvDiagramWidget : public QWidget
{
    Q_OBJECT

public:
    explicit PvDiagramWidget(QWidget *parent = nullptr);
    ~PvDiagramWidget() override;

    /// Structured path metadata shown in the header panel.
    /// vtkWindowCube fills this from the RemotePvFetchResult; the widget
    /// only renders it — no business logic inside.
    struct PvPathInfo {
        QString startPoint;
        QString endPoint;
        int     vertexCount              { 0 };
        int     widthPixels              { 1 };
        double  lengthPixels             { 0.0 };
        QString spectralAxisLabel;
        QString spatialUnit;             ///< e.g. "arcsec" or "pixels"
        double  pixelScaleArcsecPerPixel { 0.0 };
        QString bunit;                   ///< colour-bar label
        /// What one pixel of width is on the sky (arcsec); 0 when unknown. The
        /// width is shown, and can be typed, in arcsec next to pixels.
        double  stepArcsec               { 0.0 };
        /// Each vertex on the diagram's offset axis, in the axis' own unit, for
        /// the marks numbered as on the image; empty when the path is a curve
        /// (its vertices are not the cube's).
        QVector<double> vertexOffsets;
        QString vertexOffsetsText;       ///< "1 at 0.0 arcsec, 2 at ..." for the header
        QString channelsText;            ///< the channels the diagram covers; empty: whole band
        QString spectralUnit;            ///< unit of the range's values (km/s, Hz); empty: unknown
    };

    /// The spectral range typed in the panel (issue #520). @p byValue: the
    /// numbers are values of the spectral axis, else 1-based channels. NaN: no
    /// bound on that side.
    struct SpectralRangeInput {
        bool   byValue { false };
        double from    { std::numeric_limits<double>::quiet_NaN() };
        double to      { std::numeric_limits<double>::quiet_NaN() };
    };

    /// @p spectral: the coordinate of each channel, channel 0 first — it may
    /// DEcrease (CDELT3 < 0); rows are placed by value, never by index.
    void setPvData(const QVector<double> &positions,
                   const QVector<double> &spectral,
                   const QVector<double> &intensities,
                   int nx, int ny,
                   const QString &xLabel,
                   const QString &yLabel,
                   const QString &title,
                   const PvPathInfo &info);

    /// Apply dark (true) or light (false) plot theme.
    void applyPlotTheme(bool dark);

    /// Reflect the path settings in the controls without emitting the signals.
    void setPathControls(int widthPixels, bool smooth);
    /// ... and the spectral range, with the unit of the axis' values.
    void setRangeControls(const SpectralRangeInput &range, const QString &valueUnit);

    /// The colour stretch, as on a map pane: Linear, Log or Sqrt (Square and
    /// Power through the same curve). Kept across new data, so a re-taken cut
    /// comes back on it. False, and nothing changes, for Log on a diagram with
    /// no positive value.
    bool setScale(LutScale::Mode mode);
    LutScale::Mode scale() const { return m_scale; }

    /// The colour map, by its name in ColorMaps::GetColorMapNames() (issue #581);
    /// the app's default until one is picked, and kept across new data. An
    /// unknown name leaves the map as it is and returns false.
    bool setColourMap(const QString &name);
    QString colourMap() const { return m_colourMap; }

    /// Whether the path is being edited on the image (the Extract PV Diagram tool is armed on
    /// it): shown on the Edit path button, without sending editPathToggled().
    void setPathEditing(bool editing);

    /// The diagram's set of contours (issue #681): switched on, edited and
    /// exported from the cube's shared Contours tool (ContourToolBlock); this
    /// widget only holds the set and draws it on its axes (QCPCurve), from the
    /// same settings and level rules as every viewer (ContourSettings.h). The set
    /// starts the first time it is shown, with the usual default levels; hiding
    /// it keeps it; it lives and dies with the diagram.
    void setContoursVisible(bool visible);
    bool contoursVisible() const { return m_contoursOn; }
    /// A set was started and not deleted since (it may be hidden).
    bool hasContours() const { return m_contoursStarted; }
    /// Forget the set: the next start takes the default levels again.
    void deleteContours();
    /// Apply @p settings; returns why nothing can be drawn (no levels, ...).
    QString setContourSettings(const visivo::contours::Settings &settings);
    const visivo::contours::Settings &contourSettings() const { return m_contourSettings; }
    /// What the last setContourSettings() or new cut said, "" when nothing.
    QString contourProblem() const { return m_contourProblem; }
    /// Why the default levels are what they are (a log set where sigma says
    /// nothing); "" when there is nothing to say.
    QString contourNote() const { return m_contourNote; }
    /// The noise of this diagram's own pixels (0 when it cannot be told).
    double contourNoise() const;
    bool hasData() const { return m_cellColumns > 0 && m_cellRows > 0; }
    /// The set as the shared engine has it, on the diagram's own pixels (x along
    /// the offset axis, y along the rows), up to date with the data and the
    /// settings; null when there is no set or no data.
    ContourLayer *contourLayer();
    /// Whether @p layer is the one contourLayer() returns, and the image it
    /// draws (no update of either).
    bool ownsContourLayer(const ContourLayer *layer) const;
    vtkImageData *contourImage() const;

    /// Write the diagram (with its colour bar) as PNG, or PDF when @p path ends in
    /// .pdf, laid out at exportSize().
    bool exportImage(const QString &path);
    /// The window's View > Colour Bars switch; saved pictures keep their bar (#1084).
    void setColourBarShown(bool on);
    /// The size a file is laid out at: the plot's, but never below a size whose axes
    /// can be read (a pane of a four-pane view is smaller than that).
    QSize exportSize() const;

signals:
    void widthChanged(int widthPixels);
    /// A From/To bound or the unit was edited.
    void spectralRangeChanged(bool byValue, double from, double to);
    /// Write the path (and optionally the polygon of its width) as regions.
    void exportPathAsRegionRequested();
    /// Take the selected line region as the path.
    void pathFromRegionRequested();
    void smoothChanged(bool smooth);
    void newPathRequested();
    /// Edit path was switched on or off: the tool that edits the path on the image follows.
    void editPathToggled(bool editing);
    void saveFitsRequested();
    /// Log was asked for, or held over a new cut, on a diagram with no positive
    /// value; the stretch is (or stays) linear.
    void logScaleUnavailable();

protected:
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void savePng();
    void rangeEdited();
    void widthArcsecEdited();

private:
    void buildHeaderUi();
    void updateHeaderUi(const PvPathInfo &info);
    /// Fit header and footer to the pane: while the whole header (path and sampling
    /// groups) and every footer control leave half the pane to the diagram (and never
    /// less than its axes need) they are shown in full; in a shorter pane the header
    /// becomes a one-line summary and the footer keeps its main controls, each with a
    /// button that opens the rest in a popup. Each part gets exactly the height its
    /// text needs, so a short pane never squeezes a line and the diagram keeps its size.
    void updateChrome();
    /// Give the x axis as many ticks as its labels fit in at the plot's current width
    /// (the ticker's own count is fixed, and four-digit offsets ran together in a small
    /// pane). Called after every layout of the plot; when the count changes it lays the
    /// plot out again at once, so whatever is drawn next (window or file) has the right ticks.
    void fitXTickCount();
    void showHeaderPopup();
    void showFooterPopup();
    /// Put m_scale on the colour map and its bar: data range, gradient, ticker.
    void applyScale();
    /// Draw the contours again (new data, new settings, switched on or off).
    void rebuildContours();
    void clearContours();
    /// Put the diagram's pixels and the settings on the engine's layer; the
    /// settings that were actually applied come back in @p applied.
    void syncContourLayer(visivo::contours::Settings *applied = nullptr);

    LutScale::Mode m_scale{ LutScale::Mode::Linear };
    double m_dataMin{ 0.0 };
    double m_dataMax{ 1.0 };
    double m_logFloor{ 0.0 };   ///< 1st percentile of the positive values; 0 = none
    std::vector<double> m_cells;   ///< the diagram's values, row-major, as received
    int m_cellColumns{ 0 };
    int m_cellRows{ 0 };

    QString m_colourMap;   ///< a ColorMaps name; set in the constructor
    bool m_contoursOn{ false };
    bool m_contoursStarted{ false };
    QString m_contourNote;
    QString m_bunit;
    bool m_contourSettingsSet{ false };   ///< the first cut has chosen the defaults, or the user did
    visivo::contours::Settings m_contourSettings;
    QString m_contourProblem;
    double m_xLo{ 0.0 }, m_xHi{ 1.0 }, m_yLo{ 0.0 }, m_yHi{ 1.0 };   ///< the axes the cells span
    QString m_spatialUnit;
    QVector<QCPCurve *> m_contourCurves;
    struct ContourState;   ///< the VTK side of the contours (PvDiagramWidget.cpp)
    std::unique_ptr<ContourState> m_contourState;

    // ── Header labels (Path group) ────────────────────────────────────────────
    QLabel *m_lblStart    { nullptr };
    QLabel *m_lblEnd      { nullptr };
    QLabel *m_lblVertices { nullptr };
    QLabel *m_lblLength   { nullptr };
    // ── Header labels (Sampling / Axes group) ─────────────────────────────────
    QLabel *m_lblWidth    { nullptr };
    QLabel *m_lblSpectral { nullptr };
    QLabel *m_lblSpatial  { nullptr };
    QLabel *m_lblScale    { nullptr };

    // ── Plot ──────────────────────────────────────────────────────────────────
    QCustomPlot    *plot         { nullptr };
    QCPColorMap    *colorMap     { nullptr };
    PlotColourBar  *colourBar    { nullptr };
    QCPTextElement *titleElement { nullptr };
    QSpinBox       *m_widthSpin  { nullptr };
    QDoubleSpinBox *m_widthArcsecSpin { nullptr };
    double          m_stepArcsec { 0.0 };
    SpectralRangeInput m_lastRange;   ///< what the range controls last said
    QCheckBox      *m_smoothCheck{ nullptr };
    QPushButton    *m_editPathBtn{ nullptr };
    QComboBox      *m_rangeMode  { nullptr };
    QLineEdit      *m_rangeFrom  { nullptr };
    QLineEdit      *m_rangeTo    { nullptr };
    QLabel         *m_lblChannels { nullptr };
    QVector<QCPAbstractItem *> m_vertexItems;   ///< the numbered marks on the offset axis

    // ── Header/footer fitted to the pane (updateChrome) ───────────────────────
    QFrame      *m_headerFrame   { nullptr };   ///< the two groups (a PvHeaderFrame)
    QScrollArea *m_headerScroll  { nullptr };   ///< holds it at the height its text needs
    QFrame      *m_summaryFrame  { nullptr };   ///< one line: path, width, band
    QLabel      *m_summaryLabel  { nullptr };
    QToolButton *m_headerToggle  { nullptr };
    QFrame      *m_footer        { nullptr };
    FlowLayout  *m_footerMainFlow { nullptr };  ///< width, smooth, new path, "More"
    QWidget     *m_footerMore    { nullptr };   ///< save buttons, range, regions
    FlowLayout  *m_footerMoreFlow { nullptr };
    QToolButton *m_moreToggle    { nullptr };
    QFrame      *m_headerPopup   { nullptr };   ///< holds the groups in a short pane
    QFrame      *m_footerPopup   { nullptr };   ///< holds the second strip in a short pane
    bool m_headerInPopup { false };
    bool m_footerInPopup { false };
    bool m_inChrome   { false };
};

#endif

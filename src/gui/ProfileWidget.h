#ifndef ProfileWidget_h
#define ProfileWidget_h

#include "AstroUtils.h"
#include "ResultPlotArrangeable.h"
#include "app/LineFitRequest.h"

#include <vtkSmartPointer.h>

#include <QBoxLayout>
#include <QColor>
#include <QList>
#include <QPoint>
#include <QPointer>
#include <QStringList>
#include <QWidget>
#include <QVector>

#include <functional>
#include <limits>
#include <memory>

class QCPAxisRect;
class QCPGraph;
class QCPItemLine;
class QCPItemRect;
class QCPMarginGroup;
class QCPItemText;
class QCPLayoutGrid;
class QComboBox;
class QFrame;
class QHBoxLayout;
class QMenu;
class QVBoxLayout;
class QLabel;
class QPushButton;
class QToolButton;
class vtkImageData;
class vtkInteractorStyleProfile;
struct BackendLineFitResult;

QT_BEGIN_NAMESPACE
namespace Ui {
class ProfileWidget;
}
QT_END_NAMESPACE

class ProfileWidget : public QWidget, public ResultPlotArrangeable
{
    Q_OBJECT

public:
    enum class UsageMode
    {
        ProbeLive,
        RegionStatic,
    };

    explicit ProfileWidget(vtkInteractorStyleProfile *style, vtkImageData *dataset,
                           const std::string &filepath, QWidget *parent = nullptr);
    explicit ProfileWidget(QWidget *parent = nullptr);
    ~ProfileWidget();

    void setUsageMode(UsageMode mode, const QString &windowTitle = QString());
    void setupImagePlots();
    void setupImagePlots(const QString &xLabel, const QString &yLabel);
    /// The label of the value axis of both image profiles (the unit shown changed).
    void setValueAxisLabel(const QString &label);
    void setupSpectrumPlot();
    void setupSpectrumPlot(const QString &xLabel, const QString &yLabel);
    void updateSpectrumPlot(const QVector<double> &key, const QVector<double> &values,
                            const QString &title, bool live);
    void updateSpectrumPlotSeries(const QVector<double> &key,
                                  const QVector<double> &primaryValues,
                                  const QString &primaryLabel,
                                  const QVector<double> &secondaryValues,
                                  const QString &secondaryLabel,
                                  const QString &title, bool live);
    void updateImageProfiles(const QVector<double> &keyX, const QVector<double> &valuesX,
                             const QVector<double> &keyY, const QVector<double> &valuesY,
                             double probeX, double probeY, bool live);
    /// What the two image profiles plot against, set before each update: the title and the
    /// horizontal-axis label of the row profile (@p xTitle, @p xLabel) and of the column
    /// profile, and whether each axis runs backwards (a longitude that falls with the pixel).
    /// Keys are then whatever the caller passes (pixels, or degrees of the sky). Empty
    /// strings keep the defaults.
    struct ImageAxes
    {
        QString xTitle, xLabel, yTitle, yLabel;
        bool xReversed{ false };
        bool yReversed{ false };
    };
    void setImageAxes(const ImageAxes &axes);

    /// Apply dark (true) or light (false) plot theme to all active plots.
    void applyPlotTheme(bool dark);

    /// Populate the spectrum header meta row. Pass empty strings to omit a
    /// field. Pixel coordinates are shown verbatim; the optional wcsLabel is
    /// the formatted RA/Dec or Galactic l/b string the caller already
    /// computed (so we don't have to depend on AstroUtils here).
    void setSpectrumContext(const QString &fileLabel,
                            int pixelX, int pixelY,
                            const QString &wcsLabel = QString());

    /// Show / hide the "🔒 Frozen at …" badge in the header. When false, the
    /// header shows the live indicator instead. The cube viewer sets this
    /// from its own probeFrozen state; the widget does NOT auto-toggle.
    void setSpectrumFrozen(bool frozen);

    /// Region-mode header replacement. Call after setUsageMode(RegionStatic):
    /// hides the Live/Pinned badge and the pixel/hover hint, and shows a
    /// region description instead (e.g. "Circle · 195 / 195 valid pixels").
    /// The optional @p extraInfo line is appended below (e.g. "computed over
    /// the current 2D slice / all cube channels").
    void setRegionContext(const QString &shapeLabel,
                          int validPixels, int totalPixels,
                          const QString &extraInfo = QString());

    /// Generic (non-region) header line for a 1-D product mounted in a pane (Stack, Pin, …).
    /// Replaces the region-pixel semantics of setRegionContext so a reused slot does not keep
    /// showing "Region spectrum" / the previous product's description.
    void setSpectrumMeta(const QString &metaLine, const QString &extraLine = QString());

    /// Refresh the spectrum axis titles without re-running setupSpectrumPlot (which would
    /// accumulate title rows). Needed when a slot is reused for a product with different axes.
    void setSpectrumAxisLabels(const QString &xLabel, const QString &yLabel);

    /// The profile is not a spectrum (a cut along a line or a path on the sky): the header
    /// says @p title instead of "Spectral Profile", and the spectral-only buttons (Load
    /// Lines…, Clear Lines) are hidden. Fit Gaussian and Compare stay. Call after
    /// setupSpectrumPlot.
    void setSpatialProfileTitle(const QString &title);

    /// True when the widget shows a profile along a path rather than a spectrum: the Save
    /// buttons, dialogs and default names say which. Every setup that (re)uses the widget for
    /// a spectrum puts it back to false.
    void setSavesProfile(bool profile);

    /// Mark a channel as the "current" one (the slice the cube viewer is
    /// displaying). Drawn as a vertical reference line on the spectrum.
    /// Pass spectralValueAtChannel = NaN to clear the marker.
    void setSpectrumCurrentChannel(double spectralValueAtChannel);

    /// For a plot that is one of several stacked in the cube window's spectrum row (#843): while
    /// on, a change of the x range is reported (xRangeChanged) and a click that does not drag
    /// reports the spectral value under it (channelPicked). Off by default.
    void setLinkedAxisSignals(bool on);
    /// Set the x range. A change emits xRangeChanged like a drag does, so the one that links
    /// the plots guards against the echo.
    void setSpectrumXRange(double lower, double upper);
    /// For a plot stacked with others in the spectrum row (#843): they share one x axis, so only
    /// the bottom plot of a run (@p showXAxis) keeps the x tick labels and title; the others
    /// drop them, take smaller fonts, a short value-axis title and tight margins, so a short plot
    /// stays readable. @p stacked false gives the plot back its usual look.
    void setStackedStyle(bool stacked, bool showXAxis);
    /// The plot is a page of a tab widget its host manages (the cube window's spectrum row): the
    /// host shows and hides it, so it never shows itself when it is updated while hidden.
    void setShownByHost(bool on) { m_shownByHost = on; }
    /// The room the plot area would take left and right of itself on its own (the width of its
    /// value tick labels and title, the overhang of the last x label), for lining up stacked
    /// plots: each is told the widest of them (setPlotAreaMargins) so their areas, and the shared
    /// x axis and channel cursor, are at the same x. (QCPMarginGroup cannot span separate plots.)
    QMargins naturalPlotAreaMargins();
    /// A wheel step at @p globalPos that landed on the widget but not on the plot's axis area
    /// (its own margin, the room around the plot): zoom the plot as if it had landed on the
    /// nearest point of the area, so a wheel over a stacked plot always zooms it.
    /// For a plot that a live curve keeps replacing (the spectrum row): after the user zooms or
    /// drags, the next curve for the same pixel is drawn in that range instead of rescaling it.
    /// Another pixel (setSpectrumContext) starts from the full range again.
    void setKeepZoomOnUpdate(bool on);
    void forgetUserZoom() { m_userZoomed = false; }
    void zoomWheelAt(const QPoint &globalPos, const QPoint &angleDelta, Qt::KeyboardModifiers mods);
    void setPlotAreaMargins(int left, int right);

    /// Give the widget the backend coordinates so the "Fit Gaussian" button can
    /// call POST /v1/spectral/linefit on the current spectrum. Without this the
    /// fit button stays disabled.
    void setBackend(const QString &url, const QString &token);

    /// Pin the currently displayed spectrum as a persistent comparison curve
    /// (spectrum mode only). Subsequent live / region updates keep the pinned
    /// curves so several regions' spectra can be overlaid and compared. Each
    /// pin gets a distinct colour and a legend entry. No-op if there is no
    /// current spectrum. @p label names the legend entry (falls back to the
    /// current plot title, then an auto index).
    void pinCurrentSpectrum(const QString &label = QString());
    /// Drop all pinned comparison curves and hide the legend.
    void clearPinnedSpectra();

    /// One curve laid over the current spectrum by the host (the cube window's
    /// live region spectra, #521): unlike a pin it is set from outside, in a
    /// colour and under a name the host chose, and replaced as a whole.
    struct OverlayCurve
    {
        QString name;
        QColor colour;
        QVector<double> key;
        QVector<double> values;
        QString tag;   ///< what the host calls it (a product id); handed back by curveMenuRequested
    };
    /// Replace the host's overlay curves (an empty list takes them all off).
    /// While there are any, the legend is shown and the main curve is drawn in
    /// @p primaryColour under @p primaryName. They survive updateSpectrumPlot()
    /// and are not part of the CSV export, which is the main curve.
    void setOverlaySpectra(const QVector<OverlayCurve> &curves, const QString &primaryName = QString(),
                           const QColor &primaryColour = QColor());
    /// What the host calls the main curve (a product id), handed back by curveMenuRequested.
    void setPrimaryTag(const QString &tag) { m_primaryTag = tag; }
    int overlaySpectrumCount() const { return static_cast<int>(m_overlayGraphs.size()); }
    int  pinnedSpectrumCount() const { return static_cast<int>(m_pinnedGraphs.size()); }

    // ── Calls from the host window ───────────────────────────────────────────
    // The plot keeps its own controls in its header, stats bar and save footer, in the cube
    // window as in the image window; these are the same actions for a host that triggers them.

    void fitGaussianNow();                        ///< run the backend Gaussian fit + overlay
    void clearFitNow();                           ///< remove the fitted-curve overlay + its label
    /// Spectral-axis context for the line overlay: the axis CTYPE (FREQ / VOPT /
    /// VRAD / VELO), the unit its values are in, and the cube's own rest
    /// frequency in Hz (0 when the header has no RESTFRQ). Without these a rest
    /// -frequency line list cannot be placed on the axis at all.
    void setSpectralAxisContext(const QString &ctype, const QString &unit, double restFreqHz);
    /// Dataset key for parameter persistence (AnalysisParamStore), so the line
    /// list's unit and systemic velocity are remembered per cube — every other
    /// parameter dialog in the app does this, this one made you retype them.
    void setDatasetPersistKey(const QString &key) { m_datasetPersistKey = key; }
    bool hasFit() const { return m_fitGraph != nullptr || m_multiFit.valid; }   ///< a fit is currently overlaid

    // ── Many-component line fit (issue #492) ────────────────────────────────
    // The parameters are Inspector ▸ Parameters' (LineFitSettings); this widget
    // runs the call, draws the components, their sum and the residual, and
    // lets the user drag a range out for one component.
    void requestMultiLineFit(const visivo::linefit::MultiFitSpec &spec);
    bool hasMultiFit() const { return m_multiFit.valid; }
    /// Whether the residual strip is drawn under a many-component fit (a check box of the fit
    /// block). Off takes the strip out of the layout and the plot gets the room back (#1026).
    void setResidualShown(bool shown);
    bool residualShown() const { return m_residualShown; }
    bool fitInProgress() const { return m_fitInProgress; }
    const visivo::linefit::MultiFitResult &multiFit() const { return m_multiFit; }
    const visivo::linefit::MultiFitSpec &multiFitSpec() const { return m_multiFitSpec; }
    visivo::linefit::FitWindow multiFitWindow() const { return m_multiFitWindow; }
    /// Wait for the user to drag a span across component @p component's line;
    /// rangePicked() answers. cancelRangePick() lets go (rangePickEnded()).
    void beginRangePick(int component);
    void cancelRangePick();
    /// The spectrum the fit saw: channel axis values, and what they are in.
    QVector<double> spectrumKey() const { return m_lastSpectrumKey; }
    QString axisCtype() const { return m_axisCtype; }
    QString axisUnit() const { return m_axisUnit; }
    double axisRestFreqHz() const { return m_axisRestFreqHz; }
    QString spectrumYAxisLabel() const { return m_lastSpectrumYLabel; }
    /// Ask where to save and write @p csv there (the fit's parameter table).
    bool saveFitTable(const QString &csv, const QString &suggestedName);
    /// Save any curve (not only the one on show) as a FITS table or a CSV, through the same
    /// dialogs and file forms as the plot's own Save buttons: the spectrum row's right-click
    /// menu saves an overlay or a stack with it.
    /// By value: the dialog runs a nested event loop in which the live probe replaces the
    /// plot's own arrays, and the file must hold what was on show when the user asked.
    void saveCurveAs(bool fits, QVector<double> key, QVector<double> values, QString xLabel,
                     QString yLabel, int px = -1, int py = -1, QString wcsLabel = QString(),
                     QString datasetLabel = QString());
    void saveSpectrumCsvNow();                     ///< export the raw spectrum as CSV
    /// What an export (CSV, PNG) must wait for: called with the export to run,
    /// it calls it when ready, now or later, or never to cancel it. The live
    /// region spectrum keeps a full-resolution product with it first (#521).
    using ExportGate = std::function<void(std::function<void()> proceed)>;
    void setExportGate(ExportGate gate) { m_exportGate = std::move(gate); }
    bool canFit() const { return !m_backendUrl.isEmpty() && !m_fitInProgress; }   ///< can START a fit
    /// Which part of the spectrum the Gaussian fit sees (issue #416). The
    /// visible range is the default: a whole-spectrum fit locks onto whatever
    /// is strongest anywhere, an edge spike as readily as the line.
    void setFitRangeMode(visivo::linefit::RangeMode mode);
    visivo::linefit::RangeMode fitRangeMode() const { return m_fitRangeMode; }
    /// Ask for the typed fit range; true when the user gave one.
    bool editTypedFitRange();
    /// The window the next fit will be sent with.
    visivo::linefit::FitWindow currentFitWindow() const;
    /// A combo offering the three fit-range modes, kept in step with this
    /// widget's mode; for a caller that hosts the fit controls elsewhere.
    static void populateFitRangeCombo(QComboBox *combo);
    bool hasSpectrum() const { return !m_lastSpectrumValues.isEmpty(); }
    /// The x-axis title now on the plot, which says what the fit range is in.
    QString spectrumXAxisLabel() const;
    QString statsText() const;                    ///< the current stats-bar text (or empty)

    /// The height of the header, stats line and save footer that come with a spectrum plot (the
    /// parts that are showing), for a host that gives the plot a least height of its own.
    int chromeHeight() const;
    /// What chromeHeight() is once the chrome is compact.
    int compactChromeHeight() const;

    /// How much of its own controls a spectrum plot shows. Full: title, description, every
    /// button, the stats line and the save buttons. Compact keeps one thin header line (smoothing,
    /// Fit Gaussian and a "⋯" menu with the rest and the save commands); the description and the
    /// statistics are in its tooltip. Auto switches by the plot's own height (a plot hosted in the
    /// image window's result row never does: that row gives its plots the room they need). A plot
    /// too narrow for every button in one line also keeps them behind "⋯" (#1048): it never asks
    /// its pane or window for the width of the full header.
    enum class ChromeMode { Auto, Compact };
    void setChromeMode(ChromeMode mode);
    bool chromeCompact() const { return m_chromeCompact; }

    /// The two profiles of an image, side by side or one above the other (the result row's
    /// switch); a tab with one plot has none to arrange.
    bool hasSeveralPlots() const override;
    void setPlotsStacked(bool stacked) override;

signals:
    /// The x range of the spectrum plot changed (only while setLinkedAxisSignals is on).
    void xRangeChanged(double lower, double upper);
    /// The value axis range changed (only while setLinkedAxisSignals is on): its tick labels,
    /// and so the width of the plot's left margin, may have.
    void yRangeChanged();
    /// The user clicked the plot at this spectral value (only while setLinkedAxisSignals is on).
    void channelPicked(double spectralValue);

    /// Emitted whenever the displayed spectrum / its stats / pin set changes, so the host can
    /// refresh what depends on it (the line fit's target and its enabled state).
    void spectrumChanged();

    /// A right-click on the plot. @p tag is the host's name for the curve under the cursor (the
    /// main curve's when none is close), empty for a curve the host did not name (a comparison
    /// overlay). The host shows the menu: the plot has none of its own.
    void curveMenuRequested(const QPoint &globalPos, const QString &tag);

    /// Emitted when the user toggles the Pin button in the header. The cube
    /// viewer connects this to its probeFrozen state so the spectrum freezes
    /// in place even when the mouse keeps moving over the slice.
    void freezeToggled(bool frozen);

    /// A many-component fit ended. @p message is why it failed (empty when it
    /// was cancelled, stale or refused with a dialog already shown).
    void multiFitFinished(bool ok, const QString &message);
    /// The user dragged [lo, hi] (axis units) for component @p component.
    void rangePicked(int component, double lo, double hi);
    /// The drag mode ended, picked or not.
    void rangePickEnded();

protected:
    /// Sees ResultPlotRow::kHostedProperty set: the plot is now a tab (or its window).
    bool event(QEvent *e) override;
    /// A tab of a short row switches to the compact look (see applyCompactForHeight()).
    void resizeEvent(QResizeEvent *e) override;
    /// In a row: the controls and header it carries plus a readable plot for each row of plots.
    QSize minimumSizeHint() const override;
    /// The header's tooltip is its description and the statistics (a compact header hides them).
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void savePlot1Png();
    void savePlot2Png();
    /// Save the current spectrum (key + values) as a CSV: header line +
    /// two columns. Only meaningful in spectrum-mode — the button is
    /// hidden in image-profile mode.
    void saveSpectrumCsv();
    /// The same spectrum as a 1-D FITS table (the form the backend's spectrum_table writes).
    void saveSpectrumFits();
    /// The bodies of the two exports above, after the gate let them go.
    void savePlot1PngNow();
    void saveSpectrumBody(bool fits);
    /// Runs @p action at once, or when the export gate says so.
    void runGated(std::function<void()> action);
    /// Fit a Gaussian to the current spectrum via the backend and overlay it.
    void requestLineFit();

private:
    ExportGate m_exportGate;
    Ui::ProfileWidget *ui;
    vtkSmartPointer<vtkImageData> dataset;
    std::unique_ptr<AstroUtils> astro;

    float *ScalarPointer;
    int Dimensions[3];
    vtkIdType Increments[3];

    vtkSmartPointer<vtkInteractorStyleProfile> interactor;
    QCPItemLine *refLineX;
    QCPItemLine *refLineY;
    QCPItemLine *m_channelMarker{ nullptr };
    QList<QMetaObject::Connection> m_linkConnections;   ///< setLinkedAxisSignals(true)
    QString m_xLabelText, m_yLabelText;   ///< the axis titles as set (the plot shows less when stacked)
    bool m_stacked{ false };
    bool m_stackShowsX{ true };
    bool m_baseStyleSaved{ false };       ///< the look before setStackedStyle changed it
    QFont m_baseTickFont, m_baseLabelFont, m_baseTitleFont;
    int m_baseTickCountX{ 5 }, m_baseTickCountY{ 5 }, m_baseTickCountX2{ 5 }, m_baseTickCountY2{ 5 };
    QFont m_basePlot2Tick, m_basePlot2Label, m_basePlot2Title;   ///< the second plot of an image profile
    QMargins m_baseLayoutMargins, m_baseTitleMargins, m_baseContentsMargins;
    // A short spectrum plot: fewer and shorter value ticks, the legend beside the plot rather than
    // over the curves (applyShortPlotStyle), decided by the plot's own height.
    QString m_baseNumberFormat;
    int     m_baseNumberPrecision{ 6 };
    QPointer<QCPLayoutGrid> m_legendSide;   ///< the layout that holds the legend beside the plot
    void applyShortPlotStyle();
    void setLegendShown(bool shown);        ///< show/hide the legend, where it belongs
    /// The legend as the curves on the plot need it: shown for kept spectra, the host's
    /// overlay curves and a fit (#1026), with the live curve named when it has company.
    void syncLegend();
    QColor fitTotalColour() const;          ///< the fit's total: a colour no kept spectrum takes
    void restyleFit();                      ///< recolour the fit after a theme switch
    void buildResidualStrip();              ///< the residual under the profile, from m_multiFit
    void removeResidualStrip();
    void placeLegend(bool beside);
    void applyAxisTitles();
    void rescaleToData();   ///< rescaleAxes() of the spectrum, keeping the user's zoom when asked to
    bool m_keepZoom{ false };
    bool m_userZoomed{ false };
    bool m_rescaling{ false };
    bool m_wheelRouted{ false };
    QPoint m_clickPress;                                 ///< where the last left press landed
    UsageMode usageMode{ UsageMode::ProbeLive };

    QPushButton *m_btnSavePlot1 { nullptr };
    QPushButton *m_btnSavePlot2 { nullptr };
    QPushButton *m_btnSaveCsv   { nullptr };
    QPushButton *m_btnSaveFits  { nullptr };
    bool m_darkTheme{ true };

    // ── Multi-region comparison (pinned spectra) ────────────────────────────
    // Persistent overlay curves the user "pins" from successive region/probe
    // spectra so they can be compared. graph(0) is always the live/current
    // series; pinned graphs are appended after it and survive live updates.
    QVector<QCPGraph *> m_pinnedGraphs;
    QVector<QCPGraph *> m_overlayGraphs;   ///< the host's curves (setOverlaySpectra)
    QString m_overlayPrimaryName;          ///< the main curve's legend entry while they are on
    QStringList m_overlayTags;             ///< the host's names for m_overlayGraphs, same order
    QString m_primaryTag;                  ///< the host's name for the main curve
    QColor m_overlayPrimaryColour;
    QString m_lastSpectrumTitle;  ///< last title passed to updateSpectrumPlot (pin label default)
    QPushButton *m_btnPin       { nullptr };
    QPushButton *m_btnClearPins { nullptr };
    void refreshPinButtons();
    void applyPinnedLegendTheme();
    static QColor pinColour(int index);
    // Tracks whether we've already shown the window once. raise() and
    // activateWindow() must only run on the very first appearance — if we
    // call them on every hover update (which happens many times per second
    // during live probe), they steal focus from any modal native dialog
    // currently attached to this window (e.g. the Save-as file picker),
    // which on macOS shows up as the file picker closing by itself.
    bool m_initiallyRaised{ false };
    // True while a Save dialog spawned by this widget is open. Suppresses
    // all internal redraw / state-mutation paths (plotSpectrum, refreshes,
    // channel marker) for the dialog's lifetime — even ApplicationModal
    // doesn't stop timers / async callbacks from firing, and on macOS any
    // mutation of the parent window can dismiss an NSSavePanel sheet.
    bool m_dialogInProgress{ false };
    void showAndRaiseFirstTime();
    /// In a result row (ResultPlotRow::kHostedProperty): the row shows this plot, so it never
    /// shows or raises itself, and it is laid out for a short, wide place (the two image
    /// profiles side by side, a slim footer).
    bool hostedInRow() const;
    /// The plot is a page of a tab widget its host manages (see setShownByHost).
    bool m_shownByHost{ false };
    void applyHostedLayout();
    ImageAxes m_imageAxes;
    bool m_hostedLayoutApplied{ false };
    QBoxLayout *m_plotsLayout{ nullptr };   ///< holds plot1 and plot2 once hosted
    void applyCompactForHeight();

    // Cached current spectrum (last data passed to updateSpectrumPlot /
    // plotSpectrum), used for CSV export. Two parallel vectors of the same
    // length: m_lastSpectrumKey holds the x-axis values (spectral coord)
    // and m_lastSpectrumValues the y-axis intensity. Empty until first draw.
    QVector<double> m_lastSpectrumKey;
    QVector<double> m_lastSpectrumValues;
    QString         m_lastSpectrumXLabel;
    QString         m_lastSpectrumYLabel;

    // ── Gaussian line fit (backend /v1/spectral/linefit) ────────────────────
    QString      m_backendUrl;
    QString      m_backendToken;
    QPushButton *m_btnFit   { nullptr };
    bool m_spatialProfile { false };   ///< a profile along a path: it saves a profile, not a spectrum
    QPushButton *m_btnLoadLines { nullptr };   ///< spectral lines only
    QPushButton *m_btnClearLines { nullptr };
    QCPGraph    *m_fitGraph { nullptr };   ///< overlaid fitted-curve graph
    QCPItemText *m_fitLabel { nullptr };   ///< on-plot fit parameter annotation
    bool         m_fitInProgress { false };
    // Bumped every time the displayed spectrum changes; a fit reply whose
    // captured generation no longer matches is stale and is discarded (the
    // live probe may have moved on while the backend was computing).
    int          m_spectrumGeneration { 0 };
    void overlayLineFit(const BackendLineFitResult &fit, const QString &warning,
                        const visivo::linefit::FitWindow &window);
    /// The finite channels a fit would send and the window it would see, or
    /// false after saying why not (no backend, a typed range on another axis,
    /// fewer than @p minChannels channels for @p what).
    /// The application-modal Save dialog the CSV exports share; the chosen path, or empty.
    QString chooseCsvPath(const QString &title, const QString &suggestedName, bool fits = false);
    bool prepareFitInput(int minChannels, const QString &what, QVector<double> *key,
                         QVector<double> *values, visivo::linefit::FitWindow *window);
    void overlayMultiFit(const visivo::linefit::MultiFitResult &fit,
                         const visivo::linefit::FitWindow &window,
                         const visivo::linefit::MultiFitSpec &spec);
    visivo::linefit::MultiFitResult m_multiFit;
    visivo::linefit::MultiFitSpec m_multiFitSpec;
    visivo::linefit::FitWindow m_multiFitWindow;
    QVector<QCPGraph *> m_multiGraphs;           ///< components, then their sum
    QCPGraph *m_residualGraph{ nullptr };
    QCPAxisRect *m_residualRect{ nullptr };      ///< the residual strip (the plot's layout owns it while shown)
    bool m_residualShown{ true };
    bool m_fitLabelWarns{ false };               ///< the quick fit's label is the warning's red
    QCPMarginGroup *m_residualGroup{ nullptr };
    // Dragging a range for a component.
    int m_pickComponent{ -1 };
    bool m_pickActive{ false };
    double m_pickStart{ 0.0 };
    QCPItemRect *m_pickRect{ nullptr };
    int m_savedInteractions{ 0 };   ///< the plot's QCP::Interactions while the drag holds them
    QVector<QMetaObject::Connection> m_pickConnections;
    visivo::linefit::RangeMode m_fitRangeMode{ visivo::linefit::RangeMode::Visible };
    double m_fitTypedMin{ std::numeric_limits<double>::quiet_NaN() };
    double m_fitTypedMax{ std::numeric_limits<double>::quiet_NaN() };
    QString m_fitTypedAxisLabel;   ///< the x-axis the typed range was typed on
    QComboBox *m_fitRangeCombo{ nullptr };
    void clearFitOverlay();

    // ── Spectrum-mode header chrome ─────────────────────────────────────────
    // Created lazily when setupSpectrumPlot() runs so image-mode users don't
    // pay for the extra widgets.
    QFrame      *m_specHeader     { nullptr };
    QLabel      *m_specTitleLabel { nullptr };
    QLabel      *m_specMetaLabel  { nullptr };
    QLabel      *m_specStatusLabel{ nullptr };
    QToolButton *m_specPinBtn     { nullptr };
    QFrame      *m_specStatsBar   { nullptr };
    QLabel      *m_specStatsLabel { nullptr };
    QFrame      *m_specFooter     { nullptr };   ///< save-buttons footer
    // The compact look of that chrome (setChromeMode): what it hides, and the menu it moves to.
    ChromeMode   m_chromeMode{ ChromeMode::Auto };
    bool         m_chromeCompact{ false };
    bool         m_chromeFolded{ false };   ///< too narrow for the buttons: they are behind "⋯"
    QVector<QWidget *> m_compactHidden;     ///< the header parts a compact header leaves out
    QVector<QWidget *> m_foldedHidden;      ///< the buttons behind "⋯" when folded or compact
    QHBoxLayout *m_specToolRow{ nullptr };
    QPushButton *m_btnClearFit{ nullptr };
    QToolButton *m_specMoreBtn{ nullptr };   ///< "⋯": the controls a compact header moved
    QVBoxLayout *m_specHeaderLayout{ nullptr };
    void applyChrome(bool compact, bool folded);
    void updateChromeForSize();
    int fullControlsWidth() const;     ///< the narrowest width that shows every button
    int foldedControlsWidth() const;   ///< the header line with the buttons behind "⋯"
    void fillMoreMenu(QMenu *menu);
    void onFitRangePicked(int index);

    QString m_fileLabel;
    int     m_pixelX{ -1 };   ///< -1: no line of sight known (never "(0, 0)" by default)
    int     m_pixelY{ -1 };
    QString m_wcsLabel;
    bool    m_frozen{ false };

    // Spectral smoothing — applied client-side for display only (the raw
    // data is kept in m_lastSpectrum* for CSV export). The combo is built
    // lazily in buildSpectrumHeader().
    QComboBox *m_smoothCombo{ nullptr };
    void applySmoothAndReplot();
    /// The spectrum values as currently DISPLAYED — raw m_lastSpectrumValues
    /// with the active smoothing kernel applied (identity when smoothing is
    /// off). Used by both applySmoothAndReplot() and pinCurrentSpectrum() so a
    /// pinned curve matches exactly what was on screen when it was pinned.
    QVector<double> displayedSpectrumValues() const;

    // Line identification overlay — vertical annotated markers at known spectral
    // lines read from a file. What the file carries is REST frequencies; what is
    // stored here is the position on THIS axis, after the redshift shift and the
    // unit / velocity-convention conversion (see loadLineIdFile).
    struct SpectralLine {
        double frequency;   // in the same unit as the X axis
        QString label;
    };
    QVector<SpectralLine> m_lineIds;
    QString m_axisCtype;         ///< spectral CTYPE of the plotted axis
    QString m_axisUnit;          ///< unit of the plotted axis values
    double  m_axisRestFreqHz{ 0.0 };   ///< cube RESTFRQ in Hz (0 = unknown)
    QString m_datasetPersistKey;       ///< for AnalysisParamStore (may be empty)
    QVector<QCPItemLine*> m_lineIdMarkers;
    QVector<QCPItemText*> m_lineIdLabels;
    void loadLineIdFile();
    void drawLineIdOverlay();
    /// A line read from the file, before any conversion.
    struct RestLine {
        double value{ 0.0 };   ///< in the file's own unit
        QString label;
    };
    /// Parse a line list: a 2-column `value,label` CSV, or a catalogue export
    /// (Splatalogue / CDMS style) whose header row names the columns. Returns the
    /// rows plus, when the file says so, a unit hint ("GHz").
    /// @p allowHeader false forces the two-column reading. @p retryAsTwoColumn is
    /// set when the result is empty ONLY because the file's single row was read
    /// as a header — the caller then re-reads with @p allowHeader false. A real
    /// catalogue header followed by unusable data rows does NOT set it: those
    /// rows must stay rejected, not be reinterpreted (a row index read as a
    /// frequency invents a line at 1 GHz).
    static QVector<RestLine> parseLineListFile(const QString &text, QString &unitHint,
                                               QString &formatNote, bool allowHeader = true,
                                               bool *retryAsTwoColumn = nullptr);
    /// Shift the rest-frame @p lines to the observed frame and convert them to
    /// this plot's axis, then draw them. @p mode: 0 = systemic velocity in km/s
    /// (optical), 1 = redshift z, 2 = the values are already observed.
    void applyLineList(const QVector<RestLine> &lines, const QString &unitText, int mode,
                       double shift);
    void clearLineIdOverlay();
    // Region-mode header text. Populated by setRegionContext(); used by
    // refreshSpectrumHeader() when usageMode == RegionStatic so the meta
    // row describes the region instead of a pixel.
    QString m_regionMetaLine;
    QString m_regionExtraLine;

    void plotProfile(double x, double y, bool live);
    void plotSpectrum(double x, double y, bool live);
    void applyUsageModeUi(const QString &windowTitle = QString());
    void buildSpectrumHeader();
    void refreshSpectrumHeader();
    void refreshSpectrumStats(const QVector<double> &spectralKey,
                              const QVector<double> &values);
};

#endif

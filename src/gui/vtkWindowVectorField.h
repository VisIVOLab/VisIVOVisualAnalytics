#ifndef vtkWindowVectorField_h
#define vtkWindowVectorField_h

#include "app/BackendClient.h"
#include "Catalogue3DParser.h"
#include "ResultPlotRow.h"
#include "VelocityLodGeometry.h"

#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkNew.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>

#include <QFutureWatcher>
#include <QMainWindow>
#include <QPointer>
#include <QProgressDialog>
#include <QString>

#include <array>
#include <vector>

/// Result of the async galaxy-overlay fetch (built off the GUI thread): the
/// parsed catalogue positions + schema. The VTK actor is built from this on the
/// GUI thread in onCatalogueOverlayReady().
struct CatalogueOverlayData
{
    bool ok = false;
    QString error;
    QString name;                            // catalogue basename (for status)
    int totalRows = 0;                       // backend total (for the "capped" note)
    bool cartesian = false;                  // schema.isCartesian() after XYZ forcing
    Catalogue3DSchema schema;
    std::vector<Catalogue3DEntry> entries;
    int unplaced = 0;                        // rows with no distance, not drawn (issue #265)
};

class QCheckBox;
class VrHeadsetDialog;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QVTKOpenGLNativeWidget;
class vtkActor;
class vtkArrowSource;
class vtkBoxWidget2;
class vtkGlyph3DMapper;
class vtkImageData;
class vtkLookupTable;
class vtkOrientationMarkerWidget;
class vtkPolyData;
class vtkPolyDataMapper;
class vtkScalarBarActor;
class ColourBarColumn;
class LutColourBar;

/// 3-D viewer for a cosmic-flow velocity field (F1): glyph arrows + streamlines
/// over a 3-component vector grid, coloured by speed. The display grid is a
/// backend LOD (<=128³); the user can box a region and pull it at FULL
/// resolution (ROI on demand). Rendering is local VTK so seeding + box scale
/// stay interactive.
class vtkWindowVectorField : public QMainWindow
{
    Q_OBJECT

public:
    explicit vtkWindowVectorField(const QString &path,
                                  BackendVelocityGridResult grid,
                                  const QString &datasetId,
                                  const QString &backendUrl,
                                  const QString &backendToken,
                                  const QString &sessionId,
                                  QWidget *parent = nullptr);
    ~vtkWindowVectorField() override = default;

    /// Show the field in a box of @p boxMpc (0: grid units), as the Box size
    /// control does. A field a particle snapshot was gridded into (issue #34) is
    /// opened in the box it spans.
    void setBoxSize(double boxMpc);

private:
    void setupUi();
    void setupRenderer();
    void buildImageData(const BackendVelocityGridResult &grid,
                        vtkSmartPointer<vtkImageData> &out, double sx, double sy, double sz,
                        double ox, double oy, double oz);   // grid bytes -> vtkImageData(vectors+speed)
    // Build glyph / streamline actors for a given grid; returns a new actor.
    vtkSmartPointer<vtkActor> makeGlyphActor(vtkImageData *img, double cell);
    vtkSmartPointer<vtkActor> makeStreamActor(vtkImageData *img);
    void rebuildLodActors();
    void applyBoxSize(double boxMpc);   // rescale display spacing/origin in place
    void applyColorMap(const QString &name);
    void resetCamera();
    void toggleRoiWidget(bool on);
    void loadFullResRoi();
    void openInVrHeadset();   // issue #190: vtkWindowVectorField_VrHeadset.cpp
    void placeFullResRoi(const BackendVelocityGridResult &roi, double fsx, double fsy,
                         double fsz, double ox, double oy, double oz);
    void showBasins(bool on);   // F1 phase-2: gravitational-basin (watershed) regions
    void placeBasins();         // (re)build the basin actor from m_basins at the current scale

    // Density from the velocity divergence (δ ∝ −∇·v, linear theory): converging
    // flow (∇·v < 0) marks overdensities. An isosurface of the overdense cores.
    void showFieldDensity(bool on);
    void buildFieldDensity();          // ∇·v on the grid → cached field (both signs)
    // higher-res ∇·v from the backend (LOD fields), for request generation `gen`
    velocitylod::DensityReply buildFieldDensityFromBackend(int gen);
    void updateFieldDensityContour();  // (re)contour the convergent (overdense) cores
    void showFieldVoid(bool on);       // divergent side (∇·v > 0): voids / repellers
    void updateFieldVoidContour();

    // CosmicFlows combo: overlay a galaxy catalogue's point cloud in the same
    // Cartesian frame as the velocity field ("where galaxies sit in the flow").
    void overlayCatalogue();          // pick a catalogue, launch the async fetch
    void onCatalogueOverlayReady();   // build the point actor from the fetched data
    void setCatalogueVisible(bool on);
    void recolourCatalogue(const QString &key);   // colour galaxies by a catalogue attribute
    void setCatalogueShape(const QString &mode);  // Points vs Velocity arrows
    void buildCatalogueDensity();                 // bin galaxy points → smoothed density grid
    void updateCatalogueDensityContour();         // (re)contour the grid at the current level
    void showCatalogueDensity(bool on);           // overdensity isosurface on/off
    void clearCatalogueOverlay();                 // remove the overlay + reset its controls
    void showBulkFlowProfile();                   // bulk flow |⟨v⟩| vs radius (galaxies vs field)
    void showFieldBulkFlow();                     // the field's own bulk flow vs radius (no catalogue)
    /// The bulk-flow plots are tabs of a Results row under the view (#1005), as in the cube
    /// and image windows: one tab per subject, so asking again replaces it.
    QPointer<ResultPlotRow> m_resultRow;
    void addResultPlot(QWidget *result, const QString &title, const QString &key);

    // Per-axis full-resolution cell size + centred origin (point-centred model:
    // box>0 → box/(n-1) and -box/2; else unit spacing, -(n-1)/2).
    void fullCells(double &sx, double &sy, double &sz) const;
    void originVec(double &ox, double &oy, double &oz) const;
    std::array<int, 3> fullShape() const;        // full-resolution (nx, ny, nz)
    std::array<int, 3> displayFactors() const;   // the LOD grid's factor per axis
    // Factors of a product reduced to `maxDim` that came back with `n` samples.
    std::array<int, 3> productFactors(const std::array<int, 3> &n, int maxDim) const;
    // Spacing and origin of a reduced product in the viewer's frame
    // (VelocityLodGeometry.h). The reported origin and spacing are used only
    // when `trustReport` (a backend that places a block at its centre) and both
    // are given; otherwise the placement follows from the factors.
    void reducedGeometry(const std::array<int, 3> &factors, const double *reportedOrigin,
                         const double *reportedSpacing, bool trustReport, double spacing[3],
                         double origin[3]) const;

    // Largest axis the basin and backend-density grids are reduced to.
    static constexpr int kBasinMaxDim = 64;
    static constexpr int kDensityMaxDim = 256;

    QString m_path;
    BackendVelocityGridResult m_grid;    // the LOD display grid
    QString m_datasetId;
    QString m_backendUrl;
    QString m_backendToken;
    QString m_sessionId;
    double m_boxMpc = 0.0;               // 0 -> grid units

    QPointer<QVTKOpenGLNativeWidget> vtkWidget;
    vtkNew<vtkGenericOpenGLRenderWindow> renderWindow;
    vtkNew<vtkRenderer> renderer;
    vtkSmartPointer<vtkOrientationMarkerWidget> axesWidget;
    ColourBarColumn *barColumn{ nullptr };   ///< the strip beside the field (#682)
    LutColourBar *speedBar{ nullptr };       ///< |v|, in that strip
    vtkSmartPointer<vtkLookupTable> lut;
    vtkSmartPointer<vtkBoxWidget2> roiWidget;

    vtkSmartPointer<vtkImageData> imageData;     // LOD display grid
    vtkSmartPointer<vtkActor> glyphActor;
    vtkSmartPointer<vtkActor> streamActor;
    vtkSmartPointer<vtkImageData> roiImageData;  // full-res ROI grid
    vtkSmartPointer<vtkActor> roiGlyphActor;
    vtkSmartPointer<vtkActor> roiStreamActor;
    vtkSmartPointer<vtkActor> basinActor;        // gravitational-basin surfaces
    vtkSmartPointer<vtkLookupTable> basinLut;    // categorical basin colours
    BackendVelocityBasinsResult m_basins;        // cached labels (re-placed on scale change)
    // Basins and the full-res ROI are fetched off the GUI thread under the house
    // progress sheet (ToolProgressSheet.h). Each request bumps its generation, so
    // a result that a newer request (or unticking Basins) superseded is dropped.
    QPointer<QProgressDialog> m_basinSheet;
    QPointer<QProgressDialog> m_roiSheet;
    QPointer<VrHeadsetDialog> m_vrHeadsetDialog;
    int m_basinGen = 0;
    double m_basinsBoxMpc = 0.0;   // box the shown (or in-flight) basins were asked for
    int m_roiGen = 0;

    vtkSmartPointer<vtkImageData> divergenceGrid;  // cached ∇·v field (scalars); overdense = ∇·v<0
    vtkSmartPointer<vtkActor> divergenceActor;     // overdensity (convergent-core) isosurface
    vtkSmartPointer<vtkActor> voidActor;           // void (divergent-core) isosurface
    double m_divMin = 0.0;                          // most-negative ∇·v (peak overdensity)
    double m_divMax = 0.0;                          // most-positive ∇·v (peak void/divergence)
    bool m_divFromBackend = false;                  // divergenceGrid came from density_bin
    double m_divBoxMpc = 0.0;                       // box that backend ∇·v was asked for
    // Bumped by each ∇·v request and each box change: a backend reply of an
    // older generation is dropped (velocitylod::densityReplyAction).
    int m_divGen = 0;

    vtkSmartPointer<vtkActor> catalogueActor;    // overlaid galaxy point cloud
    vtkSmartPointer<vtkPolyData> cataloguePoly;  // the galaxy points + attribute arrays
    vtkSmartPointer<vtkPolyDataMapper> cataloguePointsMapper;  // Points shape
    vtkSmartPointer<vtkGlyph3DMapper> catalogueGlyphMapper;    // Velocity arrows shape
    vtkSmartPointer<vtkArrowSource> catalogueArrow;
    vtkSmartPointer<vtkLookupTable> catalogueLut; // attribute colour ramp (lazy)
    LutColourBar *catalogueBar{ nullptr };   // galaxy-attribute legend, beside the |v| bar
    bool m_catalogueHasVelocity = false;         // vx/vy/vz present → arrows available
    vtkSmartPointer<vtkImageData> catalogueDensityGrid;   // smoothed galaxy-density field (lazy)
    vtkSmartPointer<vtkActor> catalogueDensityActor;      // overdensity isosurface
    double m_catalogueDensityMax = 0.0;          // peak density → contour level = frac·max
    QString m_catalogueName;                     // basename, for the status label
    int m_catalogueCount = 0;                    // points drawn in the overlay
    QString m_summaryBase;                        // summary text before any overlay suffix
    QFutureWatcher<CatalogueOverlayData> m_catalogueWatcher;  // async overlay fetch

    // Sidebar controls
    QPointer<QCheckBox> chkGlyphs;
    QPointer<QCheckBox> chkStreamlines;
    QPointer<QCheckBox> chkColorByVorticity;   // R-17: color streamlines by |∇×v|
    QPointer<QSpinBox> spinSeeds;
    QPointer<QSpinBox> spinMaxArrows;
    QPointer<QDoubleSpinBox> spinGlyphScale;
    QPointer<QDoubleSpinBox> spinBoxSize;
    QPointer<QComboBox> comboLut;
    QPointer<QCheckBox> chkRoi;
    QPointer<QPushButton> btnLoadRoi;
    QPointer<QCheckBox> chkBasins;
    QPointer<QComboBox> comboBasinDir;   // Attraction (superclusters) / Repulsion (voids)
    QPointer<QCheckBox> chkFieldDensity;      // overdensity isosurface from ∇·v
    QPointer<QCheckBox> chkFieldVoid;         // void isosurface from ∇·v
    QPointer<QSlider> sliderFieldDensityLevel;
    QPointer<QPushButton> btnFieldBulkFlow;   // reconstruction bulk flow vs radius
    QPointer<QPushButton> btnOverlayCatalogue;
    QPointer<QPushButton> btnRemoveCatalogue;
    QPointer<QPushButton> btnBulkFlow;
    QPointer<QCheckBox> chkShowCatalogue;
    QPointer<QDoubleSpinBox> spinCataloguePointSize;
    QPointer<QComboBox> comboGalaxyColor;   // Uniform / numeric column / Speed |v|
    QPointer<QComboBox> comboGalaxyShape;   // Points / Velocity arrows
    QPointer<QCheckBox> chkGalaxyDensity;   // overdensity isosurface toggle
    QPointer<QSlider> sliderDensityLevel;   // isosurface level (% of peak)
    QPointer<QLabel> summaryLabel;
};

#endif

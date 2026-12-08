#ifndef vtkWindowVbt_h
#define vtkWindowVbt_h

#include "app/BackendClient.h"
#include "vtk/ColorMaps.h"

#include <vtkNew.h>
#include <vtkActor.h>
#include <vtkCubeAxesActor.h>
#include <vtkDoubleArray.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkLookupTable.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPiecewiseFunction.h>
#include <vtkPointGaussianMapper.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkSmartPointer.h>
#include <vtkTextActor.h>

#include <QFutureWatcher>
#include <QJsonObject>
#include <QList>
#include <QMainWindow>
#include <QPointer>

class AssistantPanel;
class vtkToneMappingPass;
class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QListWidget;
class QPushButton;
class QScrollArea;
class QSlider;
class QStackedWidget;
class QToolButton;
class QVTKOpenGLNativeWidget;
class ColourBarColumn;
class LutColourBar;

struct VbtFilterTaskResult
{
    bool valid{ false };
    QString error;
    BackendVbtSubsetResult subsetResult;
    QString statusMsg;
    int totalRows{ 0 }; // backend-reported total (before limit/offset)
};

class WorkspaceChrome;

class vtkWindowVbt : public QMainWindow
{
    Q_OBJECT

public:
    explicit vtkWindowVbt(BackendVbtOpenResult openResult, BackendVbtSubsetResult subsetResult,
                          const QString &backendUrl, const QString &backendToken,
                          const QString &sessionId, const QString &headerPath = {},
                          QWidget *parent = nullptr);
    ~vtkWindowVbt() override = default;

signals:
    /// Emitted when a session-expiry error is detected and the user requests
    /// that the dataset be reopened.  Connect to MainWindow::doOpenVbtPath.
    void reopenRequested(const QString &headerPath);

private:
    void setupUi();
    void setupRenderer();
    void buildPointCloud();
    void rebuildCoordinates();
    void applyFilter();
    void updateColorMapping();
    void useSolidSplats();
    void updateScalarBar();
    void updateSummary();
    void updateBoundsContext();
    void applyBackground();
    void applyBoxActorColors(bool darkBackground);
    void resetView();
    void updateRenderMode();

    /// Apply scientific-copilot visualisation directives to this VBT view.
    /// A point/volume table supports colormap and camera control: set_colormap
    /// (recolour by the named map) and reset_camera. Other directives (threshold,
    /// render/blend mode — cube-only) are ignored. State is snapshotted first so
    /// undoCopilotActions() can revert it.
    void applyCopilotActions(const QList<QJsonObject> &actions);
    void undoCopilotActions();

    QString activeColorFieldName() const;
    QString activeColormapName() const;
    void setScalarRange(double minValue, double maxValue);

    BackendVbtOpenResult openResult;
    BackendVbtSubsetResult subsetResult;
    QString xFieldName;
    QString yFieldName;
    QString zFieldName;
    const QString backendUrl;
    const QString backendToken;
    QString sessionId;
    const QString m_headerPath;   ///< original .head file path; used for session-expiry reopen
    WorkspaceChrome *m_workspaceChrome{ nullptr };
    /// The three control pages, mounted in the two docks by setupWorkspaceDocks:
    /// display in the LEFT column beside the dataset, filters and info in the
    /// RIGHT Inspector — the arrangement every other viewer uses.
    QPointer<QWidget> m_pageDisplay;
    QPointer<QWidget> m_pageFilters;
    QPointer<QWidget> m_pageInfo;
    QPointer<QAction> m_actionSessionPanel;
    QPointer<QLabel> m_propSession;   ///< Inspector row; replaced on recovery
    void setupWorkspaceDocks();
    /// The command bar and status rail shared with the other viewers.
    void setupViewerChrome();
    /// What the kind tag opens — the VBT's own header: fields, rows, type.
    void showVbtHeaderDialog();

    QPointer<QVTKOpenGLNativeWidget> vtkWidget;
    QPointer<QComboBox> comboRenderMode;
    QPointer<QComboBox> comboXField;
    QPointer<QComboBox> comboYField;
    QPointer<QComboBox> comboZField;
    QPointer<QComboBox> comboColorField;
    QPointer<QComboBox> comboColormap;
    QPointer<QComboBox> comboBackground;
    QPointer<QSlider> sliderPointSize;
    QPointer<QSlider> sliderRayIntensity;
    QPointer<QLabel> m_labelRayIntensity;
    QPointer<QCheckBox> checkShowBox;
    QPointer<QCheckBox> checkShowLut;
    QPointer<QCheckBox> checkShowOrientation;
    QPointer<QDoubleSpinBox> spinRangeMin;
    QPointer<QDoubleSpinBox> spinRangeMax;
    QPointer<QPushButton> buttonAutoscale;
    QPointer<QPushButton> buttonResetView;
    QPointer<QLabel> summaryLabel;
    // Info page dynamic labels (updated by updateSummary())
    QPointer<QLabel> m_infoModeVal;
    QPointer<QLabel> m_infoColorVal;
    QPointer<QLabel> m_infoXVal;
    QPointer<QLabel> m_infoYVal;
    QPointer<QLabel> m_infoZVal;
    QPointer<QLabel> m_infoScalarVal;
    QPointer<QLabel> m_infoDataMinVal;
    QPointer<QLabel> m_infoDataMaxVal;
    QPointer<QLabel> m_infoRangeMinVal;
    QPointer<QLabel> m_infoRangeMaxVal;
    QPointer<QLabel> m_infoMeanVal;
    // Multi-filter UI
    QPointer<QListWidget> filterList;
    QPointer<QPushButton> btnFilterAdd;
    QPointer<QPushButton> btnFilterRemove;
    QPointer<QPushButton> btnFilterClearAll;
    QPointer<QPushButton> btnFilterApply;
    QPointer<QLabel> filterStatusLabel;
    std::vector<BackendTabularFilter> activeFilters;
    bool filterBusy{ false };
    QFutureWatcher<VbtFilterTaskResult> filterWatcher;
    // ── Pagination ────────────────────────────────────────────────────────────
    int m_currentOffset{ 0 };
    int m_pageSize{ 50000 };
    int m_totalCount{ -1 };
    bool m_loadingMore{ false };
    QPointer<QPushButton> btnLoadMore;
    QFutureWatcher<VbtFilterTaskResult> m_loadMoreWatcher;
    void loadMoreEntries();
    // ── Session-expiry auto-recovery ──────────────────────────────────────────
    QFutureWatcher<BackendVbtOpenResult> m_reopenWatcher;
    void autoReopenThenLoadMore();
    QPointer<QListWidget> fieldList;
    QPointer<QLabel> metadataLabel;
    bool updatingRangeControls{ false };
    QString m_lastColorField;

    // ── Sidebar ──────────────────────────────────────────────────────────────
    QPointer<QAction> actionShowControlsSidebar;
    void setupSidebarUi();

    // ── Scientific copilot ────────────────────────────────────────────────────
    AssistantPanel *m_copilot{ nullptr };
    /// State captured before the copilot's last change, so Undo can restore it.
    struct CopilotUndo
    {
        bool cameraCaptured{ false };
        double position[3]{ 0, 0, 0 };
        double focalPoint[3]{ 0, 0, 0 };
        double viewUp[3]{ 0, 0, 1 };
        double parallelScale{ 1.0 };
        bool colormapCaptured{ false };
        QString colormapName;
        bool colorFieldCaptured{ false };
        int colorFieldIndex{ -1 };   // restore by index (a field may be named like the sentinel)
    } m_copilotUndo;
    double activeScalarMin{ 0.0 };
    double activeScalarMax{ 1.0 };
    double dataScalarMin{ 0.0 };
    double dataScalarMax{ 1.0 };
    double dataScalarMean{ 0.0 };

    vtkNew<vtkGenericOpenGLRenderWindow> renderWindow;
    vtkNew<vtkRenderer> renderer;
    vtkNew<vtkPoints> points;
    vtkNew<vtkPolyData> polyData;
    vtkNew<vtkDoubleArray> pointScalars;
    vtkNew<vtkLookupTable> scalarLut;
    // One colour for the splats without a colour column: vtkPointGaussianMapper
    // applies its opacity function only to mapped scalars (issue #263).
    vtkNew<vtkLookupTable> solidSplatLut;
    vtkNew<vtkPolyDataMapper> mapper;
    vtkNew<vtkPointGaussianMapper> gaussianMapper;
    vtkNew<vtkPiecewiseFunction> gaussianScaleFunction;
    vtkNew<vtkPiecewiseFunction> gaussianOpacityFunction;
    /// The float target of the splats, on the renderer in ray-casting mode
    /// only (ParticleSplatVtk, issue #457).
    vtkSmartPointer<vtkToneMappingPass> m_splatPass;
    /// The share of the box the points occupy (ParticleSplatVtk::
    /// occupiedFraction, issue #690), worked out once per set of points: the
    /// size slider restyles the splats on every move.
    double m_occupied{ 1.0 };
    vtkMTimeType m_occupiedTime{ 0 };
    vtkNew<vtkActor> actor;
    vtkNew<vtkCubeAxesActor> boxActor;
    ColourBarColumn *barColumn{ nullptr };   ///< the strip beside the points (#682)
    LutColourBar *colourBar{ nullptr };      ///< the one colour bar, in that strip
    vtkNew<vtkOrientationMarkerWidget> axesWidget;
    vtkNew<vtkTextActor> m_loadingActor;
};

#endif

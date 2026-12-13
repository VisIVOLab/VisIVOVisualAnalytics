#ifndef RegionPropertiesBlock_h
#define RegionPropertiesBlock_h

#include "RegionFrameText.h"
#include "RegionModel.h"

#include "ToolParamBlock.h"

#include <QJsonArray>
#include <QPointer>
#include <QString>

#include <functional>
#include <vector>

class RegionStyleEditor;

struct BackendRegionConvertResult;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTimer;
class QWidget;

// ---------------------------------------------------------------------------
// RegionPropertiesBlock (issue #341, in the Inspector since #685)
//
// Sets one region by numbers: its centre (or polygon vertices), sizes and
// angle, typed in a frame the user picks: image pixels counted from 1 as ds9
// does, ICRS or FK5 in degrees or sexagesimal, or galactic degrees. Sky frames
// are offered only when the dataset has a celestial WCS.
//
// Every move between pixels and the sky goes through the backend
// (POST /v1/regions/convert, astropy on the dataset's full WCS), never the
// viewer's linear approximation: a position typed from a catalogue has to land
// where ds9 would put it.
//
// A block of the right Inspector's Parameters tab, built on ToolParamBlock like
// the analysis tools' blocks and shared by the cube and the image window. The
// viewer feeds it the region again whenever it changes on screen (setRegion),
// and the numbers follow, unless the user has started typing, which is never
// overwritten. Apply sends the edited region back (regionEdited); the viewer
// puts it in its list, which is one undo step. A window without an Inspector
// opens the block as a small tool window instead. Close (closeRequested) is the
// window's cue to release and delete it.
// ---------------------------------------------------------------------------
class RegionPropertiesBlock : public ToolParamBlock
{
    Q_OBJECT

public:
    struct Backend
    {
        QString url;
        QString token;
        QString sessionId;
        QString datasetId;   ///< empty: pixels only
    };

    explicit RegionPropertiesBlock(const Backend &backend, QWidget *parent = nullptr);

    /// Show `region`. A different region discards unapplied edits; the same
    /// one (moved on screen) refreshes the numbers unless the user is editing.
    /// Ignored while the block edits a multi-selection: the selection on
    /// screen no longer says what it is about.
    void setRegion(const visivo::regions::Region &region);
    /// The same, asked for by the user (Properties…): leaves the multi-selection
    /// form when it is on.
    void showRegion(const visivo::regions::Region &region);
    /// Edit the style of these regions together (#583): only the style fields
    /// are shown, and Apply changes the ones the user ticked.
    void setRegions(const std::vector<visivo::regions::Region> &regions);
    bool isMultiple() const { return !m_multiIds.empty(); }
    int regionId() const { return m_region.id; }
    /// Follow the window's selection after its region list changed: show the
    /// selected region, or keep showing the one on screen while nothing is
    /// selected. False once that region is gone, when the window releases the
    /// block. The multi-selection form is about its own regions: left alone.
    bool follow(const visivo::regions::RegionList &regions);

signals:
    void regionEdited(const visivo::regions::Region &region);
    /// The Close button: the window takes the block off the Inspector and deletes it.
    void closeRequested();
    /// Apply in the multi-selection form: change these fields of these regions.
    void stylesEdited(const std::vector<int> &ids, const visivo::regions::StyleChange &change);

protected:
    void showEvent(QShowEvent *event) override;

private:
    using Done = std::function<void(const BackendRegionConvertResult &)>;
    void convert(const QJsonArray &regions, const QString &toFrame, const QString &unit, Done done);
    void populateFrames(bool hasCelestialWcs);
    visivo::regions::FrameChoice currentFrame() const;
    void rebuildFields();
    void scheduleRefresh();
    void showInCurrentFrame();
    void fillFields(const visivo::regions::RegionFields &fields);
    visivo::regions::RegionFields readFields() const;
    void apply();
    /// Enter in a field: Apply, once the field has committed its text.
    void applyOnEnter();
    void finishApply(visivo::regions::Region edited);
    void markEdited();
    void updateMode();
    /// The status line, remembering whether it shows a problem.
    void report(const QString &text, bool error);

    Backend m_backend;
    visivo::regions::Region m_region;
    int m_fieldsShape{ -1 };   ///< the shape the field widgets are built for
    bool m_enterQueued{ false };   ///< an Apply from Enter is waiting for the event loop
    bool m_stale{ false };     ///< the numbers were not refreshed while the block was hidden
    bool m_dirty{ false };     ///< the user typed something not yet applied
    bool m_filling{ false };   ///< the block itself is writing the fields
    bool m_styleEdited{ false };   ///< the user changed a style field, not yet applied
    std::vector<int> m_multiIds;   ///< the regions of the multi-selection form
    bool m_framesKnown{ false };
    int m_showGeneration{ 0 };
    int m_applyGeneration{ 0 };
    QString m_preferredFrame;  ///< the frame to open in once the WCS is known

    QWidget *m_headHost{ nullptr };
    QFormLayout *m_head{ nullptr };
    bool m_statusError{ false };   ///< the status line shows a problem
    RegionStyleEditor *m_style{ nullptr };        ///< one region's style
    RegionStyleEditor *m_multiStyle{ nullptr };   ///< a multi-selection's, each field ticked to change
    QLineEdit *m_name{ nullptr };
    QLabel *m_shapeLabel{ nullptr };
    QLabel *m_backgroundNote{ nullptr };   ///< what a background region is for; shown for one
    QComboBox *m_frame{ nullptr };
    QWidget *m_fieldsHost{ nullptr };
    QFormLayout *m_fieldsForm{ nullptr };
    QLineEdit *m_lon{ nullptr };
    QLineEdit *m_lat{ nullptr };
    QTableWidget *m_vertices{ nullptr };
    std::vector<QDoubleSpinBox *> m_sizes;
    QDoubleSpinBox *m_angle{ nullptr };
    QPushButton *m_applyButton{ nullptr };
    QTimer *m_refreshTimer{ nullptr };
};

#endif // RegionPropertiesBlock_h

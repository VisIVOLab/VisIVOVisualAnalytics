#pragma once

// The questions a ray-traced movie asks (issues #101, #395): how the camera moves
// (turns about the view, passes through keyframes, flies to the picked object, or
// stays), how long the movie is, whether it follows the run's outputs and the
// object picked in them, and what each frame is stamped with. One dialog for the
// orbit the card always had and the movies of a simulation.

#include "CameraPath.h"
#include "FrameStamp.h"
#include "SnapshotMovie.h"

#include <QDialog>

#include <optional>

class QCheckBox;
class QLabel;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QStackedWidget;
class QWidget;

namespace visivo {

/// What was chosen.
struct MovieChoice
{
    campath::Motion motion;
    /// A movie of the view's own output: its length; a run: seconds an output is on show.
    double seconds = 12.0;
    int fps = 30;
    bool run = false;                 ///< over the run's outputs
    int firstOutput = -1;             ///< indices into the series; -1: the ends
    int lastOutput = -1;
    bool follow = false;              ///< the camera stays on the picked object
    stamp::FrameStamp stamp;
};

class SimulationMovieDialog : public QDialog
{
    Q_OBJECT

public:
    /// @p current: the camera of the view now. @p path: the keyframes held. @p
    /// context: the run the view shows, invalid for a table that is no series
    /// (the run and object questions are then left out).
    SimulationMovieDialog(const framing::Camera &current, const campath::CameraPath &path,
                          const SimulationContext &context, const MovieChoice &last,
                          QWidget *parent = nullptr);

    MovieChoice choice() const;
    /// The keyframes as the user left them.
    campath::CameraPath path() const { return m_path; }

private:
    void refreshKeyframes();
    void syncEnabled();

    framing::Camera m_current;
    campath::CameraPath m_path;
    SimulationContext m_context;
    QComboBox *m_motion = nullptr;
    QDoubleSpinBox *m_turn = nullptr;
    QWidget *m_keyRow = nullptr;
    QListWidget *m_keys = nullptr;
    QLabel *m_flyNote = nullptr;
    QDoubleSpinBox *m_seconds = nullptr;
    QSpinBox *m_fps = nullptr;
    QRadioButton *m_ownOutput = nullptr;
    QRadioButton *m_wholeRun = nullptr;
    QComboBox *m_first = nullptr;
    QComboBox *m_last = nullptr;
    QCheckBox *m_follow = nullptr;
    QLineEdit *m_title = nullptr;
    QCheckBox *m_date = nullptr;
    QCheckBox *m_scaleBar = nullptr;
    QWidget *m_runBox = nullptr;
    bool m_series = false;   ///< the run questions are offered
};

} // namespace visivo

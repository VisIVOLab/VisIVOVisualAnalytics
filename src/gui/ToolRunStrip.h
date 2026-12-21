#ifndef TOOL_RUN_STRIP_H
#define TOOL_RUN_STRIP_H
// ToolRunStrip.h
// One progress affordance for every long-running tool, and it never blocks the
// window (issue #1011).
//
// A tool used to answer "this will take a while" with a window-modal "Working"
// sheet that froze the window and, for most tools, had no Cancel. Now the run
// is shown where the tool is: an inline strip that takes the place of the
// tool's Compute button while it runs, with a bar (indeterminate, or a real
// percentage where the work measures itself), what is running, the elapsed
// time and Cancel. Other tools stay gated by their own running state.
//
// Two parts, because a block can be switched off while its run goes on:
//   * ToolRun is the run itself (idle, running, done, failed, cancelled). It
//     belongs to whoever starts the work (a controller, a dialog, a window) and
//     outlives any block.
//   * ToolRunStrip is a view of a run: the block's, the dialog's, or the
//     window's status bar. A run may have several views.
//
// Cancel.
//   * A backend task (BackendTaskControl given): Cancel asks the worker to
//     abort, which sends DELETE /v1/tasks/{id}; the strip says it is
//     cancelling until the worker returns and the caller finishes the run.
//   * A synchronous request (no control): the request cannot be taken back
//     from the backend, so Cancel stops waiting. The strip says
//     "Stopped: the result was discarded." at once, onCancel lets the caller
//     free its tool, and finish() later returns false so the late answer is
//     thrown away.
//
// The strip shows after kShowDelayMs, so a run that is fast shows nothing.
// A run that fails or is cancelled leaves a line of text in the strip until
// the next run (the #996 rule: a tool closes on success, stays on failure). In
// the status bar a stop's note goes after 6 s, and a failure stays with a
// Dismiss button, since its reason is what the user must read.

#include "app/BackendTaskFollow.h"

#include <QElapsedTimer>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include <functional>
#include <memory>

class QBoxLayout;
class QLabel;
class QMainWindow;
class QProgressBar;
class QPushButton;

class ToolRunStrip;

/// How a run begins (ToolRun::begin).
struct ToolRunOptions
{
    /// A backend task followed by visivo::followBackendTask: Cancel asks its
    /// worker to abort, and the phase and percentage come from it.
    std::shared_ptr<visivo::BackendTaskControl> control;
    /// When the user asked for the work, if earlier than this call (a file
    /// open does a health check first): the delay and the clock count from it.
    QElapsedTimer requestedAt;
    /// Called when the user cancels a run that has no control (a synchronous
    /// request): the caller frees its tool, since the answer will be dropped.
    std::function<void()> onCancel;
    /// How long the run may go on before its strip shows.
    int delayMs{ 400 };
};

class ToolRun : public QObject
{
    Q_OBJECT
public:
    enum class State { Idle, Running, Done, Failed, Cancelled };
    enum class End { Done, Failed, Cancelled };

    /// How long a run may go on before it shows: a fast one never flashes a strip.
    static constexpr int kShowDelayMs = 400;

    using Options = ToolRunOptions;

    explicit ToolRun(QObject *parent = nullptr);
    /// A run nobody will collect (its window closed): the task is aborted.
    ~ToolRun() override;

    /// Start a run; @p what is the present participle, shown as "<what>…". The
    /// number identifies this run: finish() takes it back.
    quint64 begin(const QString &what, const Options &options = {});
    /// End the run @p run. Returns false when it no longer owns the strip (the
    /// user stopped waiting, or a newer run began): the result is to be discarded
    /// and nothing was changed. @p note is the reason, for Failed and Cancelled.
    bool finish(quint64 run, End end, const QString &note = {});
    /// What the Cancel button does; also callable from code (a window closing).
    void requestCancel();
    /// A determinate bar, 0-100; -1 back to the indeterminate one. A run with a
    /// control takes its percentage from the control.
    void setPercent(int percent);
    void setWhat(const QString &what);
    /// Back to idle, text cleared (the tool starts afresh).
    void reset();
    /// End a run in flight without a verdict, for the caller that supersedes it (a newer
    /// request, a tool switched off): its control is aborted and its answer will find
    /// owns() false. Nothing remains on the strip.
    void abandon();

    /// True while @p run is the run in flight: false once it was finished, stopped
    /// (a synchronous Cancel) or replaced. A completion handler asks it first, to know
    /// whether its result is still wanted.
    bool owns(quint64 run) const { return m_state == State::Running && run == m_id; }

    State state() const { return m_state; }
    bool running() const { return m_state == State::Running; }
    /// Running and past the show delay: the strips are up.
    bool shown() const { return m_state == State::Running && m_shown; }
    bool cancelling() const { return m_cancelling; }
    /// False for a task run as one blocking request (an older backend with no task
    /// route): there is nothing to stop, so no Cancel is offered and the text says why.
    bool cancellable() const;
    quint64 currentId() const { return m_id; }
    /// The text of the strip's label.
    QString text() const;
    /// 0-100, or -1 for an indeterminate bar.
    int percent() const;
    qint64 elapsedMs() const;

    /// Views that show this run in its tool's own place (a block, a dialog) are
    /// primary; a fallback view (the window's status bar) shows only while no
    /// primary one is on screen, e.g. after the tool was switched off mid-run.
    bool hasVisiblePrimaryView() const;

Q_SIGNALS:
    /// State, text, percentage or visibility changed: a view redraws.
    void changed();

private:
    friend class ToolRunStrip;
    void registerView(ToolRunStrip *view, bool primary);
    void tick();
    void armTimers();
    void stopTimers();

    State m_state{ State::Idle };
    QString m_what;
    QString m_note;
    quint64 m_id{ 0 };
    bool m_shown{ false };
    bool m_cancelling{ false };
    int m_percent{ -1 };
    int m_delayMs{ kShowDelayMs };
    QElapsedTimer m_clock;
    std::shared_ptr<visivo::BackendTaskControl> m_control;
    std::function<void()> m_onCancel;
    QTimer m_tick;
    QTimer m_delay;
    QMetaObject::Connection m_quitConnection;
    struct View
    {
        QPointer<ToolRunStrip> strip;
        bool primary{ true };
    };
    QVector<View> m_views;
};

class ToolRunStrip : public QWidget
{
    Q_OBJECT
public:
    enum class Role { Primary, Fallback };

    explicit ToolRunStrip(QWidget *parent = nullptr);

    /// Show @p run in this strip. A fallback strip appears only while no primary
    /// one does (see ToolRun::hasVisiblePrimaryView).
    void attach(ToolRun *run, Role role = Role::Primary);
    /// While this strip is up, @p widget (the Compute button row it stands in
    /// for) is hidden; it is back when the strip goes.
    void replaceWhileShown(QWidget *widget);
    /// One line, for a status bar: the text is elided and the bar is short.
    void setCompact(bool compact);
    /// How long a compact strip keeps the note of a stopped run (0: 6 s); for tests. The
    /// reason of a failure is kept until the next run or the strip's Dismiss.
    void setNoteLifetimeMs(int ms) { m_lifetimeMs = ms; }

    /// A strip in the status bar of @p window, shown while @p run runs: for
    /// work that has no block or dialog of its own (an archive query, opening a
    /// compressed file), and as the fallback of a block tool.
    static ToolRunStrip *inStatusBar(QMainWindow *window, ToolRun *run,
                                     Role role = Role::Primary);

    /// The run named @p key of @p window, made on first use with a strip in the
    /// status bar: for a helper shared by several windows that has no member of
    /// its own to keep one in.
    static ToolRun *statusBarRun(QMainWindow *window, const QString &key);

    /// The label's text now (what a user reads); for tests.
    QString labelText() const;
    /// The tooltip of the visible label (the full text in a compact strip); for tests.
    QString labelToolTip() const;

protected:
    /// Something else may show the strip (the status bar brings back what it folded away for a
    /// message): it then hides again when its run has nothing to say, so a failure put away
    /// meanwhile does not come back as an empty strip.
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    /// What refresh() puts on screen: the one predicate for showing and for hiding again.
    bool wantsToShow() const;
    QPointer<ToolRun> m_run;
    Role m_role{ Role::Primary };
    bool m_compact{ false };
    /// A status-bar strip drops the note of a stopped run after a while; a failure stays
    /// until the next run or Dismiss (a block's strip keeps both until the next run).
    QTimer m_expiry;
    bool m_expired{ false };
    int m_lifetimeMs{ 0 };
    QPointer<QWidget> m_replaced;
    QBoxLayout *m_column{ nullptr };   ///< top to bottom in a block, one line in the status bar
    QLabel *m_label{ nullptr };
    QProgressBar *m_bar{ nullptr };
    QPushButton *m_cancel{ nullptr };
};

#endif   // TOOL_RUN_STRIP_H

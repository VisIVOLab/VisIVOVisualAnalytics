#include "ToolRunStrip.h"

#include "app/ToolTipText.h"
#include "theme/VisivoTheme.h"

#include <QCoreApplication>
#include <QFontMetrics>
#include <QBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QShowEvent>
#include <QStatusBar>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

// ── ToolRun ───────────────────────────────────────────────────────────────────

ToolRun::ToolRun(QObject *parent)
    : QObject(parent)
{
    m_tick.setInterval(250);   // the label shows whole seconds: four looks a second keep it true
    m_delay.setSingleShot(true);
    connect(&m_tick, &QTimer::timeout, this, &ToolRun::tick);
    connect(&m_delay, &QTimer::timeout, this, &ToolRun::tick);
}

ToolRun::~ToolRun()
{
    // The window is going: nobody will collect the result, so the backend is told to stop.
    if (m_state == State::Running && m_control)
        m_control->requestAbort();
}

quint64 ToolRun::begin(const QString &what, const Options &options)
{
    // A run still going is replaced: its answer, when it comes, is no longer used.
    abandon();
    stopTimers();
    m_state = State::Running;
    m_what = what;
    m_note.clear();
    m_cancelling = false;
    m_percent = -1;
    m_shown = false;
    m_delayMs = std::max(0, options.delayMs);
    m_control = options.control;
    m_onCancel = options.onCancel;
    m_clock = options.requestedAt.isValid() ? options.requestedAt : QElapsedTimer();
    if (!m_clock.isValid())
        m_clock.start();
    ++m_id;
    if (m_control) {
        // Quitting ends the work nobody will collect: the worker sees the abort within one
        // check and sends the DELETE, as for Cancel. The application waits for its pool
        // threads on the way out, so the request leaves first.
        const std::shared_ptr<visivo::BackendTaskControl> control = m_control;
        m_quitConnection = connect(qApp, &QCoreApplication::aboutToQuit, this,
                                   [control]() { control->requestAbort(); });
    }
    armTimers();
    tick();   // a delay of 0 shows at once
    Q_EMIT changed();
    return m_id;
}

void ToolRun::armTimers()
{
    const qint64 left = static_cast<qint64>(m_delayMs) - m_clock.elapsed();
    if (left > 0)
        m_delay.start(static_cast<int>(left));
    m_tick.start();
}

void ToolRun::stopTimers()
{
    m_tick.stop();
    m_delay.stop();
    if (m_quitConnection)
        disconnect(m_quitConnection);
    m_quitConnection = {};
}

void ToolRun::tick()
{
    if (m_state != State::Running)
        return;
    if (!m_shown && m_clock.elapsed() >= m_delayMs)
        m_shown = true;
    Q_EMIT changed();
}

bool ToolRun::finish(quint64 run, End end, const QString &note)
{
    // A run the user stopped waiting for, or one a newer run replaced, owns nothing any more.
    if (run != m_id || m_state != State::Running)
        return false;
    stopTimers();
    m_cancelling = false;
    m_shown = false;
    m_control.reset();
    m_onCancel = nullptr;
    switch (end) {
    case End::Done:
        m_state = State::Done;
        m_note.clear();
        break;
    case End::Failed:
        m_state = State::Failed;
        m_note = note.isEmpty() ? QCoreApplication::translate("ToolRun", "%1 failed.").arg(m_what)
                                : note;
        break;
    case End::Cancelled:
        m_state = State::Cancelled;
        m_note = note.isEmpty() ? QCoreApplication::translate("ToolRun", "Cancelled.") : note;
        break;
    }
    Q_EMIT changed();
    return true;
}

bool ToolRun::cancellable() const
{
    return !(m_control && m_control->currentPhase() == visivo::TaskPhase::Synchronous);
}

void ToolRun::requestCancel()
{
    if (m_state != State::Running || m_cancelling || !cancellable())
        return;
    if (m_control) {
        // The worker sets Cancelling itself when it acts on the request; say it at once.
        m_control->requestAbort();
        m_control->setPhase(visivo::TaskPhase::Cancelling);
        m_cancelling = true;
        Q_EMIT changed();
        return;
    }
    // A synchronous request cannot be taken back from the backend: stop waiting, and say
    // that the answer, when it comes, is not used.
    const std::function<void()> callback = m_onCancel;
    stopTimers();
    m_state = State::Cancelled;
    m_shown = false;
    m_note = QCoreApplication::translate("ToolRun", "Stopped: the result was discarded.");
    m_onCancel = nullptr;
    ++m_id;   // the late answer's finish() finds it is no longer this run's
    Q_EMIT changed();
    if (callback)
        callback();
}

void ToolRun::setPercent(int percent)
{
    const int clamped = percent < 0 ? -1 : std::min(100, percent);
    if (clamped == m_percent)
        return;
    m_percent = clamped;
    Q_EMIT changed();
}

void ToolRun::setWhat(const QString &what)
{
    if (what == m_what)
        return;
    m_what = what;
    Q_EMIT changed();
}

void ToolRun::abandon()
{
    if (m_state != State::Running)
        return;
    if (m_control)
        m_control->requestAbort();
    stopTimers();
    m_state = State::Idle;
    m_shown = false;
    m_note.clear();
    m_onCancel = nullptr;
    ++m_id;   // the run's own finish() finds it is no longer this run's
    Q_EMIT changed();
}

void ToolRun::reset()
{
    if (m_state == State::Running)
        return;   // a run in flight is ended by finish() or abandon()
    m_state = State::Idle;
    m_note.clear();
    Q_EMIT changed();
}

int ToolRun::percent() const
{
    if (m_control && m_cancelling)
        return -1;   // stopping is not progress
    if (m_control && m_control->currentPercent() >= 0)
        return std::min(100, m_control->currentPercent());
    return m_percent;
}

qint64 ToolRun::elapsedMs() const
{
    return m_clock.isValid() ? m_clock.elapsed() : 0;
}

QString ToolRun::text() const
{
    switch (m_state) {
    case State::Idle:
    case State::Done:
        return {};
    case State::Failed:
    case State::Cancelled:
        return m_note;
    case State::Running:
        break;
    }
    if (m_control)
        return visivo::describeTaskProgress(m_what, m_control->currentPhase(), elapsedMs(),
                                            percent());
    const QString clock = visivo::elapsedClockText(elapsedMs());
    const int pct = percent();
    if (pct >= 0)
        return QCoreApplication::translate("ToolRun", "%1… %2 %, %3").arg(m_what).arg(pct).arg(clock);
    return QCoreApplication::translate("ToolRun", "%1… %2").arg(m_what, clock);
}

void ToolRun::registerView(ToolRunStrip *view, bool primary)
{
    m_views.removeIf([](const View &v) { return v.strip.isNull(); });
    m_views.append({ view, primary });
    Q_EMIT changed();
}

bool ToolRun::hasVisiblePrimaryView() const
{
    for (const View &v : m_views) {
        // On screen by its place, not by its own state (which follows the run): the strip's
        // parent is shown, so a block that is still in the Inspector counts and one that was
        // switched off (and taken out) does not.
        if (v.strip && v.primary && v.strip->parentWidget() && v.strip->parentWidget()->isVisible())
            return true;
    }
    return false;
}

// ── ToolRunStrip ──────────────────────────────────────────────────────────────

ToolRunStrip::ToolRunStrip(QWidget *parent)
    : QWidget(parent)
{
    // No Qt::WA_AlwaysShowToolTips: Qt reads it on the top-level window only, so on a child it
    // does nothing, and setting it on the whole window is a change this strip should not make.
    // The tooltips show while the window is the active one, as every tooltip here does.
    m_label = new QLabel(this);
    m_label->setWordWrap(true);
    m_label->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    m_bar = new QProgressBar(this);
    m_bar->setTextVisible(false);
    m_bar->setFixedHeight(8);
    m_bar->setRange(0, 0);
    m_cancel = VisivoTheme::makeSecondaryButton(tr("Cancel"), this);
    m_cancel->setAutoDefault(false);
    connect(m_cancel, &QPushButton::clicked, this, [this]() {
        if (!m_run)
            return;
        // The same button takes a finished run's reason off the status bar.
        if (m_run->running())
            m_run->requestCancel();
        else
            m_run->reset();
    });

    m_expiry.setSingleShot(true);
    connect(&m_expiry, &QTimer::timeout, this, [this]() {
        m_expired = true;
        refresh();
    });

    m_column = new QBoxLayout(QBoxLayout::TopToBottom, this);
    auto *column = m_column;
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    column->addWidget(m_label);
    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    row->addWidget(m_bar, 1);
    row->addWidget(m_cancel);
    column->addLayout(row);
    hide();
}

void ToolRunStrip::setCompact(bool compact)
{
    m_compact = compact;
    m_label->setWordWrap(!compact);
    if (compact) {
        m_bar->setFixedWidth(110);
        // One line, so the status bar keeps its height whatever the strip shows: the text,
        // the bar and the button side by side, the button as small as the text beside it.
        m_column->setDirection(QBoxLayout::LeftToRight);
        m_column->setSpacing(6);
        m_cancel->setStyleSheet(m_cancel->styleSheet()
                                + u"QPushButton { padding: 0px 10px; font-size: 10px; "
                                  "border-radius: 4px; }"_s);
        m_cancel->setFixedHeight(18);   // the label's 10 px text and a margin
    } else {
        m_column->setDirection(QBoxLayout::TopToBottom);
        m_column->setSpacing(4);
    }
    refresh();
}

void ToolRunStrip::attach(ToolRun *run, Role role)
{
    if (m_run)
        disconnect(m_run, nullptr, this, nullptr);
    m_run = run;
    m_role = role;
    if (!run)
        return;
    connect(run, &ToolRun::changed, this, &ToolRunStrip::refresh);
    run->registerView(this, role == Role::Primary);
    refresh();
}

void ToolRunStrip::replaceWhileShown(QWidget *widget)
{
    m_replaced = widget;
}

QString ToolRunStrip::labelText() const
{
    return m_label->text();
}

QString ToolRunStrip::labelToolTip() const
{
    return m_label->toolTip();
}

bool ToolRunStrip::wantsToShow() const
{
    if (!m_run)
        return false;
    const bool running = m_run->shown();
    const bool terminal = m_run->state() == ToolRun::State::Failed
            || m_run->state() == ToolRun::State::Cancelled;
    // The status bar's strip is the fallback of a tool whose block is on screen: it appears
    // only when that block is not (switched off mid-run), and says nothing after the run.
    const bool yields = m_role == Role::Fallback && m_run->hasVisiblePrimaryView();
    return !yields && (running || (terminal && m_role == Role::Primary && !m_expired));
}

void ToolRunStrip::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // Only ever put away, never brought up: the strip is shown by refresh() when the run has
    // something to say, and a show from outside must not undo a fold. Queued: hiding inside the
    // show that is being delivered would fight the caller's.
    QPointer<ToolRunStrip> self(this);
    QMetaObject::invokeMethod(this, [self]() {
        if (self && !self->wantsToShow())
            self->hide();
    }, Qt::QueuedConnection);
}

void ToolRunStrip::refresh()
{
    if (!m_run) {
        hide();
        return;
    }
    const bool running = m_run->shown();
    const bool terminal = m_run->state() == ToolRun::State::Failed
            || m_run->state() == ToolRun::State::Cancelled;
    // The reason of a failed or stopped run is not kept for ever in the status bar.
    if (!terminal) {
        m_expiry.stop();
        m_expired = false;
    } else if (m_compact && !m_expired && !m_expiry.isActive()
               && m_run->state() == ToolRun::State::Cancelled) {
        // A stop is a passing remark. A failure stays until the next run or Dismiss: its
        // reason is what the user has to read, and a timer took it away before it was read.
        m_expiry.start(m_lifetimeMs > 0 ? m_lifetimeMs : 6000);
    }
    const bool up = wantsToShow();

    QString text = m_run->text();
    if (m_compact) {
        text.replace(u'\n', u' ');
        // Elided to what the status bar leaves it; the full text is the tooltip. Qt never
        // wraps a plain-text tooltip, so a long reason is broken into lines first or its
        // end would run off the screen. The tooltip sits on the label (the visible text)
        // and on the strip (the gaps round it), so the hover finds it wherever it lands.
        const int room = std::max(80, parentWidget() ? parentWidget()->width() / 3 : 240);
        m_label->setText(QFontMetrics(m_label->font()).elidedText(text, Qt::ElideRight, room));
        const QString tip = visivo::wrappedToolTip(text);
        if (m_label->toolTip() != tip) {   // not rewritten on every tick: a shown tip would flicker
            m_label->setToolTip(tip);
            setToolTip(tip);
        }
    } else {
        m_label->setText(text);
    }
    m_label->setVisible(!text.isEmpty());
    m_bar->setVisible(running);
    const int pct = m_run->percent();
    if (pct >= 0) {
        if (m_bar->maximum() != 100)
            m_bar->setRange(0, 100);
        m_bar->setValue(pct);
    } else if (m_bar->maximum() != 0) {
        m_bar->setRange(0, 0);
    }
    // A status-bar strip that keeps the reason of a failure offers to put it away.
    const bool dismissable = up && terminal && m_compact;
    m_cancel->setVisible((running && m_run->cancellable()) || dismissable);
    m_cancel->setEnabled(!m_run->cancelling());
    if (dismissable) {
        m_cancel->setText(tr("Dismiss"));
        m_cancel->setToolTip(tr("Dismiss this message"));
    } else if (m_run->cancelling()) {
        m_cancel->setText(tr("Cancelling…"));
        m_cancel->setToolTip({});
    } else {
        m_cancel->setText(tr("Cancel"));
        m_cancel->setToolTip(tr("Stop this run"));
    }
    m_label->setStyleSheet(m_run->state() == ToolRun::State::Failed
                                   ? u"QLabel { color: #d9534f; font-size: 10px; }"_s
                                   : VisivoTheme::infoKeyStyleSheet());

    if (isVisibleTo(parentWidget()) != up)
        setVisible(up);
    // The strip stands in for the Compute buttons only while it shows the bar.
    if (m_replaced)
        m_replaced->setVisible(!(up && running));
}

ToolRunStrip *ToolRunStrip::inStatusBar(QMainWindow *window, ToolRun *run, Role role)
{
    if (!window || !run)
        return nullptr;
    auto *strip = new ToolRunStrip(window->statusBar());
    strip->setCompact(true);
    strip->attach(run, role);
    // After the window's own messages; permanent, so a temporary message does not cover it.
    window->statusBar()->addPermanentWidget(strip);
    return strip;
}

ToolRun *ToolRunStrip::statusBarRun(QMainWindow *window, const QString &key)
{
    if (!window)
        return nullptr;
    if (auto *existing = window->findChild<ToolRun *>(key, Qt::FindDirectChildrenOnly))
        return existing;
    auto *run = new ToolRun(window);
    run->setObjectName(key);
    inStatusBar(window, run);
    return run;
}

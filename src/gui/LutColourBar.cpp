#include "LutColourBar.h"

#include "ColourBarColumn.h"
#include "ColourBarLayout.h"
#include "CubeViewportGeometry.h"
#include "LayerBlend.h"
#include "SeriesMoviePlan.h"
#include "VolumeColorbar.h"
#include "vtk/RenderExport.h"

#include <QChildEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <vtkActor2D.h>
#include <vtkCallbackCommand.h>
#include <vtkCommand.h>
#include <vtkLookupTable.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkScalarsToColors.h>
#include <vtkWeakPointer.h>

#include <algorithm>
#include <tuple>
#include <cmath>

namespace {
/// The plate behind the bars of one render widget: as wide as the column the bars there need,
/// set before every frame. A bar that comes, goes or changes width asks for a frame.
class BarColumnPlate : public QObject
{
public:
    BarColumnPlate(QWidget *host, vtkRenderWindow *window, vtkRenderer *renderer)
        : QObject(host),
          m_host(host),
          m_window(window),
          m_renderer(renderer),
          m_plate(CubeGeom::addColumnPlate(renderer))
    {
        m_tag = window->AddObserver(vtkCommand::StartEvent, this, &BarColumnPlate::place);
        host->installEventFilter(this);
        for (QObject *child : host->children())
            if (qobject_cast<VolumeColorbar *>(child))
                child->installEventFilter(this);
    }

    ~BarColumnPlate() override
    {
        if (m_window)
            m_window->RemoveObserver(m_tag);
    }

    bool eventFilter(QObject *obj, QEvent *event) override
    {
        const QEvent::Type type = event->type();
        if (obj == m_host) {
            // Not yet known to be a bar: a child is announced while it is being built.
            if (type == QEvent::ChildAdded)
                static_cast<QChildEvent *>(event)->child()->installEventFilter(this);
            // A deleted bar (a removed field's) is no longer one when its hide is seen.
            else if (type == QEvent::ChildRemoved)
                this->followLater();
        } else if (type == QEvent::ShowToParent || type == QEvent::HideToParent
                   || type == QEvent::Resize || type == QEvent::Move) {
            if (qobject_cast<VolumeColorbar *>(obj))
                this->followLater();
        }
        return false;
    }

private:
    double width() const
    {
        if (!m_host)
            return 0.0;
        // A pane too small for its bars draws none (they stay, cramped): no column then.
        const auto bars = m_host->findChildren<VolumeColorbar *>(Qt::FindDirectChildrenOnly);
        const bool drawn = std::any_of(bars.begin(), bars.end(), [](const VolumeColorbar *bar) {
            return !bar->isHidden() && !bar->isCramped();
        });
        // The window's own pixels per widget pixel: the screen's, or a movie frame's.
        const int *size = m_window ? m_window->GetSize() : nullptr;
        return drawn && size && m_host->width() > 0
                ? ColourBarColumn::widthNeeded(m_host) * double(size[0]) / m_host->width()
                : 0.0;
    }

    void followLater()
    {
        QMetaObject::invokeMethod(this, [this]() { this->follow(); }, Qt::QueuedConnection);
    }

    void place()
    {
        m_drawn = this->width();
        CubeGeom::placeColumnPlate(m_plate, m_renderer, m_drawn);
    }

    void follow()
    {
        if (m_window && m_host && m_host->isVisible() && this->width() != m_drawn)
            m_window->Render();
    }

    QPointer<QWidget> m_host;
    vtkWeakPointer<vtkRenderWindow> m_window;
    vtkWeakPointer<vtkRenderer> m_renderer;
    vtkSmartPointer<vtkActor2D> m_plate;
    unsigned long m_tag{ 0 };
    double m_drawn{ 0.0 };
};
}   // namespace

void LutColourBar::keepDataClear(QWidget *host, vtkRenderWindow *window, vtkRenderer *renderer)
{
    if (host && window && renderer)
        new BarColumnPlate(host, window, renderer);
}

QImage LutColourBar::frameWithBars(vtkRenderWindow *window, vtkRenderer *renderer, QWidget *host,
                                   const QSize &frame, QString *error,
                                   const std::function<void(double)> &pixelScale)
{
    const int *size = window ? window->GetSize() : nullptr;
    const QSize view = size ? QSize(size[0], size[1]) : QSize();
    // A frame larger than the view is drawn that large; a smaller one is the view reduced.
    const QSize target = visivo::seriesmovie::fitRect(view, frame).size();
    QImage shot = visivo::renderexport::renderMagnified(window, renderer, target, pixelScale,
                                                        error);
    if (shot.isNull())
        return shot;
    if (host && host->width() > 0 && host->height() > 0) {
        // The widget is in logical pixels, the picture in the window's device pixels.
        QPainter painter(&shot);
        painter.scale(double(shot.width()) / host->width(), double(shot.height()) / host->height());
        const auto bars = host->findChildren<VolumeColorbar *>(Qt::FindDirectChildrenOnly);
        for (VolumeColorbar *bar : bars)
            if (!bar->isHidden() && !bar->isCramped())
                bar->render(&painter, bar->pos(), QRegion(), QWidget::DrawChildren);
    }
    double background[3];
    renderer->GetBackground(background);
    return visivo::seriesmovie::letterbox(
            shot, frame, QColor::fromRgbF(background[0], background[1], background[2]));
}

LutColourBar::LutColourBar(QWidget *host, QObject *parent)
    : QObject(parent)
{
    m_bar = new VolumeColorbar(host);
    m_bar->hide();   // until there is a table to show
    m_bar->attachTo(host);
    m_observer = vtkSmartPointer<vtkCallbackCommand>::New();
    m_observer->SetClientData(this);
    m_observer->SetCallback(&LutColourBar::onModified);
}

LutColourBar::~LutColourBar()
{
    if (m_lut && m_observerTag)
        m_lut->RemoveObserver(m_observerTag);
    // The bar is the host's child: it goes with the host, or here when the
    // owner is dropped first (a window closed with its views alive is not a case).
    delete m_bar;
}

void LutColourBar::setLookupTable(vtkScalarsToColors *lut)
{
    if (lut == m_lut.Get())
        return;
    if (m_lut && m_observerTag)
        m_lut->RemoveObserver(m_observerTag);
    m_observerTag = 0;
    m_lut = lut;
    if (m_lut)
        m_observerTag = m_lut->AddObserver(vtkCommand::ModifiedEvent, m_observer);
    refresh();
}

void LutColourBar::setScale(std::function<std::pair<LutScale::Mode, double>()> scale)
{
    m_scale = std::move(scale);
    refresh();
}

void LutColourBar::setLabelHull(std::function<std::optional<std::pair<double, double>>()> hull)
{
    m_hull = std::move(hull);   // another cube: the kept width is not its own
    m_keptLabel.clear();
    refresh();
}

void LutColourBar::setLabelRanges(std::function<QList<std::pair<double, double>>()> ranges)
{
    m_ranges = std::move(ranges);
    refresh();
}

void LutColourBar::setKeepWidestLabels(bool on)
{
    m_keepWidest = on;
    m_keptLabel.clear();
    refresh();
}

void LutColourBar::setTitle(const QString &title)
{
    if (title == m_title)
        return;
    m_title = title;
    m_keptLabel.clear();   // another quantity: its labels are its own
    if (m_bar)
        m_bar->setTitle(title);
}

void LutColourBar::setChannelGain(const std::array<float, 3> &gain)
{
    if (gain == m_gain)
        return;
    m_gain = gain;
    refresh();   // now: a bar drawn once with the old gain would show colours the picture does not
}

void LutColourBar::setNote(const QString &note)
{
    if (note == m_note)
        return;
    m_note = note;
    if (m_bar)
        m_bar->setNote(note);
}

void LutColourBar::setSlimNote(bool on)
{
    m_slimNote = on;
    if (m_bar)
        m_bar->setSlimNote(on);
}

void LutColourBar::setFullTitle(const QString &title, const QString &fileName)
{
    m_fullTitle = title;
    m_fileName = fileName;
    if (m_bar)
        m_bar->setFullTitle(title, fileName);
}

void LutColourBar::setShown(bool shown)
{
    m_shown = shown;
    if (!m_bar)
        return;
    if (shown && m_lut)
        refresh();
    m_bar->setVisible(shown && m_lut);
}

void LutColourBar::onModified(vtkObject *caller, unsigned long, void *client, void *)
{
    auto *self = static_cast<LutColourBar *>(client);
    if (self && caller && caller->GetMTime() > self->m_seenMTime)
        self->scheduleRefresh();
}

void LutColourBar::scheduleRefresh()
{
    if (m_pending)
        return;
    m_pending = true;
    QTimer::singleShot(0, this, [this]() {
        m_pending = false;
        refresh();
    });
}

void LutColourBar::ensureCurrent()
{
    if (m_lut && m_lut->GetMTime() > m_seenMTime)
        refresh();
}

void LutColourBar::showTable(VolumeColorbar &bar, vtkScalarsToColors *lut, LutScale::Mode mode,
                             double gamma, const std::array<float, 3> &gain)
{
    const double *range = lut->GetRange();
    double lo = range[0];
    double hi = range[1];
    if (!(hi > lo))
        hi = lo + std::max(1e-12, std::abs(lo) * 1e-6);
    // A log table (VTK's own scale) spaces its ticks in decades; the others lay
    // their colours on a LutScale stretch.
    auto *table = vtkLookupTable::SafeDownCast(lut);
    const bool vtkLog = table && table->GetScale() == VTK_SCALE_LOG10 && lo > 0.0;
    if (vtkLog) {
        mode = LutScale::Mode::Linear;
        gamma = 2.0;
    }
    bar.setFromScale(
            [=](double u) {
                return vtkLog ? lo * std::pow(hi / lo, u) : LutScale::valueAt(mode, u, lo, hi, gamma);
            },
            [lut, gain](double value, double *rgb) {
                lut->GetColor(value, rgb);
                visivo::blend::applyGain(rgb, gain);
            });
}

void LutColourBar::refresh()
{
    if (!m_bar || !m_lut)
        return;
    LutScale::Mode mode = LutScale::Mode::Linear;
    double gamma = 2.0;
    if (m_scale)
        std::tie(mode, gamma) = m_scale();
    showTable(*m_bar, m_lut, mode, gamma, m_gain);
    m_bar->setTitle(m_title);
    m_bar->setFullTitle(m_fullTitle, m_fileName);
    m_bar->setNote(m_note);
    m_bar->setSlimNote(m_slimNote);
    // The room for the labels: the widest of the whole range's, else the widest so far.
    const QFontMetrics fm(VolumeColorbar::barFont());
    const auto advance = [&fm](const QString &text) { return fm.horizontalAdvance(text); };
    const auto hull = m_hull ? m_hull() : std::nullopt;
    QString reserve = hull ? visivo::colourbar::labelReserve(hull->first, hull->second, advance)
                           : QString();
    if (m_ranges) {
        const QString others = visivo::colourbar::labelReserveOver(m_ranges(), advance);
        reserve = visivo::colourbar::widerLabel(reserve, others, advance);
    }
    if (m_keepWidest) {
        // On top of the hull's room, whatever a very narrow channel range has needed beyond it.
        if (mode != m_keptMode)
            m_keptLabel.clear();   // another scale writes other labels
        m_keptMode = mode;
        m_keptLabel = visivo::colourbar::widerLabel(m_keptLabel, reserve, advance);
        for (const auto &tick : m_bar->look().ticks)
            m_keptLabel = visivo::colourbar::widerLabel(m_keptLabel, tick.second, advance);
        reserve = m_keptLabel;
    }
    m_bar->setLabelReserve(reserve);
    m_seenMTime = m_lut->GetMTime();
    if (m_shown)
        m_bar->show();
    emit refreshed();
}

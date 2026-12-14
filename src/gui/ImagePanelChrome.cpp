#include "ImagePanelChrome.h"

#include "PaneGrid.h"
#include "theme/VisivoTheme.h"

#include <QAction>
#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QMenu>
#include <QPalette>
#include <QRegion>
#include <QToolButton>

#include <algorithm>

using namespace Qt::StringLiterals;

ImagePanelChrome::ImagePanelChrome(QWidget *view, QObject *parent)
    : QObject(parent)
    , m_view(view)
{
}

void ImagePanelChrome::make(int panel)
{
    Panel &p = m_panels[static_cast<std::size_t>(panel)];
    if (p.header || !m_view)
        return;
    if (!m_backdrop) {
        m_backdrop = new QWidget(m_view);
        m_backdrop->setObjectName(u"imagePanelBackdrop"_s);
        m_backdrop->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_backdrop->setAutoFillBackground(true);
        m_backdrop->hide();
    }
    // Bottom to top: the backdrop, the bar's host, the header, then the frame whose border runs over the
    // header's edge. Neither the host nor the frame takes the mouse: the render widget
    // under them gets it, and the bar lets it through already.
    p.barHost = new QWidget(m_view);
    p.barHost->setAttribute(Qt::WA_TransparentForMouseEvents);
    p.barHost->setObjectName(u"imagePanelBarHost"_s);
    // The theme gives every QWidget the window's background: the host spans the whole
    // plot, so only its bar may paint.
    p.barHost->setStyleSheet(u"QWidget#imagePanelBarHost { background: transparent; }"_s);

    const PaneGrid::HeaderParts parts = PaneGrid::makeHeader(m_view, /*withDetach=*/true);
    p.header = parts.header;
    p.dot = parts.dot;
    p.title = parts.titleBtn;
    p.qualifier = parts.qualifier;
    p.maxBtn = parts.maxBtn;
    p.detachBtn = parts.detachBtn;
    // A press on the header makes the panel active, as in the grid; the view must not see
    // it (it is not on any panel's picture).
    p.header->installEventFilter(this);
    QObject::connect(parts.maxBtn, &QToolButton::clicked, this,
                     [this, panel]() { emit maximiseToggled(panel); });
    QObject::connect(parts.detachBtn, &QToolButton::clicked, this,
                     [this, panel]() { emit detachToggled(panel); });

    // The title is the layer's dropdown, as a pane's title picks what it shows.
    p.menu = new QMenu(p.title);
    QObject::connect(p.menu, &QMenu::aboutToShow, this, [this, panel]() {
        Panel &self = m_panels[static_cast<std::size_t>(panel)];
        self.menu->clear();
        for (int row = 0; row < m_layerNames.size(); ++row) {
            QAction *action = self.menu->addAction(m_layerNames[row]);
            action->setCheckable(true);
            action->setChecked(row == self.row);
            QObject::connect(action, &QAction::triggered, this,
                             [this, panel, row]() { emit layerPicked(panel, row); });
        }
    });
    p.title->setMenu(p.menu);

    p.frame = new QFrame(m_view);
    p.frame->setObjectName(u"paneFrame"_s);
    p.frame->setAttribute(Qt::WA_TransparentForMouseEvents);
    p.frame->setFrameShape(QFrame::NoFrame);

    // Where a popped-out panel's picture went: over its plot, painted text only.
    p.note = new QLabel(u"In its own window"_s, m_view);
    p.note->setObjectName(u"imagePanelNote"_s);
    p.note->setAttribute(Qt::WA_TransparentForMouseEvents);
    p.note->setAlignment(Qt::AlignCenter);
    p.note->setStyleSheet(QStringLiteral("QLabel#imagePanelNote { background: transparent; color: %1; "
                                         "font-family: 'Lato'; font-size: 11px; }")
                                  .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));

    p.barHost->hide();
    p.header->hide();
    p.frame->hide();
    p.note->hide();
    this->restyle(panel);
}

void ImagePanelChrome::restyle(int panel)
{
    const Panel &p = m_panels[static_cast<std::size_t>(panel)];
    // Opaque: the header stands over the render widget, which has nothing of its own there.
    PaneGrid::styleChrome(p.frame, p.dot, p.header, panel == m_active, false,
                          QColor(QLatin1StringView(VisivoTheme::kBackground())));
    // Over the whole panel, the plot included: only the border may paint (the theme's
    // QWidget background would cover the picture, the header and the bar).
    p.frame->setStyleSheet(p.frame->styleSheet()
                           + u" QFrame#paneFrame { background: transparent; }"_s);
}

void ImagePanelChrome::setCount(int count)
{
    m_count = std::clamp(count, 0, kMaxPanels);
    if (m_count == 0 && m_backdrop)
        m_backdrop->hide();
    for (int i = 0; i < kMaxPanels; ++i) {
        if (i < m_count) {
            this->make(i);
            continue;
        }
        Panel &p = m_panels[static_cast<std::size_t>(i)];
        p.shown = false;
        for (QWidget *w : { p.barHost.data(), static_cast<QWidget *>(p.frame.data()), p.header.data(),
                            static_cast<QWidget *>(p.note.data()) })
            if (w)
                w->hide();
    }
}

void ImagePanelChrome::place(int panel, const visivo::panels::PxRect &frame)
{
    if (panel < 0 || panel >= m_count)
        return;
    Panel &p = m_panels[static_cast<std::size_t>(panel)];
    if (!p.header)
        return;
    const bool show = frame.w > 0 && frame.h > 0;
    // Called at every frame: nothing is touched, nothing repainted, while it stays put.
    if (show && p.shown && p.placed == frame)
        return;
    p.shown = show;
    if (!show) {
        p.barHost->hide();
        p.header->hide();
        p.frame->hide();
        p.note->hide();
        return;
    }
    p.placed = frame;
    const int headerPx = std::min(PaneGrid::kHeaderHeight, frame.h);
    p.frame->setGeometry(frame.x, frame.y, frame.w, frame.h);
    p.header->setGeometry(frame.x, frame.y, frame.w, headerPx);
    p.barHost->setGeometry(frame.x, frame.y + headerPx, frame.w, frame.h - headerPx);
    p.note->setGeometry(frame.x, frame.y + headerPx, frame.w, frame.h - headerPx);
    p.note->setVisible(p.detached);
    p.barHost->show();
    p.header->show();
    p.frame->show();
    p.barHost->lower();
    // The backdrop is always under the hosts: the host just lowered went below it, and the plots
    // (which would lower it again) do not change when a render has laid the new layout out
    // before the new panels were made. A bar in its gutter would be painted over.
    if (m_backdrop)
        m_backdrop->lower();
    p.note->raise();
    p.header->raise();
    p.frame->raise();
}

void ImagePanelChrome::setPlots(const std::vector<visivo::panels::PxRect> &plots,
                                const QColor &background)
{
    if (!m_backdrop || !m_view || m_count == 0)
        return;
    // A style sheet, not the palette: the theme's QWidget background rule wins over a palette.
    if (m_backdropColour != background) {
        m_backdropColour = background;
        m_backdrop->setStyleSheet(u"QWidget#imagePanelBackdrop { background: %1; }"_s.arg(background.name()));
    }
    // Called at every frame: nothing is touched while the plots stay where they were.
    if (m_backdrop->isVisible() && plots == m_plots && m_plotsFor == m_view->size())
        return;
    m_plots = plots;
    m_plotsFor = m_view->size();
    QRegion region(QRect(QPoint(0, 0), m_view->size()));
    for (const visivo::panels::PxRect &plot : plots)
        region -= QRect(plot.x, plot.y, plot.w, plot.h);
    m_backdrop->setGeometry(QRect(QPoint(0, 0), m_view->size()));
    m_backdrop->setMask(region);
    m_backdrop->show();
    m_backdrop->lower();
}

QWidget *ImagePanelChrome::barHost(int panel) const
{
    if (panel < 0 || panel >= kMaxPanels)
        return nullptr;
    return m_panels[static_cast<std::size_t>(panel)].barHost;
}

void ImagePanelChrome::setLayerNames(const QStringList &names)
{
    m_layerNames = names;
}

void ImagePanelChrome::setPanel(int panel, const QString &title, const QString &qualifier,
                                int row, bool maximised, bool detached)
{
    if (panel < 0 || panel >= m_count)
        return;
    Panel &p = m_panels[static_cast<std::size_t>(panel)];
    if (!p.header)
        return;
    p.row = row;
    p.title->setText(title + u"  ▾"_s);
    p.title->setToolTip(u"The layer this panel shows. Pick another from the list."_s);
    p.qualifier->setText(qualifier);
    p.maxBtn->setText(maximised ? u"⤡"_s : u"⤢"_s);
    p.maxBtn->setToolTip(maximised ? u"Restore layout"_s : u"Maximize pane"_s);
    // The glyphs and words of a pane of the grid (PaneGrid::detach / dock).
    p.detachBtn->setText(detached ? u"⤵"_s : u"⤴"_s);
    p.detachBtn->setToolTip(detached ? u"Dock back into the window"_s : u"Pop out to a window"_s);
    if (p.detached != detached) {
        p.detached = detached;
        p.note->setVisible(detached && p.shown);
    }
}

void ImagePanelChrome::setActive(int panel)
{
    if (panel == m_active)
        return;
    m_active = panel;
    for (int i = 0; i < m_count; ++i)
        if (m_panels[static_cast<std::size_t>(i)].header)
            this->restyle(i);
}

bool ImagePanelChrome::eventFilter(QObject *watched, QEvent *event)
{
    for (int i = 0; i < m_count; ++i) {
        if (watched != m_panels[static_cast<std::size_t>(i)].header)
            continue;
        switch (event->type()) {
        case QEvent::MouseButtonPress:
            emit panelPressed(i);
            return true;
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
            return true;   // not for the view behind it
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

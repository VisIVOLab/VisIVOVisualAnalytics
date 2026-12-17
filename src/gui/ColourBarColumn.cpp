#include "ColourBarColumn.h"

#include "Bar3dPlacement.h"
#include "ColourBarLayout.h"
#include "VolumeColorbar.h"

#include <QChildEvent>
#include <QDebug>
#include <QFontInfo>
#include <QFontMetrics>
#include <QBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QPainter>
#include <QPointer>
#include <QStackedWidget>
#include <QTimer>
#include <QSplitter>

#include <algorithm>
#include <cmath>

using namespace Qt::Literals::StringLiterals;

ColourBarColumn::ColourBarColumn(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(0);
    setVisible(false);
}

ColourBarColumn *ColourBarColumn::wrap(QWidget *content)
{
    QWidget *parent = content->parentWidget();
    const bool hidden = content->isHidden();
    auto *host = new QWidget(parent);
    host->setObjectName(QStringLiteral("colourBarHost"));
    // The host takes the content's place before the content moves into it: a
    // widget that changes parent leaves its layout item.
    if (auto *splitter = qobject_cast<QSplitter *>(parent)) {
        const int index = splitter->indexOf(content);
        const QList<int> sizes = splitter->sizes();
        splitter->insertWidget(index, host);
        splitter->setSizes(sizes);
    } else if (parent && parent->layout()) {
        // The host keeps the content's share of the box layout it replaces it in.
        auto *box = qobject_cast<QBoxLayout *>(parent->layout());
        const int index = box ? box->indexOf(content) : -1;
        const int stretch = index >= 0 ? box->stretch(index) : 0;
        parent->layout()->replaceWidget(content, host);
        if (box && stretch > 0)
            box->setStretchFactor(host, stretch);
    }
    host->setSizePolicy(content->sizePolicy());
    auto *row = new QHBoxLayout(host);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto *column = new ColourBarColumn(host);
    row->addWidget(content, 1);
    row->addWidget(column, 0);
    content->setVisible(!hidden);
    return column;
}

void ColourBarColumn::setBackground(const QColor &colour)
{
    if (colour == m_background)
        return;
    m_background = colour;
    update();
}

bool ColourBarColumn::eventFilter(QObject *obj, QEvent *event)
{
    // The host's size places an overlay column.
    if (m_overlay && obj == parentWidget() && event->type() == QEvent::Resize) {
        this->updateMode();
        this->placeOverlay();
        // The layout has not resized the view inside the host yet: the camera is read for the
        // size it has a turn of the loop from now.
        QTimer::singleShot(0, this, [this]() { this->updateAside(); });
    }
    // A strip held to a share of the host follows the host's width and height; so does one that
    // holds an item (the isosurface legend), whose form depends on the pane's width.
    if ((m_maxShare > 0.0 || m_overlay) && obj == parentWidget() && event->type() == QEvent::Resize)
        QTimer::singleShot(0, this, [this]() { this->refit(); });
    switch (event->type()) {
    case QEvent::ShowToParent:   // delivered also while the column itself is hidden
    case QEvent::HideToParent:
    case QEvent::Move:
    case QEvent::Resize:
        // Not while the items are placing themselves: the refit that asked goes on to the width
        // they now have.
        if (obj != this && obj->parent() == this && !m_placingItems)
            refit();
        break;
    default:
        break;
    }
    return QWidget::eventFilter(obj, event);
}

void ColourBarColumn::childEvent(QChildEvent *event)
{
    if (event->added() && event->child()->isWidgetType())
        event->child()->installEventFilter(this);
    QWidget::childEvent(event);
    // A bar that left (a removed field's, deleted later): the strip shrinks once
    // it is out of the children, on the next turn of the loop.
    if (event->removed())
        QMetaObject::invokeMethod(this, &ColourBarColumn::refit, Qt::QueuedConnection);
}

int ColourBarColumn::barsReach(const QWidget *host)
{
    // Each bar stands its offset from the right edge, so the strip needs the furthest reach of
    // any shown bar, not the sum of their widths.
    int reach = 0;
    for (QObject *child : host->children()) {
        const auto *bar = qobject_cast<VolumeColorbar *>(child);
        if (bar && !bar->isHidden() && bar->width() > 0)
            reach = std::max(reach, bar->rightOffset() + bar->width());
    }
    return reach;
}

int ColourBarColumn::stackReach(const QWidget *host)
{
    // The bars, and what stands in the strip beside them (the isosurface legend); a 2-D view
    // has other overlays on it.
    int reach = barsReach(host);
    for (QObject *child : host->children()) {
        auto *w = qobject_cast<QWidget *>(child);
        const auto *item = dynamic_cast<ColourBarStripItem *>(w);
        if (item && !w->isHidden() && w->width() > 0)
            reach = std::max(reach, item->stripRightOffset() + w->width());
    }
    return reach;
}

namespace {
/// A slim bar (a narrow pane) keeps tighter gaps.
bool anySlimBar(const QWidget *host)
{
    for (QObject *child : host->children())
        if (const auto *bar = qobject_cast<VolumeColorbar *>(child))
            if (!bar->isHidden() && bar->look().slim)
                return true;
    return false;
}
}   // namespace

bool ColourBarColumn::anySlim(const QWidget *host)
{
    return anySlimBar(host);
}

int ColourBarColumn::plotReach(const QWidget *host)
{
    // From what each bar's look takes (widthFor, the figure the gutter's room is made of) and
    // where fitToPane stood it, not from its geometry: a bar not placed yet, or one whose title
    // or note changed since, still has the width the gutter counts on (#846).
    const QFontMetrics fm(VolumeColorbar::barFont());
    int reach = 0;
    for (QObject *child : host->children()) {
        const auto *w = qobject_cast<QWidget *>(child);
        if (!w || w->isHidden())
            continue;
        if (const auto *bar = qobject_cast<const VolumeColorbar *>(w)) {
            if (bar->look().drawn())
                reach = std::max(reach, bar->rightOffset() + VolumeColorbar::widthFor(fm, bar->look()));
        } else if (const auto *item = dynamic_cast<const ColourBarStripItem *>(w); item && w->width() > 0) {
            reach = std::max(reach, item->stripRightOffset() + w->width());
        }
    }
    return reach;
}

int ColourBarColumn::plotSideExtent(const QWidget *host)
{
    const int reach = plotReach(host);
    if (reach == 0)
        return 0;
    const bool slim = anySlimBar(host);
    return static_cast<int>(std::lround(visivo::colourbar::barsPartDrawn(
            slim ? visivo::colourbar::kSlimGap : visivo::colourbar::kDataGap, reach,
            visivo::colourbar::barPad(slim))));
}

int ColourBarColumn::widthNeeded(const QWidget *host)
{
    const int reach = stackReach(host);
    if (reach == 0)
        return 0;
    return anySlimBar(host) ? visivo::colourbar::kSlimGap + reach + visivo::colourbar::kSlimMargin
                            : visivo::colourbar::kDataGap + reach + visivo::colourbar::kColumnMargin;
}

namespace {

constexpr const char *kSpanProperty = "colourBarSpan";
constexpr const char *kBottomReserveProperty = "colourBarBottomReserve";
constexpr const char *kRightInsetProperty = "colourBarRightInset";
constexpr const char *kHintName = "colourBarHint";
/// How far the plate under the 3-D bars reaches past them, on every side (px).
constexpr int kPlatePad = 4;

/// The small note in a pane's top right corner when its bars gave way.
void showHiddenHint(QWidget *host, bool show)
{
    QLabel *hint = host->findChild<QLabel *>(QLatin1String(kHintName), Qt::FindDirectChildrenOnly);
    if (!show) {
        if (hint)
            hint->hide();
        return;
    }
    if (!hint) {
        hint = new QLabel(visivo::colourbar::hiddenBarHint(), host);
        hint->setObjectName(QLatin1String(kHintName));
        hint->setAttribute(Qt::WA_TransparentForMouseEvents);
        QFont font = VolumeColorbar::barFont();
        font.setPixelSize(11);
        hint->setFont(font);
        hint->setStyleSheet(QStringLiteral(
                "QLabel { color: rgb(235,235,235); background: rgba(0,0,0,150);"
                " padding: 1px 5px; border-radius: 3px; font-size: 11px; }"));
    }
    hint->adjustSize();
    // Within the pane even when it is narrower than the sentence.
    hint->move(std::max(2, host->width() - hint->width() - 4), 4);
    hint->show();
    hint->raise();
}

/// Gives each bar of the column the short name it writes when slim: its title without the prefix
/// the column's titles share (#959). Set whatever the form, so the slim width measured before a
/// bar goes slim already counts the name.
void applySlimNames(const QList<VolumeColorbar *> &bars)
{
    QStringList titles;
    for (const VolumeColorbar *bar : bars) {
        const VolumeColorbar::Look &look = bar->look();
        titles << (look.fullTitle.isEmpty() ? look.title : look.fullTitle);
    }
    const QStringList names = visivo::colourbar::slimNames(titles);
    for (int i = 0; i < bars.size(); ++i)
        bars[i]->setSlimName(names[i]);
}

}   // namespace

int ColourBarColumn::roomIfFull(const QWidget *host)
{
    const QFontMetrics fm(VolumeColorbar::barFont());
    QVector<int> widths;
    for (QObject *child : host->children()) {
        const auto *bar = qobject_cast<VolumeColorbar *>(child);
        if (!bar || bar->isHidden() || !bar->look().drawn())
            continue;
        VolumeColorbar::Look look = bar->look();
        look.slim = false;
        widths << VolumeColorbar::widthFor(fm, look);
    }
    return visivo::colourbar::columnWidth(widths);
}

ColourBarColumn::PaneFit ColourBarColumn::fitToPane(QWidget *host, double paneWidth,
                                                    double axisWanted, double standardRight)
{
    using visivo::colourbar::BarFit;
    // The bars standing in the gutter, nearest the data last as they stack.
    QList<VolumeColorbar *> bars;
    for (QObject *child : host->children()) {
        auto *bar = qobject_cast<VolumeColorbar *>(child);
        if (bar && !bar->isHidden() && bar->look().drawn())
            bars << bar;
    }
    std::sort(bars.begin(), bars.end(), [](const VolumeColorbar *a, const VolumeColorbar *b) {
        return a->rightOffset() != b->rightOffset() ? a->rightOffset() < b->rightOffset()
                                                    : a->serial() < b->serial();
    });
    PaneFit out;
    if (bars.isEmpty()) {
        showHiddenHint(host, false);
        return out;
    }
    applySlimNames(bars);
    // What each form of the bars takes, measured without changing them.
    const QFontMetrics fm(VolumeColorbar::barFont());
    QVector<int> fullWidths, slimWidths;
    for (const VolumeColorbar *bar : bars) {
        VolumeColorbar::Look look = bar->look();
        look.slim = false;
        fullWidths << VolumeColorbar::widthFor(fm, look);
        look.slim = true;
        slimWidths << VolumeColorbar::widthFor(fm, look);
    }
    const double fullRoom = visivo::colourbar::columnWidth(fullWidths);
    const double slimRoom = visivo::colourbar::slimColumnWidth(slimWidths);
    if (standardRight >= fullRoom - 1.0) {
        out.fit = BarFit::Full;
    } else {
        const visivo::colourbar::PaneGutter plan =
                visivo::colourbar::planPaneGutter(paneWidth, axisWanted, fullRoom, slimRoom);
        out.fit = plan.fit;
        out.override = true;
        out.left = plan.left;
        out.right = plan.right;
    }
    // Apply: the form, the stack at that form's widths, and the hint.
    const bool slim = out.fit == BarFit::Slim;
    const QVector<int> &widths = slim ? slimWidths : fullWidths;
    int offset = 0;
    for (int i = 0; i < bars.size(); ++i) {
        bars[i]->setSlim(slim);
        bars[i]->setCramped(out.fit == BarFit::Hidden);
        bars[i]->setRightOffset(offset);
        offset += widths[i] + visivo::colourbar::kBarGap;
    }
    showHiddenHint(host, out.fit == BarFit::Hidden);
    return out;
}

void ColourBarColumn::setSpanOnAll(QWidget *host, std::optional<QPair<int, int>> span)
{
    host->setProperty(kSpanProperty,
                      span ? QVariant(QPoint(span->first, span->second)) : QVariant());
    // A copy of the list: placing a bar raises it, which moves it to the end of the host's
    // children, and a loop over the live list would skip the bar that followed (it kept the
    // old span until the next redraw, taller or shorter than its neighbours).
    const QObjectList bars = host->children();
    for (QObject *child : bars)
        if (auto *bar = qobject_cast<VolumeColorbar *>(child))
            bar->setVerticalSpan(span);
}

void ColourBarColumn::setBottomReserve(QWidget *host, int pixels)
{
    if (!host)
        return;
    // Read by each bar when it is placed (every resize of the host places them).
    host->setProperty(kBottomReserveProperty, std::max(0, pixels));
}

int ColourBarColumn::bottomReserveOf(const QWidget *host)
{
    return host ? host->property(kBottomReserveProperty).toInt() : 0;
}

void ColourBarColumn::setRightInset(QWidget *host, std::optional<int> pixels)
{
    if (!host || pixels == rightInsetOf(host))
        return;
    host->setProperty(kRightInsetProperty, pixels ? QVariant(*pixels) : QVariant());
    // A copy of the list: placing a bar raises it (see setSpanOnAll).
    const QObjectList bars = host->children();
    for (QObject *child : bars)
        if (auto *bar = qobject_cast<VolumeColorbar *>(child))
            bar->reposition();
}

std::optional<int> ColourBarColumn::rightInsetOf(const QWidget *host)
{
    const QVariant v = host ? host->property(kRightInsetProperty) : QVariant();
    if (!v.isValid())
        return std::nullopt;
    return v.toInt();
}

void ColourBarColumn::standBesidePicture(QWidget *host, double paneWidth, double imageRight)
{
    const int reach = host ? plotReach(host) : 0;
    if (!host || reach == 0) {
        setRightInset(host, std::nullopt);
        return;
    }
    const bool slim = anySlimBar(host);
    const double gap = slim ? visivo::colourbar::kSlimGap : visivo::colourbar::kDataGap;
    setRightInset(host, static_cast<int>(std::lround(visivo::colourbar::barRightInset(
                                paneWidth, imageRight, gap, reach, visivo::colourbar::barPad(slim)))));
}

ColourBarColumn *ColourBarColumn::wrapOverlay(QWidget *content)
{
    ColourBarColumn *column = wrap(content);
    QWidget *host = column->parentWidget();
    // The view alone fills the host; the column is no longer in its layout but over it.
    if (auto *row = qobject_cast<QHBoxLayout *>(host->layout()))
        row->removeWidget(column);
    column->m_overlay = true;
    // Mouse events go through to the view everywhere: only the bars' own rect is covered, and
    // that has nothing to click on.
    column->setAttribute(Qt::WA_TransparentForMouseEvents);
    host->installEventFilter(column);
    return column;
}

void ColourBarColumn::keepStripOnTop(QWidget *strip)
{
    m_topStrip = strip;
    this->raiseTopStrip();
}

void ColourBarColumn::raiseTopStrip()
{
    if (m_topStrip && m_topStrip->parentWidget() == parentWidget())
        m_topStrip->raise();
}

void ColourBarColumn::setDataRightProvider(std::function<std::optional<double>()> provider)
{
    m_dataRight = std::move(provider);
    // Looked at again on a timer, besides after every frame: a camera that moved while no frame
    // was swapped (a view that only redraws its own texture) must still be seen.
    if (!m_poll) {
        m_poll = new QTimer(this);
        m_poll->setInterval(200);
        QObject::connect(m_poll, &QTimer::timeout, this, [this]() {
            if (this->isVisible())
                this->updateAside();
        });
        m_poll->start();
    }
    this->updateAside();
}

void ColourBarColumn::followCamera(QStackedWidget *stack, QWidget *page, QWidget *view,
                                   std::function<std::optional<double>(int, int)> dataRight)
{
    if (!stack || !page || !view)
        return;
    m_cameraPages.push_back({ page, view, std::move(dataRight) });
    if (m_cameraStack)
        return;   // the provider is there: one answer per page on show
    m_cameraStack = stack;
    this->setDataRightProvider([this]() -> std::optional<double> {
        QWidget *shown = m_cameraStack ? m_cameraStack->currentWidget() : nullptr;
        for (const CameraPage &entry : std::as_const(m_cameraPages))
            if (entry.page && entry.view && entry.page == shown)
                return entry.dataRight(entry.view->width(), entry.view->height());
        return std::nullopt;
    });
}

void ColourBarColumn::keepBesideOn(QStackedWidget *stack, std::function<bool(QWidget *)> noCamera)
{
    if (!stack || !noCamera)
        return;
    m_noCameraStack = stack;
    m_noCamera = std::move(noCamera);
    QObject::connect(stack, &QStackedWidget::currentChanged, this, [this]() { this->refreshMode(); });
    this->refreshMode();
}

void ColourBarColumn::refreshMode()
{
    this->updateMode();
    this->placeOverlay();
    this->updateAside();
    this->raiseTopStrip();
}

void ColourBarColumn::followPageBackground(QStackedWidget *stack,
                                           std::function<QColor(QWidget *)> backgroundOf)
{
    if (!stack || !backgroundOf)
        return;
    const auto apply = [this, stack = QPointer<QStackedWidget>(stack), backgroundOf]() {
        if (stack && stack->currentWidget())
            this->setBackground(backgroundOf(stack->currentWidget()));
    };
    QObject::connect(stack, &QStackedWidget::currentChanged, this, apply);
    apply();
}

void ColourBarColumn::updateMode()
{
    QWidget *host = parentWidget();
    auto *row = host ? qobject_cast<QHBoxLayout *>(host->layout()) : nullptr;
    if (!m_overlay || !row)
        return;
    // Over a picture whose camera cannot be read the bars cannot step aside from data they cannot
    // see: beside, whatever the room.
    QWidget *shown = m_noCameraStack ? m_noCameraStack->currentWidget() : nullptr;
    const bool forced = shown && m_noCamera && m_noCamera(shown);
    m_besideByRoom = visivo::colourbar::bar3dBesideView(m_besideByRoom, host->width(), host->height(), m_width);
    const bool beside = m_besideByRoom || forced;
    if (beside == m_beside)
        return;
    m_beside = beside;
    m_aside = false;
    qDebug().noquote() << u"[colourbar] 3-D bars %1 (pane %2x%3, column %4, room to move aside %5)"_s
                                 .arg(beside ? (forced ? u"BESIDE the view (no camera to read on this page)"_s
                                                       : u"BESIDE the view (no room to move aside)"_s)
                                             : u"OVER the view (room to move aside)"_s)
                                 .arg(host->width())
                                 .arg(host->height())
                                 .arg(m_width)
                                 .arg(visivo::colourbar::bar3dAsideRoom(host->width(), host->height(), m_width));
    if (beside) {
        // The pre-overlay arrangement: [view | column], the view stops at the bars. The layout
        // sets both on its next pass, which this makes now so the view's resize event (which the
        // windows reframe their camera by) carries the width it will have.
        row->addWidget(this, 0);
    } else {
        row->removeWidget(this);
    }
    row->activate();
    this->raiseTopStrip();   // the column, painted whole beside the view, must not cover it
    update();
}

void ColourBarColumn::placeOverlay()
{
    QWidget *host = parentWidget();
    if (!m_overlay || m_beside || !host || m_width <= 0)
        return;
    // A host too short to place against is left as it is (it is being laid out).
    if (host->height() < visivo::colourbar::kMinPlacementPx)
        return;
    const int x = visivo::colourbar::bar3dColumnX(host->width(), host->height(), m_width, m_aside);
    const QRect target(x, 0, m_width, host->height());
    if (geometry() != target)
        setGeometry(target);
    raise();
    this->raiseTopStrip();
}

void ColourBarColumn::updateAside()
{
    QWidget *host = parentWidget();
    if (!m_overlay || m_beside || !host || m_width <= 0 || !m_dataRight
        || host->height() < visivo::colourbar::kMinPlacementPx)
        return;
    const std::optional<double> right = m_dataRight();
    // What the provider answers, now and then (a line a second at most, and only for a change):
    // the move-aside depends on a camera read the client cannot show.
    if (!m_logClock.isValid() || m_logClock.elapsed() > 1000) {
        const bool none = !right.has_value();
        if (none != m_lastNone || (right && std::abs(*right - m_lastRight) > 6.0)) {
            m_logClock.restart();
            m_lastNone = none;
            m_lastRight = right.value_or(0.0);
            qDebug().noquote() << u"[colourbar] 3-D bars: data reaches %1 (pane %2x%3, framed column x=%4, edge x=%5, %6)"_s
                                         .arg(right ? QString::number(*right, 'f', 0) : u"unknown (no camera read)"_s)
                                         .arg(host->width())
                                         .arg(host->height())
                                         .arg(visivo::colourbar::bar3dFramedX(host->width(), host->height(), m_width))
                                         .arg(visivo::colourbar::bar3dEdgeX(host->width(), m_width))
                                         .arg(m_aside ? u"aside"_s : u"beside the box"_s);
        }
    }
    if (!right)
        return;   // no camera to read: the bars stay where they are
    const int framed = visivo::colourbar::bar3dFramedX(host->width(), host->height(), m_width);
    const bool aside = visivo::colourbar::bar3dMovesAside(
            m_aside, *right, framed + visivo::colourbar::kDataGap);
    if (aside == m_aside)
        return;
    m_aside = aside;
    // How far the bars move: none in a pane that is not much wider than tall, where the framed
    // spot already is the edge (the data then runs under the plate however far it is zoomed).
    qDebug().noquote() << u"[colourbar] 3-D bars %1: data reaches x=%2, framed column x=%3, edge x=%4"_s
                                 .arg(aside ? u"aside"_s : u"back beside the box"_s)
                                 .arg(*right, 0, 'f', 0)
                                 .arg(framed)
                                 .arg(visivo::colourbar::bar3dEdgeX(host->width(), m_width));
    this->placeOverlay();
}

std::optional<QPair<int, int>> ColourBarColumn::spanOf(const QWidget *host)
{
    const QVariant v = host ? host->property(kSpanProperty) : QVariant();
    if (!v.isValid())
        return std::nullopt;
    const QPoint p = v.toPoint();
    return QPair<int, int>(p.x(), p.y());
}

ColourBarColumn::Snapshot ColourBarColumn::snapshot() const
{
    Snapshot s;
    // The legend stands on screen only: the saved strip is as wide as its bars need, with no
    // blank band where the legend was.
    const int reach = barsReach(this);
    s.width = reach == 0 ? 0
                         : (anySlimBar(this) ? visivo::colourbar::kSlimGap + reach + visivo::colourbar::kSlimMargin
                                             : visivo::colourbar::kDataGap + reach + visivo::colourbar::kColumnMargin);
    s.background = m_background;
    s.span = spanOf(this);
    for (QObject *child : children()) {
        const auto *bar = qobject_cast<VolumeColorbar *>(child);
        if (bar && !bar->isHidden() && bar->look().drawn())
            s.bars << qMakePair(bar->look(), bar->rightOffset());
    }
    return s;
}

void ColourBarColumn::paint(QPainter &painter, const QSize &strip, const Snapshot &snapshot)
{
    QFont font = VolumeColorbar::barFont();
    font.setPixelSize(QFontInfo(font).pixelSize());   // as large as on screen
    painter.save();
    painter.setFont(font);
    painter.setRenderHint(QPainter::Antialiasing);
    const QFontMetrics fm(font);
    // The bars of one strip share their rows and their ground, as on screen.
    QVector<VolumeColorbar::Look> looks;
    for (const auto &entry : snapshot.bars) {
        looks << entry.first;
        looks.back().background = snapshot.background;
    }
    QVector<VolumeColorbar::Look *> all;
    for (VolumeColorbar::Look &look : looks)
        all << &look;
    VolumeColorbar::shareRows(all, fm);
    for (int i = 0; i < looks.size(); ++i)
        VolumeColorbar::paint(painter,
                              VolumeColorbar::placement(strip, fm, looks[i], snapshot.bars[i].second,
                                                        snapshot.span),
                              fm, looks[i]);
    painter.restore();
}

void ColourBarColumn::setMaxShare(double share)
{
    share = std::max(0.0, share);
    if (share == m_maxShare)
        return;
    m_maxShare = share;
    // The host's width decides the plan: the strip is laid out again when it changes.
    if (QWidget *host = parentWidget(); host && !m_overlay) {   // an overlay's filter stays
        if (share > 0.0)
            host->installEventFilter(this);
        else
            host->removeEventFilter(this);
    }
    if (share <= 0.0) {
        // The bars go back to the form and place they have on their own (a bar that stood in a
        // plan must not come back slim or short).
        for (QObject *child : children()) {
            if (auto *bar = qobject_cast<VolumeColorbar *>(child)) {
                bar->setSlim(false);
                bar->setVerticalSpan(std::nullopt);
            }
        }
    }
    refit();
}

void ColourBarColumn::stackWithinShare(const QList<VolumeColorbar *> &bars)
{
    applySlimNames(bars);
    const QFontMetrics fm(VolumeColorbar::barFont());
    QVector<int> full, slim;
    for (const VolumeColorbar *bar : bars) {
        VolumeColorbar::Look look = bar->look();
        look.slim = false;
        full << VolumeColorbar::widthFor(fm, look);
        look.slim = true;
        slim << VolumeColorbar::widthFor(fm, look);
    }
    const QWidget *host = parentWidget();
    const int hostWidth = host ? host->width() : 0;
    const int hostHeight = host ? host->height() : height();
    const visivo::colourbar::StackPlan plan =
            visivo::colourbar::planStack(hostWidth, full, slim, m_maxShare);
    // Sizes first: a bar's width follows its form, and the offsets are made of widths.
    for (VolumeColorbar *bar : bars)
        bar->setSlim(plan.slim);
    QVector<int> offsets(bars.size(), 0);
    for (int i = 0; i < bars.size(); ++i) {
        const int column = i % plan.perRow;
        offsets[i] = column == 0 ? 0 : offsets[i - 1] + bars[i - 1]->width() + visivo::colourbar::kBarGap;
    }
    for (int i = 0; i < bars.size(); ++i) {
        const int row = i / plan.perRow;
        std::optional<QPair<int, int>> span;   // one row: the bars' usual extent
        if (plan.rows > 1)
            span = visivo::colourbar::stackRowSpan(hostHeight, plan.rows, row);
        bars[i]->setVerticalSpan(span);
        bars[i]->setRightOffset(offsets[i]);
    }
}

void ColourBarColumn::placeItems()
{
    if (m_placingItems)
        return;
    m_placingItems = true;   // an item's own geometry change comes back here through the filter
    for (QObject *child : children()) {
        if (auto *item = dynamic_cast<ColourBarStripItem *>(child))
            item->placeInStrip();
    }
    m_placingItems = false;
}

void ColourBarColumn::refit()
{
    if (m_autoStack && !m_stacking) {
        m_stacking = true;   // setRightOffset() re-fits; this pass is the stack
        QList<VolumeColorbar *> bars;
        for (QObject *child : children()) {
            auto *bar = qobject_cast<VolumeColorbar *>(child);
            if (bar && !bar->isHidden() && bar->width() > 0)
                bars << bar;
        }
        std::sort(bars.begin(), bars.end(),
                  [](const VolumeColorbar *a, const VolumeColorbar *b) { return a->serial() < b->serial(); });
        if (m_maxShare > 0.0 && !bars.isEmpty()) {
            this->stackWithinShare(bars);
        } else {
            int offset = 0;
            for (VolumeColorbar *bar : bars) {
                bar->setRightOffset(offset);
                offset += bar->width() + visivo::colourbar::kBarGap;
            }
        }
        m_stacking = false;
    }
    this->placeItems();   // left of the bars as they stand now
    int needed = widthNeeded(this);
    // A strip held to a share of the host has the width its plan took, not the widest it had.
    if (m_keepWidest && m_maxShare <= 0.0)
        needed = visivo::colourbar::steadyColumnWidth(needed, m_width);
    if (m_overlay)
        update();   // the plate follows the bars, whatever their width
    if (needed == m_width)
        return;
    m_width = needed;
    setFixedWidth(needed);
    setVisible(needed > 0);
    if (m_overlay) {
        this->updateMode();
        this->placeOverlay();
        this->updateAside();
    }
    emit reservedWidthChanged(needed);
    update();
}

void ColourBarColumn::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    if (!m_overlay || m_beside) {
        painter.fillRect(rect(), m_background);
        return;
    }
    // An overlay paints its plate itself, in the colour of the view's background (the style
    // sheet's colour for widgets must not reach it), and only where the bars stand: the rest of
    // the column is the view.
    QRect plate;
    for (const QObject *child : children()) {
        const auto *w = qobject_cast<const QWidget *>(child);
        if (!w || w->isHidden() || w->width() <= 0
            || !(qobject_cast<const VolumeColorbar *>(w) || dynamic_cast<const ColourBarStripItem *>(w)))
            continue;
        plate = plate.united(w->geometry());
    }
    // Never into the strip a control keeps along the bottom of the view (the channel slider),
    // whatever stands above what in the host.
    QRect limit = rect();
    limit.setHeight(std::max(0, limit.height() - bottomReserveOf(this)));
    if (plate.isValid())
        painter.fillRect(plate.adjusted(-kPlatePad, -kPlatePad, kPlatePad, kPlatePad).intersected(limit), m_background);
}

#include "ColourBarColumn.h"

#include "ColourBarLayout.h"
#include "VolumeColorbar.h"

#include <QChildEvent>
#include <QFontInfo>
#include <QFontMetrics>
#include <QBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QPainter>
#include <QSplitter>

#include <algorithm>
#include <cmath>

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
    if (m_contentLimit && parentWidget()) {
        QPalette palette = parentWidget()->palette();
        palette.setColor(QPalette::Window, m_background);
        parentWidget()->setPalette(palette);
    }
    update();
}

bool ColourBarColumn::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == parentWidget() && event->type() == QEvent::Resize && m_contentLimit)
        this->updateContentLimit();
    switch (event->type()) {
    case QEvent::ShowToParent:   // delivered also while the column itself is hidden
    case QEvent::HideToParent:
    case QEvent::Resize:
        if (obj != this && obj->parent() == this)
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

int ColourBarColumn::stackReach(const QWidget *host)
{
    // Each child stands its offset from the right edge, so the strip needs the
    // furthest reach of any shown child, not the sum of their widths.
    int reach = 0;
    for (QObject *child : host->children()) {
        auto *w = qobject_cast<QWidget *>(child);
        // Only what stands in the strip: the bars, and what sets kColourBarItem
        // (the isosurface legend); a 2-D view has other overlays on it.
        const auto *bar = qobject_cast<VolumeColorbar *>(w);
        if (!w || w->isHidden() || w->width() <= 0 || !(bar || w->property(kColourBarItem).toBool()))
            continue;
        reach = std::max(reach, (bar ? bar->rightOffset() : 0) + w->width());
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

int ColourBarColumn::plotSideExtent(const QWidget *host)
{
    const int reach = stackReach(host);
    if (reach == 0)
        return 0;
    return (anySlimBar(host) ? visivo::colourbar::kSlimGap : visivo::colourbar::kDataGap) + reach;
}

int ColourBarColumn::widthNeeded(const QWidget *host)
{
    const int extent = plotSideExtent(host);
    if (extent == 0)
        return 0;
    return extent + (anySlimBar(host) ? visivo::colourbar::kSlimMargin : visivo::colourbar::kColumnMargin);
}

namespace {

constexpr const char *kSpanProperty = "colourBarSpan";
constexpr const char *kBottomReserveProperty = "colourBarBottomReserve";
constexpr const char *kRightInsetProperty = "colourBarRightInset";
constexpr const char *kHintName = "colourBarHint";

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
    const int reach = stackReach(host);
    if (!host || reach == 0) {
        setRightInset(host, std::nullopt);
        return;
    }
    const double gap = anySlimBar(host) ? visivo::colourbar::kSlimGap : visivo::colourbar::kDataGap;
    setRightInset(host, static_cast<int>(std::lround(
                                visivo::colourbar::barRightInset(paneWidth, imageRight, gap, reach))));
}

void ColourBarColumn::setContentWidthLimit(std::function<int(int)> maxContentWidth)
{
    m_contentLimit = std::move(maxContentWidth);
    if (QWidget *host = parentWidget()) {
        host->installEventFilter(this);   // its size sets the limit
        // The margins show the host's own ground, the column's.
        host->setAutoFillBackground(true);
        QPalette palette = host->palette();
        palette.setColor(QPalette::Window, m_background);
        host->setPalette(palette);
    }
    this->updateContentLimit();
}

void ColourBarColumn::updateContentLimit()
{
    QWidget *host = parentWidget();
    auto *row = host ? qobject_cast<QHBoxLayout *>(host->layout()) : nullptr;
    if (!row)
        return;
    int each = 0;
    if (m_contentLimit) {
        const int limit = m_contentLimit(host->height());
        const int extra = limit > 0 ? host->width() - m_width - limit : 0;
        each = std::max(0, extra / 2);
    }
    if (row->contentsMargins().left() != each)
        row->setContentsMargins(each, 0, each, 0);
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
    s.width = m_width;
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
        int offset = 0;
        for (VolumeColorbar *bar : bars) {
            bar->setRightOffset(offset);
            offset += bar->width() + visivo::colourbar::kBarGap;
        }
        m_stacking = false;
    }
    const int needed = widthNeeded(this);
    if (needed == m_width)
        return;
    m_width = needed;
    this->updateContentLimit();
    setFixedWidth(needed);
    setVisible(needed > 0);
    emit reservedWidthChanged(needed);
    update();
}

void ColourBarColumn::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), m_background);
}

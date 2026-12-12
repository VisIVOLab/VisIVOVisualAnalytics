// LayerCardDelegate.cpp — see LayerCardDelegate.h.

#include "LayerCardDelegate.h"

#include "ColormapIcon.h"
#include "LayerCardGeometry.h"
#include "LayerCardRoles.h"
#include "LutScale.h"
#include "theme/VisivoTheme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QTimer>

#include <algorithm>

using namespace Qt::Literals::StringLiterals;

namespace {

// The metrics and the layout arithmetic live in LayerCardGeometry.h, where
// they are tested; these are the two names used often enough to alias here.
constexpr visivo::LayerCardMetrics kMetrics{};
constexpr int kPadX = kMetrics.paddingX;
constexpr int kGap = kMetrics.gap;
constexpr int kBoxSide = kMetrics.boxSide;
constexpr int kStripHeight = kMetrics.stripHeight;

QFont monoFontFor(const QFont &base)
{
    QFont font = base;
    font.setFamilies({ u"JetBrains Mono"_s, u"SF Mono"_s, u"Menlo"_s, u"monospace"_s });
    font.setPixelSize(9);
    return font;
}

const QString &blendWord()
{
    static const QString word = u"blend"_s;
    return word;
}

/// What the model says of the row besides its name (LayerCardRoles.h).
bool hasBlend(const QModelIndex &index)
{
    return index.data(visivo::layercard::BlendTick).isValid();
}
bool hasSides(const QModelIndex &index)
{
    return index.data(visivo::layercard::CompareSide).isValid();
}
bool isRemovable(const QModelIndex &index)
{
    return index.data(visivo::layercard::Removable).toBool();
}

/// Where the Blend tick of this row sits: left of the tag (the "base" word, which
/// only the base image carries) and of the remove button, which only some cards
/// have. Paint and click read the one rectangle.
QRect blendRectFor(const QStyleOptionViewItem &option, const QModelIndex &index, int *tagWidth)
{
    const QFontMetrics mono(monoFontFor(option.font));
    const QString tag = index.data(visivo::layercard::Tag).toString();
    const int tagW = tag.isEmpty() ? 0 : mono.horizontalAdvance(tag) + kGap;
    if (tagWidth)
        *tagWidth = tagW;
    const int removeW = isRemovable(index) ? visivo::layerRemoveReserve(kMetrics) : 0;
    return visivo::layerBlendRect(option.rect.adjusted(4, 2, -4, -2), tagW + removeW,
                                  mono.horizontalAdvance(blendWord()), kMetrics);
}

/// Where the L / R chips of a Swipe sit on this row: the Blend tick's place.
std::pair<QRect, QRect> sideChipsFor(const QStyleOptionViewItem &option, const QModelIndex &index)
{
    const QFontMetrics mono(monoFontFor(option.font));
    const QString tag = index.data(visivo::layercard::Tag).toString();
    const int tagW = tag.isEmpty() ? 0 : mono.horizontalAdvance(tag) + kGap;
    const int removeW = isRemovable(index) ? visivo::layerRemoveReserve(kMetrics) : 0;
    return visivo::layerSideChipRects(option.rect.adjusted(4, 2, -4, -2), tagW + removeW, kMetrics);
}

/// A click on the card's remove button.
bool removableHit(const QStyleOptionViewItem &option, const QModelIndex &index, const QPoint &pos)
{
    return isRemovable(index)
            && visivo::layerRemoveHitRect(option.rect.adjusted(4, 2, -4, -2), kMetrics).contains(pos);
}

/// One gradient per colormap, rendered once at a fixed width and scaled to the
/// strip. Building a 256-sample vtkLookupTable inside paint() would do it on
/// every repaint of every row; keying the cache by width as well would grow it
/// by one entry per pixel while the dock is being dragged.
QPixmap gradientFor(const std::string &name)
{
    static constexpr int kSourceWidth = 256;
    static QHash<QString, QPixmap> cache;
    const QString key = QString::fromStdString(name);
    auto found = cache.constFind(key);
    if (found != cache.constEnd())
        return found.value();
    const QPixmap pixmap =
            makeColormapIcon(name, kSourceWidth, kMetrics.stripHeight)
                    .pixmap(kSourceWidth, kMetrics.stripHeight);
    cache.insert(key, pixmap);
    return pixmap;
}

}   // namespace

LayerCardDelegate::LayerCardDelegate(QObject *parent) : QStyledItemDelegate(parent) { }

QRect LayerCardDelegate::checkboxRect(const QStyleOptionViewItem &option)
{
    return visivo::layerCheckboxRect(option.rect, kMetrics);
}

namespace {
class ViewportWidthWatcher : public QObject
{
public:
    explicit ViewportWidthWatcher(QAbstractItemView *view) : QObject(view), m_view(view) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Resize) {
            const auto *re = static_cast<QResizeEvent *>(event);
            if (re->size().width() != re->oldSize().width() && !m_queued) {
                m_queued = true;   // one relayout per burst of resizes
                QTimer::singleShot(0, this, [this]() {
                    m_queued = false;
                    m_view->doItemsLayout();
                });
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QAbstractItemView *m_view;
    bool m_queued = false;
};
}   // namespace

void visivo::relayoutOnViewportWidthChange(QAbstractItemView *view)
{
    if (view && view->viewport())
        view->viewport()->installEventFilter(new ViewportWidthWatcher(view));
}

QSize LayerCardDelegate::sizeHint(const QStyleOptionViewItem &option,
                                  const QModelIndex &index) const
{
    Q_UNUSED(index);
    // Deliberately not the model's SizeHintRole: the card is taller than the
    // one-line row it replaces, and the model's 36 px describes that old row.
    // The width is the view's viewport, not option.rect: the list asks for the
    // hint before it has a geometry (and caches it, uniform sizes), so the
    // rect's width was a stale default wider than the dock and the cards
    // scrolled sideways.
    if (const auto *view = qobject_cast<const QAbstractItemView *>(parent()))
        return QSize(view->viewport()->width(), kMetrics.height);
    return QSize(option.rect.width(), kMetrics.height);
}

void LayerCardDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const bool selected = option.state & QStyle::State_Selected;
    const QRect card = option.rect.adjusted(4, 2, -4, -2);

    // The selected layer is the one the settings above the list act on, so it
    // is the one that has to be unmistakable.
    const QColor fill = selected ? QColor(4, 138, 191, 41)
                                 : QColor(QLatin1StringView(VisivoTheme::kSurfaceContainerLow()));
    const QColor border = selected ? QColor(4, 138, 191, 102) : QColor(4, 138, 191, 36);
    painter->setPen(QPen(border, 1));
    painter->setBrush(fill);
    painter->drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);

    // ── Row 1: visibility, name, tag ─────────────────────────────────────────
    const QRect box = checkboxRect(option);
    const bool visible =
            index.data(Qt::CheckStateRole).value<Qt::CheckState>() == Qt::Checked;
    // The item-view indicator, drawn through the VIEW's style and with the view
    // passed along: the theme styles `QAbstractItemView::indicator`, and a bare
    // QApplication::style() call with no widget context silently falls back to
    // the platform checkbox instead.
    QStyleOptionViewItem check(option);
    check.rect = box;
    check.state = (option.state & ~QStyle::State_HasFocus)
            | (visible ? QStyle::State_On : QStyle::State_Off);
    const QWidget *view = option.widget;
    (view ? view->style() : QApplication::style())
            ->drawPrimitive(QStyle::PE_IndicatorItemViewItemCheck, &check, painter, view);

    const int textLeft = box.right() + kGap;
    // The remove button at the right end, when the card has one.
    const bool removable = isRemovable(index);
    int textRight = card.right() - kPadX;
    if (removable) {
        const QRect x = visivo::layerRemoveRect(card, kMetrics);
        painter->setPen(QPen(QColor(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())), 1.5));
        const QRectF g = QRectF(x).adjusted(3.5, 3.5, -3.5, -3.5);
        painter->drawLine(g.topLeft(), g.bottomRight());
        painter->drawLine(g.topRight(), g.bottomLeft());
        textRight -= visivo::layerRemoveReserve(kMetrics);
    }

    const QString tag = index.data(visivo::layercard::Tag).toString();
    int tagWidth = 0;
    const QFont monoFont = monoFontFor(option.font);
    if (!tag.isEmpty()) {
        const QFontMetrics monoMetrics(monoFont);
        tagWidth = monoMetrics.horizontalAdvance(tag) + kGap;
        painter->setFont(monoFont);
        painter->setPen(QColor(QLatin1StringView(VisivoTheme::kPrimary())));
        painter->drawText(QRect(textRight - tagWidth + kGap, box.top(), tagWidth, kBoxSide),
                          Qt::AlignRight | Qt::AlignVCenter, tag);
    }

    // The Blend tick, apart from visibility: the layers it marks are the ones
    // Additive Blend, RGB Composite and Blink act on. A model with nothing to
    // blend (the cube window's fields) has none.
    int nameRight = textRight - tagWidth;
    if (hasSides(index)) {
        // A Swipe is on: which side of the divider this layer is on, in place of the
        // Blend tick (the sum is not in play). The chosen side is filled.
        const auto chips = sideChipsFor(option, index);
        nameRight = chips.first.left();
        const int side = index.data(visivo::layercard::CompareSide).toInt();
        const QString letters = index.data(visivo::layercard::CompareSideNames).toString();
        painter->setFont(monoFont);
        const QRect rects[2] = { chips.first, chips.second };
        for (int i = 0; i < 2; ++i) {
            const bool on = side == i + 1;
            painter->setPen(QPen(QColor(QLatin1StringView(VisivoTheme::kPrimary())), 1));
            painter->setBrush(on ? QColor(QLatin1StringView(VisivoTheme::kPrimary())) : Qt::NoBrush);
            painter->drawRoundedRect(QRectF(rects[i]).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
            painter->setPen(QColor(QLatin1StringView(on ? VisivoTheme::kOnPrimary()
                                                        : VisivoTheme::kOnSurfaceVariant())));
            painter->drawText(rects[i], Qt::AlignCenter, letters.mid(i, 1));
        }
        painter->setBrush(Qt::NoBrush);
    } else if (hasBlend(index)) {
        const QRect blendRect = blendRectFor(option, index, nullptr);
        nameRight = blendRect.left();
        const bool ticked = index.data(visivo::layercard::BlendTick).toBool();
        QStyleOptionViewItem tick(option);
        tick.rect = visivo::layerBlendBoxRect(blendRect, kMetrics);
        tick.state = (option.state & ~QStyle::State_HasFocus)
                | (ticked ? QStyle::State_On : QStyle::State_Off);
        (view ? view->style() : QApplication::style())
                ->drawPrimitive(QStyle::PE_IndicatorItemViewItemCheck, &tick, painter, view);
        painter->setFont(monoFont);
        painter->setPen(QColor(QLatin1StringView(ticked ? VisivoTheme::kPrimary()
                                                        : VisivoTheme::kOnSurfaceVariant())));
        painter->drawText(QRect(tick.rect.right() + kGap / 2, blendRect.top(),
                                blendRect.right() - tick.rect.right() - kGap / 2 + 1, kBoxSide),
                          Qt::AlignLeft | Qt::AlignVCenter, blendWord());
    }

    QFont nameFont = option.font;
    nameFont.setPixelSize(12);
    painter->setFont(nameFont);
    painter->setPen(QColor(QLatin1StringView(VisivoTheme::kOnSurface())));
    const QRect nameRect(textLeft, box.top(), std::max(0, nameRight - kGap - textLeft), kBoxSide);
    painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                      QFontMetrics(nameFont).elidedText(index.data(Qt::DisplayRole).toString(),
                                                        Qt::ElideMiddle, nameRect.width()));

    // ── Row 2: the layer's own colour map, stretch and opacity ───────────────
    const auto mode = std::clamp(index.data(visivo::layercard::Scale).toInt(), 0, 4);
    const QString scale =
            QString::fromLatin1(LutScale::modeLabels().at(static_cast<std::size_t>(mode)))
                    .toLower();
    const QString opacity =
            u"%1%"_s.arg(std::lround(index.data(visivo::layercard::Opacity).toDouble() * 100.0));

    painter->setFont(monoFont);
    const QFontMetrics monoMetrics(monoFont);
    const QString detail = u"%1 · %2"_s.arg(scale, opacity);
    const int detailWidth = monoMetrics.horizontalAdvance(detail) + kGap;

    const QRect strip = visivo::layerStripRect(card, detailWidth, kMetrics);
    const int stripTop = strip.top();
    painter->drawPixmap(strip, gradientFor(index.data(visivo::layercard::ColourMap).toString().toStdString()));
    // A hairline around the strip, or a dark colormap dissolves into the card.
    painter->setPen(QPen(QColor(4, 138, 191, 60), 1));
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(strip);

    painter->setPen(QColor(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    painter->drawText(QRect(strip.right() + kGap, stripTop - 1, detailWidth, kStripHeight + 2),
                      Qt::AlignRight | Qt::AlignVCenter, detail);

    // A hidden layer is still listed, but it should read as switched off.
    if (!visible) {
        painter->setBrush(QColor(QLatin1StringView(VisivoTheme::kSurface())));
        painter->setPen(Qt::NoPen);
        painter->setOpacity(0.45);
        painter->drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    }

    painter->restore();
}

bool LayerCardDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                    const QStyleOptionViewItem &option, const QModelIndex &index)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseButtonRelease: {
        // Mouse events are answered HERE and nowhere else. The base class
        // hit-tests a checkbox of its own — vertically centred in a row that is
        // now 52 px tall — so forwarding a click that missed our box would let
        // it toggle visibility from an empty-looking part of the card.
        const QRect hit = visivo::layerVisibilityHitRect(option.rect, kMetrics);
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton)
            return false;
        const bool onVisibility = hit.contains(mouse->pos());
        // The Blend tick and its word, with the same vertical slack as the
        // visibility gutter.
        const bool onRemove = removableHit(option, index, mouse->pos());
        // A Swipe's L / R chips, with the same vertical slack.
        int chipSide = 0;
        if (!onVisibility && !onRemove && hasSides(index)) {
            const auto chips = sideChipsFor(option, index);
            const QMargins slack(kGap / 2, kMetrics.paddingY, kGap / 2, kMetrics.paddingY);
            if (chips.first.marginsAdded(slack).contains(mouse->pos()))
                chipSide = 1;
            else if (chips.second.marginsAdded(slack).contains(mouse->pos()))
                chipSide = 2;
        }
        const bool onBlend = !onVisibility && !onRemove && chipSide == 0 && !hasSides(index)
                && hasBlend(index)
                && blendRectFor(option, index, nullptr)
                           .adjusted(-kGap / 2, -kMetrics.paddingY, kGap / 2, kMetrics.paddingY)
                           .contains(mouse->pos());
        if (!onVisibility && !onBlend && !onRemove && chipSide == 0)
            return false;   // not ours: the view selects and starts drags as usual
        if (event->type() != QEvent::MouseButtonRelease)
            return true;    // handled: the toggle happens on the release
        if (onRemove) {
            emit removeRequested(index);
            return true;
        }
        if (chipSide != 0) {
            model->setData(index, chipSide, visivo::layercard::CompareSide);
            return true;
        }
        if (onBlend) {
            const bool ticked = index.data(visivo::layercard::BlendTick).toBool();
            model->setData(index, !ticked, visivo::layercard::BlendTick);
            return true;
        }
        const bool visible =
                index.data(Qt::CheckStateRole).value<Qt::CheckState>() == Qt::Checked;
        model->setData(index, visible ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
        return true;
    }
    default:
        // Keyboard toggling (Space) and everything else stays with the base.
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }
}

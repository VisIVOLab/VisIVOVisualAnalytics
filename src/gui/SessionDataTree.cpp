#include "SessionDataTree.h"

#include "OverlayTreeRows.h"
#include "ProductBadge.h"
#include "RegionTreeRows.h"
#include "app/FontSize.h"
#include "app/ProductRegistry.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"

#include <QHash>
#include <QGuiApplication>
#include <QHeaderView>

#include <algorithm>
#include <functional>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QFont>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardItem>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>
#include <QWidget>

namespace {
using namespace Qt::StringLiterals;
constexpr int kParentKeyRole = Qt::UserRole;       // dataset roots
constexpr int kProductIdRole = Qt::UserRole + 1;   // product children
constexpr int kProductShownRole = Qt::UserRole + 20;   // the box as syncProductChecks last wrote it
constexpr int kViewTagRole = Qt::UserRole + 2;     // intrinsic view rows ("view3d"/"slice2d")
constexpr int kPaneNumbersRole = Qt::UserRole + 3; // (#4) QVariantList of pane numbers (1..4)
// (#388) The Regions node and its rows: what the row is, and its region id or
// its import's batch.
constexpr int kRegionNodeRole = Qt::UserRole + 4;
constexpr int kRegionKeyRole = Qt::UserRole + 5;
enum RegionNode { NotRegion = 0, RegionsRoot = 1, RegionGroup = 2, RegionRow = 3 };

int regionNodeOf(const QModelIndex &idx) { return idx.data(kRegionNodeRole).toInt(); }

// (#861) The Overlays node and its rows: what the row is, and the key the window
// knows the overlay by (OverlayTreeRows.h).
constexpr int kOverlayNodeRole = Qt::UserRole + 6;
constexpr int kOverlayKeyRole = Qt::UserRole + 7;
enum OverlayNode { NotOverlay = 0, OverlaysRoot = 1, OverlayRowItem = 2 };

int overlayNodeOf(const QModelIndex &idx) { return idx.data(kOverlayNodeRole).toInt(); }

Qt::CheckState qtCheck(visivo::regions::TreeCheck c)
{
    switch (c) {
    case visivo::regions::TreeCheck::Unchecked: return Qt::Unchecked;
    case visivo::regions::TreeCheck::Partial:   return Qt::PartiallyChecked;
    case visivo::regions::TreeCheck::Checked:   return Qt::Checked;
    }
    return Qt::Checked;
}

/// A small square of the region's colour (the overlay's cyan when it has none). Several
/// colours separated by ';' (lines coloured by level) are drawn as vertical stripes.
QIcon regionSwatch(const QString &color)
{
    const QStringList names = color.split(u';', Qt::SkipEmptyParts);
    QColor c(names.value(0));
    if (!c.isValid())
        c = QColor(51, 230, 255);
    QPixmap pm(12, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    if (names.size() > 1) {
        for (int i = 0; i < names.size(); ++i) {
            const int x = i * 12 / names.size();
            p.fillRect(x, 0, (i + 1) * 12 / names.size() - x, 12, QColor(names.at(i)));
        }
        p.setPen(QPen(QColor(90, 100, 110), 1));
        p.setBrush(Qt::NoBrush);
    } else {
        p.setPen(QPen(c.darker(160), 1));
        p.setBrush(c);
    }
    p.drawRect(QRectF(0.5, 0.5, 11, 11));
    return QIcon(pm);
}

/// The text colour of a region row: muted while the region is hidden. A real
/// colour in both cases (see styleItem in upsertProduct for why).
QBrush regionForeground(bool visible)
{
    return QBrush(QColor(QString::fromLatin1(visible ? VisivoTheme::kOnSurface()
                                                     : VisivoTheme::kOnSurfaceVariant())));
}

// (#4) The pane-number badges are laid out 16×16 from the RIGHT edge of the row, in
// ascending pane order. Shared by the delegate (paint) and the viewport filter (hit-test)
// so a click lands exactly on what's drawn.
QList<QRect> paneBadgeRects(const QRect &itemRect, int count)
{
    QList<QRect> rects;
    constexpr int sz = 16, gap = 4, padRight = 8;
    int right = itemRect.right() - padRight;
    for (int i = 0; i < count; ++i) {
        const int top = itemRect.top() + (itemRect.height() - sz) / 2;
        rects.prepend(QRect(right - sz, top, sz, sz));   // build right→left, store ascending
        right -= (sz + gap);
    }
    return rects;
}

// Paints the default row, then the pane-number badges (outline box + muted number).
class PaneBadgeDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &opt,
               const QModelIndex &idx) const override
    {
        const QVariantList nums = idx.data(kPaneNumbersRole).toList();
        // Reserve a right-side band so the base delegate ELIDES the label before the badges
        // (never draws text under them), then draw the badges at the ORIGINAL rect.
        QStyleOptionViewItem o = opt;
        if (!nums.isEmpty()) {
            const int n = static_cast<int>(nums.size());
            const int band = n * 16 + (n - 1) * 4 + 8 + 6;   // badges + right pad + gap
            o.rect.setRight(o.rect.right() - band);
        }
        QStyledItemDelegate::paint(p, o, idx);
        if (nums.isEmpty())
            return;
        const QList<QRect> rects = paneBadgeRects(opt.rect, static_cast<int>(nums.size()));
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        QFont f = opt.font;
        // The row's font may be in pixels (the style sheet's), where pointSizeF
        // is -1: scale whichever unit it has.
        if (f.pointSizeF() > 0.0)
            f.setPointSizeF(visivo::fontsize::scaled(f.pointSizeF(), 0.82, 6.0));
        else if (f.pixelSize() > 0)
            f.setPixelSize(int(visivo::fontsize::scaled(f.pixelSize(), 0.82, 8.0) + 0.5));
        p->setFont(f);
        const QColor border(QString::fromLatin1(VisivoTheme::kOutline()));
        const QColor text(QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()));
        for (int i = 0; i < rects.size() && i < nums.size(); ++i) {
            p->setPen(QPen(border, 1));
            p->setBrush(Qt::NoBrush);
            p->drawRoundedRect(QRectF(rects[i]).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
            p->setPen(text);
            p->drawText(rects[i], Qt::AlignCenter, QString::number(nums[i].toInt()));
        }
        p->restore();
    }
};

// Moment products share kind "moment"; their badge must carry the ORDER (MOM0, MOM1, …)
// or every order reads as MOM0 (§3.2). The order lives in the id ("moment<order>@…").
QString momentBadge(const AnalysisProduct &p)
{
    const int at = p.productId.indexOf(u'@');
    if (p.productId.startsWith(u"moment"_s) && at > 6)
        return u"MOM"_s + p.productId.mid(6, at - 6);
    return u"MOM"_s;
}

QString productText(const AnalysisProduct &p)
{
    const QString chip = (p.kind == u"moment"_s) ? momentBadge(p) : visivo::productBadge(p.kind);
    const QString badge = p.kind.isEmpty() ? QString() : QStringLiteral("%1  ").arg(chip);
    QString t = badge + (p.label.isEmpty() ? p.kind : p.label);
    if (p.status == u"running"_s)
        t += QStringLiteral(" · %1%").arg(int(p.progress * 100.0 + 0.5));
    else if (p.status == u"failed"_s)
        t += QStringLiteral(" · failed");
    return t;
}
/// The tree asks for as much height as its rows need (the column hands it that when it has the
/// room) and can be squeezed down to a few rows when it has not, rather than being fixed at
/// its rows' height: a fixed height is also the column's minimum, which kept a bottom dock
/// from taking room until the cap had caught up (#740).
class RowsTreeView : public QTreeView
{
public:
    using QTreeView::QTreeView;

    void setPreferredHeight(int height)
    {
        m_height = height;
        updateGeometry();
    }

    /// A row's editor is open (its Enter is the editor's, not a row activation).
    bool isEditing() const { return state() == QAbstractItemView::EditingState; }

    QSize sizeHint() const override
    {
        QSize hint = QTreeView::sizeHint();
        if (m_height > 0)
            hint.setHeight(m_height);
        return hint;
    }

private:
    int m_height = 0;
};

constexpr int kFewRows = 120;   ///< the least height the tree can be squeezed to

} // namespace

QIcon SessionDataTree::swatchIcon(const QString &color)
{
    // The same colour gives the same icon: each new pixmap leaves painted copies in Qt's
    // pixmap cache under a key nothing asks for again, and the rows are rewritten at every
    // load and removal (#889).
    auto it = m_swatchIcons.find(color);
    if (it == m_swatchIcons.end())
        it = m_swatchIcons.insert(color, regionSwatch(color));
    return it.value();
}

SessionDataTree::SessionDataTree(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_model = new QStandardItemModel(this);
    m_tree = new RowsTreeView(this);
    m_tree->setModel(m_model);
    m_tree->setHeaderHidden(true);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // Several products at once (#580): Cmd/Ctrl or Shift click, then Delete. A
    // plain click still selects one row, so nothing else about the tree changes.
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setIconSize(QSize(40, 26));
    m_tree->setIndentation(14);                // tight indent; branch chevron is 10px (§3.2)
    m_tree->setExpandsOnDoubleClick(false);   // double-click activates products
    m_tree->header()->setStretchLastSection(true);
    // Soft selection (§3.0c): a full-width solid-cyan band erased the parent/child
    // hierarchy — use a 16%-alpha tint + a 2 px brand-blue left marker instead.
    m_tree->setStyleSheet(QStringLiteral(
            "QTreeView { background: transparent; border: none; outline: none; }"
            "QTreeView::item { padding: 4px 2px; border-left: 2px solid transparent; }"
            "QTreeView::item:selected {"
            "  background: rgba(4, 138, 191, 0.16);"
            "  border-left: 2px solid %1;"
            "  color: %2;"
            "}"
            // Themed branch chevron — the default triangle stays black in dark mode
            // (§3.2), so a QSS image replaces the system indicator.
            //
            // Its own icon rather than the shared chevron_*.svg the combo boxes
            // use: Qt draws a ::branch image at the SVG's intrinsic size and
            // ignores width/height on the sub-control (measured), so the combo
            // glyph — 12x8 at stroke-width 2, sized for a drop-down — came out
            // heavy against these 34 px thumbnail rows. The tree pair is 9x6 at
            // stroke-width 1.4, in the muted foreground rather than near-white.
            "QTreeView::branch:has-children:!has-siblings:closed,"
            "QTreeView::branch:closed:has-children:has-siblings {"
            "  image: url(:/icons/tree_chevron_right%3.svg);"
            "}"
            "QTreeView::branch:open:has-children:!has-siblings,"
            "QTreeView::branch:open:has-children:has-siblings {"
            "  image: url(:/icons/tree_chevron_down%3.svg);"
            "}")
            .arg(QLatin1StringView(VisivoTheme::kPrimary()),
                 QLatin1StringView(VisivoTheme::kOnSurface()),
                 // A QSS `image:` is a resource URL, so it cannot carry a
                 // colour — the stroke is baked into the file and the pair has
                 // to be chosen here. The dark stroke (#9FA6AC) sits at ~2.4:1
                 // on the light panel, which is not a visible glyph.
                 VisivoTheme::isDark() ? QLatin1StringView("")
                                       : QLatin1StringView("_light")));
    m_tree->setItemDelegate(new PaneBadgeDelegate(m_tree));   // (#4) paints pane-number badges
    m_tree->viewport()->installEventFilter(this);             // (#4) badge clicks → activate pane
    m_tree->installEventFilter(this);                         // (#580) Delete / Backspace on rows
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);      // right-click → Show in ▸ menu
    connect(m_tree, &QTreeView::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QModelIndex idx = m_tree->indexAt(pos);
        const QPoint global = m_tree->viewport()->mapToGlobal(pos);
        switch (regionNodeOf(idx)) {
        case RegionRow:
            emit regionContextMenuRequested(idx.data(kRegionKeyRole).toInt(), global);
            return;
        case RegionGroup:
            emit regionGroupContextMenuRequested(idx.data(kRegionKeyRole).toInt(), global);
            return;
        case RegionsRoot:
            emit regionGroupContextMenuRequested(-1, global);
            return;
        default:
            break;
        }
        if (overlayNodeOf(idx) == OverlayRowItem) {
            emit overlayContextMenuRequested(idx.data(kOverlayKeyRole).toString(), global);
            return;
        }
        const QString pid = idx.data(kProductIdRole).toString();
        const QString viewTag = idx.data(kViewTagRole).toString();
        if (!pid.isEmpty() || !viewTag.isEmpty())
            emit rowContextMenuRequested(viewTag, pid, m_tree->viewport()->mapToGlobal(pos));
    });
    layout->addWidget(m_tree);

    connect(m_tree, &QTreeView::doubleClicked, this, &SessionDataTree::onActivated);
    // Keep the tree exactly as tall as its visible rows (no dead space above the
    // LAYERS section below it), growing as products/datasets appear.
    connect(m_tree, &QTreeView::expanded, this, [this]() { updateHeightToContents(); });
    connect(m_tree, &QTreeView::collapsed, this, [this]() { updateHeightToContents(); });
    connect(m_model, &QStandardItemModel::rowsInserted, this,
            [this]() { updateHeightToContents(); });
    connect(m_model, &QStandardItemModel::rowsRemoved, this,
            [this]() { updateHeightToContents(); });
    // Selecting a row INSPECTS it, and focuses the pane that already shows it —
    // it never MOUNTS anything or rearranges panes. Mounting is the explicit
    // gesture: double-click (onActivated), or right-click ▸ Show in.
    //
    // ANY button, the right one included. Qt makes the pressed row current
    // whichever button pressed it, and a right-click that highlights a row
    // without taking the focus with it leaves exactly the split this signal
    // exists to close: the tree pointing at one view while the dock's DISPLAY
    // section is titled after another — and the highlight OUTLIVES the menu, so
    // the misleading state is what you are left looking at (user report). The
    // historical reason to keep the right-click inert was that selection used to
    // MOUNT, which made "Show in ▸" pointless by acting before it opened; that
    // menu is built per visible pane and never consults the active one, so
    // moving the focus cannot disturb it.
    //
    // Selection used to mount into the active pane, which had two consequences.
    // It replaced whatever that pane was showing just because the user clicked a
    // row to read its provenance — and since Qt makes the pressed row current on
    // ANY button, a RIGHT-click mounted the product before its own "Show in ▸"
    // menu had even opened, which made the menu pointless (user report).
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex &cur, const QModelIndex &) {
                // The region rows have their own signals (selectionChanged
                // below): they are neither a product to inspect nor a view.
                if (m_updatingOverlays) {
                    return;   // setOverlays() removed or rewrote the current row
                }
                if (overlayNodeOf(cur) == OverlayRowItem && !m_selectingProgrammatically)
                    emit overlaySelected(cur.data(kOverlayKeyRole).toString());
                if (m_updatingRegions || regionNodeOf(cur) != NotRegion) {
                    // A region row: Provenance shows what was measured on that region
                    // (nothing when it was not), not the last tool that ran.
                    if (m_regionProvenance && !m_updatingRegions && regionNodeOf(cur) == RegionRow)
                        emit productSelected(
                                m_regionProducts.value(cur.data(kRegionKeyRole).toInt()));
                    return;
                }
                QStandardItem *it = m_model->itemFromIndex(cur);
                const QString productId = it ? it->data(kProductIdRole).toString() : QString();
                emit productSelected(productId);                 // → Inspector › Provenance
                // A selection the USER made also moves the focus to the pane already
                // showing that row, so the dock's DISPLAY section is about the thing
                // that is highlighted. A programmatic one stays passive.
                if (!m_selectingProgrammatically) {
                    if (!productId.isEmpty())
                        emit productPicked(productId);
                    const QString viewTag = it ? it->data(kViewTagRole).toString() : QString();
                    if (!viewTag.isEmpty() || !productId.isEmpty())
                        emit rowSelected(viewTag, productId);
                }
            });

    // A view row has nothing to inspect: a plain click on it asks to see that view, and the
    // viewer says what that means (#1106). Not a Cmd/Ctrl or Shift click, which selects.
    connect(m_tree, &QAbstractItemView::clicked, this, [this](const QModelIndex &index) {
        const QString viewTag = index.data(kViewTagRole).toString();
        // A stale keypad flag (macOS) is not a modifier the user holds.
        const Qt::KeyboardModifiers held =
                QGuiApplication::keyboardModifiers() & ~Qt::KeyboardModifiers(Qt::KeypadModifier);
        if (!viewTag.isEmpty() && held == Qt::NoModifier)
            emit viewRowClicked(viewTag);
    });

    // Pressing the row that is already current changes nothing for the model, but the user
    // means it: the catalogue table may have gone to another overlay since, and Clear and
    // Export must act on the row just pressed. The listener takes the same key twice quietly.
    connect(m_tree, &QAbstractItemView::pressed, this, [this](const QModelIndex &index) {
        if (!m_updatingOverlays && !m_selectingProgrammatically
            && overlayNodeOf(index) == OverlayRowItem)
            emit overlaySelected(index.data(kOverlayKeyRole).toString());
    });

    // (#388) A region row the user selects selects the region on the image.
    // On the selection, not the current row: setRegions() clears the
    // highlight when the image lets go of the region and leaves the current
    // row where it was, and pressing that row again must still select it.
    connect(m_tree->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this](const QItemSelection &selected, const QItemSelection &) {
                if (m_updatingRegions || m_selectingProgrammatically)
                    return;
                const QModelIndexList idx = selected.indexes();
                if (idx.size() == 1 && regionNodeOf(idx.first()) == RegionRow)
                    emit regionSelected(idx.first().data(kRegionKeyRole).toInt());
            });
    connect(m_model, &QStandardItemModel::itemChanged, this, [this](QStandardItem *item) {
        if (!m_updatingRegions && item && item->data(kRegionNodeRole).toInt() != NotRegion)
            onRegionCheckChanged(item);
        if (!m_updatingOverlays && item && item->data(kOverlayNodeRole).toInt() != NotOverlay)
            onOverlayCheckChanged(item);
        // Only a change of the box: a new label or colour on a ticked row is not a tick.
        if (!m_updatingProductChecks && item && item->isCheckable()
            && !item->data(kProductIdRole).toString().isEmpty()
            && item->data(kProductShownRole).toBool() != (item->checkState() == Qt::Checked)) {
            // After the event: the window closes a plot or hides an overlay, and
            // writes the boxes again, which must not happen inside this emission.
            const QString id = item->data(kProductIdRole).toString();
            const bool shown = item->checkState() == Qt::Checked;
            item->setData(shown, kProductShownRole);
            QTimer::singleShot(0, this, [this, id, shown]() { emit productVisibilityRequested(id, shown); });
        }
    });

    ProductRegistry &reg = ProductRegistry::instance();
    connect(&reg, &ProductRegistry::productAdded, this, &SessionDataTree::onProductAdded);
    connect(&reg, &ProductRegistry::productUpdated, this, &SessionDataTree::onProductUpdated);
    connect(&reg, &ProductRegistry::productRemoved, this, &SessionDataTree::onProductRemoved);
}

QStandardItem *SessionDataTree::datasetItem(const QString &parentKey, const QString &label,
                                            const QString &kind, bool createIfMissing)
{
    QStandardItem *root = m_model->invisibleRootItem();
    for (int i = 0; i < root->rowCount(); ++i) {
        QStandardItem *it = root->child(i);
        if (it && it->data(kParentKeyRole).toString() == parentKey)
            return it;
    }
    if (!createIfMissing)
        return nullptr;

    const QString badge = kind.isEmpty() ? QString() : QStringLiteral("%1  ").arg(kind.toUpper());
    auto *it = new QStandardItem(badge + (label.isEmpty() ? parentKey : label));
    it->setData(parentKey, kParentKeyRole);
    it->setToolTip(parentKey);
    const QPixmap thumb = ThumbnailCache::load(parentKey, 40, 26);
    if (!thumb.isNull())
        it->setIcon(QIcon(thumb));
    root->appendRow(it);

    // The cube's intrinsic views (3D Volume, 2D Slice) are first-class rows under the
    // dataset — selecting one activates its pane and points DISPLAY at its LUT. They are
    // NOT products (no id in ProductRegistry); the derived products nest below them. Only
    // a cube has these views — a flat 2-D image (vtkWindowImage) has neither.
    if (kind.compare(u"cube"_s, Qt::CaseInsensitive) == 0) {
        auto addViewRow = [&](const QString &text, const QString &tag) {
            auto *v = new QStandardItem(text);
            v->setData(tag, kViewTagRole);
            v->setToolTip(tag == u"slice2d"_s
                                  ? QStringLiteral("Click to show it in place of a map, "
                                                   "double-click to show it in the active pane, "
                                                   "right-click for “Show in ▸”")
                                  : QStringLiteral("Double-click to show it in a pane, "
                                                   "right-click for “Show in ▸”"));
            it->appendRow(v);
        };
        addViewRow(u"3D Volume"_s, u"view3d"_s);
        addViewRow(u"2D Slice"_s, u"slice2d"_s);
    }

    m_tree->expand(it->index());
    return it;
}

void SessionDataTree::upsertProduct(const AnalysisProduct &p)
{
    QStandardItem *ds = datasetItem(p.parentKey, p.parentLabel, QString(), /*create=*/true);
    if (!ds)
        return;
    // A measurement made on a region (#861) is not a row of its own: the region's
    // row carries its summary and opens it. Provenance shows it while that region
    // is the selected one.
    if (p.regionId >= 0) {
        m_regionProducts.insert(p.regionId, p.productId);
        if (p.regionId == m_lastRegionSelected)
            emit productSelected(p.productId);
        return;
    }
    // A TRANSITORY "live" entry (e.g. the Extract-Spectrum live preview) reads distinct from
    // a stable product: italic label in the muted foreground.
    const bool live = (p.status == u"live"_s);
    auto styleItem = [&](QStandardItem *item) {
        QFont f = item->font();
        f.setItalic(live);
        item->setFont(f);
        // Both branches must name a real colour. A default-constructed QBrush is
        // an INVALID brush, and the model stores it as a set ForegroundRole all
        // the same — the delegate then installs it over the palette's Text
        // entry and paints the row black, which on the dark panel is an
        // unreadable product name (measured on MOM0 / SPEC rows). The dataset
        // rows above them looked right only because they set no brush at all.
        item->setForeground(QBrush(QColor(QString::fromLatin1(
                live ? VisivoTheme::kOnSurfaceVariant() : VisivoTheme::kOnSurface()))));
    };
    for (int i = 0; i < ds->rowCount(); ++i) {
        QStandardItem *child = ds->child(i);
        if (child && child->data(kProductIdRole).toString() == p.productId) {
            child->setText(productText(p));
            styleItem(child);
            return;
        }
    }
    auto *child = new QStandardItem(productText(p));
    child->setData(p.productId, kProductIdRole);
    // Selecting a row only inspects it, so the row itself says how to show it.
    child->setToolTip(QStringLiteral("%1 - double-click to show it in a pane, "
                                     "right-click for “Show in ▸”").arg(p.kind));
    styleItem(child);
    ds->appendRow(child);
    m_tree->expand(ds->index());
}

void SessionDataTree::syncProductChecks(const ProductShownFn &shownOf)
{
    if (!shownOf)
        return;
    QScopedValueRollback<bool> guard(m_updatingProductChecks, true);
    for (int r = 0; r < m_model->rowCount(); ++r) {
        QStandardItem *ds = m_model->item(r);
        for (int i = 0; ds && i < ds->rowCount(); ++i) {
            QStandardItem *child = ds->child(i);
            const QString id = child ? child->data(kProductIdRole).toString() : QString();
            if (id.isEmpty())
                continue;   // a view row (3D Volume / 2D Slice), the Regions or Overlays node
            const AnalysisProduct p = ProductRegistry::instance().product(id);
            const std::optional<bool> shown = p.productId.isEmpty() ? std::nullopt : shownOf(p);
            if (!shown) {
                if (child->isCheckable()) {
                    child->setCheckable(false);
                    child->setData(QVariant(), Qt::CheckStateRole);
                    child->setToolTip(QStringLiteral("%1 - double-click to show it in a pane, "
                                                     "right-click for “Show in ▸”").arg(p.kind));
                }
                continue;
            }
            child->setCheckable(true);
            child->setCheckState(*shown ? Qt::Checked : Qt::Unchecked);
            child->setData(*shown, kProductShownRole);
            child->setToolTip(QStringLiteral("%1 - tick to show it, untick to put it away and keep it "
                                             "(Remove deletes it); double-click also shows it.")
                                      .arg(p.kind));
        }
    }
}

void SessionDataTree::onProductRemoved(const QString &productId)
{
    if (productId.isEmpty())
        return;
    for (auto it = m_regionProducts.begin(); it != m_regionProducts.end(); ++it) {
        if (it.value() != productId)
            continue;
        const int regionId = it.key();
        m_regionProducts.erase(it);
        if (regionId == m_lastRegionSelected)
            emit productSelected(QString());   // its numbers are gone: Provenance too
        return;
    }
    for (int r = 0; r < m_model->rowCount(); ++r) {
        QStandardItem *ds = m_model->item(r);
        if (!ds)
            continue;
        for (int i = 0; i < ds->rowCount(); ++i) {
            QStandardItem *child = ds->child(i);
            if (child && child->data(kProductIdRole).toString() == productId) {
                // Removing the current row makes a NEIGHBOUR current, and that
                // is not a selection gesture: without the guard, deleting a
                // product would move the focus (and the dock's DISPLAY section)
                // to whatever row happened to take its place.
                const bool wasCurrent = m_tree->currentIndex() == child->index();
                {
                    QScopedValueRollback<bool> guard(m_selectingProgrammatically, true);
                    ds->removeRow(i);
                }
                updateHeightToContents();
                if (wasCurrent)
                    emit currentRowRemoved();
                return;
            }
        }
    }
}

void SessionDataTree::setCurrentDataset(const QString &parentKey, const QString &label,
                                        const QString &kind)
{
    if (parentKey.isEmpty())
        return;
    m_currentDatasetKey = parentKey;
    QStandardItem *ds = datasetItem(parentKey, label, kind, /*create=*/true);
    // Load any products already registered for this dataset (e.g. reopened).
    const QList<AnalysisProduct> existing = ProductRegistry::instance().productsFor(parentKey);
    for (const AnalysisProduct &p : existing)
        if (ownsProduct(p))
            upsertProduct(p);
    if (ds) {
        // A dataset root carries neither a view tag nor a product id, so this
        // cannot emit rowSelected today; guarded anyway, because "the code moved
        // the selection" is the rule, not a property of this particular row.
        QScopedValueRollback<bool> guard(m_selectingProgrammatically, true);
        m_tree->setCurrentIndex(ds->index());
    }
    // Defer once so row heights are realised by the layout before we measure.
    updateHeightToContents();
    QTimer::singleShot(0, this, [this]() { updateHeightToContents(); });
}

bool SessionDataTree::ownsProduct(const AnalysisProduct &product) const
{
    // Session-wide registry: only surface products this window produced. An empty scope means
    // the tree was never bound to a window (back-compat) → show everything.
    return m_ownerScope.isEmpty() || product.ownerId == m_ownerScope;
}

void SessionDataTree::onProductAdded(const AnalysisProduct &product)
{
    if (!ownsProduct(product))
        return;   // a sibling window's product — its render widgets live over there
    upsertProduct(product);
}

void SessionDataTree::selectProduct(const QString &productId)
{
    if (productId.isEmpty())
        return;
    // A measurement of a region shows in Provenance only while its region is the
    // selected one: a profile that finishes after the selection moved on must not
    // take the panel from the region now selected (#861).
    for (auto it = m_regionProducts.cbegin(); it != m_regionProducts.cend(); ++it) {
        if (it.value() != productId)
            continue;
        if (it.key() == m_lastRegionSelected)
            emit productSelected(productId);
        return;
    }
    for (int r = 0; r < m_model->rowCount(); ++r) {
        QStandardItem *ds = m_model->item(r);
        if (!ds)
            continue;
        for (int i = 0; i < ds->rowCount(); ++i) {
            QStandardItem *child = ds->child(i);
            if (child && child->data(kProductIdRole).toString() == productId) {
                // Programmatic selection (e.g. registerAnalysisProduct populating
                // Provenance): drive productSelected but NOT rowActivated — a passive
                // registration must never mount/steal a pane.
                // Passive: a product registering itself must not steal a pane.
                QScopedValueRollback<bool> guard(m_selectingProgrammatically, true);
                m_tree->selectionModel()->setCurrentIndex(
                        child->index(),   // → currentChanged → productSelected
                        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                return;
            }
        }
    }
}

void SessionDataTree::onProductUpdated(const AnalysisProduct &product)
{
    if (!ownsProduct(product))
        return;
    upsertProduct(product);
    // …and if this row is the one the Inspector is showing, tell it again. The
    // Provenance panel is fed by productSelected, which only ever came from
    // currentChanged, so a product that gained its parameters WHILE selected
    // kept displaying the old ones: a baseline run watched from its own row sat
    // at "Status: running…" after it finished, and selecting away and back was
    // the only way to see the result.
    if (const QStandardItem *cur = m_model->itemFromIndex(m_tree->currentIndex())) {
        if (cur->data(kProductIdRole).toString() == product.productId)
            emit productSelected(product.productId);
    }
}

void SessionDataTree::setProductPaneAssignments(const QHash<QString, QList<int>> &assignments)
{
    // (#4) Stamp each product row with the pane numbers that currently SHOW it (empty →
    // no badge). Walk every dataset's product children; a productId absent from the map
    // clears its badges.
    for (int r = 0; r < m_model->rowCount(); ++r) {
        QStandardItem *ds = m_model->item(r);
        if (!ds)
            continue;
        for (int i = 0; i < ds->rowCount(); ++i) {
            QStandardItem *child = ds->child(i);
            if (!child)
                continue;
            const QString pid = child->data(kProductIdRole).toString();
            if (pid.isEmpty())
                continue;   // a view row (3D Volume / 2D Slice), not a product
            QVariantList nums;
            for (int n : assignments.value(pid))
                nums << n;
            child->setData(nums, kPaneNumbersRole);
        }
    }
    if (m_tree && m_tree->viewport())
        m_tree->viewport()->update();
}

bool SessionDataTree::eventFilter(QObject *watched, QEvent *event)
{
    // (#4) A click on a pane-number badge activates that pane (§5.1) — consume it so it
    // doesn't also change the tree selection.
    if (m_tree && watched == m_tree->viewport()
        && (event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonDblClick)) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            const QPoint pos = me->position().toPoint();
            const QModelIndex idx = m_tree->indexAt(pos);
            const QVariantList nums = idx.data(kPaneNumbersRole).toList();
            if (!nums.isEmpty()) {
                const QList<QRect> rects =
                        paneBadgeRects(m_tree->visualRect(idx), static_cast<int>(nums.size()));
                for (int i = 0; i < rects.size() && i < nums.size(); ++i)
                    if (rects[i].contains(pos)) {
                        // Emit once (on press); swallow the dbl-click too so it neither
                        // re-emits nor reaches onActivated().
                        if (event->type() == QEvent::MouseButtonPress)
                            emit paneBadgeActivated(nums[i].toInt());
                        return true;   // swallow — do not select/activate the row
                    }
            }
        }
    }
    // (#580) Delete or Backspace on the selected product rows. Region rows keep
    // the region list's own Delete (#388); a selection with no product in it
    // does nothing here.
    // (#861) The same keys on the rows of overlays (a catalogue, a set of contours);
    // a selection of both removes both.
    if (m_tree && watched == m_tree && event->type() == QEvent::KeyPress) {
        const auto *ke = static_cast<QKeyEvent *>(event);
        // Enter / Return on the current row does what a double-click does (its default
        // action: show it, open it, expand it). An editor the row opened keeps its own Enter.
        if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)
            && !static_cast<RowsTreeView *>(m_tree)->isEditing()
            && m_tree->currentIndex().isValid()) {
            const QModelIndex current = m_tree->currentIndex();
            // After the key event, like the double-click: opening a window or remounting a
            // pane does not belong inside this handler.
            QTimer::singleShot(0, this, [this, current]() {
                if (current.isValid())
                    onActivated(current);
            });
            return true;
        }
        if (ke->key() == Qt::Key_Delete || ke->key() == Qt::Key_Backspace) {
            const QStringList keys = selectedOverlayKeys();
            const QStringList ids = m_removal.remove ? selectedProductIds() : QStringList();
            if (!keys.isEmpty() || !ids.isEmpty()) {
                // After the key event: the removal changes the selection and may
                // open a question, neither of which belongs inside this handler.
                QTimer::singleShot(0, this, [this, keys, ids]() {
                    if (!keys.isEmpty())
                        emit overlayRemoveRequested(keys);
                    if (!ids.isEmpty())
                        requestRemoval(ids);
                });
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

QStringList SessionDataTree::selectedProductIds() const
{
    QStringList ids;
    if (!m_tree || !m_tree->selectionModel())
        return ids;
    QModelIndexList rows = m_tree->selectionModel()->selectedIndexes();
    // Tree order, not the order the user clicked in.
    std::sort(rows.begin(), rows.end(), [](const QModelIndex &a, const QModelIndex &b) {
        const int pa = a.parent().isValid() ? a.parent().row() : -1;
        const int pb = b.parent().isValid() ? b.parent().row() : -1;
        return pa != pb ? pa < pb : a.row() < b.row();
    });
    for (const QModelIndex &idx : std::as_const(rows)) {
        if (regionNodeOf(idx) != NotRegion)
            continue;
        const QString id = idx.data(kProductIdRole).toString();
        if (!id.isEmpty() && !ids.contains(id))
            ids << id;
    }
    return ids;
}

void SessionDataTree::appendRemoveAction(QMenu *menu, const QString &productId)
{
    if (!menu || productId.isEmpty() || !m_removal.remove)
        return;
    QStringList ids = selectedProductIds();
    if (!ids.contains(productId))
        ids = QStringList{ productId };
    if (!menu->isEmpty())
        menu->addSeparator();
    QAction *remove = menu->addAction(ids.size() == 1
                                              ? tr("Remove from Session")
                                              : tr("Remove %1 Items from Session").arg(ids.size()));
    remove->setToolTip(tr("Close what shows it and forget it. A permanent copy saved on disk "
                          "is never deleted."));
    connect(remove, &QAction::triggered, this, [this, ids]() { requestRemoval(ids); });
}

void SessionDataTree::requestRemoval(const QStringList &productIds)
{
    if (!m_removal.remove || productIds.isEmpty() || m_removing)
        return;
    // One removal at a time: a held Delete key queues several, and a second
    // question must not open inside the first one's event loop. The question
    // runs an event loop and the tree can be destroyed inside it, so the flag
    // is put back only if the tree is still there.
    m_removing = true;
    QPointer<SessionDataTree> self(this);
    auto release = qScopeGuard([self]() {
        if (self)
            self->m_removing = false;
    });
    ProductRegistry &reg = ProductRegistry::instance();

    // The boxes live on the heap behind a guarded pointer: a stack box would be
    // deleted a second time by its parent when the tree goes away mid-question.
    auto makeBox = [this]() {
        auto *box = new QMessageBox(this);
        box->setWindowTitle(tr("Remove from Session"));
        return QPointer<QMessageBox>(box);
    };

    // The question runs an event loop, and job updates arrive in it: what the
    // user confirmed is checked against the registry again afterwards (settle
    // below), and asked once more if it can no longer be what was shown.
    QStringList shownIds;   // what an earlier pass of this request has put to the user
    for (bool firstPass = true;; firstPass = false) {
        const QList<AnalysisProduct> all = reg.all();
        const visivo::removal::Plan plan =
                visivo::removal::planRemoval(all, productIds, m_removal.refuse);

        if (plan.ids.isEmpty()) {
            // Nothing can go: say why rather than leave the key or the entry
            // silent (not on a second pass: the user has just answered).
            if (firstPass && !plan.refused.isEmpty()) {
                QPointer<QMessageBox> box = makeBox();
                box->setIcon(QMessageBox::Information);
                box->setText(tr("Cannot be removed now.\n\n%1").arg(plan.refused.join(u"\n"_s)));
                box->exec();
                if (box)
                    box->deleteLater();
            }
            return;
        }

        QStringList toRemove = plan.ids;
        if (!plan.needsConfirmation() && !firstPass) {
            // Nothing to ask now, but a product that was left in place in the
            // question and has finished since was never shown as going.
            for (const QString &id : plan.ids)
                if (!shownIds.contains(id))
                    toRemove.removeAll(id);
        }
        if (plan.needsConfirmation()) {
            shownIds += plan.ids;
            const visivo::removal::Prints prints =
                    visivo::removal::printsOf(all, plan.ids + plan.dependants);
            QPointer<QMessageBox> box = makeBox();
            box->setIcon(QMessageBox::Question);
            box->setText(visivo::removal::confirmationText(all, plan));
            if (!plan.refused.isEmpty())
                box->setInformativeText(tr("Left in place: %1.").arg(plan.refused.join(u"; "_s)));
            QPushButton *only = box->addButton(plan.dependants.isEmpty() ? tr("Remove")
                                                                         : tr("Remove Only These"),
                                               QMessageBox::DestructiveRole);
            QPushButton *withDependants = nullptr;
            if (!plan.dependants.isEmpty())
                withDependants = box->addButton(tr("Remove With What Was Made From Them"),
                                                QMessageBox::DestructiveRole);
            QPushButton *cancel = box->addButton(QMessageBox::Cancel);
            box->setDefaultButton(cancel);
            box->exec();
            if (!self || !box)
                return;   // the window closed under the question
            const QAbstractButton *clicked = box->clickedButton();
            box->deleteLater();
            const bool wantsAll = withDependants && clicked == withDependants;
            if (!wantsAll && clicked != only)
                return;
            const visivo::removal::Settled settled = visivo::removal::settleAfterQuestion(
                    reg.all(), productIds, plan, prints, wantsAll, m_removal.refuse);
            if (settled.askAgain)
                continue;
            toRemove = settled.ids;
        }
        if (toRemove.isEmpty())
            return;

        // The window frees what it holds first; whatever it left in the registry
        // goes now, which is what takes the row out of this tree.
        m_removal.remove(toRemove);
        for (const QString &id : std::as_const(toRemove))
            reg.removeProduct(id);
        return;
    }
}

bool SessionDataTree::selectForView(const QString &viewTag, const QString &productId)
{
    // Match either an intrinsic view row (by tag) or a product row (by id), anywhere in
    // the tree, and select it without re-emitting rowActivated (would loop pane→tree→pane).
    QStandardItem *match = nullptr;
    std::function<void(QStandardItem *)> walk = [&](QStandardItem *parent) {
        if (match || !parent)
            return;
        for (int i = 0; i < parent->rowCount() && !match; ++i) {
            QStandardItem *it = parent->child(i);
            if (!it)
                continue;
            const bool hitView = !viewTag.isEmpty()
                    && it->data(kViewTagRole).toString() == viewTag;
            const bool hitProd = !productId.isEmpty()
                    && it->data(kProductIdRole).toString() == productId;
            if (hitView || hitProd) {
                match = it;
                return;
            }
            walk(it);
        }
    };
    walk(m_model->invisibleRootItem());
    if (!match)
        return false;
    // Passive: this is the pane→tree direction, so it must not emit rowSelected and
    // bounce straight back as tree→pane.
    QScopedValueRollback<bool> guard(m_selectingProgrammatically, true);
    // Only this row, whatever keys are held: QAbstractItemView::setCurrentIndex follows the
    // keyboard modifiers (Shift extends, Cmd/Ctrl toggles), which left the row the focus came from
    // highlighted next to the new one.
    m_tree->selectionModel()->setCurrentIndex(
            match->index(), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    return true;
}

int SessionDataTree::visibleRowHeight(const QModelIndex &parent) const
{
    int h = 0;
    const int n = m_model->rowCount(parent);
    for (int i = 0; i < n; ++i) {
        const QModelIndex idx = m_model->index(i, 0, parent);
        const int rh = m_tree->visualRect(idx).height();          // public; 0 if not shown
        h += rh > 0 ? rh : m_tree->sizeHintForIndex(idx).height();
        if (m_tree->isExpanded(idx))
            h += visibleRowHeight(idx);
    }
    return h;
}

void SessionDataTree::setHeightCap(int pixels)
{
    pixels = std::max(0, pixels);
    if (pixels == m_heightCap)
        return;
    m_heightCap = pixels;
    updateHeightToContents();
}

void SessionDataTree::updateHeightToContents()
{
    int h = 2 * m_tree->frameWidth() + visibleRowHeight(QModelIndex());
    if (h <= 0)
        h = m_tree->frameWidth() * 2 + 24;       // at least one row's worth
    if (m_heightCap > 0)
        h = std::min(h, m_heightCap);
    m_tree->setMinimumHeight(std::min(h, kFewRows));
    m_tree->setMaximumHeight(h);
    static_cast<RowsTreeView *>(m_tree)->setPreferredHeight(h);
}

void SessionDataTree::onActivated(const QModelIndex &index)
{
    QStandardItem *it = m_model->itemFromIndex(index);
    if (!it)
        return;
    switch (it->data(kRegionNodeRole).toInt()) {
    case RegionRow:
        emit regionActivated(it->data(kRegionKeyRole).toInt());
        return;
    case RegionGroup:
    case RegionsRoot:
        m_tree->setExpanded(index, !m_tree->isExpanded(index));
        return;
    default:
        break;
    }
    switch (it->data(kOverlayNodeRole).toInt()) {
    case OverlayRowItem:
        emit overlayActivated(it->data(kOverlayKeyRole).toString());
        return;
    case OverlaysRoot:
        m_tree->setExpanded(index, !m_tree->isExpanded(index));
        return;
    default:
        break;
    }
    const QString productId = it->data(kProductIdRole).toString();
    const QString viewTag = it->data(kViewTagRole).toString();
    if (productId.isEmpty()) {
        // An intrinsic view row (3D Volume / 2D Slice): mount it. These used to
        // arrive in a pane through the selection side effect, so double-click did
        // nothing for them; with selection made passive they need the same
        // explicit path as a product.
        if (!viewTag.isEmpty())
            emit rowActivated(viewTag, QString());
        return;   // else a dataset root — nothing to focus
    }
    const AnalysisProduct p = ProductRegistry::instance().product(productId);
    if (!p.renderer.isEmpty()) {
        // A pane-renderable product (image / spectrum / PV diagram): (re)mount it in a pane
        // rather than raising a window. Emitting rowActivated forces activation even when the
        // row is already current — currentChanged wouldn't re-fire, so the parked no-free-pane
        // product would otherwise be unreachable from its own already-selected row.
        emit rowActivated(viewTag, productId);
        return;
    }
    if (p.window) {
        p.window->show();
        p.window->raise();
        p.window->activateWindow();
        return;
    }
    // No window (closed, or never created): not nothing — ask the viewer, which
    // knows whether this product can be reopened from a file it left behind.
    emit productReopenRequested(productId);
}

// ── Regions (#388) ───────────────────────────────────────────────────────────

QStandardItem *SessionDataTree::regionsNode(bool createIfMissing)
{
    QStandardItem *ds = datasetItem(m_currentDatasetKey, QString(), QString(), /*create=*/false);
    if (!ds)
        return nullptr;
    int afterViews = 0;
    for (int i = 0; i < ds->rowCount(); ++i) {
        QStandardItem *child = ds->child(i);
        if (!child)
            continue;
        if (child->data(kRegionNodeRole).toInt() == RegionsRoot)
            return child;
        if (!child->data(kViewTagRole).toString().isEmpty())
            afterViews = i + 1;
    }
    if (!createIfMissing)
        return nullptr;
    // Below the views of a cube (3D Volume, 2D Slice), above the products,
    // which are appended as they are made.
    auto *node = new QStandardItem(u"Regions"_s);
    node->setData(RegionsRoot, kRegionNodeRole);
    node->setData(-1, kRegionKeyRole);
    node->setEditable(false);
    node->setCheckable(true);
    node->setToolTip(u"The regions of this window. Untick to hide them on every view; "
                     u"right-click to show, hide, delete or export them all."_s);
    node->setForeground(regionForeground(true));
    ds->insertRow(afterViews, node);
    m_tree->expand(ds->index());
    m_tree->expand(node->index());
    return node;
}

QStandardItem *SessionDataTree::regionItem(int regionId) const
{
    std::function<QStandardItem *(QStandardItem *)> walk = [&](QStandardItem *parent) -> QStandardItem * {
        for (int i = 0; parent && i < parent->rowCount(); ++i) {
            QStandardItem *it = parent->child(i);
            if (!it)
                continue;
            if (it->data(kRegionNodeRole).toInt() == RegionRow
                && it->data(kRegionKeyRole).toInt() == regionId)
                return it;
            if (QStandardItem *found = walk(it))
                return found;
        }
        return nullptr;
    };
    return walk(m_model->invisibleRootItem());
}

QList<int> SessionDataTree::regionIdsUnder(const QStandardItem *item) const
{
    QList<int> ids;
    if (!item)
        return ids;
    if (item->data(kRegionNodeRole).toInt() == RegionRow) {
        ids << item->data(kRegionKeyRole).toInt();
        return ids;
    }
    for (int i = 0; i < item->rowCount(); ++i)
        ids << regionIdsUnder(item->child(i));
    return ids;
}

void SessionDataTree::onRegionCheckChanged(QStandardItem *item)
{
    // A group shown in part goes to "all shown" on a click (Qt turns a
    // partial box into a ticked one).
    const bool visible = item->checkState() != Qt::Unchecked;
    const QList<int> ids = regionIdsUnder(item);
    if (ids.isEmpty())
        return;
    // After this event: the window edits the list and rewrites these rows
    // through setRegions(), which must not run inside the model's own
    // itemChanged emission for the very item it rewrites.
    QTimer::singleShot(0, this, [this, ids, visible]() { emit regionVisibilityRequested(ids, visible); });
}

QList<int> SessionDataTree::selectedRegionIds() const
{
    QList<int> ids;
    if (!m_tree || !m_tree->selectionModel())
        return ids;
    for (const QModelIndex &idx : m_tree->selectionModel()->selectedIndexes())
        if (idx.column() == 0 && regionNodeOf(idx) == RegionRow)
            ids << idx.data(kRegionKeyRole).toInt();
    return ids;
}

void SessionDataTree::setRegions(const visivo::regions::RegionTreeView &view)
{
    using visivo::regions::RegionTreeEntry;
    using visivo::regions::RegionTreeRow;
    // Everything below is the list's state written into the rows: no check
    // box, current-row or selection change made here is a user's gesture.
    QScopedValueRollback<bool> updating(m_updatingRegions, true);
    QScopedValueRollback<bool> passive(m_selectingProgrammatically, true);

    // Taken before rows go: removing the current row hands the highlight to a
    // neighbour, which may be a product row the user never picked.
    const int currentKind = regionNodeOf(m_tree->currentIndex());
    QItemSelectionModel *sel = m_tree->selectionModel();

    QStandardItem *node = regionsNode(/*createIfMissing=*/!view.isEmpty());
    if (view.isEmpty()) {
        if (node && node->parent())
            node->parent()->removeRow(node->row());
        if (currentKind != NotRegion)
            sel->clearSelection();
        m_regionSignature.clear();
        m_lastRegionSelected = -1;
        updateHeightToContents();
        return;
    }
    if (!node)
        return;   // no dataset row to hang it under yet
    node->setText(view.title());
    node->setCheckState(qtCheck(view.check));

    const auto writeRow = [this](QStandardItem *it, const RegionTreeRow &row) {
        it->setText(row.summary.isEmpty() ? row.text : row.text + u"   "_s + row.summary);
        it->setToolTip(row.tooltip);
        it->setIcon(swatchIcon(row.color));
        it->setCheckState(row.visible ? Qt::Checked : Qt::Unchecked);
        it->setForeground(regionForeground(row.visible));
        if (row.background) {
            QFont f = it->font();
            f.setItalic(true);
            it->setFont(f);
        } else {
            it->setData(QVariant(), Qt::FontRole);   // the tree's own font
        }
    };
    const auto newRow = [&writeRow](const RegionTreeRow &row) {
        auto *it = new QStandardItem;
        it->setData(RegionRow, kRegionNodeRole);
        it->setData(row.id, kRegionKeyRole);
        it->setEditable(false);
        it->setCheckable(true);
        writeRow(it, row);
        return it;
    };
    const auto writeGroup = [](QStandardItem *g, const RegionTreeEntry &e) {
        g->setText(e.title);
        g->setCheckState(qtCheck(e.check));
        g->setToolTip(u"The regions read from %1. Untick to hide them all; right-click to "
                      u"show, hide, delete or export them."_s.arg(e.title));
    };

    const QString signature = view.signature();
    if (signature != m_regionSignature) {
        // Other rows: rebuilt, keeping which groups the user opened or closed.
        QHash<int, bool> expanded;
        for (int i = 0; i < node->rowCount(); ++i) {
            QStandardItem *child = node->child(i);
            if (child && child->data(kRegionNodeRole).toInt() == RegionGroup)
                expanded.insert(child->data(kRegionKeyRole).toInt(), m_tree->isExpanded(child->index()));
        }
        node->removeRows(0, node->rowCount());
        for (const RegionTreeEntry &e : view.entries) {
            if (e.batch == 0) {
                node->appendRow(newRow(e.rows.front()));
                continue;
            }
            auto *g = new QStandardItem;
            g->setData(RegionGroup, kRegionNodeRole);
            g->setData(e.batch, kRegionKeyRole);
            g->setEditable(false);
            g->setCheckable(true);
            g->setForeground(regionForeground(true));
            writeGroup(g, e);
            for (const RegionTreeRow &row : e.rows)
                g->appendRow(newRow(row));
            node->appendRow(g);
            // A small file opens, a catalogue of hundreds stays closed: the
            // panel grows with every row shown.
            constexpr int kOpenUpTo = 12;
            m_tree->setExpanded(g->index(),
                                expanded.value(e.batch, int(e.rows.size()) <= kOpenUpTo));
        }
        m_regionSignature = signature;
    } else {
        // Same rows: names, colours and check boxes written in place.
        for (int i = 0; i < int(view.entries.size()) && i < node->rowCount(); ++i) {
            const RegionTreeEntry &e = view.entries[std::size_t(i)];
            QStandardItem *child = node->child(i);
            if (!child)
                continue;
            if (e.batch == 0) {
                writeRow(child, e.rows.front());
                continue;
            }
            writeGroup(child, e);
            for (int k = 0; k < int(e.rows.size()) && k < child->rowCount(); ++k)
                if (QStandardItem *rowItem = child->child(k))
                    writeRow(rowItem, e.rows[std::size_t(k)]);
        }
    }

    // The selection, from the list. Moved only when the list's selection
    // changed or a region row is already the current one, so an edit to the
    // list does not take the highlight away from a product row picked since.
    if (view.selectedId >= 0) {
        QStandardItem *it = regionItem(view.selectedId);
        const bool changed = view.selectedId != m_lastRegionSelected;
        if (it && (changed || currentKind == RegionRow)) {
            if (changed && it->parent())
                m_tree->expand(it->parent()->index());   // a region picked on the image is shown
            // Already there when the row itself was clicked: this runs inside
            // that click's selectionChanged, which must not be re-entered.
            if (m_tree->currentIndex() != it->index() || !sel->isSelected(it->index()))
                m_tree->setCurrentIndex(it->index());
        } else if (currentKind != NotRegion && regionNodeOf(m_tree->currentIndex()) == NotRegion) {
            sel->clearSelection();   // a rebuild moved the highlight off the Regions node
        }
    } else if (currentKind != NotRegion) {
        sel->clearSelection();   // the image let go of it; the current row stays
    }
    const bool selectionMoved = view.selectedId != m_lastRegionSelected;
    m_lastRegionSelected = view.selectedId;
    // Provenance follows the region selected on the image too (#861).
    // Let go of on the image while its row was the current one: nothing is selected
    // any more, and the panel must not keep showing the region it was.
    if (m_regionProvenance && selectionMoved
        && (view.selectedId >= 0 || currentKind != NotRegion))
        emit productSelected(m_regionProducts.value(view.selectedId));
    updateHeightToContents();
}

// ── Overlays (#861) ──────────────────────────────────────────────────────────

QStandardItem *SessionDataTree::overlaysNode(bool createIfMissing)
{
    QStandardItem *ds = datasetItem(m_currentDatasetKey, QString(), QString(), /*create=*/false);
    if (!ds)
        return nullptr;
    int after = 0;
    for (int i = 0; i < ds->rowCount(); ++i) {
        QStandardItem *child = ds->child(i);
        if (!child)
            continue;
        if (child->data(kOverlayNodeRole).toInt() == OverlaysRoot)
            return child;
        if (!child->data(kViewTagRole).toString().isEmpty()
            || child->data(kRegionNodeRole).toInt() == RegionsRoot)
            after = i + 1;
    }
    if (!createIfMissing)
        return nullptr;
    // Below the views and the Regions node, above the products.
    auto *node = new QStandardItem(u"Overlays"_s);
    node->setData(OverlaysRoot, kOverlayNodeRole);
    node->setEditable(false);
    node->setCheckable(true);
    node->setToolTip(u"What is drawn over the image: the catalogue, sets of contours, rulers, "
                     u"angles and annotations. Untick to hide them; right-click a row to "
                     u"colour, move or remove it."_s);
    node->setForeground(regionForeground(true));
    ds->insertRow(after, node);
    m_tree->expand(ds->index());
    m_tree->expand(node->index());
    return node;
}

QStringList SessionDataTree::selectedOverlayKeys() const
{
    QStringList keys;
    if (!m_tree || !m_tree->selectionModel())
        return keys;
    for (const QModelIndex &idx : m_tree->selectionModel()->selectedIndexes())
        if (idx.column() == 0 && overlayNodeOf(idx) == OverlayRowItem)
            keys << idx.data(kOverlayKeyRole).toString();
    return keys;
}

void SessionDataTree::onOverlayCheckChanged(QStandardItem *item)
{
    const bool visible = item->checkState() != Qt::Unchecked;
    QStringList keys;
    if (item->data(kOverlayNodeRole).toInt() == OverlayRowItem) {
        keys << item->data(kOverlayKeyRole).toString();
    } else {
        for (int i = 0; i < item->rowCount(); ++i)
            if (QStandardItem *child = item->child(i))
                keys << child->data(kOverlayKeyRole).toString();
    }
    if (keys.isEmpty())
        return;
    // After this event: the window changes what is drawn and writes these rows
    // again through setOverlays(), which must not run inside the model's own
    // itemChanged emission for the very item it rewrites.
    QTimer::singleShot(0, this, [this, keys, visible]() { emit overlayVisibilityRequested(keys, visible); });
}

void SessionDataTree::setOverlays(const visivo::overlays::OverlayTreeView &view)
{
    QScopedValueRollback<bool> updating(m_updatingOverlays, true);
    QScopedValueRollback<bool> passive(m_selectingProgrammatically, true);

    QStandardItem *node = overlaysNode(/*createIfMissing=*/!view.isEmpty());
    if (view.isEmpty()) {
        if (node && node->parent())
            node->parent()->removeRow(node->row());
        m_overlaySignature.clear();
        updateHeightToContents();
        return;
    }
    if (!node)
        return;   // no dataset row to hang it under yet
    node->setText(view.title());
    int shown = 0;
    for (const auto &r : view.rows)
        shown += r.visible ? 1 : 0;
    node->setCheckState(shown == 0 ? Qt::Unchecked
                                   : shown == int(view.rows.size()) ? Qt::Checked
                                                                    : Qt::PartiallyChecked);

    const auto writeRow = [this](QStandardItem *it, const visivo::overlays::OverlayRow &row) {
        it->setText(row.text);
        it->setToolTip(row.tooltip);
        // The viewer's default cyan when it has none.
        it->setIcon(swatchIcon(row.colors.isEmpty() ? row.color : row.colors.join(u';')));
        it->setCheckState(row.visible ? Qt::Checked : Qt::Unchecked);
        it->setForeground(regionForeground(row.visible));
    };
    if (view.signature() != m_overlaySignature) {
        node->removeRows(0, node->rowCount());
        for (const auto &row : view.rows) {
            auto *it = new QStandardItem;
            it->setData(OverlayRowItem, kOverlayNodeRole);
            it->setData(row.key, kOverlayKeyRole);
            it->setEditable(false);
            it->setCheckable(true);
            writeRow(it, row);
            node->appendRow(it);
        }
        m_overlaySignature = view.signature();
    } else {
        for (int i = 0; i < int(view.rows.size()) && i < node->rowCount(); ++i)
            if (QStandardItem *it = node->child(i))
                writeRow(it, view.rows[std::size_t(i)]);
    }
    updateHeightToContents();
}

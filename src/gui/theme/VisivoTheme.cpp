#include "VisivoTheme.h"
#include "app/DatasetName.h"
#include "app/ToolTipText.h"

#include <QApplication>
#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPalette>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QStyleFactory>
#include <QSvgRenderer>
#include <QPainter>
#include <QPointer>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

using namespace Qt::StringLiterals;

namespace VisivoTheme {

// ── Theme mode (set by applyDarkTo / applyLightTo, read by inline accessors) ─
namespace {
Mode g_mode = Mode::Dark;
}

void setMode(Mode m) { g_mode = m; }
Mode currentMode()   { return g_mode; }

// ── Font loading ──────────────────────────────────────────────────────────────

bool loadBundledFonts()
{
    bool ok = true;

    const struct { const char *path; const char *label; } kFonts[] = {
        { ":/fonts/Lato-Light.ttf",   "Lato Light"   },
        { ":/fonts/Lato-Regular.ttf", "Lato Regular" },
        { ":/fonts/Lato-Bold.ttf",    "Lato Bold"    },
        { ":/fonts/Lato-Black.ttf",   "Lato Black"   },
    };

    for (const auto &f : kFonts) {
        const int id = QFontDatabase::addApplicationFont(QLatin1StringView(f.path));
        if (id < 0) {
            qWarning("[VisivoTheme] failed to load bundled font: %s", f.label);
            ok = false;
        }
    }

    return ok;
}

// ── Combo popup: items that cannot be chosen ──────────────────────────────────

namespace {

// Paints through the popup's own delegate (so its row height, padding and
// selection colours stay those of the other combo boxes) at a low opacity for
// an item that is not enabled.
class DimDisabledDelegate : public QStyledItemDelegate
{
public:
    DimDisabledDelegate(QAbstractItemDelegate *inner, QObject *parent)
        : QStyledItemDelegate(parent), m_inner(inner)
    {
    }
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        if (!m_inner) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        const bool off = !(index.flags() & Qt::ItemIsEnabled);
        if (off) {
            painter->save();
            painter->setOpacity(painter->opacity() * 0.4);
        }
        m_inner->paint(painter, option, index);
        if (off)
            painter->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return m_inner ? m_inner->sizeHint(option, index)
                       : QStyledItemDelegate::sizeHint(option, index);
    }

    QAbstractItemDelegate *inner() const { return m_inner; }

private:
    // The combo box owns its delegate and may replace it (a style change does).
    QPointer<QAbstractItemDelegate> m_inner;
};

void wrapComboPopup(QComboBox *combo)
{
    if (!combo || !combo->view() || !combo->view()->itemDelegate())
        return;
    if (dynamic_cast<DimDisabledDelegate *>(combo->view()->itemDelegate()))
        return;   // already wrapped
    // Not QComboBox::setItemDelegate: it deletes the delegate it replaces.
    combo->view()->setItemDelegate(
            new DimDisabledDelegate(combo->view()->itemDelegate(), combo->view()));
}

void unwrapComboPopup(QComboBox *combo)
{
    if (!combo || !combo->view())
        return;
    if (auto *wrapper = dynamic_cast<DimDisabledDelegate *>(combo->view()->itemDelegate())) {
        combo->view()->setItemDelegate(wrapper->inner());
        wrapper->deleteLater();
    }
}

class DimComboFilter : public QObject
{
public:
    explicit DimComboFilter(QComboBox *combo) : QObject(combo), m_combo(combo) {}
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_combo && event->type() == QEvent::StyleChange) {
            unwrapComboPopup(m_combo);
            QPointer<QComboBox> combo = m_combo;
            QTimer::singleShot(0, m_combo, [combo]() { wrapComboPopup(combo); });
        }
        return false;
    }

private:
    QPointer<QComboBox> m_combo;
};

} // namespace

void dimDisabledComboItems(QComboBox *combo)
{
    wrapComboPopup(combo);
    // Qt swaps the popup's built-in delegate when the style changes between a
    // menu-style and a list-style popup (SH_ComboBox_Popup), and only does so
    // while the built-in one is in place. So on a style change the wrapper is
    // taken off before the combo handles the event (a filter runs first) and
    // put on again once Qt has chosen.
    if (combo && !combo->findChild<QObject *>(u"dimDisabledFilter"_s, Qt::FindDirectChildrenOnly)) {
        auto *filter = new DimComboFilter(combo);
        filter->setObjectName(u"dimDisabledFilter"_s);
        combo->installEventFilter(filter);
    }
}

namespace {

// Puts the picked choice into the box's tooltip just before it is shown, so a
// choice picked in silence (a blocked signal) is still the text that is read.
class CurrentTextTipFilter : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            if (auto *box = qobject_cast<QComboBox *>(watched))
                box->setToolTip(visivo::wrappedToolTip(box->currentText()));
        }
        return false;
    }
};

}   // namespace

void showFullTextOnHover(QComboBox *combo)
{
    if (!combo)
        return;
    const QPointer<QComboBox> box(combo);
    const auto tipTheLines = [box]() {
        if (!box)
            return;
        for (int i = 0; i < box->count(); ++i)
            if (!box->itemData(i, Qt::ToolTipRole).isValid())
                box->setItemData(i, visivo::wrappedToolTip(box->itemText(i)), Qt::ToolTipRole);
    };
    tipTheLines();
    // A rebuilt list (clear, then addItem) gives its lines no tooltip yet.
    QObject::connect(combo->model(), &QAbstractItemModel::rowsInserted, combo, tipTheLines);
    combo->installEventFilter(new CurrentTextTipFilter(combo));
}

// ── Component factories ───────────────────────────────────────────────────────

QLabel *makeSectionLabel(const QString &text, QWidget *parent)
{
    auto *lbl = new QLabel(text.toUpper(), parent);
    lbl->setStyleSheet(
            QStringLiteral(
                    "QLabel {"
                    "  color: %1;"
                    "  font-family: %2;"
                    "  font-size: 10px;"
                    "  font-weight: 700;"
                    "  letter-spacing: 0.18em;"
                    "  background-color: transparent;"
                    "}")
                    .arg(QLatin1StringView(kOnSurfaceVariant()),
                         QLatin1StringView(kBrandFamily)));
    return lbl;
}

QFrame *makeCard(QWidget *parent, bool elevated)
{
    auto *card = new QFrame(parent);
    // Scope the border + background via object-name selector so the rule
    // applies ONLY to this QFrame and not to any QFrame-derived child
    // (QLabel inherits QFrame; without the # selector every label inside
    // the card would inherit the border, producing the boxed-in look the
    // user spotted in the Data Hub).
    const QString name = QStringLiteral("themeCard%1").arg(quintptr(card), 0, 16);
    card->setObjectName(name);
    const QLatin1StringView bg(elevated ? kSurfaceContainerHighest() : kSurfaceContainerHigh());
    card->setStyleSheet(
            QStringLiteral(
                    "QFrame#%1 {"
                    "  background-color: %2;"
                    "  border-radius: 8px;"
                    "  border: 1px solid %3;"
                    "}")
                    .arg(name, bg, QLatin1StringView(kOutline())));
    return card;
}

QLabel *makeBadge(const QString &text, BadgeKind kind, QWidget *parent)
{
    auto *lbl = new QLabel(text, parent);
    QLatin1StringView bg, fg;
    switch (kind) {
    case BadgeKind::Success:
        bg = QLatin1StringView(kTertiaryContainer());
        fg = QLatin1StringView(kOnTertiaryFixed());
        break;
    case BadgeKind::Error:
        bg = QLatin1StringView(kErrorContainer());
        fg = QLatin1StringView(kOnErrorContainer());
        break;
    case BadgeKind::Warning:
        bg = QLatin1StringView(kWarningContainer());
        fg = QLatin1StringView(kOnWarningContainer());
        break;
    default:
        bg = QLatin1StringView(kSurfaceContainerHighest());
        fg = QLatin1StringView(kOnSurfaceVariant());
        break;
    }
    lbl->setStyleSheet(
            QStringLiteral(
                    "QLabel {"
                    "  background-color: %1;"
                    "  color: %2;"
                    "  font-family: %3;"
                    "  font-size: 10px;"
                    "  font-weight: 700;"
                    "  letter-spacing: 0.12em;"
                    "  padding: 3px 10px;"
                    "  border-radius: 10px;"
                    "  border: none;"
                    "}")
                    .arg(bg, fg, QLatin1StringView(kBrandFamily)));
    return lbl;
}

QPushButton *makePrimaryButton(const QString &text, QWidget *parent)
{
    auto *btn = new QPushButton(text, parent);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setStyleSheet(
            QStringLiteral(
                    "QPushButton {"
                    "  background-color: %1;"
                    "  color: %2;"
                    "  font-family: %3;"
                    "  font-size: 13px;"
                    "  font-weight: 700;"
                    "  padding: 10px 24px;"
                    "  border-radius: 6px;"
                    "  border: none;"
                    "}"
                    "QPushButton:hover {"
                    "  background-color: %4;"
                    "}"
                    "QPushButton:pressed {"
                    "  background-color: %5;"
                    "}"
                    "QPushButton:disabled {"
                    "  background-color: rgba(4, 138, 191, 0.25);"
                    "  color: rgba(255,255,255, 0.45);"
                    "}")
                    .arg(QLatin1StringView(kPrimary()),
                         QLatin1StringView(kOnPrimary()),
                         QLatin1StringView(kBrandFamily),
                         QLatin1StringView(kPrimaryDim()),
                         QLatin1StringView(kPrimaryFixed())));
    return btn;
}

QPushButton *makeSecondaryButton(const QString &text, QWidget *parent)
{
    auto *btn = new QPushButton(text, parent);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setStyleSheet(
            QStringLiteral(
                    "QPushButton {"
                    "  background-color: %1;"
                    "  color: %2;"
                    "  font-family: %3;"
                    "  font-size: 12px;"
                    "  font-weight: 600;"
                    "  padding: 8px 18px;"
                    "  border-radius: 6px;"
                    "  border: 1px solid rgba(4, 138, 191, 0.38);"
                    "}"
                    "QPushButton:hover {"
                    "  background-color: %4;"
                    "  border-color: %5;"
                    "  color: %2;"
                    "}"
                    "QPushButton:pressed {"
                    "  background-color: %6;"
                    "}"
                    // Without this a disabled secondary button kept the brand
                    // colour and border, and read exactly like an enabled one
                    // (gui test of the SoFiA-2 dialog's Cancel run).
                    "QPushButton:disabled {"
                    "  background-color: %7;"
                    "  color: %8;"
                    "  border-color: %9;"
                    "}")
                    .arg(QLatin1StringView(kSurfaceContainerHigh()),
                         QLatin1StringView(kPrimary()),
                         QLatin1StringView(kBrandFamily),
                         QLatin1StringView(kSurfaceContainerHighest()),
                         QLatin1StringView(kPrimary()),
                         QLatin1StringView(kSurfaceBright()),
                         QLatin1StringView(kSurfaceContainerLow()),
                         QLatin1StringView(kOutline()),
                         QLatin1StringView(kOutlineVariant())));
    return btn;
}

// ── Stylesheet helpers (theme-aware) ──────────────────────────────────────────

QString sidebarHeaderStyleSheet()
{
    return QStringLiteral(
                   "QLabel {"
                   "  color: %1;"
                   "  font-size: 10px;"
                   "  font-weight: 600;"
                   "  padding-bottom: 4px;"
                   "  border-bottom: 1px solid rgba(4, 138, 191, 0.20);"
                   "}")
            .arg(QLatin1StringView(kOnSurfaceVariant()));
}

QString sidebarSubHeaderStyleSheet()
{
    return QStringLiteral("QLabel { color: %1; font-size: 9px; font-weight: 600; }")
            .arg(QLatin1StringView(kOnSurfaceVariant()));
}

QString sidebarCardStyleSheet()
{
    // Idle card tint must read on the surrounding surface in either theme.
    const QLatin1StringView tint = isDark()
            ? "rgba(255, 255, 255, 0.03)"_L1
            : "rgba(0, 0, 0, 0.03)"_L1;
    // The QFrame/QGroupBox rule applies to the styled widget AND every
    // QFrame-derived descendant (QLabel inherits QFrame). Without an
    // explicit counter-rule, every child label inherits the 1-px border —
    // visible as boxed-in section headers ("RENDERING MODE", "COLOR MAP", …)
    // in viewer sidebars. Neutralise borders + tinted backgrounds on
    // labels and tool buttons so only the outer card frame keeps the
    // border and the inner controls render flat.
    return QStringLiteral(
                   "QFrame, QGroupBox {"
                   "  background-color: %1;"
                   "  border: 1px solid rgba(4, 138, 191, 0.14);"
                   "  border-radius: 6px;"
                   "}"
                   "QLabel {"
                   "  background: transparent;"
                   "  border: none;"
                   "  border-radius: 0;"
                   "}"
                   "QToolButton {"
                   "  background: transparent;"
                   "  border: 1px solid transparent;"
                   "}")
            .arg(tint);
}

QString infoKeyStyleSheet()
{
    return QStringLiteral("QLabel { color: %1; font-size: 10px; }")
            .arg(QLatin1StringView(kOnSurfaceVariant()));
}

QString infoValueStyleSheet()
{
    return QStringLiteral(
                   "QLabel { color: %1; font-size: 10px; font-family: monospace; }")
            .arg(QLatin1StringView(kOnSurface()));
}

QString sidebarToolButtonStyleSheet()
{
    // Brand-blue alpha overlays for hover/checked — readable on either theme.
    return QStringLiteral(
            "QToolButton { text-align: left; padding: 4px 8px; border-radius: 4px;"
            "              border: 1px solid transparent; }"
            "QToolButton:hover { background-color: rgba(4,138,191,0.12);"
            "                    border: 1px solid rgba(4,138,191,0.25); }"
            "QToolButton:checked { background-color: rgba(4,138,191,0.20);"
            "                      border: 1px solid rgba(4,138,191,0.40); }"
            // A disabled button has to LOOK disabled. Measured before adding
            // this: the mean luminance of an enabled and a disabled button under
            // this sheet was identical to 0.1, so a tool correctly greyed out in
            // the Tools menu appeared perfectly normal in the sidebars built
            // from the same QAction. The application stylesheet gives
            // QToolButton an explicit colour, and an explicit colour applies in
            // every state until a more specific rule says otherwise — the menu
            // escaped because that sheet does carry a QMenu::item:disabled rule
            // and this one carried no equivalent.
            "QToolButton:disabled { color: %1;"
            // Background and border reset too, not just the text. A checkable
            // tool can be disabled while still checked, and the :checked fill
            // would otherwise keep it looking armed.
            "                       background-color: transparent;"
            "                       border: 1px solid transparent; }"
            // And it must not light up under the pointer — hover feedback on
            // something that cannot be pressed says the opposite.
            "QToolButton:disabled:hover { background-color: transparent;"
            "                             border: 1px solid transparent; }")
            .arg(QLatin1StringView(kSecondary()));
}

namespace {

// Helpers used by makeViewerToolbar — kept local to this TU.

QToolButton *makeToolbarButton(const QString &text, bool primary, QWidget *parent)
{
    auto *btn = new QToolButton(parent);
    btn->setText(text);
    btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    btn->setCursor(Qt::PointingHandCursor);
    const QLatin1StringView bg(primary ? kSurfaceContainerHighest() : kSurfaceContainerHigh());
    const QLatin1StringView fg(primary ? kPrimary() : kOnSurface());
    btn->setStyleSheet(
            QStringLiteral(
                    "QToolButton {"
                    "  background-color: %1;"
                    "  color: %2;"
                    "  border: 1px solid %3;"
                    "  border-radius: 6px;"
                    "  padding: 4px 12px;"
                    "  font-size: 11px;"
                    "  font-weight: 600;"
                    "}"
                    "QToolButton:hover {"
                    "  border-color: %4;"
                    "}")
                    .arg(bg, fg,
                         QLatin1StringView(kOutline()),
                         QLatin1StringView(kPrimary())));
    return btn;
}

QLabel *makeTagChip(const QString &text, bool accent, QWidget *parent)
{
    auto *lbl = new QLabel(text, parent);
    const QLatin1StringView bg = accent
            ? QLatin1StringView(kSurfaceContainerHigh())
            : QLatin1StringView(kSurfaceContainerLow());
    const QLatin1StringView fg = accent
            ? QLatin1StringView(kPrimary())
            : QLatin1StringView(kOnSurfaceVariant());
    lbl->setStyleSheet(
            QStringLiteral(
                    "QLabel {"
                    "  background-color: %1; color: %2;"
                    "  font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"
                    "  font-size: 10px; font-weight: 600;"
                    "  padding: 3px 8px; border-radius: 4px;"
                    "  border: 1px solid %3;"
                    "}")
                    .arg(bg, fg, QLatin1StringView(kOutline())));
    return lbl;
}

// Same visual as makeTagChip but as a clickable QToolButton so callers can
// connect QAbstractButton::clicked. Used for the primary "CUBE · …" tag in
// the viewer toolbar that opens the FITS header dialog on click.
QToolButton *makeTagButton(const QString &text, bool accent, QWidget *parent)
{
    auto *btn = new QToolButton(parent);
    btn->setText(text);
    btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    btn->setCursor(Qt::PointingHandCursor);
    const QLatin1StringView bg = accent
            ? QLatin1StringView(kSurfaceContainerHigh())
            : QLatin1StringView(kSurfaceContainerLow());
    const QLatin1StringView fg = accent
            ? QLatin1StringView(kPrimary())
            : QLatin1StringView(kOnSurfaceVariant());
    btn->setStyleSheet(
            QStringLiteral(
                    "QToolButton {"
                    "  background-color: %1; color: %2;"
                    "  font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"
                    "  font-size: 10px; font-weight: 600;"
                    "  padding: 3px 8px; border-radius: 4px;"
                    "  border: 1px solid %3;"
                    "}"
                    "QToolButton:hover {"
                    "  border-color: %2;"
                    "}")
                    .arg(bg, fg, QLatin1StringView(kOutline())));
    return btn;
}

} // namespace

QPixmap renderThemeIcon(const QString &resourcePath, int size,
                        const QColor *colorOverride, double dpr)
{
    // Load the SVG text from the Qt resource bundle, swap `currentColor`
    // tokens for the active theme's hex, then render via QSvgRenderer. We
    // do the substitution at the byte-array level — QSvgRenderer doesn't
    // resolve `currentColor` itself, and adding a separate stylesheet to
    // the SVG's CSS scope is brittle across versions.
    QFile f(resourcePath);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QByteArray svg = f.readAll();

    const QColor color = colorOverride && colorOverride->isValid()
            ? *colorOverride
            : QColor(QString::fromLatin1(kOnSurfaceVariant()));
    const QByteArray hex = color.name(QColor::HexRgb).toLatin1();
    svg.replace("currentColor", hex);

    QSvgRenderer renderer(svg);
    if (!renderer.isValid()) return {};

    // DPR-correct: back the pixmap with size×dpr physical pixels and tag it, so it
    // stays crisp on a retina panel while still measuring `size` logical px (§3.0c).
    const double d = dpr > 0. ? dpr : 1.;
    QPixmap pm(static_cast<int>(std::lround(size * d)), static_cast<int>(std::lround(size * d)));
    pm.setDevicePixelRatio(d);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&p, QRectF(0, 0, size, size));
    return pm;
}

QLabel *makeBreadcrumbTag(const QString &text, QWidget *parent)
{
    auto *lbl = new QLabel(text, parent);
    lbl->setStyleSheet(
            QStringLiteral(
                    "QLabel {"
                    "  background-color: %1;"
                    "  color: %2;"
                    "  font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"
                    "  font-size: 10px; font-weight: 600;"
                    "  padding: 3px 8px; border-radius: 4px;"
                    "  border: 1px solid %3;"
                    "}")
                    .arg(QLatin1StringView(kSurfaceContainerLow()),
                         QLatin1StringView(kOnSurfaceVariant()),
                         QLatin1StringView(kOutline())));
    return lbl;
}

namespace {

// A compact square glyph button (▼ switcher, ◐ theme toggle) matching the
// toolbar's neutral chrome.
QToolButton *makeGlyphButton(const QString &glyph, QWidget *parent)
{
    auto *btn = new QToolButton(parent);
    btn->setText(glyph);
    btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setStyleSheet(
            QStringLiteral(
                    "QToolButton {"
                    "  background-color: %1; color: %2;"
                    "  border: 1px solid %3; border-radius: 6px;"
                    "  padding: 3px 7px; font-size: 11px; font-weight: 600;"
                    "}"
                    "QToolButton:hover { border-color: %4; color: %4; }"
                    "QToolButton:checked { border-color: %4; color: %4; }"
                    "QToolButton::menu-indicator { image: none; width: 0; }")
                    .arg(QLatin1StringView(kSurfaceContainerHigh()),
                         QLatin1StringView(kOnSurfaceVariant()),
                         QLatin1StringView(kOutline()),
                         QLatin1StringView(kPrimary())));
    return btn;
}

} // namespace

QString wrappingToolTip(const QString &text)
{
    return visivo::wrappedToolTip(text);
}

QWidget *makeViewerToolbar(const ViewerToolbarSpec &spec,
                           ViewerToolbarWidgets *out,
                           QWidget *parent)
{
    auto *bar = new QFrame(parent);
    bar->setObjectName(QStringLiteral("viewerToolbar"));
    bar->setStyleSheet(
            QStringLiteral(
                    "QFrame#viewerToolbar {"
                    "  background-color: %1;"
                    "  border: 1px solid %2;"
                    "  border-radius: 8px;"
                    "}"
                    "QFrame#viewerToolbar QLabel { background: transparent; }")
                    .arg(QLatin1StringView(kSurfaceContainerLow()),
                         QLatin1StringView(kOutline())));

    auto *hbox = new QHBoxLayout(bar);
    hbox->setContentsMargins(10, 6, 10, 6);
    hbox->setSpacing(8);

    // ── VisIVO app mark: the brand logo + divider ───────────────────────
    //
    // The same mark the Data Hub and the startup dialog show, so the app is
    // identified one way throughout rather than by an accent square and a
    // typeset word here and the logo everywhere else. 18 px keeps it inside the
    // bar's 6 px vertical margins without enlarging the row.
    {
        if (auto *logo = createVisivoLogoLabel(18, bar))
            hbox->addWidget(logo, 0, Qt::AlignVCenter);
        auto *divider = new QFrame(bar);
        divider->setFrameShape(QFrame::VLine);
        divider->setFixedWidth(1);
        divider->setStyleSheet(QStringLiteral("color: %1; background: %1; border: none;")
                                       .arg(QLatin1StringView(kOutline())));
        hbox->addWidget(divider);
    }

    // ── Path-pill: home glyph + dim parent path + bright file name ───────────
    auto *pill = new QFrame(bar);
    pill->setObjectName(QStringLiteral("viewerPathPill"));
    pill->setStyleSheet(
            QStringLiteral(
                    "QFrame#viewerPathPill {"
                    "  background-color: %1;"
                    "  border: 1px solid %2;"
                    "  border-radius: 6px;"
                    "}"
                    "QFrame#viewerPathPill QLabel { background: transparent; }")
                    .arg(QLatin1StringView(kSurfaceContainerHigh()),
                         QLatin1StringView(kOutline())));
    auto *pillLayout = new QHBoxLayout(pill);
    pillLayout->setContentsMargins(10, 4, 10, 4);
    pillLayout->setSpacing(8);

    auto *icon = new QLabel(QStringLiteral("⌂"), pill);
    icon->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;")
                    .arg(QLatin1StringView(kPrimary())));
    pillLayout->addWidget(icon);

    // Split file path: dim directory + bright filename (Layout B aesthetic).
    // A field of a VBT volume: its file's folder, and "volume · field".
    const QFileInfo fi(visivo::datasetFilePath(spec.filePath));
    // A name given, or a copy another application sent (staged under a hashed
    // name): the name alone, the path in the tooltip.
    const bool named = !spec.displayName.trimmed().isEmpty()
            || visivo::isReceivedCopy(spec.filePath);
    const QString dirText = spec.filePath.isEmpty() || named
            ? QString()
            : (fi.absolutePath().endsWith(QLatin1Char('/'))
                       ? fi.absolutePath()
                       : fi.absolutePath() + QLatin1Char('/'));
    const QString fileText = spec.displayName.trimmed().isEmpty()
            ? visivo::datasetDisplayName(spec.filePath)
            : spec.displayName.trimmed();

    if (!dirText.isEmpty()) {
        // Long paths are elided in the middle, and the label is given a hard
        // maximum width. A file opened from a deep working directory used to
        // push the search field and the backend chip off the right-hand edge of
        // the window — the bar has a fixed set of controls and the path is the
        // only part of it that can be any length.
        //
        // Elision is by WIDTH, not by counting characters: a path of three
        // components can still be 300 characters wide, and cutting on
        // separators mangles a Windows root ("C:/…") or a UNC prefix. Qt's own
        // elision leaves whatever fits and puts the ellipsis in the middle,
        // whatever the separators are.
        constexpr int kMaxPathWidth = 340;
        auto *dir = new QLabel(pill);
        dir->setMaximumWidth(kMaxPathWidth);
        dir->setToolTip(wrappingToolTip(spec.filePath));
        dir->setStyleSheet(
                QStringLiteral(
                        "color: %1; font-family: 'JetBrains Mono', 'SF Mono', monospace; "
                        "font-size: 11px;")
                        .arg(QLatin1StringView(kOnSurfaceVariant())));
        dir->setTextInteractionFlags(Qt::TextSelectableByMouse);
        // Elided with the label's OWN metrics, and only after the stylesheet
        // has been applied and polished: the font that ends up in use is
        // whichever of the CSS family list this machine actually has, and
        // measuring a font constructed by name here would elide against a
        // different one — cutting the path early on a machine without
        // JetBrains Mono, or overshooting the width on one with it.
        dir->ensurePolished();
        dir->setText(dir->fontMetrics().elidedText(dirText, Qt::ElideMiddle, kMaxPathWidth));
        pillLayout->addWidget(dir);
    }

    auto *file = new QLabel(fileText.isEmpty() ? spec.filePath : fileText, pill);
    file->setStyleSheet(
            QStringLiteral(
                    "color: %1; font-family: 'JetBrains Mono', 'SF Mono', monospace; "
                    "font-size: 11px; font-weight: 600;")
                    .arg(QLatin1StringView(kOnSurface())));
    file->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (named)
        file->setToolTip(wrappingToolTip(spec.filePath));
    pillLayout->addWidget(file);

    hbox->addWidget(pill);

    // ── Dataset switcher (▼): opens a recent-datasets menu ───────────────────
    auto *switchBtn = makeGlyphButton(QStringLiteral("▼"), bar);
    switchBtn->setToolTip(QStringLiteral("Switch dataset"));
    switchBtn->setPopupMode(QToolButton::InstantPopup);
    hbox->addWidget(switchBtn);
    if (out) out->datasetSwitch = switchBtn;

    // ── Tag chips (primary cyan-tinted clickable, secondary neutral) ─────────
    if (!spec.primaryTag.isEmpty()) {
        auto *primaryBtn = makeTagButton(spec.primaryTag, /*accent=*/true, bar);
        primaryBtn->setToolTip(QStringLiteral("Show FITS header"));
        hbox->addWidget(primaryBtn);
        if (out) out->primaryTag = primaryBtn;
    }
    if (!spec.secondaryTag.isEmpty())
        hbox->addWidget(makeTagChip(spec.secondaryTag, /*accent=*/false, bar));

    hbox->addStretch(1);

    // ── Centred search field: opens the ⌘K command palette ───────────────────
    // Rendered as a button styled like a search input with a trailing key-cap.
    {
        auto *search = new QToolButton(bar);
        search->setCursor(Qt::PointingHandCursor);
        search->setText(QStringLiteral("⌕   Search datasets, tools, products…        ⌘K"));
        search->setToolButtonStyle(Qt::ToolButtonTextOnly);
        search->setFixedWidth(420);
        search->setStyleSheet(
                QStringLiteral(
                        "QToolButton {"
                        "  text-align: left; background-color: %1; color: %2;"
                        "  border: 1px solid %3; border-radius: 7px;"
                        "  padding: 5px 12px; font-size: 12px;"
                        "}"
                        "QToolButton:hover { border-color: %4; }")
                        .arg(QLatin1StringView(kSurfaceContainerHigh()),
                             QLatin1StringView(kOnSurfaceVariant()),
                             QLatin1StringView(kOutline()),
                             QLatin1StringView(kPrimary())));
        hbox->addWidget(search);
        // Reuse the "command" slot so WorkspaceChrome wires it to openCommandPalette.
        if (out) out->command = search;
    }

    hbox->addStretch(1);

    // ── Live remote/health chip ("● host · N running") ───────────────────────
    auto *remoteChip = makeTagChip(QStringLiteral("remote"), /*accent=*/false, bar);
    remoteChip->setToolTip(QStringLiteral("Backend host and running-task count"));
    hbox->addWidget(remoteChip);
    if (out) out->remoteChip = remoteChip;

    // ── Colour map panel toggle ──────────────────────────────────────────────
    // Next to the panel toggles of the window (View menu); the window gives it
    // its action once the panel exists. Checkable: lit while the panel is up.
    if (spec.colourMapToggle) {
        auto *cmap = makeGlyphButton(QStringLiteral("Colour map"), bar);
        cmap->setObjectName(QStringLiteral("colourMapToggle"));
        cmap->setCheckable(true);
        cmap->setToolTip(QStringLiteral("Show the colour map editor as a panel under the view"));
        hbox->addWidget(cmap);
        if (out) out->colourMap = cmap;
    }

    // ── Theme toggle (◐) ─────────────────────────────────────────────────────
    // No dark/light toggle here. Flipping the theme at run time only restyles
    // the widgets that subscribe to ThemeManager::themeChanged; the many that
    // bake theme tokens into their stylesheet at construction keep the old
    // palette, so the window ended up half in one theme and half in the other.
    // The choice lives in Settings → Theme, which takes effect on restart.

    return bar;
}

// ── Dark QSS ──────────────────────────────────────────────────────────────────

QString darkStyleSheet()
{
    // Lato is the VisIVO brand typeface. It is bundled and registered in
    // loadBundledFonts() before this stylesheet is applied, so the font-family
    // reference here will resolve to the bundled copy on all platforms.
    return QStringLiteral(
            // ── Base ──────────────────────────────────────────────────────
            "QWidget {"
            "  background-color: #090F14;"
            "  color: #F1F4F6;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 13px;"
            "  selection-background-color: rgba(4, 138, 191, 0.30);"
            "  selection-color: #F1F4F6;"
            "}"

            // ── Main window / dialog shells ────────────────────────────────
            "QMainWindow, QDialog {"
            "  background-color: #090F14;"
            "}"
            "QMainWindow::separator {"
            "  width: 1px; height: 1px;"
            "  background-color: rgba(4, 138, 191, 0.20);"
            "}"

            // ── Status bar ─────────────────────────────────────────────────
            "QStatusBar {"
            "  background-color: #11181F;"
            "  color: #9FA6AC;"
            "  font-size: 11px;"
            "  border-top: 1px solid rgba(4, 138, 191, 0.25);"
            "}"

            // ── Menu bar ───────────────────────────────────────────────────
            // Uses the VisIVO corporate navy — consistent with brand imagery.
            "QMenuBar {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 13px;"
            "  font-weight: 500;"
            "  padding: 2px 4px;"
            "  border-bottom: 1px solid rgba(4, 138, 191, 0.22);"
            "  spacing: 2px;"
            "}"
            "QMenuBar::item {"
            "  padding: 6px 12px;"
            "  border-radius: 4px;"
            "  background-color: transparent;"
            "}"
            "QMenuBar::item:selected {"
            "  background-color: #11181F;"
            "  color: #048ABF;"
            "}"
            "QMenuBar::item:pressed {"
            "  background-color: #192229;"
            "  color: #048ABF;"
            "}"

            // ── Drop-down menus ────────────────────────────────────────────
            "QMenu {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  border: 1px solid rgba(4, 138, 191, 0.28);"
            "  border-radius: 6px;"
            "  padding: 4px;"
            "}"
            "QMenu::item {"
            "  padding: 8px 28px 8px 16px;"
            "  border-radius: 4px;"
            "}"
            "QMenu::item:selected {"
            "  background-color: #192229;"
            "  color: #048ABF;"
            "}"
            "QMenu::item:disabled {"
            "  color: rgba(138, 184, 204, 0.4);"
            "}"
            "QMenu::separator {"
            "  height: 1px;"
            "  background-color: rgba(4, 138, 191, 0.20);"
            "  margin: 4px 8px;"
            "}"
            // Submenu arrow. Qt draws the default indicator scaled to the item
            // rect, and this sheet's 8 px vertical item padding makes that rect
            // tall — so a "Show in ▸" arrow came out as a large chevron next to
            // 12 px text. An explicit image with an explicit size caps it; the
            // tree's square-viewBox chevron is reused (see its own note on why a
            // square box is what keeps a QSS image from growing to fill).
            "QMenu::right-arrow {"
            "  image: url(:/icons/tree_chevron_right.svg);"
            "  width: 9px;"
            "  height: 9px;"
            "  subcontrol-position: right center;"
            "  subcontrol-origin: padding;"
            "  right: 10px;"
            "}"

            // ── Toolbar ────────────────────────────────────────────────────
            "QToolBar {"
            "  background-color: #11181F;"
            "  border-bottom: 1px solid rgba(4, 138, 191, 0.22);"
            "  spacing: 4px;"
            "  padding: 3px 6px;"
            "}"
            "QToolBar::separator {"
            "  width: 1px;"
            "  background-color: rgba(4, 138, 191, 0.22);"
            "  margin: 4px 2px;"
            "}"
            "QToolButton {"
            "  background-color: transparent;"
            "  color: #F1F4F6;"
            "  padding: 5px 8px;"
            "  border-radius: 4px;"
            "  border: none;"
            "}"
            "QToolButton:hover {"
            "  background-color: #11181F;"
            "  color: #048ABF;"
            "}"
            "QToolButton:pressed, QToolButton:checked {"
            "  background-color: #192229;"
            "  color: #048ABF;"
            "}"

            // ── Tab widget ─────────────────────────────────────────────────
            "QTabWidget::pane {"
            "  border: none;"
            "  background-color: #090F14;"
            "}"
            "QTabBar {"
            "  background-color: #11181F;"
            "  qproperty-drawBase: 0;"
            "}"
            "QTabBar::tab {"
            "  background-color: transparent;"
            "  color: #9FA6AC;"
            "  padding: 9px 22px;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 13px;"
            "  font-weight: 500;"
            "  border: none;"
            "  border-bottom: 2px solid transparent;"
            "  margin-right: 2px;"
            "}"
            "QTabBar::tab:selected {"
            "  color: #048ABF;"
            "  border-bottom: 2px solid #048ABF;"
            "}"
            "QTabBar::tab:hover:!selected {"
            "  color: #F1F4F6;"
            "  background-color: rgba(18, 51, 79, 0.6);"
            "}"

            // ── Dock widget ────────────────────────────────────────────────
            // Title uses Lato uppercase tracked — consistent with brand section labels.
            "QDockWidget {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  border: none;"
            // The platform draws these two in a dark grey that vanishes on the
            // dark title bar (and url(none) removed them altogether, #634).
            "  titlebar-close-icon: url(:/icons/dock_close.svg);"
            "  titlebar-normal-icon: url(:/icons/dock_float.svg);"
            "}"
            "QDockWidget::title {"
            "  background-color: #11181F;"
            "  color: #9FA6AC;"
            "  padding: 8px 14px;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 10px;"
            "  font-weight: 700;"
            "  letter-spacing: 0.18em;"
            "  border-bottom: 1px solid rgba(4, 138, 191, 0.18);"
            "}"
            "QDockWidget::close-button, QDockWidget::float-button {"
            "  background-color: transparent;"
            "  border: none;"
            "  border-radius: 3px;"
            "  padding: 2px;"
            "}"
            "QDockWidget::close-button:hover, QDockWidget::float-button:hover {"
            "  background-color: #192229;"
            "}"

            // ── Push button (default ghost style) ─────────────────────────
            "QPushButton {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 13px;"
            "  font-weight: 500;"
            "  padding: 8px 16px;"
            "  border-radius: 6px;"
            "  border: 1px solid rgba(4, 138, 191, 0.28);"
            "  outline: none;"
            "}"
            "QPushButton:hover {"
            "  background-color: #192229;"
            "  color: #048ABF;"
            "  border-color: rgba(4, 138, 191, 0.55);"
            "}"
            "QPushButton:pressed {"
            "  background-color: #242E37;"
            "  color: #048ABF;"
            "}"
            "QPushButton:disabled {"
            "  background-color: #11181F;"
            "  color: rgba(230, 244, 249, 0.30);"
            "  border-color: rgba(4, 138, 191, 0.12);"
            "}"
            "QPushButton:flat {"
            "  background-color: transparent;"
            "  border: none;"
            "  color: #048ABF;"
            "}"
            "QPushButton:flat:hover {"
            "  background-color: rgba(18, 51, 79, 0.8);"
            "}"

            // ── Group box ──────────────────────────────────────────────────
            "QGroupBox {"
            "  background-color: #11181F;"
            "  border: 1px solid rgba(4, 138, 191, 0.18);"
            "  border-radius: 8px;"
            "  margin-top: 18px;"
            "  padding-top: 6px;"
            "  color: #9FA6AC;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 10px;"
            "  font-weight: 700;"
            "  letter-spacing: 0.18em;"
            "}"
            "QGroupBox::title {"
            "  subcontrol-origin: margin;"
            "  subcontrol-position: top left;"
            "  padding: 0 8px;"
            "  left: 12px;"
            "  color: #9FA6AC;"
            "  font-size: 10px;"
            "  font-weight: 700;"
            "  letter-spacing: 0.18em;"
            "}"

            // ── Line edit / spin box ───────────────────────────────────────
            "QLineEdit, QDoubleSpinBox, QSpinBox, QTextEdit {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  border: 1px solid rgba(4, 138, 191, 0.32);"
            "  border-radius: 4px;"
            "  padding: 6px 10px;"
            "  font-size: 13px;"
            "  selection-background-color: rgba(4, 138, 191, 0.28);"
            "}"
            "QLineEdit:focus, QDoubleSpinBox:focus, QSpinBox:focus, QTextEdit:focus {"
            "  background-color: #11181F;"
            "  border-color: rgba(4, 138, 191, 0.55);"
            "}"
            "QDoubleSpinBox::up-button, QDoubleSpinBox::down-button,"
            "QSpinBox::up-button, QSpinBox::down-button {"
            "  background-color: #11181F;"
            "  border: none;"
            "  width: 18px;"
            "}"
            "QDoubleSpinBox::up-button:hover, QDoubleSpinBox::down-button:hover,"
            "QSpinBox::up-button:hover, QSpinBox::down-button:hover {"
            "  background-color: #192229;"
            "}"
            // The arrows: styling the buttons takes the style's own away.
            "QSpinBox::up-arrow, QDoubleSpinBox::up-arrow {"
            "  image: url(:/icons/chevron_up.svg);"
            "  width: 8px; height: 6px;"
            "}"
            "QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {"
            "  image: url(:/icons/chevron_down.svg);"
            "  width: 8px; height: 6px;"
            "}"

            // ── Combo box ──────────────────────────────────────────────────
            "QComboBox {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  border: 1px solid rgba(4, 138, 191, 0.32);"
            "  border-radius: 4px;"
            "  padding: 6px 10px;"
            "  font-size: 13px;"
            // A list that drops below the field, not the menu-style popup laid over it:
            // Qt sizes that one from the field's own padding, and a field with less
            // (the docks' 2 px) got a list too short for its rows, with scroll arrows and
            // its last choice blank (#740).
            "  combobox-popup: 0;"
            "}"
            "QComboBox:hover { border-color: rgba(4, 138, 191, 0.55); }"
            "QComboBox:focus { border-color: rgba(4, 138, 191, 0.70); }"
            "QComboBox::drop-down {"
            "  border: none;"
            "  width: 24px;"
            "  subcontrol-origin: padding;"
            "  subcontrol-position: center right;"
            "}"
            "QComboBox::down-arrow {"   // themed chevron, not the system arrow (§3.0c)
            "  image: url(:/icons/chevron_down.svg);"
            "  width: 10px; height: 7px;"
            "}"
            "QComboBox QAbstractItemView {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  border: 1px solid rgba(4, 138, 191, 0.32);"
            "  border-radius: 4px;"
            "  selection-background-color: #192229;"
            "  selection-color: #048ABF;"
            "  outline: none;"
            "  padding: 4px;"
            "}"

            // ── List / tree widget ─────────────────────────────────────────
            "QListWidget, QTreeWidget, QTreeView {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  border: none;"
            "  outline: none;"
            "}"
            "QListWidget::item, QTreeWidget::item {"
            "  padding: 8px 12px;"
            "  border-radius: 4px;"
            "}"
            "QListWidget::item:selected, QTreeWidget::item:selected {"
            "  background-color: #11181F;"
            "  color: #048ABF;"
            "}"
            "QListWidget::item:hover:!selected, QTreeWidget::item:hover:!selected {"
            "  background-color: rgba(18, 51, 79, 0.65);"
            "}"

            // Disclosure arrow for EVERY tree. Qt draws the platform
            // indicator in a near-black triangle, which is invisible on a
            // dark row: the catalogue table's band-merged groups looked like
            // rows with nothing to expand. SessionDataTree had already fixed
            // this in its own widget stylesheet, so the fix only reached that
            // one tree; it belongs here, where every QTreeView gets it.
            //
            // Qt draws a ::branch image at the SVG's intrinsic size and
            // ignores width/height on the sub-control, hence the dedicated
            // 9x6 tree_chevron pair rather than the heavier combo-box glyph.
            "QTreeView::branch:has-children:!has-siblings:closed,"
            "QTreeView::branch:closed:has-children:has-siblings {"
            "  image: url(:/icons/tree_chevron_right.svg);"
            "}"
            "QTreeView::branch:open:has-children:!has-siblings,"
            "QTreeView::branch:open:has-children:has-siblings {"
            "  image: url(:/icons/tree_chevron_down.svg);"
            "}"


            // ── Table view ─────────────────────────────────────────────────
            "QTableView {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  gridline-color: rgba(4, 138, 191, 0.14);"
            "  border: none;"
            "  outline: none;"
            "  alternate-background-color: #090F14;"
            "}"
            "QTableView::item { padding: 6px 8px; }"
            "QTableView::item:selected { background-color: #11181F; color: #048ABF; }"
            "QHeaderView { background-color: #11181F; border: none; }"
            "QHeaderView::section {"
            "  background-color: #11181F;"
            "  color: #9FA6AC;"
            "  padding: 7px 10px;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 10px;"
            "  font-weight: 700;"
            "  letter-spacing: 0.10em;"
            "  border: none;"
            "  border-bottom: 1px solid rgba(4, 138, 191, 0.20);"
            "  border-right: 1px solid rgba(4, 138, 191, 0.10);"
            "}"
            "QHeaderView::section:hover { background-color: #192229; color: #048ABF; }"

            // ── Scroll bars ────────────────────────────────────────────────
            "QScrollBar:vertical {"
            "  background-color: transparent;"
            "  width: 8px; border: none; margin: 0;"
            "}"
            "QScrollBar::handle:vertical {"
            "  background-color: rgba(4, 138, 191, 0.40);"
            "  border-radius: 4px; min-height: 24px;"
            "}"
            "QScrollBar::handle:vertical:hover { background-color: #048ABF; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
            "  background: none; border: none; height: 0;"
            "}"
            "QScrollBar:horizontal {"
            "  background-color: transparent;"
            "  height: 8px; border: none; margin: 0;"
            "}"
            "QScrollBar::handle:horizontal {"
            "  background-color: rgba(4, 138, 191, 0.40);"
            "  border-radius: 4px; min-width: 24px;"
            "}"
            "QScrollBar::handle:horizontal:hover { background-color: #048ABF; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,"
            "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {"
            "  background: none; border: none; width: 0;"
            "}"

            // ── Scroll area ────────────────────────────────────────────────
            "QScrollArea { background-color: #090F14; border: none; }"
            "QScrollArea > QWidget { background-color: transparent; }"

            // ── Slider ─────────────────────────────────────────────────────
            // Transparent: the base QWidget rule above would paint the slider's
            // own rectangle darker than the panel it sits in (#634). The groove
            // is lighter than the panel so the empty part of the track reads.
            "QSlider { background: transparent; }"
            "QSlider::groove:horizontal {"
            "  background-color: #34444F;"
            "  height: 4px; border-radius: 2px;"
            "}"
            "QSlider::handle:horizontal {"
            "  background-color: #048ABF;"
            "  width: 14px; height: 14px;"
            "  margin: -5px 0; border-radius: 7px;"
            "  border: 2px solid #11181F;"
            "}"
            "QSlider::handle:horizontal:hover { background-color: #5BB8D8; }"
            "QSlider::sub-page:horizontal {"
            "  background-color: #005574;"
            "  height: 4px; border-radius: 2px;"
            "}"

            // ── Splitter ───────────────────────────────────────────────────
            "QSplitter::handle { background-color: rgba(4, 138, 191, 0.20); }"
            "QSplitter::handle:horizontal { width: 1px; }"
            "QSplitter::handle:vertical   { height: 1px; }"

            // ── Radio / check box ──────────────────────────────────────────
            // padding + min-height: three radios stacked in a group box came out
            // as one block of text with dots. The row also becomes a comfortable
            // click target — the label is part of it, and it was 16 px tall.
            "QRadioButton, QCheckBox {"
            "  color: #F1F4F6; spacing: 10px; background-color: transparent;"
            "  padding: 3px 0; min-height: 20px;"
            "}"
            // A radio has to read as a RING, and as a ring with a dot when it is
            // on. The old rule put an 8 px radius on a 16 px box with a 2 px
            // border — 20 px painted — so it came out a rounded square, and the
            // checked state filled it solid, which is what a checkbox does.
            "QRadioButton::indicator {"
            "  width: 14px; height: 14px; border-radius: 9px;"
            "  border: 2px solid #4A5257; background-color: transparent;"
            "}"
            "QCheckBox::indicator {"
            "  width: 16px; height: 16px; border-radius: 3px;"
            "  border: 1px solid #4A5257; background-color: transparent;"
            "}"
            "QRadioButton::indicator:checked {"
            "  border-color: #048ABF; background-color: #048ABF;"
            "  image: url(:/icons/radio_dot.svg);"
            "}"
            "QCheckBox::indicator:checked {"
            "  background-color: #048ABF; border-color: #048ABF;"
            "  image: url(:/icons/check.svg);"
            "}"
            // An item view's check box is the SAME control as a QCheckBox and has
            // to look like one: without these rules the list fell back to the
            // platform style, so a visible layer showed a filled square while the
            // band filter next to it showed a tick. The explicit box also fixes
            // the vertical placement - the indicator was drawn at the top of a
            // 36 px row while the label sat centred.
            "QAbstractItemView::indicator {"
            "  width: 16px; height: 16px; border-radius: 3px;"
            "  border: 1px solid #4A5257; background-color: transparent;"
            "}"
            "QAbstractItemView::indicator:checked {"
            "  background-color: #048ABF; border-color: #048ABF;"
            "  image: url(:/icons/check.svg);"
            "}"
            // Partly ticked (a group some of whose rows are on): a dash, not
            // the empty box it fell back to.
            "QAbstractItemView::indicator:indeterminate {"
            "  background-color: #048ABF; border-color: #048ABF;"
            "  image: url(:/icons/check_partial.svg);"
            "}"
            "QAbstractItemView::indicator:hover { border-color: #048ABF; }"
            "QRadioButton::indicator:hover, QCheckBox::indicator:hover {"
            "  border-color: #048ABF;"
            "}"

            // ── Labels ─────────────────────────────────────────────────────
            "QLabel { background-color: transparent; color: #F1F4F6; }"

            // ── Tooltip ────────────────────────────────────────────────────
            "QToolTip {"
            "  background-color: #11181F;"
            "  color: #F1F4F6;"
            "  border: 1px solid rgba(4, 138, 191, 0.35);"
            "  border-radius: 4px;"
            "  padding: 6px 10px;"
            "  font-size: 12px;"
            "}"

            // ── Web engine ─────────────────────────────────────────────────
            "QWebEngineView { background-color: #090F14; }");
}

QLabel *createVisivoLogoLabel(int height, QWidget *parent)
{
    // Pick the logo variant that reads against the active surface palette:
    //   • Dark theme → white logo (high contrast on navy)
    //   • Light theme → colored brand logo (the canonical VisIVO mark)
    const QString logoPath = isDark()
            ? QStringLiteral(":/icons/visivo_logo_white.svg")
            : QStringLiteral(":/icons/VisIVO.svg");

    // Try the SVG resource first — crisp at any DPI.
    QSvgRenderer renderer(logoPath);
    if (renderer.isValid()) {
        const QSize svgSize = renderer.defaultSize();
        // Scale width to match requested height while preserving aspect ratio.
        const int w = (svgSize.height() > 0)
                ? qRound(svgSize.width() * static_cast<double>(height) / svgSize.height())
                : height * 2;
        // Rasterise at the device pixel ratio, not at logical size: a w x height
        // bitmap gets scaled up on a Retina display and the mark goes soft,
        // which defeats starting from an SVG at all.
        const qreal dpr = parent ? parent->devicePixelRatioF()
                                 : qApp->devicePixelRatio();
        QPixmap pm(qRound(w * dpr), qRound(height * dpr));
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter painter(&pm);
        painter.setRenderHint(QPainter::Antialiasing, true);
        // Explicit LOGICAL bounds. render(painter) with no rect falls back to
        // the paint device's own size, which is in device pixels, while the
        // painter already carries the DPR scale — so at DPR 2 the mark comes
        // out twice too big and clipped to its top-left quarter. Measured: with
        // the rect, the DPR-2 raster matches the DPR-1 geometry; without it,
        // nothing like it.
        renderer.render(&painter, QRectF(0, 0, w, height));
        painter.end();

        auto *lbl = new QLabel(parent);
        lbl->setPixmap(pm);
        lbl->setFixedSize(w, height);
        lbl->setStyleSheet(u"background: transparent; border: none;"_s);
        lbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        return lbl;
    }

    // SVG failed — fall back to the bundled 128-px PNG.
    QPixmap fallback(QStringLiteral(":/icons/VisIVO_128.png"));
    if (!fallback.isNull()) {
        const QPixmap scaled = fallback.scaledToHeight(height, Qt::SmoothTransformation);
        auto *lbl = new QLabel(parent);
        lbl->setPixmap(scaled);
        lbl->setFixedSize(scaled.width(), scaled.height());
        lbl->setStyleSheet(u"background: transparent; border: none;"_s);
        lbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        return lbl;
    }

    qWarning("[VisivoTheme] createVisivoLogoLabel: both SVG and PNG resources failed to load");
    return nullptr;
}


// ── Tooltip style guard ──────────────────────────────────────────────────────
//
// The application stylesheet styles QToolTip, and for most tooltips that is
// enough. It is not enough for a tooltip shown from a widget that carries its
// own stylesheet written WITHOUT a selector — `w->setStyleSheet("background:
// transparent;")` — because in Qt a widget's own sheet outranks the
// application's, and it applies to that widget's tooltip as well. The tooltip
// then keeps the theme's border and loses its background: light text on
// nothing, which is unreadable, and which is what the Data Hub's recent-dataset
// rows showed.
//
// Measured, not assumed: with an anchor widget styled that way the tip label
// renders with an unpainted background; with the same declarations scoped to an
// id selector it renders correctly.
//
// Fixing all ~150 unscoped stylesheets one by one would leave the next one to
// be written broken again. This is the backstop: the tip label is given its own
// stylesheet the moment it is shown, and nothing outranks a widget's own sheet.
// The scoped-stylesheet hygiene is still worth doing — this only guarantees the
// tooltip.
namespace {

class ToolTipStyleGuard : public QObject
{
public:
    explicit ToolTipStyleGuard(QObject *parent) : QObject(parent) { }

    void setCss(const QString &css) { m_css = css; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // QTipLabel is private to Qt, so it is matched by class name. Polish as
        // well as Show: a reused tip label is polished again before it is shown
        // with new text, and a style set only on Show can be undone by that.
        if ((event->type() == QEvent::Show || event->type() == QEvent::Polish)
            && !m_css.isEmpty()
            && qstrcmp(watched->metaObject()->className(), "QTipLabel") == 0) {
            if (auto *w = qobject_cast<QWidget *>(watched)) {
                if (w->styleSheet() != m_css)
                    w->setStyleSheet(m_css);   // guarded: setStyleSheet repolishes
                if (event->type() == QEvent::Show)
                    fitOnScreen(w);
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    // The tip label is sized before it is styled: with the font of the sheet it
    // inherits from the widget it belongs to (an Inspector value: 11px
    // monospace), while the sheet above draws it at 12px. Every such tooltip
    // lost its last glyphs and, when wrapped, its bottom line. Measured with an
    // offscreen harness: 134x51 for a text needing 141x52. So on Show it is
    // given the size of the font it is drawn with (never smaller than Qt made
    // it), and kept on the screen: Qt placed it for the size it had.
    static void fitOnScreen(QWidget *w)
    {
        w->ensurePolished();
        w->resize(w->size().expandedTo(w->sizeHint() + QSize(1, 0)));
        const QScreen *screen = w->screen();
        if (!screen)
            return;
        const QRect area = screen->availableGeometry();
        // Frame coordinates, as pos() and move() use: geometry() is inside
        // the frame, and moving to it shifts the window by the frame margin.
        QRect r = w->frameGeometry();
        r.moveRight(std::min(r.right(), area.right()));
        r.moveBottom(std::min(r.bottom(), area.bottom()));
        r.moveLeft(std::max(r.left(), area.left()));
        r.moveTop(std::max(r.top(), area.top()));
        if (const QPoint shift = r.topLeft() - w->frameGeometry().topLeft(); !shift.isNull())
            w->move(w->pos() + shift);
    }

    QString m_css;
};

/// The lists of the combo boxes drop below the field (combobox-popup: 0 in the sheets), and
/// such a list is only as wide as the field: a long choice in a narrow combo (a dock's 150 px,
/// a dialog's service list) was cut, with no horizontal scroll. On show, the list is given the
/// width of its longest choice, and moved left when it would run past the screen's right edge.
class ComboPopupWidthGuard : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QEvent::Type type = event->type();
        if ((type == QEvent::Show || type == QEvent::Move)
            && qstrcmp(watched->metaObject()->className(), "QComboBoxPrivateContainer") == 0) {
            auto *popup = qobject_cast<QWidget *>(watched);
            auto *combo = popup ? qobject_cast<QComboBox *>(popup->parentWidget()) : nullptr;
            if (combo && combo->view()) {
                if (type == QEvent::Show)
                    widen(popup, combo);
                else if (popup->isVisible() && combo->screen())
                    // Qt places the list again after the show (a label wider than the
                    // screen ended up two pixels past its edge): a move to a place that
                    // is off the screen is corrected, one that is not is left alone.
                    keepInside(popup, combo->screen()->availableGeometry());
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    static void widen(QWidget *popup, QComboBox *combo)
    {
        const QAbstractItemView *view = combo->view();
        // The delegate's hint is measured in the field's smaller font and comes out short
        // of what the list draws, so the text is measured here too.
        int widest = view->sizeHintForColumn(0);
        const QFontMetrics fm(view->font());
        for (int i = 0; i < combo->count(); ++i)
            widest = std::max(widest, fm.horizontalAdvance(combo->itemText(i))
                                              + combo->iconSize().width() + 16);
        const int chrome = popup->width() - view->viewport()->width();
        const QScreen *screen = combo->screen();
        const QRect room = screen ? screen->availableGeometry() : QRect();
        int width = widest + chrome;
        if (!room.isEmpty())
            width = std::min(width, room.width());
        if (width <= popup->width())
            return;
        popup->resize(width, popup->height());
        keepInside(popup, room);
        // Qt may place the list again once the show has been handled (a label wider than the
        // screen ended up two pixels past its edge): look again when control returns.
        const QPointer<QWidget> guarded(popup);
        QTimer::singleShot(0, popup, [guarded, room]() {
            if (guarded)
                keepInside(guarded, room);
        });
    }

    /// Moves the popup left, as far as needed, so that it ends on the screen (and starts on it).
    static void keepInside(QWidget *popup, const QRect &room)
    {
        if (room.isEmpty())
            return;
        // Frame coordinates, as move() uses them.
        const QRect frame = popup->frameGeometry();
        const int x = std::max(room.left(), std::min(frame.left(), room.right() + 1 - frame.width()));
        if (x != frame.left())
            popup->move(popup->pos() + QPoint(x - frame.left(), 0));
    }
};

/// Install once per application.
void installComboPopupGuard(QApplication *app)
{
    if (!app)
        return;
    static ComboPopupWidthGuard *guard = nullptr;
    if (!guard) {
        guard = new ComboPopupWidthGuard(app);
        app->installEventFilter(guard);
    }
}

/// Install once per application; later calls only refresh the colours.
void installToolTipGuard(QApplication *app, const QString &css)
{
    if (!app)
        return;
    static ToolTipStyleGuard *guard = nullptr;
    if (!guard) {
        guard = new ToolTipStyleGuard(app);
        app->installEventFilter(guard);
    }
    guard->setCss(css);
}

}   // namespace

QString dockFieldStyleSheet()
{
    // An attribute selector outranks the plain type selectors of the theme, so
    // this wins over their 6px 10px / 13px (a 32 px field) without !important.
    return QStringLiteral(
            "QLineEdit[dockField=\"true\"], QAbstractSpinBox[dockField=\"true\"],"
            "QComboBox[dockField=\"true\"] {"
            "  padding: 2px 8px;"
            "  font-size: 12px;"
            "}");
}

void applyDarkTo(QApplication *app)
{
    // Mark the active theme so factory functions / inline accessors return the
    // dark palette. Must be set BEFORE building the QPalette below, because the
    // accessors are conditional on currentMode().
    setMode(Mode::Dark);

    // Declaration-only on purpose: this is applied to the tip label itself, so
    // a selector would not match it.
    installComboPopupGuard(app);
    installToolTipGuard(app, QStringLiteral(
            "background-color: #11181F; color: #F1F4F6;"
            "border: 1px solid rgba(4, 138, 191, 0.35); border-radius: 4px;"
            "padding: 6px 10px; font-size: 12px;"));

    // ── 1. Register bundled fonts first ───────────────────────────────────────
    // Must happen before any QFont or QSS that references "Lato".
    loadBundledFonts();

    // ── 2. Set Lato as the application default font ───────────────────────────
    // This covers widgets that bypass QSS font-family (native delegates, VTK
    // overlays, platform renderers). Lato Regular at 13px matches the brand body
    // size and is a safe, readable default.
    QFont appFont(QStringLiteral("Lato"));
    appFont.setPointSize(13);
    appFont.setWeight(QFont::Normal);
    app->setFont(appFont);

    // ── 3. QPalette ───────────────────────────────────────────────────────────
    // Ensures widgets that skip QSS get coherent VisIVO-navy colours.
    QPalette pal;
    pal.setColor(QPalette::Window,          QColor(kBackground()));
    pal.setColor(QPalette::WindowText,      QColor(kOnSurface()));
    pal.setColor(QPalette::Base,            QColor(kSurfaceContainerLow()));
    pal.setColor(QPalette::AlternateBase,   QColor(kSurface()));
    pal.setColor(QPalette::Text,            QColor(kOnSurface()));
    pal.setColor(QPalette::BrightText,      QColor(kPrimary()));
    pal.setColor(QPalette::Button,          QColor(kSurfaceContainerHigh()));
    pal.setColor(QPalette::ButtonText,      QColor(kOnSurface()));
    pal.setColor(QPalette::Highlight,       QColor(kSurfaceBright()));
    pal.setColor(QPalette::HighlightedText, QColor(kPrimary()));
    pal.setColor(QPalette::Link,            QColor(kPrimary()));
    pal.setColor(QPalette::LinkVisited,     QColor(kPrimaryDim()));
    pal.setColor(QPalette::ToolTipBase,     QColor(kSurfaceContainerHigh()));
    pal.setColor(QPalette::ToolTipText,     QColor(kOnSurface()));
    pal.setColor(QPalette::PlaceholderText, QColor(kOnSurfaceVariant()));
    pal.setColor(QPalette::Mid,             QColor(kOutlineVariant()));
    pal.setColor(QPalette::Midlight,        QColor(kSurfaceContainer()));
    pal.setColor(QPalette::Dark,            QColor(kSurfaceContainerLow()));
    pal.setColor(QPalette::Shadow,          QColor(kBackground()));
    app->setPalette(pal);

    // ── 4. QSS ────────────────────────────────────────────────────────────────
    app->setStyleSheet(darkStyleSheet() + dockFieldStyleSheet());
}

// ── Light theme ───────────────────────────────────────────────────────────────
//
// Design intent:
//   • Retain the VisIVO blue accent (#005574, #048ABF) as the interactive
//     colour — brand-consistent on both themes.
//   • Background hierarchy mirrors the dark theme but in light grays with
//     a subtle blue tint, preserving the VisIVO visual identity.
//   • Text is near-black navy (#1C2734) rather than pure black for warmth.
//
// Light palette tokens (named in parallel with the dark namespace above):
inline constexpr auto kLightBg              = "#FFFFFF";   // deepest bg (blue-tinted near-white)
inline constexpr auto kLightSurface         = "#FFFFFF";   // standard panel
inline constexpr auto kLightSurfaceLow      = "#FAFBFD";   // slightly tinted widget base
inline constexpr auto kLightSurfaceHigh     = "#F1F4F9";   // elevated widget
inline constexpr auto kLightHover           = "#F4F6FA";   // hover/selected
inline constexpr auto kLightText            = "#1C2734";   // primary text (dark navy)
inline constexpr auto kLightTextMuted       = "#5B6A7E";   // secondary/muted
inline constexpr auto kLightOutline         = "#D8DEE7";   // border

QString lightStyleSheet()
{
    return QStringLiteral(
            // ── Base ──────────────────────────────────────────────────────────
            "QWidget {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 13px;"
            "  selection-background-color: rgba(4, 138, 191, 0.20);"
            "  selection-color: #1C2734;"
            "}"

            // ── Main window / dialog shells ────────────────────────────────────
            "QMainWindow, QDialog {"
            "  background-color: #FFFFFF;"
            "}"
            "QMainWindow::separator {"
            "  width: 1px; height: 1px;"
            "  background-color: rgba(3, 103, 166, 0.15);"
            "}"

            // ── Status bar ─────────────────────────────────────────────────────
            "QStatusBar {"
            "  background-color: #FAFBFD;"
            "  color: #5B6A7E;"
            "  font-size: 11px;"
            "  border-top: 1px solid rgba(3, 103, 166, 0.18);"
            "}"

            // ── Menu bar ───────────────────────────────────────────────────────
            "QMenuBar {"
            "  background-color: #FAFBFD;"
            "  color: #1C2734;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 13px;"
            "  font-weight: 500;"
            "  padding: 2px 4px;"
            "  border-bottom: 1px solid rgba(3, 103, 166, 0.18);"
            "  spacing: 2px;"
            "}"
            "QMenuBar::item {"
            "  padding: 6px 12px;"
            "  border-radius: 4px;"
            "  background-color: transparent;"
            "}"
            "QMenuBar::item:selected {"
            "  background-color: #F4F6FA;"
            "  color: #005574;"
            "}"
            "QMenuBar::item:pressed {"
            "  background-color: #C8DCF0;"
            "  color: #005574;"
            "}"

            // ── Drop-down menus ────────────────────────────────────────────────
            "QMenu {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  border: 1px solid rgba(3, 103, 166, 0.22);"
            "  border-radius: 6px;"
            "  padding: 4px;"
            "}"
            "QMenu::item {"
            "  padding: 8px 28px 8px 16px;"
            "  border-radius: 4px;"
            "}"
            "QMenu::item:selected {"
            "  background-color: #F4F6FA;"
            "  color: #005574;"
            "}"
            "QMenu::item:disabled {"
            "  color: rgba(90, 122, 143, 0.5);"
            "}"
            "QMenu::separator {"
            "  height: 1px;"
            "  background-color: rgba(3, 103, 166, 0.15);"
            "  margin: 4px 8px;"
            "}"
            // Submenu arrow. Qt draws the default indicator scaled to the item
            // rect, and this sheet's 8 px vertical item padding makes that rect
            // tall — so a "Show in ▸" arrow came out as a large chevron next to
            // 12 px text. An explicit image with an explicit size caps it; the
            // tree's square-viewBox chevron is reused (see its own note on why a
            // square box is what keeps a QSS image from growing to fill).
            "QMenu::right-arrow {"
            "  image: url(:/icons/tree_chevron_right_light.svg);"
            "  width: 9px;"
            "  height: 9px;"
            "  subcontrol-position: right center;"
            "  subcontrol-origin: padding;"
            "  right: 10px;"
            "}"

            // ── Toolbar ────────────────────────────────────────────────────────
            "QToolBar {"
            "  background-color: #FAFBFD;"
            "  border-bottom: 1px solid rgba(3, 103, 166, 0.18);"
            "  spacing: 4px;"
            "  padding: 3px 6px;"
            "}"
            "QToolBar::separator {"
            "  width: 1px;"
            "  background-color: rgba(3, 103, 166, 0.18);"
            "  margin: 4px 2px;"
            "}"
            "QToolButton {"
            "  background-color: transparent;"
            "  color: #1C2734;"
            "  padding: 5px 8px;"
            "  border-radius: 4px;"
            "  border: none;"
            "}"
            "QToolButton:hover {"
            "  background-color: #F4F6FA;"
            "  color: #005574;"
            "}"
            "QToolButton:pressed, QToolButton:checked {"
            "  background-color: #C8DCF0;"
            "  color: #005574;"
            "}"

            // ── Tab widget ─────────────────────────────────────────────────────
            "QTabWidget::pane {"
            "  border: none;"
            "  background-color: #FFFFFF;"
            "}"
            "QTabBar {"
            "  background-color: #FAFBFD;"
            "  qproperty-drawBase: 0;"
            "}"
            "QTabBar::tab {"
            "  background-color: transparent;"
            "  color: #5B6A7E;"
            "  padding: 9px 22px;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 13px;"
            "  font-weight: 500;"
            "  border: none;"
            "  border-bottom: 2px solid transparent;"
            "  margin-right: 2px;"
            "}"
            "QTabBar::tab:selected {"
            "  color: #005574;"
            "  border-bottom: 2px solid #005574;"
            "}"
            "QTabBar::tab:hover:!selected {"
            "  color: #1C2734;"
            "  background-color: rgba(213, 230, 242, 0.6);"
            "}"

            // ── Dock widget ────────────────────────────────────────────────────
            "QDockWidget {"
            "  background-color: #FAFBFD;"
            "  color: #1C2734;"
            "  border: none;"
            "}"
            "QDockWidget::title {"
            "  background-color: #F1F4F9;"
            "  color: #5B6A7E;"
            "  padding: 8px 14px;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 10px;"
            "  font-weight: 700;"
            "  letter-spacing: 0.18em;"
            "  border-bottom: 1px solid rgba(3, 103, 166, 0.15);"
            "}"
            "QDockWidget::close-button, QDockWidget::float-button {"
            "  background-color: transparent;"
            "  border: none;"
            "  border-radius: 3px;"
            "  padding: 2px;"
            "}"
            "QDockWidget::close-button:hover, QDockWidget::float-button:hover {"
            "  background-color: #F4F6FA;"
            "}"

            // ── Push button ────────────────────────────────────────────────────
            "QPushButton {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 13px;"
            "  font-weight: 500;"
            "  padding: 8px 16px;"
            "  border-radius: 6px;"
            "  border: 1px solid rgba(3, 103, 166, 0.30);"
            "  outline: none;"
            "}"
            "QPushButton:hover {"
            "  background-color: #FAFBFD;"
            "  color: #005574;"
            "  border-color: rgba(3, 103, 166, 0.55);"
            "}"
            "QPushButton:pressed {"
            "  background-color: #F4F6FA;"
            "  color: #005574;"
            "}"
            "QPushButton:disabled {"
            "  background-color: #FFFFFF;"
            "  color: rgba(26, 43, 60, 0.35);"
            "  border-color: rgba(3, 103, 166, 0.12);"
            "}"
            "QPushButton:flat {"
            "  background-color: transparent;"
            "  border: none;"
            "  color: #005574;"
            "}"
            "QPushButton:flat:hover {"
            "  background-color: rgba(213, 230, 242, 0.8);"
            "}"

            // ── Group box ──────────────────────────────────────────────────────
            "QGroupBox {"
            "  background-color: #FAFBFD;"
            "  border: 1px solid rgba(3, 103, 166, 0.18);"
            "  border-radius: 8px;"
            "  margin-top: 18px;"
            "  padding-top: 6px;"
            "  color: #5B6A7E;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 10px;"
            "  font-weight: 700;"
            "  letter-spacing: 0.18em;"
            "}"
            "QGroupBox::title {"
            "  subcontrol-origin: margin;"
            "  subcontrol-position: top left;"
            "  padding: 0 8px;"
            "  left: 12px;"
            "  color: #5B6A7E;"
            "  font-size: 10px;"
            "  font-weight: 700;"
            "  letter-spacing: 0.18em;"
            "}"

            // ── Line edit / spin box ───────────────────────────────────────────
            "QLineEdit, QDoubleSpinBox, QSpinBox, QTextEdit {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  border: 1px solid rgba(3, 103, 166, 0.30);"
            "  border-radius: 4px;"
            "  padding: 6px 10px;"
            "  font-size: 13px;"
            "  selection-background-color: rgba(4, 138, 191, 0.20);"
            "}"
            "QLineEdit:focus, QDoubleSpinBox:focus, QSpinBox:focus, QTextEdit:focus {"
            "  background-color: #FFFFFF;"
            "  border-color: rgba(3, 103, 166, 0.60);"
            "}"
            "QDoubleSpinBox::up-button, QDoubleSpinBox::down-button,"
            "QSpinBox::up-button, QSpinBox::down-button {"
            "  background-color: #FAFBFD;"
            "  border: none;"
            "  width: 18px;"
            "}"
            "QDoubleSpinBox::up-button:hover, QDoubleSpinBox::down-button:hover,"
            "QSpinBox::up-button:hover, QSpinBox::down-button:hover {"
            "  background-color: #F4F6FA;"
            "}"
            // As in the dark sheet, in the muted foreground the light field shows.
            "QSpinBox::up-arrow, QDoubleSpinBox::up-arrow {"
            "  image: url(:/icons/chevron_up_light.svg);"
            "  width: 8px; height: 6px;"
            "}"
            "QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {"
            "  image: url(:/icons/chevron_down_light.svg);"
            "  width: 8px; height: 6px;"
            "}"

            // ── Combo box ──────────────────────────────────────────────────────
            "QComboBox {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  border: 1px solid rgba(3, 103, 166, 0.30);"
            "  border-radius: 4px;"
            "  padding: 6px 10px;"
            "  font-size: 13px;"
            // A list that drops below the field, not the menu-style popup laid over it:
            // Qt sizes that one from the field's own padding, and a field with less
            // (the docks' 2 px) got a list too short for its rows, with scroll arrows and
            // its last choice blank (#740).
            "  combobox-popup: 0;"
            "}"
            "QComboBox:hover { border-color: rgba(3, 103, 166, 0.55); }"
            "QComboBox:focus { border-color: rgba(3, 103, 166, 0.70); }"
            "QComboBox::drop-down {"
            "  border: none;"
            "  width: 24px;"
            "  subcontrol-origin: padding;"
            "  subcontrol-position: center right;"
            "}"
            "QComboBox::down-arrow {"   // themed chevron, not the system arrow (§3.0c)
            "  image: url(:/icons/chevron_down_light.svg);"
            "  width: 10px; height: 7px;"
            "}"
            "QComboBox QAbstractItemView {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  border: 1px solid rgba(3, 103, 166, 0.25);"
            "  border-radius: 4px;"
            "  selection-background-color: #F4F6FA;"
            "  selection-color: #005574;"
            "  outline: none;"
            "  padding: 4px;"
            "}"

            // ── List / tree widget ─────────────────────────────────────────────
            "QListWidget, QTreeWidget, QTreeView {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  border: none;"
            "  outline: none;"
            "}"
            "QListWidget::item, QTreeWidget::item {"
            "  padding: 8px 12px;"
            "  border-radius: 4px;"
            "}"
            "QListWidget::item:selected, QTreeWidget::item:selected {"
            "  background-color: #F4F6FA;"
            "  color: #005574;"
            "}"
            "QListWidget::item:hover:!selected, QTreeWidget::item:hover:!selected {"
            "  background-color: rgba(213, 230, 242, 0.65);"
            "}"

            // Disclosure arrow for EVERY tree. Qt draws the platform
            // indicator in a near-black triangle, which is invisible on a
            // light row: the catalogue table's band-merged groups looked like
            // rows with nothing to expand. SessionDataTree had already fixed
            // this in its own widget stylesheet, so the fix only reached that
            // one tree; it belongs here, where every QTreeView gets it.
            //
            // Qt draws a ::branch image at the SVG's intrinsic size and
            // ignores width/height on the sub-control, hence the dedicated
            // 9x6 tree_chevron pair rather than the heavier combo-box glyph.
            "QTreeView::branch:has-children:!has-siblings:closed,"
            "QTreeView::branch:closed:has-children:has-siblings {"
            "  image: url(:/icons/tree_chevron_right_light.svg);"
            "}"
            "QTreeView::branch:open:has-children:!has-siblings,"
            "QTreeView::branch:open:has-children:has-siblings {"
            "  image: url(:/icons/tree_chevron_down_light.svg);"
            "}"


            // ── Table view ─────────────────────────────────────────────────────
            "QTableView {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  gridline-color: rgba(3, 103, 166, 0.12);"
            "  border: none;"
            "  outline: none;"
            "  alternate-background-color: #FFFFFF;"
            "}"
            "QTableView::item { padding: 6px 8px; }"
            "QTableView::item:selected { background-color: #F4F6FA; color: #005574; }"
            "QHeaderView { background-color: #FAFBFD; border: none; }"
            "QHeaderView::section {"
            "  background-color: #FAFBFD;"
            "  color: #5B6A7E;"
            "  padding: 7px 10px;"
            "  font-family: \"Lato\", \"Helvetica Neue\", \"Arial\", sans-serif;"
            "  font-size: 10px;"
            "  font-weight: 700;"
            "  letter-spacing: 0.10em;"
            "  border: none;"
            "  border-bottom: 1px solid rgba(3, 103, 166, 0.18);"
            "  border-right: 1px solid rgba(3, 103, 166, 0.10);"
            "}"
            "QHeaderView::section:hover { background-color: #F4F6FA; color: #005574; }"

            // ── Scroll bars ────────────────────────────────────────────────────
            "QScrollBar:vertical {"
            "  background-color: transparent;"
            "  width: 8px; border: none; margin: 0;"
            "}"
            "QScrollBar::handle:vertical {"
            "  background-color: rgba(3, 103, 166, 0.35);"
            "  border-radius: 4px; min-height: 24px;"
            "}"
            "QScrollBar::handle:vertical:hover { background-color: #005574; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
            "  background: none; border: none; height: 0;"
            "}"
            "QScrollBar:horizontal {"
            "  background-color: transparent;"
            "  height: 8px; border: none; margin: 0;"
            "}"
            "QScrollBar::handle:horizontal {"
            "  background-color: rgba(3, 103, 166, 0.35);"
            "  border-radius: 4px; min-width: 24px;"
            "}"
            "QScrollBar::handle:horizontal:hover { background-color: #005574; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,"
            "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {"
            "  background: none; border: none; width: 0;"
            "}"

            // ── Scroll area ────────────────────────────────────────────────────
            "QScrollArea { background-color: #FFFFFF; border: none; }"
            "QScrollArea > QWidget { background-color: transparent; }"

            // ── Slider ─────────────────────────────────────────────────────────
            "QSlider::groove:horizontal {"
            "  background-color: #C8DCF0;"
            "  height: 4px; border-radius: 2px;"
            "}"
            "QSlider::handle:horizontal {"
            "  background-color: #005574;"
            "  width: 14px; height: 14px;"
            "  margin: -5px 0; border-radius: 7px;"
            "  border: 2px solid #FFFFFF;"
            "}"
            "QSlider::handle:horizontal:hover { background-color: #048ABF; }"
            "QSlider::sub-page:horizontal {"
            "  background-color: #048ABF;"
            "  height: 4px; border-radius: 2px;"
            "}"

            // ── Splitter ───────────────────────────────────────────────────────
            "QSplitter::handle { background-color: rgba(3, 103, 166, 0.15); }"
            "QSplitter::handle:horizontal { width: 1px; }"
            "QSplitter::handle:vertical   { height: 1px; }"

            // ── Radio / check box ──────────────────────────────────────────────
            // See the dark sheet: room between stacked radios, and a row tall
            // enough to click.
            "QRadioButton, QCheckBox {"
            "  color: #1C2734; spacing: 10px; background-color: transparent;"
            "  padding: 3px 0; min-height: 20px;"
            "}"
            // See the dark sheet: a ring, not a rounded square.
            "QRadioButton::indicator {"
            "  width: 14px; height: 14px; border-radius: 9px;"
            "  border: 2px solid #B7C0CC; background-color: #FFFFFF;"
            "}"
            "QCheckBox::indicator {"
            "  width: 16px; height: 16px; border-radius: 3px;"
            "  border: 1px solid #B7C0CC; background-color: transparent;"
            "}"
            "QRadioButton::indicator:checked {"
            "  border-color: #005574; background-color: #005574;"
            "  image: url(:/icons/radio_dot.svg);"
            "}"
            "QCheckBox::indicator:checked {"
            "  background-color: #005574; border-color: #005574;"
            "  image: url(:/icons/check.svg);"
            "}"
            // See the dark sheet: an item view's check box is a QCheckBox too.
            // Without these the platform box came out as a black square with a
            // near-invisible tick on the light panel.
            "QAbstractItemView::indicator {"
            "  width: 16px; height: 16px; border-radius: 3px;"
            "  border: 1px solid #B7C0CC; background-color: #FFFFFF;"
            "}"
            "QAbstractItemView::indicator:checked {"
            "  background-color: #005574; border-color: #005574;"
            "  image: url(:/icons/check.svg);"
            "}"
            "QAbstractItemView::indicator:indeterminate {"
            "  background-color: #005574; border-color: #005574;"
            "  image: url(:/icons/check_partial.svg);"
            "}"
            "QAbstractItemView::indicator:hover { border-color: #005574; }"
            "QRadioButton::indicator:hover, QCheckBox::indicator:hover {"
            "  border-color: #005574;"
            "}"

            // ── Labels ─────────────────────────────────────────────────────────
            "QLabel { background-color: transparent; color: #1C2734; }"

            // ── Tooltip ────────────────────────────────────────────────────────
            "QToolTip {"
            "  background-color: #FFFFFF;"
            "  color: #1C2734;"
            "  border: 1px solid rgba(3, 103, 166, 0.30);"
            "  border-radius: 4px;"
            "  padding: 6px 10px;"
            "  font-size: 12px;"
            "}"

            // ── Web engine ─────────────────────────────────────────────────────
            "QWebEngineView { background-color: #FFFFFF; }"
    );
}

void applyLightTo(QApplication *app)
{
    // Mark the active theme so factory functions / inline accessors return the
    // light palette. Must be set BEFORE building widgets through any factory.
    setMode(Mode::Light);

    installComboPopupGuard(app);
    installToolTipGuard(app, QStringLiteral(
            "background-color: #FFFFFF; color: #1C2734;"
            "border: 1px solid rgba(3, 103, 166, 0.30); border-radius: 4px;"
            "padding: 6px 10px; font-size: 12px;"));

    // ── 1. Register bundled fonts (idempotent) ────────────────────────────────
    loadBundledFonts();

    // ── 2. Default font ───────────────────────────────────────────────────────
    QFont appFont(QStringLiteral("Lato"));
    appFont.setPointSize(13);
    appFont.setWeight(QFont::Normal);
    app->setFont(appFont);

    // ── 3. QPalette ───────────────────────────────────────────────────────────
    app->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette pal;
    pal.setColor(QPalette::Window,          QColor(kLightBg));
    pal.setColor(QPalette::WindowText,      QColor(kLightText));
    pal.setColor(QPalette::Base,            QColor(kLightSurface));
    pal.setColor(QPalette::AlternateBase,   QColor(kLightSurfaceLow));
    pal.setColor(QPalette::Text,            QColor(kLightText));
    pal.setColor(QPalette::BrightText,      QColor(kBlueBright));
    pal.setColor(QPalette::Button,          QColor(kLightSurfaceHigh));
    pal.setColor(QPalette::ButtonText,      QColor(kLightText));
    pal.setColor(QPalette::Highlight,       QColor(kBlueBright));
    pal.setColor(QPalette::HighlightedText, QColor(kLightSurface));
    pal.setColor(QPalette::Link,            QColor(kBlue));
    pal.setColor(QPalette::LinkVisited,     QColor(kLightTextMuted));
    pal.setColor(QPalette::ToolTipBase,     QColor(kLightSurfaceHigh));
    pal.setColor(QPalette::ToolTipText,     QColor(kLightText));
    pal.setColor(QPalette::PlaceholderText, QColor(kLightTextMuted));
    pal.setColor(QPalette::Mid,             QColor(kLightOutline));
    pal.setColor(QPalette::Midlight,        QColor(kLightSurfaceLow));
    pal.setColor(QPalette::Dark,            QColor(u"#C0D0DB"_s));
    pal.setColor(QPalette::Shadow,          QColor(u"#8AABBF"_s));
    app->setPalette(pal);

    // ── 4. QSS ────────────────────────────────────────────────────────────────
    app->setStyleSheet(lightStyleSheet() + dockFieldStyleSheet());
}

} // namespace VisivoTheme

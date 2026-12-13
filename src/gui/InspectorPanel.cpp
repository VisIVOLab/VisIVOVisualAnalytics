#include "InspectorPanel.h"
#include "FileSheet.h"
#include "ElideOnResize.h"

#include <QPointer>
#include <QSignalBlocker>

#include <algorithm>
#include <functional>

#include "AssistantPanel.h"
#include "ParametersBadge.h"
#include "ProvenanceWrap.h"
#include "ToolRowText.h"
#include "app/ProductRecipe.h"
#include "app/ProvenanceFollow.h"
#include "theme/DockWidgets.h"
#include "theme/VisivoTheme.h"
#include <QDockWidget>
#include "WorkspaceChrome.h"

#include <QAction>
#include <QButtonGroup>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QDebug>
#include <QFileDialog>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

using visivo::dock::fitPageToViewportWidth;

InspectorPanel::InspectorPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // NOTE: the 1/2/4 + Linked strip lives in the CENTRE toolbar (above the pane
    // splitter), not here — it controls the views, not the panel. Keeping it out
    // of the Inspector also gives the three tabs the full 320px (no truncation).

    // ── Tabs ──────────────────────────────────────────────────────────────────
    m_tabs = new QTabWidget(this);
    // Properties, Analysis, Parameters and Copilot have to fit 320 px: trim the
    // tab padding (the global QSS default was wide enough to force truncation).
    // Scroll arrows would hide the last tab behind them; if a font ever makes
    // the labels wider than the panel they are elided instead, all four still
    // reachable.
    m_tabs->tabBar()->setElideMode(Qt::ElideRight);
    m_tabs->tabBar()->setUsesScrollButtons(false);
    m_tabs->tabBar()->setExpanding(false);
    m_tabs->setStyleSheet(QStringLiteral("QTabBar::tab { padding: 8px 8px; }"));
    root->addWidget(m_tabs, 1);

    // Properties (scrollable — hosts KV rows plus migrated setting sections)
    auto *propsScroll = new QScrollArea(m_tabs);
    m_propsScroll = propsScroll;
    propsScroll->setWidgetResizable(true);
    propsScroll->setFrameShape(QFrame::NoFrame);
    m_propsPage = new QWidget(propsScroll);
    m_propsPage->setObjectName(u"inspectorPropertiesPage"_s);
    m_propsLayout = new QVBoxLayout(m_propsPage);
    // No side margins: each section brings its own, the same as the left dock's.
    m_propsLayout->setContentsMargins(0, 8, 0, 4);
    m_propsLayout->setSpacing(0);
    m_propsLayout->addStretch(1);
    beginIdentityBlock();
    fitPageToViewportWidth(propsScroll, m_propsPage);
    propsScroll->setWidget(m_propsPage);
    m_tabs->addTab(propsScroll, u"Properties"_s);

    // Analysis (scrollable list of tool groups)
    auto *analysisScroll = new QScrollArea(m_tabs);
    analysisScroll->setWidgetResizable(true);
    analysisScroll->setFrameShape(QFrame::NoFrame);
    m_analysisPage = new QWidget(analysisScroll);
    m_analysisLayout = new QVBoxLayout(m_analysisPage);
    m_analysisLayout->setContentsMargins(0, 8, 0, 4);
    m_analysisLayout->setSpacing(0);
    m_analysisLayout->addStretch(1);
    fitPageToViewportWidth(analysisScroll, m_analysisPage);
    analysisScroll->setWidget(m_analysisPage);
    m_tabs->addTab(analysisScroll, u"Analysis"_s);

    // Provenance (scrollable: a tool's settings block plus a long recipe must
    // not squeeze each other into the panel's height)
    auto *provScroll = new QScrollArea(m_tabs);
    provScroll->setWidgetResizable(true);
    provScroll->setFrameShape(QFrame::NoFrame);
    m_provPage = new QWidget(provScroll);
    m_provLayout = new QVBoxLayout(m_provPage);
    m_provLayout->setContentsMargins(4, 8, 4, 4);
    m_provLayout->setSpacing(6);
    m_provTitle = new QLabel(u"Select a product in Session Data."_s, m_provPage);
    m_provTitle->setWordWrap(true);
    m_provTitle->setStyleSheet(
            QStringLiteral("QLabel { color:%1; font-weight:600; }")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurface())));
    m_provBody = new QLabel(m_provPage);
    m_provBody->setWordWrap(true);
    m_provBody->setTextInteractionFlags(Qt::TextSelectableByMouse);
    // showProvenance() puts zero-width spaces into long values so they wrap; a
    // copy out of this label must not carry them into a path or a number, so
    // both ways to copy (the shortcut and the context menu) go through here.
    m_provBody->installEventFilter(this);
    m_provBody->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_provBody, &QLabel::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu menu(m_provBody);
        QAction *copy = menu.addAction(u"Copy"_s);
        copy->setShortcut(QKeySequence::Copy);
        copy->setEnabled(m_provBody->hasSelectedText());
        QAction *chosen = menu.exec(m_provBody->mapToGlobal(pos));
        if (chosen == copy)
            copyProvenanceSelection();
    });
    m_provBody->setStyleSheet(
            QStringLiteral("QLabel { color:%1; font-family:'JetBrains Mono',monospace;"
                           " font-size:11px; }")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    auto *exportBtn = new QPushButton(u"Export recipe as JSON…"_s, m_provPage);
    exportBtn->setCursor(Qt::PointingHandCursor);
    exportBtn->setToolTip(u"Save how this product was made as a visivo-recipe/1 file. "
                          u"File ▸ Replay Recipe… reads it back and runs the same "
                          u"steps on the data open now."_s);
    connect(exportBtn, &QPushButton::clicked, this, [this]() {
        if (m_provParams.isEmpty())
            return;
        const QString path = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile,
                u"Export recipe"_s, u"recipe.json"_s, u"JSON (*.json)"_s);
        if (path.isEmpty())
            return;
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(recipeJson(m_provProduct)).toJson());
        }
    });
    // ── Two halves, one tab ──────────────────────────────────────────────────
    // The tool you have OPEN and the product you have SELECTED both answer the
    // same question - "which numbers produced what I am looking at" - so they
    // live in one place instead of the three the settings used to be spread
    // over (a dock block, a dialog, nowhere). The top half is the active tool's
    // live settings, the bottom half the recorded ones of the selected product.
    // Nothing is lost by merging: the bottom half IS the provenance - still
    // called that, still with its Export recipe button - it just no longer has
    // the tab to itself.
    m_toolCaption = new QLabel(m_provPage);
    m_toolCaption->setStyleSheet(
            QStringLiteral("QLabel { color:%1; font-weight:700; font-size:10px;"
                           " letter-spacing:0.14em; }")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    m_toolCaption->hide();
    m_toolSettingsHost = new QWidget(m_provPage);
    auto *toolHostLayout = new QVBoxLayout(m_toolSettingsHost);
    toolHostLayout->setContentsMargins(0, 0, 0, 0);
    toolHostLayout->setSpacing(4);
    m_toolSettingsHost->hide();
    // Where a settings block waits while its tool is off. Unmounting used to
    // setParent(nullptr), which does not delete the widget but takes it out of
    // every ownership tree: nothing freed it and nothing would have. Parked here
    // it is owned by this panel, hidden, and ready to be mounted again.
    m_toolSettingsParking = new QWidget(m_provPage);
    m_toolSettingsParking->setObjectName(u"toolSettingsParking"_s);
    m_toolSettingsParking->hide();
    m_provCaption = new QLabel(u"PROVENANCE"_s, m_provPage);
    m_provCaption->setStyleSheet(m_toolCaption->styleSheet());

    m_provLayout->addWidget(m_toolCaption);
    m_provLayout->addWidget(m_toolSettingsHost);
    m_provLayout->addWidget(m_provCaption);
    m_provLayout->addWidget(m_provTitle);
    m_provLayout->addWidget(m_provBody);
    m_provLayout->addWidget(exportBtn);
    m_provLayout->addStretch(1);
    fitPageToViewportWidth(provScroll, m_provPage);
    provScroll->setWidget(m_provPage);
    m_parametersTab = m_tabs->addTab(provScroll, u"Parameters"_s);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) { refreshParametersBadge(); });

    // The product the block describes can leave the session (Remove from Session):
    // its name and recipe then describe nothing that exists.
    m_provFollow = new ProvenanceFollow(this);
    connect(m_provFollow, &ProvenanceFollow::gone, this, [this]() { clearProvenance(); });
}

void InspectorPanel::clearProperties()
{
    while (m_propsLayout->count() > 1) {   // keep the trailing stretch
        QLayoutItem *item = m_propsLayout->takeAt(0);
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
    beginIdentityBlock();
}

void InspectorPanel::beginIdentityBlock()
{
    // The rows before the first caption (dataset, type) belong to no section;
    // they sit in a block with the same side margins a section's content has.
    auto *block = new QWidget(m_propsPage);
    auto *l = new QVBoxLayout(block);
    l->setContentsMargins(10, 0, 10, 4);
    l->setSpacing(6);
    m_propsLayout->insertWidget(m_propsLayout->count() - 1, block);
    m_propsTarget = l;
}

QWidget *InspectorPanel::addPropertyCaption(const QString &caption, bool sub)
{
    if (sub) {
        // A sub-caption stays inside the section it sits in.
        auto *lbl = new QLabel(caption, m_propsPage);
        lbl->setStyleSheet(
                QStringLiteral("QLabel { color:%1; font-family:'Lato'; font-size:10px;"
                               " font-weight:600; padding:6px 0 1px 0; }")
                        .arg(QLatin1StringView(VisivoTheme::kSecondary())));
        insertIntoProperties(lbl);
        return lbl;
    }
    // A section: the same collapsible header as the left dock's, and every row
    // added after it goes inside it until the next caption.
    auto *section = new visivo::dock::CollapsibleSection(caption, /*expanded=*/true,
                                                         /*divider=*/false, m_propsPage);
    m_propsLayout->insertWidget(m_propsLayout->count() - 1, section);
    m_propsTarget = section->contentLayout();
    return section;
}

void InspectorPanel::insertIntoProperties(QWidget *w)
{
    m_propsTarget->addWidget(w);
}

void InspectorPanel::applyValueStyle(QLabel *label, const QString &value)
{
    visivo::dock::styleValueLabel(label, value);
}

void InspectorPanel::addPropertyRow(const QString &key, const QString &value)
{
    auto *val = new QLabel;
    applyValueStyle(val, value);
    addPropertyRow(key, static_cast<QWidget *>(val));
}

void InspectorPanel::addPropertyRow(const QString &key, QWidget *valueWidget)
{
    insertIntoProperties(visivo::dock::makeKeyValueRow(key, valueWidget, m_propsPage));
}

void InspectorPanel::setProperties(const QList<QPair<QString, QString>> &rows)
{
    clearProperties();
    for (const auto &kv : rows)
        addPropertyRow(kv.first, kv.second);
}

void InspectorPanel::addPropertiesSection(QWidget *section)
{
    if (!section)
        return;
    section->setParent(m_propsPage);
    // Controls in the section take the size of the left dock's.
    WorkspaceChrome::fitControlsToColumn(section);
    // Inside the section the last caption opened, or before the trailing
    // stretch when there is none.
    insertIntoProperties(section);
    section->show();
}

QVBoxLayout *InspectorPanel::groupLayout(const QString &caption)
{
    if (auto *l = m_groupLayouts.value(caption, nullptr))
        return l;
    // Insert a new group before the trailing stretch. A group is the same
    // collapsible section the left dock and the Properties tab use.
    auto *section = new visivo::dock::CollapsibleSection(caption.toUpper(), /*expanded=*/true,
                                                         /*divider=*/false, m_analysisPage);
    auto *boxLayout = section->contentLayout();
    boxLayout->setSpacing(2);   // a list of tool buttons, not a form
    m_analysisLayout->insertWidget(m_analysisLayout->count() - 1, section);
    m_groupLayouts.insert(caption, boxLayout);
    m_groupCaptions.insert(caption, section);
    return boxLayout;
}

void InspectorPanel::refreshGroupVisibility(const QString &caption)
{
    QVBoxLayout *l = m_groupLayouts.value(caption, nullptr);
    QWidget *cap = m_groupCaptions.value(caption, nullptr);
    if (!l || !cap)
        return;
    // Hidden ON PURPOSE: a widget never shown yet is isHidden() too.
    const auto hiddenOnPurpose = [](const QWidget *w) {
        return w->isHidden() && w->testAttribute(Qt::WA_WState_ExplicitShowHide);
    };
    bool any = false;
    for (int i = 0; i < l->count() && !any; ++i) {
        QWidget *w = l->itemAt(i)->widget();
        any = w && !hiddenOnPurpose(w);
    }
    // The section as a whole: its content is shown or hidden by the user's
    // collapse, which a re-count of the tools must not undo.
    cap->setVisible(any);
}

void InspectorPanel::addAnalysisSection(QWidget *section)
{
    if (!section)
        return;
    section->setParent(m_analysisPage);
    // The page has none; the groups bring their own, and so does a section that is
    // one of the same collapsible sections (its header is then in line with theirs).
    if (!qobject_cast<visivo::dock::CollapsibleSection *>(section))
        section->setContentsMargins(10, 0, 10, 0);
    WorkspaceChrome::fitControlsToColumn(section);
    m_analysisLayout->insertWidget(0, section);   // top of the tab, above the tool groups
}

void InspectorPanel::removeAnalysisSection(QWidget *section, QWidget *newParent)
{
    if (!section)
        return;
    m_analysisLayout->removeWidget(section);
    section->hide();
    section->setParent(newParent);
}

void InspectorPanel::addToolGroup(const QString &caption)
{
    groupLayout(caption);
}

namespace {

/// A tool button that announces itself BEFORE its default action runs.
///
/// QAbstractButton emits clicked() only after nextCheckState() has already
/// triggered the action — so with a default action, a connection on clicked()
/// arrives after a modal dialog has opened AND closed. The Inspector needs to
/// expand onto its Analysis tab first (§4.1.4), which is the whole reason the
/// notification exists, so it has to go out from inside nextCheckState().
class ToolLaunchButton : public QToolButton
{
public:
    ToolLaunchButton(std::function<void()> announce, QWidget *parent)
        : QToolButton(parent), m_announce(std::move(announce))
    {
    }

protected:
    // A checkable action is a setting with a state, not a command: draw the
    // state in front of the label (ToolRowText) so a click that switches it off
    // is seen. Only the drawn text changes; the action still owns the label.
    void paintEvent(QPaintEvent *) override
    {
        QStyleOptionToolButton opt;
        initStyleOption(&opt);
        if (const QAction *a = defaultAction())
            opt.text = ToolRowText::rowLabel(opt.text, showsState(a), a->isChecked());
        QStylePainter p(this);
        p.drawComplexControl(QStyle::CC_ToolButton, opt);
    }

    // The base size measures the label without the mark, so a long checkable
    // label would clip its last letters in a narrow Inspector.
    QSize sizeHint() const override { return withMark(QToolButton::sizeHint()); }
    QSize minimumSizeHint() const override { return withMark(QToolButton::minimumSizeHint()); }

    void nextCheckState() override
    {
        // Guarded: the announcement runs a slot synchronously, and if a future
        // one ever deletes this button the base call below would run on a dead
        // object. Qt's own guard wraps the click, not the inside of an override.
        QPointer<ToolLaunchButton> alive(this);
        if (m_announce)
            m_announce();
        if (!alive)
            return;
        QToolButton::nextCheckState();   // triggers the default action
    }

private:
    // A setting or mode has a mark; a command, and a tool that only opens its
    // panel (ToolRowText::markPanelTool), does not.
    static bool showsState(const QAction *a)
    {
        return a && ToolRowText::showsState(
                a->isCheckable(), a->property(ToolRowText::kPanelToolProperty).toBool());
    }

    QSize withMark(QSize base) const
    {
        if (showsState(defaultAction()))
            base.rwidth() += fontMetrics().horizontalAdvance(ToolRowText::checkMark(true)
                                                             + QLatin1Char(' '));
        return base;
    }

    std::function<void()> m_announce;
};

}  // namespace

void InspectorPanel::addTool(const QString &groupCaption, const QString &label, QAction *action)
{
    QVBoxLayout *g = groupLayout(groupCaption);
    auto *btn = new ToolLaunchButton([this]() { emit toolLaunched(); }, m_analysisPage);
    btn->setText(label);
    btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    btn->setCursor(Qt::PointingHandCursor);
    // Full-width + left-aligned text (matches the section headers above), same
    // treatment as the sidebar tool buttons.
    btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    btn->setStyleSheet(VisivoTheme::sidebarToolButtonStyleSheet());
    if (action) {
        // setDefaultAction, not a hand-rolled connect(changed).
        //
        // The button has to mirror enabled AND checked state now that this tab
        // carries every tool rather than a hand-picked set of dialogs — and a
        // manual connection to QAction::changed() misses every place that
        // updates an action under a QSignalBlocker, of which this codebase has
        // several: clearing a catalogue overlay, cancelling PV Width, the linked
        // blend mode. Qt delivers QEvent::ActionChanged to a default-action
        // button regardless of blocked SIGNALS, so this tracks all of them
        // without a patch at each site.
        //
        // The trade is that the action owns the text; `label` is honoured only
        // when there is no action to take it from.
        btn->setDefaultAction(action);
        // The announcement comes from ToolLaunchButton, before the trigger —
        // see the note there for why clicked() is too late.

        // A DISABLED tool must still be able to say why. Qt does not deliver
        // QEvent::ToolTip to a disabled widget, so the gate's carefully written
        // reasons ("open a 2D image viewer first - the slice overlays there as
        // contours") were invisible exactly when they were needed, and a greyed
        // entry in this list was mute (user report: "why isn't Send Slice to
        // Image Viewer clickable?"). Mouse events over a disabled child go to
        // its parent, so the reason is mirrored onto a wrapper that stays
        // enabled, and kept in step with the action.
        auto *slot = new QWidget(m_analysisPage);
        auto *slotLayout = new QVBoxLayout(slot);
        slotLayout->setContentsMargins(0, 0, 0, 0);
        slotLayout->setSpacing(0);
        slotLayout->addWidget(btn);
        const auto mirrorTip = [slot, action]() {
            slot->setToolTip(action->toolTip());
            // The status bar line on hover, for the same reason as the tooltip.
            slot->setStatusTip(action->statusTip());
        };
        mirrorTip();
        QObject::connect(action, &QAction::changed, slot, mirrorTip);
        g->addWidget(slot);
        // A hidden action hides its entry, as a menu does (setDefaultAction
        // carries text, enabled and checked, not visibility).
        // The first sync is unconditional: a slot never shown yet reads as
        // hidden, so comparing would skip an action the gate hid already.
        const auto mirrorVisible = [this, slot, action, groupCaption]() {
            slot->setVisible(action->isVisible());
            refreshGroupVisibility(groupCaption);
        };
        mirrorVisible();
        QObject::connect(action, &QAction::changed, slot,
                         [slot, action, mirrorVisible]() {
                             const bool hiddenOnPurpose = slot->isHidden()
                                     && slot->testAttribute(Qt::WA_WState_ExplicitShowHide);
                             if (hiddenOnPurpose != !action->isVisible())
                                 mirrorVisible();
                         });
        return;
    }
    g->addWidget(btn);
}

void InspectorPanel::showTab(int index)
{
    if (m_tabs && index >= 0 && index < m_tabs->count())
        m_tabs->setCurrentIndex(index);
}

int InspectorPanel::currentTab() const
{
    return m_tabs ? m_tabs->currentIndex() : -1;
}

int InspectorPanel::propertiesContentHeight() const
{
    return m_propsPage ? m_propsPage->sizeHint().height() : 0;
}

void InspectorPanel::logPropertiesFit()
{
    // Defer to after the first layout pass — at construction the scroll viewport
    // has no real height yet (reads ~30 px), which is meaningless.
    QTimer::singleShot(0, this, [this]() {
        if (!m_propsPage || !m_propsScroll)
            return;
        const int content = m_propsPage->sizeHint().height();
        const int viewport = m_propsScroll->viewport()->height();
        const QRect g = m_propsPage->geometry();
        qDebug().noquote() << QStringLiteral(
                "[step0] Properties fit: widget='%1' geom=%2,%3 %4x%5  contentHint=%6  "
                "viewport=%7  %8")
                .arg(m_propsPage->objectName())
                .arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height())
                .arg(content).arg(viewport)
                .arg(content <= viewport ? u"OK (no scroll)"_s
                                         : u"OVERFLOW → scrolls"_s);
    });
}

bool InspectorPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_provBody && event->type() == QEvent::ShortcutOverride
        && static_cast<QKeyEvent *>(event)->matches(QKeySequence::Copy)) {
        event->accept();   // keep the shortcut ours, then the key press arrives
        return true;
    }
    if (watched == m_provBody && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->matches(QKeySequence::Copy)) {
        copyProvenanceSelection();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void InspectorPanel::copyProvenanceSelection() const
{
    if (m_provBody->hasSelectedText())
        QGuiApplication::clipboard()->setText(m_provBody->selectedText().remove(QChar(0x200B)));
}

QJsonObject InspectorPanel::recipeJson(const AnalysisProduct &p)
{
    // The record itself is ProductRecipe (testable without a widget); the panel
    // only says who is writing it and when.
    return visivo::productRecipe(
            p,
            u"%1 %2"_s.arg(QCoreApplication::applicationName(),
                           QCoreApplication::applicationVersion()),
            QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
}

void InspectorPanel::showProvenance(const AnalysisProduct &product)
{
    showProvenance(product.label.isEmpty() ? product.kind : product.label, product.params);
    m_provProduct = product;   // after: the two-argument form resets it
    m_provFollow->setShown(product.productId);
}

void InspectorPanel::showProvenance(const QString &title, const QVariantMap &params)
{
    m_provParams = params;
    m_provFollow->setShown(QString());
    m_provProduct = AnalysisProduct{};
    m_provProduct.label = title;
    m_provProduct.params = params;
    m_provTitle->setText(title);
    if (params.isEmpty()) {
        m_provBody->setText(u"No recorded parameters for this product."_s);
        return;
    }
    // Same grid as Properties (§3.0c): key left/muted, value right/mono. And a
    // preferred order — Order is the product's identity, so it leads; Channels/Mask
    // are its parameters. Unknown keys follow, in insertion/alpha order.
    QStringList keys;
    for (const QString &k : { u"Order"_s, u"Channels"_s, u"Mask"_s, u"Scope"_s, u"Unit"_s })
        if (params.contains(k))
            keys << k;
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        if (!keys.contains(it.key()))
            keys << it.key();

    const QString muted = QString::fromLatin1(VisivoTheme::kOnSurfaceVariant());
    const QString ink = QString::fromLatin1(VisivoTheme::kOnSurface());
    // Values such as file names, ids and seed lists are long unbroken tokens: a
    // zero-width space at each separator, and inside a long word with none, lets
    // them wrap inside the panel instead of widening the table past its right
    // edge (ProvenanceWrap.h).
    const auto breakable = [](const QString &value) { return visivo::provenance::breakable(value); };
    QString html = u"<table width='100%' cellspacing='0' cellpadding='2'>"_s;
    for (const QString &k : std::as_const(keys)) {
        const QString text = visivo::provenance::valueText(params.value(k));
        const QString keyStyle = QStringLiteral(
                "color:%1; font-family:Lato; font-size:11px; white-space:nowrap;").arg(muted);
        const QString valueStyle = QStringLiteral(
                "color:%1; font-family:\"JetBrains Mono\",\"SF Mono\",monospace; font-size:11px;")
                                           .arg(ink);
        if (visivo::provenance::isLongValue(text)) {
            // A sentence beside its label wraps in a few characters a line: it
            // goes under the label, across the whole width.
            html += QStringLiteral("<tr><td colspan='2' valign='top' style='%1'>%2</td></tr>"
                                   "<tr><td colspan='2' align='left' style='%3'>%4</td></tr>")
                            .arg(keyStyle, k.toHtmlEscaped(), valueStyle, breakable(text));
            continue;
        }
        html += QStringLiteral("<tr><td valign='top' style='%1'>%2</td>"
                               "<td align='right' style='%3'>%4</td></tr>")
                        .arg(keyStyle, k.toHtmlEscaped(), valueStyle, breakable(text));
    }
    html += u"</table>"_s;
    m_provBody->setText(html);
    m_provBody->setTextFormat(Qt::RichText);
}

QString InspectorPanel::activeToolSettings() const
{
    return m_activeToolName;
}

void InspectorPanel::setToolSettings(const QString &toolName, QWidget *settings)
{
    if (!m_toolSettingsHost)
        return;
    auto *layout = qobject_cast<QVBoxLayout *>(m_toolSettingsHost->layout());
    if (!layout)
        return;
    // Re-home whatever was there: the widget belongs to the window, which keeps
    // it alive and reuses it, so it is removed from this layout, never deleted.
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->setParent(m_toolSettingsParking);
            w->hide();
        }
        delete item;
    }
    if (!settings) {
        clearToolSettings();
        return;
    }
    // The same field size as the left dock's, wherever the tool's block comes from.
    WorkspaceChrome::fitControlsToColumn(settings);
    layout->addWidget(settings);
    settings->show();
    *m_toolSettingsShown = settings;
    // A block deleted while on show (its window is closing, its tool was dropped without
    // being released) takes its caption with it instead of leaving an empty header. The
    // handler touches nothing of this panel but what it holds a guard on: it may run while
    // the panel itself is being destroyed.
    if (!settings->property("visivoInspectorWatched").toBool()) {
        settings->setProperty("visivoInspectorWatched", true);
        connect(settings, &QObject::destroyed,
                [shown = m_toolSettingsShown, host = QPointer<QWidget>(m_toolSettingsHost),
                 caption = QPointer<QLabel>(m_toolCaption),
                 panel = QPointer<InspectorPanel>(this)](QObject *gone) {
                    if (*shown != gone)
                        return;
                    *shown = nullptr;
                    if (host)
                        host->hide();
                    if (caption)
                        caption->hide();
                    // The Parameters tab no longer has a tool waiting in it.
                    if (panel) {
                        panel->m_activeToolName.clear();
                        panel->refreshParametersBadge();
                    }
                });
    }
    m_activeToolName = toolName;
    m_toolCaption->setText(toolName.toUpper());
    m_toolCaption->show();
    m_toolSettingsHost->show();
    refreshParametersBadge();
}

void InspectorPanel::refreshParametersBadge()
{
    if (!m_tabs || m_parametersTab < 0)
        return;
    const bool inFront = m_tabs->currentIndex() == m_parametersTab;
    m_tabs->setTabText(m_parametersTab,
                       ParametersBadge::tabText(u"Parameters"_s, m_activeToolName, inFront));
    m_tabs->setTabToolTip(m_parametersTab,
                          ParametersBadge::tabToolTip(m_activeToolName, inFront));
}

void InspectorPanel::clearToolSettings()
{
    m_activeToolName.clear();
    *m_toolSettingsShown = nullptr;
    if (!m_toolSettingsHost)
        return;
    if (auto *layout = qobject_cast<QVBoxLayout *>(m_toolSettingsHost->layout())) {
        while (QLayoutItem *item = layout->takeAt(0)) {
            if (QWidget *w = item->widget()) {
                w->setParent(m_toolSettingsParking);
                w->hide();
            }
            delete item;
        }
    }
    m_toolSettingsHost->hide();
    if (m_toolCaption)
        m_toolCaption->hide();
    refreshParametersBadge();
}

void InspectorPanel::clearProvenance()
{
    m_provParams.clear();
    m_provFollow->setShown(QString());
    m_provProduct = AnalysisProduct{};
    m_provTitle->setText(u"Select a product in Session Data."_s);
    m_provBody->clear();
}

AssistantPanel *InspectorPanel::ensureCopilotTab()
{
    if (!m_copilot) {
        m_copilot = new AssistantPanel(this);
        m_tabs->addTab(m_copilot, u"Copilot"_s);
    }
    return m_copilot;
}


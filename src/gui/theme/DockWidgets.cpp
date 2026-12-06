#include "DockWidgets.h"

#include "DockRowLayout.h"
#include "ElideOnResize.h"
#include "SegmentedToggle.h"
#include "VisivoTheme.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractItemModel>
#include <QAbstractSpinBox>
#include <QBoxLayout>
#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QScreen>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace visivo::dock {

namespace {

/// The right-hand inset a QLineEdit keeps inside its own frame.
constexpr int kLineEditInset = 5;

/// What a combo box draws around its text: the arrow and the paddings.
constexpr int kComboChrome = 28;

/// The row's RowColumnsFilter, as a property of the row.
constexpr const char *kRowFilterProperty = "dockRowFilter";

/// Between the label and the value that was put under it.
constexpr int kStackedGap = 2;

/// Size a read-only line edit (a statistic) to its text. A QLineEdit keeps the
/// width of about 17 characters whatever it holds, and a longer value is scrolled
/// to its END, where the cursor is: "-0.00124432 JY/BEAM" read "00124432 JY/BEAM",
/// sign and leading digits gone. Sized to the text, up to the value column its row
/// gives it, it shows the whole value. Called again when the text or the column
/// changes, so the field both shrinks and grows back.
void refitLineEditToText(QLineEdit *edit)
{
    edit->ensurePolished();
    const QFontMetrics fm = edit->fontMetrics();
    const QString text = edit->text();
    // sizeHint() is 17 'x' wide plus the frame, the margins and the text
    // margins; that overhead is kept, and the text replaces the 17 x.
    const int overhead = edit->sizeHint().width() - 17 * fm.horizontalAdvance(u'x');
    const int wanted = overhead + fm.horizontalAdvance(text) + 1;   // +1: the cursor
    edit->setFixedWidth(fittedValueWidth(wanted, edit->property("dockValueCap").toInt()));
    edit->setCursorPosition(0);
    edit->setToolTip(VisivoTheme::wrappingToolTip(text));
}

void fitLineEditToText(QLineEdit *edit)
{
    refitLineEditToText(edit);
    QObject::connect(edit, &QLineEdit::textChanged, edit, [edit]() { refitLineEditToText(edit); });
}

/// Gives the label column its width when the row is resized: kLabelColumn, less
/// only where the row is too narrow to leave the value its minimum. And puts a
/// value too wide for the column under its label, or back beside it.
class RowColumnsFilter : public QObject
{
public:
    RowColumnsFilter(QWidget *row, QBoxLayout *layout, QLabel *key, QLineEdit *fitted)
        : QObject(row), m_row(row), m_layout(layout), m_key(key), m_fitted(fitted)
    {
        row->installEventFilter(this);
        // So a value that changes its own minimum after the row was shown (a combo
        // that gets a longer entry) can ask for the stacking to be decided again.
        row->setProperty(kRowFilterProperty, QVariant::fromValue(static_cast<QObject *>(this)));
    }

    /// Decide again whether the value sits beside the label or under it.
    void refresh() { updateStacking(); }

    /// The row's value, once it is known (the filter is made with the key).
    void setValue(QWidget *value, bool editable)
    {
        m_value = value;
        m_editable = editable;
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_row && event->type() == QEvent::Resize && m_key) {
            updateStacking();
            const RowColumns c = rowColumns(m_row->width());
            if (m_key->width() != c.label)
                m_key->setFixedWidth(c.label);
            if (m_fitted && m_fitted->property("dockValueCap").toInt() != c.value) {
                // The field is sized from its text again, so it narrows in a narrow
                // dock and takes its width back when the dock is widened.
                m_fitted->setProperty("dockValueCap", c.value);
                refitLineEditToText(m_fitted);
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void updateStacking()
    {
        if (!m_value)
            return;
        const bool stack = dropsUnderLabel(m_row->width(), valueMinWidth(m_value));
        if (stack == m_stacked)
            return;
        m_stacked = stack;
        m_row->setProperty("dockStacked", stack);
        m_layout->setDirection(stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        m_layout->setSpacing(stack ? kStackedGap : kColumnGap);
        // The row's own minimum height is explicit (a layout does not override it), so
        // it grows by the label's line when the value goes under it.
        m_row->setMinimumHeight(rowHeight(m_editable)
                                + (stack ? rowHeight(false) + kStackedGap : 0));
        m_row->updateGeometry();
    }

    QWidget *m_row;
    QBoxLayout *m_layout;
    QLabel *m_key;
    QPointer<QLineEdit> m_fitted;
    QPointer<QWidget> m_value;
    bool m_editable{ true };
    bool m_stacked{ false };
};

}   // namespace

void fitPageToViewportWidth(QScrollArea *scroll, QWidget *page)
{
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Ignored: QScrollArea then takes no minimum width from the page.
    page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
}

QScrollArea *makeDockColumn(QWidget *parent, QVBoxLayout **contentLayout)
{
    auto *scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *page = new QWidget(scroll);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addStretch(1);
    fitPageToViewportWidth(scroll, page);
    scroll->setWidget(page);
    if (contentLayout)
        *contentLayout = layout;
    return scroll;
}

namespace {

/// What a colour-map combo needs to show its longest name whole.
int keptComboFloor(QComboBox *combo)
{
    combo->ensurePolished();
    const QFontMetrics fm(combo->font());
    int widest = 0;
    bool anyIcon = false;
    for (int i = 0; i < combo->count(); ++i) {
        widest = std::max(widest, fm.horizontalAdvance(combo->itemText(i)));
        anyIcon = anyIcon || !combo->itemIcon(i).isNull();
    }
    return widest + (anyIcon ? combo->iconSize().width() + 4 : 0) + kComboChrome;
}

/// The items changed: take the new floor, and let the row it is in decide again
/// whether the combo still fits beside its label.
void refreshKeptCombo(QComboBox *combo)
{
    // A width the caller fixed is left alone, as fitControlsToColumn does.
    if (combo->minimumWidth() != combo->maximumWidth())
        combo->setMinimumWidth(keptComboFloor(combo));
    for (QWidget *w = combo->parentWidget(); w; w = w->parentWidget()) {
        if (auto *filter = qvariant_cast<QObject *>(w->property(kRowFilterProperty))) {
            static_cast<RowColumnsFilter *>(filter)->refresh();
            break;
        }
    }
}

/// Opens a combo's list as wide as its longest choice, when the field is narrower. The theme's
/// lists drop below the field (combobox-popup: 0), and such a list is only as wide as the
/// field, which in a dock is about 150 px: "Automatic (the run's, else cubic spline)" was cut.
class PopupWidthFilter : public QObject
{
public:
    explicit PopupWidthFilter(QComboBox *combo) : QObject(combo), m_combo(combo) {}

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show && m_combo && watched == m_combo->view()->window()) {
            QWidget *popup = m_combo->view()->window();
            const int chrome = popup->width() - m_combo->view()->viewport()->width();
            // The delegate's hint is measured in the field's smaller font and comes out
            // short of what the list draws, so the text is measured here too.
            int widest = m_combo->view()->sizeHintForColumn(0);
            const QFontMetrics fm(m_combo->view()->font());
            for (int i = 0; i < m_combo->count(); ++i)
                widest = std::max(widest, fm.horizontalAdvance(m_combo->itemText(i))
                                                  + m_combo->iconSize().width() + 16);
            const int wanted = widest + chrome;
            const QRect room = m_combo->screen()->availableGeometry();
            const int width = std::min(wanted, room.right() - popup->x());
            if (width > popup->width())
                popup->resize(width, popup->height());
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QPointer<QComboBox> m_combo;
};

void widenPopupToChoices(QComboBox *combo)
{
    if (combo->property("dockPopupWidened").toBool())
        return;
    combo->setProperty("dockPopupWidened", true);
    // The list's window exists from here on, and is the one that is shown each time.
    combo->view()->window()->installEventFilter(new PopupWidthFilter(combo));
}

/// Watches the combo's items, once. Several changes in a row (a map and its
/// separator) are one refresh, made when control returns to the event loop.
void watchKeptCombo(QComboBox *combo)
{
    if (combo->property("dockComboWatched").toBool())
        return;
    combo->setProperty("dockComboWatched", true);
    const QPointer<QComboBox> guard(combo);
    const auto schedule = [guard]() {
        if (!guard || guard->property("dockComboRefreshPending").toBool())
            return;
        guard->setProperty("dockComboRefreshPending", true);
        QMetaObject::invokeMethod(
                guard.data(),
                [guard]() {
                    if (!guard)
                        return;
                    guard->setProperty("dockComboRefreshPending", false);
                    refreshKeptCombo(guard);
                },
                Qt::QueuedConnection);
    };
    if (QAbstractItemModel *model = combo->model()) {
        QObject::connect(model, &QAbstractItemModel::rowsInserted, combo, schedule);
        QObject::connect(model, &QAbstractItemModel::rowsRemoved, combo, schedule);
        QObject::connect(model, &QAbstractItemModel::dataChanged, combo, schedule);
        QObject::connect(model, &QAbstractItemModel::modelReset, combo, schedule);
    }
}

}   // namespace

void fitControlsToColumn(QWidget *w)
{
    if (!w)
        return;
    // Let the controls fit the column, which is a fixed 272 px.
    //
    // What overflows is not the layout, it is the MINIMUM width of individual
    // fields: a QComboBox asks for its longest entry ("MIP (Max Intensity)",
    // "Supergalactic (SGL, SGB)"), and a QDoubleSpinBox with 12 decimals asks
    // for "0.383494066596" plus its buttons. Add a label and the card's margins
    // and the page cannot be drawn in the column however the layout is written,
    // so its right-hand edge was clipped. Each of these is allowed to shrink and
    // elide instead; the full value stays readable by clicking into the field,
    // and a combo's entries are all in its popup.
    // EXPANDING with a small minimum, not Ignored: a field has to be able to
    // shrink to fit the column, and then take every pixel the column leaves it.
    // Ignored does the first and not the second — the fields collapsed to their
    // minimum and the entries read "Ellipsoic", "Comput", "Planck1" with most
    // of the column empty beside them.
    const auto relax = [](QWidget *widget, int minimumWidth) {
        // A width the caller FIXED is a decision, not an accident: minimum ==
        // maximum is what setFixedWidth() leaves behind, and overwriting it
        // would silently undo it.
        if (widget->minimumWidth() == widget->maximumWidth())
            return;
        widget->setMinimumWidth(minimumWidth);
        widget->setSizePolicy(QSizePolicy::Expanding, widget->sizePolicy().verticalPolicy());
    };
    // The compact field both docks share (issue #684): the same height and the
    // same padding in the left dock and in the Inspector. A height the caller
    // FIXED already is left alone, like the width above; the padding and font
    // come from the theme's dockField rule.
    const auto compact = [](QWidget *widget) {
        if (widget->minimumHeight() != widget->maximumHeight())
            widget->setFixedHeight(visivo::dock::kFieldHeight);
        if (!widget->property("dockField").toBool()) {
            widget->setProperty("dockField", true);
            // Already polished (a re-hosted widget): the rule has to be applied.
            if (widget->testAttribute(Qt::WA_WState_Polished)) {
                widget->style()->unpolish(widget);
                widget->style()->polish(widget);
            }
        }
    };
    for (QComboBox *combo : w->findChildren<QComboBox *>()) {
        compact(combo);
        // The minimum is what the combo may shrink TO, not what it will show:
        // four characters plus the arrow, so a long entry no longer sets the
        // width of the whole page. A combo whose short choices must always be
        // read in full says so with the "visivoKeepContentsLength" property and
        // keeps the length it asked for.
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        const bool keep = combo->property("visivoKeepContentsLength").toBool();
        if (!keep)
            combo->setMinimumContentsLength(4);
        // A combo that keeps its contents length does not shrink to the 70 px
        // floor: its minimum is what its longest name needs (text, strip, arrow),
        // so a row that cannot give it that stacks (makeKeyValueRow) instead of
        // eliding the name. Measured from the items, not from a character count,
        // which asked for 150 px for eight characters, and measured again when the
        // items change (the pane adds "More maps..." and a registry map after the
        // row was shown).
        if (keep) {
            relax(combo, keptComboFloor(combo));
            watchKeptCombo(combo);
        } else {
            relax(combo, 70);
        }
        widenPopupToChoices(combo);
    }
    for (QAbstractSpinBox *spin : w->findChildren<QAbstractSpinBox *>()) {
        compact(spin);
        relax(spin, 70);
    }
    for (QLineEdit *edit : w->findChildren<QLineEdit *>()) {
        // Not the editor INSIDE a spin box or an editable combo: that one is
        // sized by its owner, which has already been given a minimum here, and
        // forcing the same 70 px on the inner editor leaves no room for the
        // frame and the buttons around it.
        if (qobject_cast<QAbstractSpinBox *>(edit->parentWidget())
            || qobject_cast<QComboBox *>(edit->parentWidget()))
            continue;
        // A read-only line edit made to read as a value keeps its own size.
        if (!edit->isReadOnly())
            compact(edit);
        relax(edit, 70);
    }
    // And let the forms GIVE them that width. QFormLayout's default on macOS is
    // FieldsStayAtSizeHint: the field column stays at the size hint whatever
    // room there is, so relaxing the minimum alone left the controls at their
    // minimum — a 100 px combo reading "Comput" beside 150 px of empty column.
    for (QFormLayout *form : w->findChildren<QFormLayout *>())
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
}

CollapsibleSection::CollapsibleSection(const QString &title, bool expanded, bool divider,
                                       QWidget *parent)
    : QWidget(parent)
    , m_title(title)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // QPushButton, not QToolButton: Qt's stylesheet `text-align` is honoured by
    // QPushButton and silently ignored by QToolButton, which always centres its
    // label, so the headers came out centred over left-aligned controls.
    m_header = new QPushButton(this);
    m_header->setCheckable(true);
    m_header->setChecked(expanded);
    m_header->setCursor(Qt::PointingHandCursor);
    m_header->setFlat(true);
    // TabFocus: reachable by keyboard, but a click does not take focus.
    m_header->setFocusPolicy(Qt::TabFocus);
    m_header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_header->setStyleSheet(
            QStringLiteral("QPushButton{background:transparent;border:none;color:%1;%2"
                           "padding:8px 14px;text-align:left;}")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()),
                         VisivoTheme::sectionHeaderCss()));
    m_header->setText(sectionHeaderText(m_title, expanded));
    outer->addWidget(m_header);

    m_content = new QWidget(this);
    m_contentLayout = new QVBoxLayout(m_content);
    m_contentLayout->setContentsMargins(10, 0, 10, 8);
    m_contentLayout->setSpacing(6);
    m_content->setVisible(expanded);
    outer->addWidget(m_content);

    if (divider) {
        auto *rule = new QFrame(this);
        rule->setFixedHeight(1);
        rule->setStyleSheet(u"background: rgba(4,138,191,0.20); border:none;"_s);
        outer->addWidget(rule);
    }

    connect(m_header, &QPushButton::toggled, this, [this](bool on) {
        m_header->setText(sectionHeaderText(m_title, on));
        m_content->setVisible(on);
        emit expandedChanged(on);
    });
}

void CollapsibleSection::setTitle(const QString &title)
{
    m_title = title;
    m_header->setText(sectionHeaderText(m_title, m_header->isChecked()));
}

bool CollapsibleSection::isExpanded() const
{
    return m_header->isChecked();
}

void CollapsibleSection::setExpanded(bool expanded)
{
    m_header->setChecked(expanded);
}

void styleValueLabel(QLabel *label, const QString &value)
{
    if (!label)
        return;
    label->setStyleSheet(
            QStringLiteral("color:%1; font-family:'JetBrains Mono','SF Mono',monospace;"
                           " font-size:11px;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurface())));
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    // A long path has no spaces, and a one-line tooltip cut its end off: it is
    // broken into lines; a short value is left exactly as it is.
    label->setToolTip(VisivoTheme::wrappingToolTip(value));
    // A long value (a path, a session UUID) used to widen the whole page: the
    // dock is a fixed width, so the page then scrolled sideways and every SHORT
    // value was pushed out of sight beyond the right edge. Elided with the
    // label's own metrics, the full text in the tooltip; the label takes the
    // width its row gives it and elides to that (issue #502).
    label->setMinimumWidth(1);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    label->setProperty("inspectorFillRow", true);
    ElideOnResize::apply(label, value);
}

QString flatValueCss()
{
    return QStringLiteral("border:none; background:transparent; padding:0; color:%1;"
                          " font-family:'JetBrains Mono','SF Mono',monospace; font-size:11px;")
            .arg(QLatin1StringView(VisivoTheme::kOnSurface()));
}

void styleColourMapCombo(QComboBox *combo)
{
    if (!combo)
        return;
    combo->setIconSize(QSize(kColourMapIconWidth, 12));
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    // Long enough for "CoolWarm"; fitControlsToColumn() would shrink it to four.
    combo->setMinimumContentsLength(kColourMapNameChars);
    combo->setProperty("visivoKeepContentsLength", true);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    combo->setFixedHeight(kFieldHeight);
}

void styleLinkButton(QAbstractButton *button)
{
    if (!button)
        return;
    button->setCursor(Qt::PointingHandCursor);
    button->setStyleSheet(
            QStringLiteral("QAbstractButton{background:transparent;border:none;color:%1;"
                           "font-size:11px;font-weight:600;padding:0 2px;}")
                    .arg(QLatin1StringView(VisivoTheme::kPrimary())));
    if (auto *tool = qobject_cast<QToolButton *>(button))
        tool->setToolButtonStyle(Qt::ToolButtonTextOnly);
    // Exactly as wide as its text as the style sheet draws it (11 px, semi-bold)
    // and its 2 px padding: the style's own size hint adds margins of its own,
    // which took 10 px a row from the field beside it.
    QFont font = button->font();
    font.setPixelSize(11);
    font.setWeight(QFont::DemiBold);
    button->setFixedWidth(QFontMetrics(font).horizontalAdvance(button->text()) + 2 * 2 + 4);
}

QWidget *makeValueWithAction(QWidget *field, QWidget *action, QWidget *parent)
{
    auto *box = new QWidget(parent);
    // The row gives this the value column; it may be narrower than its parts'
    // natural width and then the field is what gives.
    box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    box->setProperty("inspectorFillRow", true);
    auto *h = new QHBoxLayout(box);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(kActionGap);
    if (field)
        h->addWidget(field, 1);
    if (action)
        h->addWidget(action, 0, Qt::AlignVCenter);
    return box;
}

QWidget *makeValuePair(QWidget *first, QWidget *second, QWidget *parent)
{
    auto *box = new QWidget(parent);
    box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    box->setProperty("inspectorFillRow", true);
    auto *h = new QHBoxLayout(box);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(kActionGap);
    for (QWidget *w : { first, second }) {
        if (!w)
            continue;
        // The two share the column equally whatever their own size hints are.
        w->setMinimumWidth(0);
        w->setSizePolicy(QSizePolicy::Ignored, w->sizePolicy().verticalPolicy());
        h->addWidget(w, 1);
    }
    return box;
}

QWidget *makeCheckRow(QWidget *check, QWidget *action, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(kColumnGap);
    if (check)
        h->addWidget(check, 1);
    if (action)
        h->addWidget(action, 0, Qt::AlignVCenter);
    row->setMinimumHeight(rowHeight(true));
    return row;
}

int valueMinWidth(const QWidget *value)
{
    if (!value)
        return 0;
    // A composite (a field and its action, a segmented toggle): what its layout
    // needs. Its own size policy is Ignored so that the row can shrink it, which
    // is exactly why the layout's minimum is the number that matters.
    if (const QLayout *layout = value->layout())
        return layout->minimumSize().width();
    return value->minimumWidth() > 0 ? value->minimumWidth() : value->minimumSizeHint().width();
}

QWidget *makeKeyValueRow(const QString &key, QWidget *value, QWidget *parent)
{
    auto *row = new QWidget(parent);
    row->setProperty("dockKeyValueRow", true);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(kColumnGap);

    auto *k = new QLabel(row);
    k->setObjectName(u"dockRowKey"_s);
    k->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;")
                             .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    // The same width in every row: that is what lines the values up. A key too
    // long for it is elided, whole in the tooltip.
    k->setFixedWidth(kLabelColumn);
    k->setMinimumWidth(1);
    k->setToolTip(key);
    ElideOnResize::apply(k, key, Qt::ElideRight);
    h->addWidget(k, 0, Qt::AlignVCenter);
    auto *fittedEdit = qobject_cast<QLineEdit *>(value);
    auto *columns = new RowColumnsFilter(row, h, k,
                                         fittedEdit && fittedEdit->isReadOnly() ? fittedEdit : nullptr);

    // Detach the value from any previous layout first (re-hosted live widgets),
    // so no stale layout item is left behind in the parked page it came from.
    if (value) {
        if (auto *p = value->parentWidget(); p && p != row)
            if (auto *l = p->layout())
                l->removeWidget(value);
    }

    // A segmented toggle in the value column takes less padding to fit it.
    if (auto *segmented = qobject_cast<SegmentedToggle *>(value))
        segmented->setCompact(true);

    // What kind of value this is decides its height and how it sits.
    bool editable = true;
    if (auto *label = qobject_cast<QLabel *>(value)) {
        // A label that elides to its room takes the row's spare width and puts
        // its text at the right edge; a label added before it is styled (the
        // Unit row is styled on every refresh) is made one here, so an Ignored
        // policy set later cannot leave it with no width.
        editable = false;
        label->setMinimumWidth(1);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        label->setProperty("inspectorFillRow", true);
        h->addWidget(label, 1);
    } else if (auto *edit = qobject_cast<QLineEdit *>(value); edit && edit->isReadOnly()) {
        editable = false;
        edit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        // A line edit keeps a small inset of its own (measured at 5 px on the right
        // at 11 px type), so its text stopped short of where a label's ends. Taken
        // back, the statistics end at the same edge as every other value.
        edit->setTextMargins(0, 0, -kLineEditInset, 0);
        fitLineEditToText(edit);
        h->addWidget(edit, 1, Qt::AlignRight | Qt::AlignVCenter);
    } else if (value) {
        const bool fills = qobject_cast<QComboBox *>(value) || qobject_cast<QAbstractSpinBox *>(value)
                || qobject_cast<QLineEdit *>(value) || qobject_cast<SegmentedToggle *>(value)
                || qobject_cast<QAbstractSlider *>(value)
                || value->property("inspectorFillRow").toBool();
        if (fills)
            h->addWidget(value, 1);
        else
            h->addWidget(value, 1, Qt::AlignRight | Qt::AlignVCenter);
        // A button or a check box is a control as well: it keeps the control's step.
        editable = true;
    }
    row->setMinimumHeight(rowHeight(editable));
    // A text value elides to its column, so it never needs to go under the label.
    if (editable)
        columns->setValue(value, editable);
    // The same fitting a whole page gets: a field shrinks to the value column
    // and takes all of it, so no row is wider than its dock.
    fitControlsToColumn(row);
    return row;
}

QWidget *makeKeyValueRow(const QString &key, const QString &value, QWidget *parent)
{
    auto *label = new QLabel;
    styleValueLabel(label, value);
    return makeKeyValueRow(key, label, parent);
}

QWidget *keyValueRowOf(QWidget *value)
{
    // The value is a direct child of its row, put there by makeKeyValueRow().
    QWidget *row = value ? value->parentWidget() : nullptr;
    return row && row->property("dockKeyValueRow").toBool() ? row : nullptr;
}

void setRowVisible(QWidget *value, bool visible)
{
    if (!value)
        return;
    QWidget *row = keyValueRowOf(value);
    (row ? row : value)->setVisible(visible);
}

void setRowEnabled(QWidget *value, bool enabled)
{
    if (!value)
        return;
    // The row, so the label greys with the control; the value alone when it is
    // not in one.
    QWidget *row = keyValueRowOf(value);
    (row ? row : value)->setEnabled(enabled);
}

void setRowKey(QWidget *value, const QString &key)
{
    QWidget *row = keyValueRowOf(value);
    if (!row)
        return;
    if (auto *k = row->findChild<QLabel *>(u"dockRowKey"_s, Qt::FindDirectChildrenOnly)) {
        k->setToolTip(key);
        ElideOnResize::apply(k, key, Qt::ElideRight);
    }
}

}   // namespace visivo::dock

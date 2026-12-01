#include "DockWidgets.h"

#include "DockRowLayout.h"
#include "ElideOnResize.h"
#include "VisivoTheme.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace visivo::dock {

namespace {

/// The widest a value shown as a line edit may be: the dock is a fixed width,
/// and the key beside it needs the rest.
constexpr int kMaxValueWidth = 190;

/// The right-hand inset a QLineEdit keeps inside its own frame.
constexpr int kLineEditInset = 5;

/// Gives the label column its width when the row is resized: kLabelColumn, less
/// only where the row is too narrow to leave the value its minimum.
class RowColumnsFilter : public QObject
{
public:
    RowColumnsFilter(QWidget *row, QLabel *key, QLineEdit *fitted)
        : QObject(row), m_row(row), m_key(key), m_fitted(fitted)
    {
        row->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_row && event->type() == QEvent::Resize && m_key) {
            const RowColumns c = rowColumns(m_row->width());
            if (m_key->width() != c.label)
                m_key->setFixedWidth(c.label);
            if (m_fitted && m_fitted->property("dockValueCap").toInt() != c.value) {
                // The cap is read by the next refit (a text change); a value already
                // wider than the column is narrowed now.
                m_fitted->setProperty("dockValueCap", c.value);
                if (m_fitted->width() > c.value)
                    m_fitted->setFixedWidth(std::max(1, c.value));
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QWidget *m_row;
    QLabel *m_key;
    QPointer<QLineEdit> m_fitted;
};

/// Size a read-only line edit (a statistic) to its text. A QLineEdit keeps the
/// width of about 17 characters whatever it holds, and a longer value is scrolled
/// to its END, where the cursor is: "-0.00124432 JY/BEAM" read "00124432 JY/BEAM",
/// sign and leading digits gone. Sized to the text, up to kMaxValueWidth, it
/// shows the whole value.
void fitLineEditToText(QLineEdit *edit)
{
    const auto refit = [edit]() {
        edit->ensurePolished();
        const QFontMetrics fm = edit->fontMetrics();
        const QString text = edit->text();
        // sizeHint() is 17 'x' wide plus the frame, the margins and the text
        // margins; that overhead is kept, and the text replaces the 17 x.
        const int overhead = edit->sizeHint().width() - 17 * fm.horizontalAdvance(u'x');
        const int wanted = overhead + fm.horizontalAdvance(text) + 1;   // +1: the cursor
        // Never wider than the value column its row leaves it (set on resize), or
        // a long value would push the row past the dock's edge.
        const int cap = edit->property("dockValueCap").toInt();
        edit->setFixedWidth(std::min({ wanted, kMaxValueWidth, cap > 0 ? cap : kMaxValueWidth }));
        edit->setCursorPosition(0);
        edit->setToolTip(VisivoTheme::wrappingToolTip(text));
    };
    refit();
    QObject::connect(edit, &QLineEdit::textChanged, edit, refit);
}

}   // namespace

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

QWidget *makeKeyValueRow(const QString &key, QWidget *value, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(kColumnGap);

    auto *k = new QLabel(row);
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
    new RowColumnsFilter(row, k, fittedEdit && fittedEdit->isReadOnly() ? fittedEdit : nullptr);

    // Detach the value from any previous layout first (re-hosted live widgets),
    // so no stale layout item is left behind in the parked page it came from.
    if (value) {
        if (auto *p = value->parentWidget(); p && p != row)
            if (auto *l = p->layout())
                l->removeWidget(value);
    }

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
                || qobject_cast<QLineEdit *>(value) || value->property("inspectorFillRow").toBool();
        if (fills)
            h->addWidget(value, 1);
        else
            h->addWidget(value, 1, Qt::AlignRight | Qt::AlignVCenter);
        // A button or a check box is a control as well: it keeps the control's step.
        editable = true;
    }
    row->setMinimumHeight(rowHeight(editable));
    return row;
}

QWidget *makeKeyValueRow(const QString &key, const QString &value, QWidget *parent)
{
    auto *label = new QLabel;
    styleValueLabel(label, value);
    return makeKeyValueRow(key, label, parent);
}

}   // namespace visivo::dock

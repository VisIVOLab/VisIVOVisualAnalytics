#include "ToolResultDialog.h"
#include <QCoreApplication>
#include "ResultGridPlan.h"
#include "ResultPlotRow.h"
#include "ToolResultRecord.h"
#include "theme/VisivoTheme.h"

#include <QDialogButtonBox>
#include <QDynamicPropertyChangeEvent>
#include <QKeyEvent>
#include <QFrame>
#include <QFontMetrics>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QResizeEvent>
#include <QShowEvent>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
// Helpers that return Layout B-tinted theme colors as QStrings, so the QSS
// templates below stay readable.
QString tBg()         { return QString::fromLatin1(VisivoTheme::kSurface()); }
QString tHeaderBg()   { return QString::fromLatin1(VisivoTheme::kSurfaceContainerLow()); }
QString tBorder()     { return QString::fromLatin1(VisivoTheme::kOutline()); }
QString tTitle()      { return QString::fromLatin1(VisivoTheme::kOnSurface()); }
QString tSubtitle()   { return QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()); }
QString tKey()        { return QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()); }
QString tValue()      { return QString::fromLatin1(VisivoTheme::kOnSurface()); }
QString tGroupTitle() { return QString::fromLatin1(VisivoTheme::kPrimary()); }
}

ToolResultDialog::ToolResultDialog(QWidget *parent)
    : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowModality(Qt::NonModal);
    setWindowTitle(u"Analysis Result"_s);
    setMinimumWidth(360);
    setSizeGripEnabled(true);
    // A frameless tool window reads as a "side-sheet" rather than a regular
    // OS dialog — closer to the Layout B intent of attaching analysis output
    // to the viewer rather than spawning loose floating windows.
    setWindowFlag(Qt::Tool, true);

    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setSpacing(0);
    outerLayout->setContentsMargins(0, 0, 0, 0);

    // Outer container styling (matches Layout B's surface ramp).
    setStyleSheet(
            QStringLiteral("ToolResultDialog { background: %1; }").arg(tBg()));

    // ── Header ───────────────────────────────────────────────────────────────
    auto *headerWidget = new QWidget();
    m_header = headerWidget;
    headerWidget->setObjectName(u"toolResultHeader"_s);
    headerWidget->setStyleSheet(
            u"QWidget#toolResultHeader {"
            u"  background: %1;"
            u"  border-bottom: 1px solid %2;"
            u"}"_s.arg(tHeaderBg(), tBorder()));

    auto *headerLayout = new QVBoxLayout(headerWidget);
    headerLayout->setContentsMargins(16, 12, 16, 12);
    headerLayout->setSpacing(3);

    m_titleLabel = new QLabel();
    m_titleLabel->setStyleSheet(
            u"font-size: 14px; font-weight: bold; color: %1; background: transparent;"_s
                    .arg(tTitle()));
    headerLayout->addWidget(m_titleLabel);

    m_subtitleLabel = new QLabel();
    m_subtitleLabel->setStyleSheet(
            u"font-size: 11px; color: %1; background: transparent;"_s.arg(tSubtitle()));
    m_subtitleLabel->setWordWrap(true);
    m_subtitleLabel->hide();
    headerLayout->addWidget(m_subtitleLabel);

    m_staleLabel = new QLabel();
    m_staleLabel->setStyleSheet(
            u"font-size: 11px; color: %1; background: transparent;"_s.arg(
                    QString::fromLatin1(VisivoTheme::kWarning())));
    m_staleLabel->setWordWrap(true);
    m_staleLabel->hide();
    headerLayout->addWidget(m_staleLabel);

    outerLayout->addWidget(headerWidget);

    // ── Scrollable body ───────────────────────────────────────────────────────
    auto *scrollArea = new QScrollArea();
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);
    scrollArea->setStyleSheet(u"QScrollArea { background: %1; border: none; }"_s.arg(tBg()));

    auto *bodyWidget = new QWidget();
    bodyWidget->setStyleSheet(u"background: %1;"_s.arg(tBg()));
    m_bodyLayout = new QVBoxLayout(bodyWidget);
    m_bodyLayout->setContentsMargins(14, 12, 14, 12);
    m_bodyLayout->setSpacing(10);
    m_bodyLayout->addStretch();   // kept last; the content goes before it (rebuild)

    m_scroll = scrollArea;
    scrollArea->viewport()->installEventFilter(this);   // a new room: lay the sections out again
    scrollArea->setWidget(bodyWidget);
    outerLayout->addWidget(scrollArea, 1);

    // ── Footer ────────────────────────────────────────────────────────────────
    auto *footer = new QWidget();
    m_footer = footer;
    footer->setStyleSheet(
            u"QWidget { background: %1; border-top: 1px solid %2; }"_s
                    .arg(tHeaderBg(), tBorder()));
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(12, 8, 12, 8);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    footerLayout->addWidget(buttons);

    outerLayout->addWidget(footer);
}

bool ToolResultDialog::event(QEvent *event)
{
    if (event->type() == QEvent::DynamicPropertyChange) {
        auto *change = static_cast<QDynamicPropertyChangeEvent *>(event);
        if (change->propertyName() == ResultPlotRow::kHostedProperty
            && property(ResultPlotRow::kHostedProperty).toBool()) {
            if (m_footer)
                m_footer->hide();
            setSizeGripEnabled(false);
            setMinimumWidth(0);
            // The tab names the result and the row is low: a slim header, no title line, and a
            // body without wide margins (#948).
            if (m_titleLabel)
                m_titleLabel->hide();
            if (auto *lay = qobject_cast<QVBoxLayout *>(m_header ? m_header->layout() : nullptr)) {
                lay->setContentsMargins(10, 4, 10, 4);
                lay->setSpacing(1);
            }
            m_bodyLayout->setContentsMargins(8, 6, 8, 6);
            m_bodyLayout->setSpacing(4);
            m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            rebuild();   // the low row is wide, not tall: the sections go side by side
        }
    }
    return QDialog::event(event);
}

void ToolResultDialog::done(int result)
{
    if (property(ResultPlotRow::kHostedProperty).toBool())
        return;
    QDialog::done(result);
}

void ToolResultDialog::keyPressEvent(QKeyEvent *event)
{
    if (property(ResultPlotRow::kHostedProperty).toBool()
        && (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Return
            || event->key() == Qt::Key_Enter)) {
        event->ignore();
        return;
    }
    QDialog::keyPressEvent(event);
}

void ToolResultDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (property(ResultPlotRow::kHostedProperty).toBool())
        return;                        // a tab of the row: placed by it
    if (m_anchored) return;            // only on first show
    if (!parentWidget()) return;       // free-floating fallback if parentless

    // Anchor as a side-sheet on the right edge of the top-level parent. Both
    // WIDTH and HEIGHT are driven by the content — narrow tools (PV info)
    // stay compact, dense ones (Region Analysis: 8 stat rows + a note)
    // get the room they need without forcing the user to scroll inside the
    // sheet for what is fundamentally a short fixed-size report.
    QWidget *root = parentWidget()->window();
    if (!root) return;
    const QRect parentGeo = root->geometry();

    // Force the layout to compute the preferred size now that all sections
    // have been added (addSection() runs BEFORE show()). adjustSize() polls
    // sizeHint() and resizes the dialog to it.
    adjustSize();
    const QSize natural = sizeHint();
    // Width: take the content's preferred width, clamped to a sensible
    // legibility range. Old cap of 460 was too tight for monospace value
    // columns ("Mean = 0.014592503") and forced wrapping that made the
    // sheet look cramped. 620 is comfortable on a 1080p+ screen without
    // dominating the viewer.
    const int parentQuarter = parentGeo.width() / 4;
    const int width = qBound(420,
                             qMax(natural.width(), parentQuarter),
                             qMax(540, qMin(parentGeo.width() / 3, 720)));
    // Height: also content-driven. Cap at parent height — the inner
    // QScrollArea takes over if the content genuinely doesn't fit.
    const int height = qBound(220, natural.height(), parentGeo.height());

    int x = parentGeo.right() - width + 1;
    int y = parentGeo.top();

    // Keep the sheet on-screen if the parent is right-aligned to the display.
    if (auto *scr = root->screen()) {
        const QRect avail = scr->availableGeometry();
        x = qMin(x, avail.right() - width);
        y = qMax(y, avail.top());
    }

    setGeometry(x, y, width, height);
    m_anchored = true;
}

void ToolResultDialog::setTitle(const QString &title)
{
    if (m_titleLabel) {
        m_titleLabel->setText(title);
        setWindowTitle(title);
    }
}

void ToolResultDialog::setStaleNote(const QString &note)
{
    if (m_staleLabel) {
        m_staleLabel->setText(note);
        m_staleLabel->setVisible(!note.isEmpty());
    }
}

void ToolResultDialog::setSubtitle(const QString &subtitle)
{
    if (m_subtitleLabel) {
        m_subtitleLabel->setText(subtitle);
        m_subtitleLabel->setVisible(!subtitle.isEmpty());
    }
}

void ToolResultDialog::addSection(const QString &sectionTitle,
                                  const QList<QPair<QString, QString>> &rows)
{
    if (!m_bodyLayout || rows.isEmpty())
        return;
    m_data.push_back({ sectionTitle, rows });
    rebuild();
}

bool ToolResultDialog::hosted() const
{
    return property(ResultPlotRow::kHostedProperty).toBool();
}

namespace {
QFont keyFont()
{
    QFont f;
    f.setPixelSize(11);
    return f;
}
QFont valueFont()
{
    QFont f;
    f.setFamilies({ u"JetBrains Mono"_s, u"SF Mono"_s, u"Menlo"_s, u"monospace"_s });
    f.setStyleHint(QFont::Monospace);
    f.setPixelSize(11);
    return f;
}

QLabel *keyLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setStyleSheet(u"color: %1; font-size: 11px; background: transparent;"_s.arg(tKey()));
    return l;
}

QLabel *valueLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setStyleSheet(u"color: %1; font-size: 11px; background: transparent; "
                     u"font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"_s.arg(tValue()));
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

QGroupBox *sectionBox(const QString &title)
{
    auto *box = new QGroupBox(title);
    box->setStyleSheet(
            u"QGroupBox {"
            u"  background: transparent;"
            u"  border: 1px solid %1;"
            u"  border-radius: 6px;"
            u"  margin-top: 10px;"
            u"  color: %2;"
            u"  font-weight: 700;"
            u"  font-size: 10px;"
            u"  letter-spacing: 0.10em;"
            u"}"
            u"QGroupBox::title {"
            u"  subcontrol-origin: margin;"
            u"  left: 10px;"
            u"  padding: 0 6px;"
            u"  text-transform: uppercase;"
            u"}"_s.arg(tBorder(), tGroupTitle()));
    return box;
}

constexpr int kKeyValueGap = 10;    // between a key and its value
constexpr int kColumnGap = 22;      // between two pair-columns of a box
constexpr int kBoxGap = 8;          // between boxes
constexpr int kBoxPad = 16;         // a box's left and right margins
constexpr int kBoxTop = 20;         // its title and top margin
constexpr int kBoxBottom = 4;
constexpr int kRowGap = 2;
}   // namespace

void ToolResultDialog::rebuild()
{
    if (!m_bodyLayout || !m_scroll)
        return;
    const bool hosted = this->hosted();
    namespace rg = visivo::resultgrid;

    // The room: what the scroll area shows, less the margins; the vertical scroll bar's width is
    // kept back always, so that one appearing does not change the plan (and the plan, the bar).
    const int barExtent = style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    const int margins = hosted ? 16 : 28;
    const int viewW = m_scroll->viewport()->width();
    const int availW = viewW > 0 ? std::max(160, m_scroll->width() - barExtent - margins - 2) : 0;

    const QFontMetrics kfm(keyFont()), vfm(valueFont());

    // What is a figure, what is a paragraph.
    struct Part
    {
        QString title;
        QList<QPair<QString, QString>> figures;
    };
    QList<Part> parts;
    QStringList notes;
    for (const SectionData &d : std::as_const(m_data)) {
        Part part{ d.title, {} };
        for (const auto &row : d.rows) {
            if (hosted && rg::isNoteRow(row.first, row.second))
                notes << (row.first.trimmed().isEmpty() ? row.second
                                                        : row.first.trimmed() + u": "_s + row.second);
            else
                part.figures.append(row);
        }
        if (!part.figures.isEmpty() || !hosted)
            parts.append(part);
    }

    // The plan: one column of boxes stacked (a side sheet), or side by side.
    std::vector<rg::SectionPlan> plan(static_cast<std::size_t>(parts.size()));
    int keyCap = 100000;
    if (hosted) {
        // A key longer than the room is cut (its tooltip has it whole): a one-column box
        // must never be wider than the window.
        int widestValue = 0;
        for (const Part &part : std::as_const(parts))
            for (const auto &row : part.figures)
                widestValue = std::max(widestValue, vfm.horizontalAdvance(row.second));
        keyCap = availW > 0 ? std::max(60, availW - kBoxPad - kKeyValueGap - widestValue) : 100000;
        std::vector<rg::SectionSpec> specs;
        for (const Part &part : std::as_const(parts)) {
            int keyW = 0, valW = 0;
            for (const auto &row : part.figures) {
                keyW = std::max(keyW, std::min(keyCap, kfm.horizontalAdvance(row.first + u":"_s)));
                valW = std::max(valW, vfm.horizontalAdvance(row.second));
            }
            specs.push_back({ static_cast<int>(part.figures.size()), keyW + kKeyValueGap + valW });
        }
        // As flat as the width allows: the row is wide and low, and what it needs in height is
        // then measured below and asked of the row, so the plan does not depend on the height
        // the row happens to have (no scroll bar, and no loop of the two).
        plan = rg::planSections(specs, availW > 0 ? availW : 100000, 1, kBoxGap, kColumnGap, kBoxPad);
    }

    QString key = hosted ? u"hosted"_s : u"sheet"_s;
    key += u"|%1"_s.arg(availW > 0 ? 1 : 0);
    for (std::size_t i = 0; i < plan.size(); ++i)
        key += u"|%1,%2"_s.arg(plan[i].columns).arg(plan[i].line);
    key += u"|n%1|d%2"_s.arg(notes.size()).arg(m_data.size());
    if (hosted)
        key += u"|w%1"_s.arg(availW);   // the paragraphs re-wrap with the width
    if (key == m_builtKey && m_content)
        return;
    m_builtKey = key;

    // Rebuilt whole: it is a few dozen labels.
    if (m_content) {
        m_bodyLayout->removeWidget(m_content);
        m_content->hide();
        m_content->deleteLater();
    }
    m_content = new QWidget();
    m_content->setStyleSheet(u"background: transparent;"_s);
    auto *column = new QVBoxLayout(m_content);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(hosted ? 4 : 10);

    // The boxes: one grid of boxes, a line each.
    auto *boxes = new QGridLayout();
    boxes->setContentsMargins(0, 0, 0, 0);
    boxes->setHorizontalSpacing(kBoxGap);
    boxes->setVerticalSpacing(kBoxGap);
    int perLine[16] = {};
    for (int i = 0; i < parts.size(); ++i) {
        const Part &part = parts[i];
        QGroupBox *box = sectionBox(part.title);
        auto *grid = new QGridLayout(box);
        if (hosted)
            grid->setContentsMargins(kBoxPad / 2, kBoxTop - 6, kBoxPad / 2, kBoxBottom);
        else
            grid->setContentsMargins(12, 14, 12, 10);
        grid->setHorizontalSpacing(hosted ? kKeyValueGap : 12);
        grid->setVerticalSpacing(hosted ? kRowGap : 6);
        const int columns = hosted ? plan[static_cast<std::size_t>(i)].columns : 1;
        const int count = static_cast<int>(part.figures.size());
        for (int r = 0; r < count; ++r) {
            const auto cell = rg::cellFor(r, count, columns);
            const QString fullKey = part.figures[r].first + u":"_s;
            QLabel *k = keyLabel(kfm.elidedText(fullKey, Qt::ElideRight, keyCap), box);
            if (k->text() != fullKey)
                k->setToolTip(fullKey);
            grid->addWidget(k, cell.row, cell.column * 3, Qt::AlignRight | Qt::AlignVCenter);
            grid->addWidget(valueLabel(part.figures[r].second, box), cell.row, cell.column * 3 + 1,
                            Qt::AlignLeft | Qt::AlignVCenter);
        }
        for (int c = 0; c < columns - 1; ++c)
            grid->setColumnMinimumWidth(c * 3 + 2, std::max(0, kColumnGap - 2 * kKeyValueGap));
        grid->setColumnStretch(columns * 3, 1);
        if (hosted) {
            const int line = std::min(plan[static_cast<std::size_t>(i)].line, 15);
            boxes->addWidget(box, line, perLine[line]++, Qt::AlignTop);
        } else {
            boxes->addWidget(box, i, 0);
        }
    }
    int widest = 1;
    for (int n : perLine)
        widest = std::max(widest, n);
    if (hosted)
        boxes->setColumnStretch(widest, 1);   // the boxes keep to the left
    column->addLayout(boxes);

    // The notes: paragraphs as wide as the window, wrapped, never cut.
    for (const QString &note : std::as_const(notes)) {
        auto *l = new QLabel(note, m_content);
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l->setStyleSheet(u"color: %1; font-size: 11px; background: transparent;"_s.arg(tKey()));
        l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        // A wrapped label's minimum height is its height at the narrowest width (one word to
        // a line), which a scroll area takes as the content's least height: a blank tail a
        // screen tall. Its height at the width it is given is exact (as wide as the room,
        // never wider, so a wider real width only leaves a spare line).
        l->ensurePolished();
        l->setFixedHeight(availW > 0 ? l->heightForWidth(availW) : l->sizeHint().height());
        column->addWidget(l);
    }
    m_bodyLayout->insertWidget(0, m_content);
    m_content->show();

    // What the whole of it needs, measured on what was just built (the boxes' real chrome and
    // the paragraphs' real wrapped lines, not an estimate): the body's margins and spacing,
    // the header, and the scroll area's frame. The results row reads it as this page's
    // minimum height and grows to it.
    if (hosted && availW > 0) {
        const QMargins bm = m_bodyLayout->contentsMargins();
        // The content is exactly this tall: a scroll area otherwise sizes it from minimum
        // hints and height-for-width guesses that can disagree (a blank tail to scroll to).
        // A page of numbers only (the noise report) has no wrapping child, so the layout has no
        // height for a width (-1): its plain hint is then its height, never a collapsed page.
        const int contentH = column->hasHeightForWidth() ? column->totalHeightForWidth(availW)
                                                         : column->sizeHint().height();
        m_content->setFixedHeight(contentH);
        int need = bm.top() + bm.bottom() + contentH + 4;
        if (m_header && m_header->layout())
            need += m_header->layout()->hasHeightForWidth()
                    ? m_header->layout()->totalHeightForWidth(width())
                    : m_header->sizeHint().height();
        if (need != m_neededHeight) {
            m_neededHeight = need;
            updateGeometry();
            QCoreApplication::postEvent(this, new QEvent(QEvent::LayoutRequest));
        }
    }
}

QSize ToolResultDialog::minimumSizeHint() const
{
    QSize hint = QDialog::minimumSizeHint();
    // The measured height replaces the layout's: that one takes a wrapped label (the
    // subtitle) at its narrowest, which is far taller than the row needs.
    if (hosted() && m_neededHeight > 0)
        hint.setHeight(m_neededHeight);
    return hint;
}

bool ToolResultDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && m_scroll && watched == m_scroll->viewport() && hosted())
        rebuild();
    return QDialog::eventFilter(watched, event);
}

QVariantMap ToolResultDialog::makeRecord(
        const QString &title, const QString &subtitle,
        const QList<QPair<QString, QList<QPair<QString, QString>>>> &sections)
{
    return visivo::encodeResultRecord(title, subtitle, sections);
}

void ToolResultDialog::applyRecord(const QVariantMap &record)
{
    setTitle(visivo::recordTitle(record));
    const QString subtitle = visivo::recordSubtitle(record);
    if (!subtitle.isEmpty())
        setSubtitle(subtitle);
    for (const visivo::ResultSection &section : visivo::decodeResultSections(record))
        addSection(section.first, section.second);
}

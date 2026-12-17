#include "IsoLegend.h"

#include "ColourBarColumn.h"

#include <QEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace {
constexpr int kTop = 44;      // clear of the view's header controls
constexpr int kPad = 8;
constexpr int kSwatch = 12;
constexpr int kGap = 6;
}

IsoLegend::IsoLegend(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_TranslucentBackground);
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setPointSizeF(10.0);
    setFont(f);
    hide();
}

void IsoLegend::attachTo(QWidget *host)
{
    if (!host || host == parentWidget())
        return;
    if (QWidget *current = parentWidget())
        current->removeEventFilter(this);
    const bool shown = !isHidden();
    setParent(host);
    host->installEventFilter(this);
    setVisible(shown);   // setParent() hides a widget
    reposition();
}

void IsoLegend::setLevels(const QVector<visivo::isolevels::Level> &levels, const QString &unit)
{
    m_levels = levels;
    m_unit = unit;
    reposition();
    update();
}

QString IsoLegend::rowText(const visivo::isolevels::Level &level, bool compact)
{
    const QString value = visivo::isolevels::label(level.value);
    if (compact)
        return value;
    return QStringLiteral("%1   %2 %").arg(value).arg(static_cast<int>(std::lround(level.opacity * 100.0)));
}

bool IsoLegend::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == parentWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
        reposition();
    return QWidget::eventFilter(obj, event);
}

void IsoLegend::reposition()
{
    this->relayout();
    if (auto *column = qobject_cast<ColourBarColumn *>(parentWidget()))
        column->refit();   // the strip is as wide as what stands in it
}

void IsoLegend::relayout()
{
    QWidget *p = parentWidget();
    if (!p)
        return;
    namespace il = visivo::isolegend;
    const QFontMetrics fm(font());
    // Header: the name, and the unit once under it (not on every row).
    int headerW = fm.horizontalAdvance(QStringLiteral("Isosurfaces"));
    if (!m_unit.isEmpty())
        headerW = std::max(headerW, fm.horizontalAdvance(m_unit));
    int fullText = headerW, compactText = headerW;
    for (const auto &level : m_levels) {
        fullText = std::max(fullText, kSwatch + kGap + fm.horizontalAdvance(rowText(level, false)));
        compactText = std::max(compactText, kSwatch + kGap + fm.horizontalAdvance(rowText(level, true)));
    }
    // The strip's own pane (the column's host), not the strip: its form depends on the room.
    const QWidget *pane = p->parentWidget() ? p->parentWidget() : p;
    const il::Placement plan = m_levels.isEmpty()
            ? il::Placement{}
            : il::place(pane->width(), ColourBarColumn::barsReach(p), kPad + fullText + kPad,
                        kPad + compactText + kPad, ColourBarColumn::anySlim(p));
    m_form = plan.form;
    const int kMargin = plan.margin;   // as the bars' own, slim or not
    m_rightOffset = plan.rightOffset;
    if (plan.form == il::Form::Hidden) {
        m_rowsShown = -1;
        setGeometry(p->width() - kMargin - m_rightOffset, kTop, 0, 0);
        return;
    }
    // The rows that fit above the host's bottom reserve (the 3-D view's channel
    // slider, ColourBarColumn::setBottomReserve); the others are counted in a
    // last "+N more" row, highest levels kept.
    const int headerRows = m_unit.isEmpty() ? 1 : 2;
    const int rowHeight = fm.height() + 2;
    const int room = p->height() - kTop - std::max(kMargin, ColourBarColumn::bottomReserveOf(p))
            - (kPad + headerRows * fm.height() + 4 + kPad);
    const int total = static_cast<int>(m_levels.size());
    m_rowsShown = il::rowsThatFit(total, room, rowHeight);
    if (m_rowsShown < 0) {
        m_form = il::Form::Hidden;
        setGeometry(p->width() - kMargin - m_rightOffset, kTop, 0, 0);
        return;
    }
    const int w = plan.width;   // the "+N more" line is elided to it when painted
    const int rows = m_rowsShown + (m_rowsShown < total ? 1 : 0);
    const int h = kPad + headerRows * fm.height() + 4 + rows * rowHeight + kPad;
    setGeometry(p->width() - w - kMargin - m_rightOffset, kTop, w, h);
    raise();   // above the render surface
}

void IsoLegend::paintEvent(QPaintEvent *)
{
    if (m_levels.isEmpty() || m_rowsShown < 0 || m_form == visivo::isolegend::Form::Hidden)
        return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QFontMetrics fm(font());
    const QColor textColour(235, 235, 235);
    const QColor halo(0, 0, 0, 190);
    const auto label = [&painter, textColour, halo](int x, int y, const QString &text) {
        painter.setPen(halo);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx != 0 || dy != 0)
                    painter.drawText(x + dx, y + dy, text);
        painter.setPen(textColour);
        painter.drawText(x, y, text);
    };
    int y = kPad + fm.ascent();
    label(kPad, y, QStringLiteral("Isosurfaces"));
    if (!m_unit.isEmpty()) {
        y += fm.height();
        label(kPad, y, m_unit);
    }
    y += fm.height() + 4;
    const bool compact = m_form == visivo::isolegend::Form::Compact;
    // Highest level first: the inner surface of an emission peak is the top row.
    const int total = static_cast<int>(m_levels.size());
    const int last = total - std::min(m_rowsShown, total);
    for (int i = total - 1; i >= last; --i) {
        const auto &level = m_levels[i];
        const int top = y - fm.ascent() + (fm.height() - kSwatch) / 2;
        painter.setPen(QPen(halo, 3.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(kPad, top, kSwatch, kSwatch);
        painter.setPen(QColor(255, 255, 255, 160));
        painter.setBrush(level.colour);
        painter.drawRect(kPad, top, kSwatch, kSwatch);
        label(kPad + kSwatch + kGap, y, rowText(level, compact));
        y += fm.height() + 2;
    }
    if (last > 0)
        label(kPad, y, fm.elidedText(moreText(last), Qt::ElideRight, width() - 2 * kPad));
}

QString IsoLegend::moreText(int hidden)
{
    return QStringLiteral("+%1 more (Inspector)").arg(hidden);
}

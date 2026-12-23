// LineFitSettings.cpp
// See LineFitSettings.h.

#include "LineFitSettings.h"

#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QEvent>
#include <QResizeEvent>
#include <QSettings>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
namespace lf = visivo::linefit;

namespace {

/// "Velocity (km/s)" -> "km/s".
QString unitOf(const QString &label)
{
    const qsizetype open = label.lastIndexOf(u'(');
    const qsizetype close = label.lastIndexOf(u')');
    return open >= 0 && close > open ? label.mid(open + 1, close - open - 1).trimmed() : QString();
}

QString withUnit(const QString &name, const QString &unit)
{
    return unit.isEmpty() ? name : u"%1 (%2)"_s.arg(name, unit);
}

/// Draws and measures the results table's cells with ONE text layout, so a row is as
/// tall as the text really painted in it. The style's own item drawing measured with
/// one font (the application's, 13 pt) and painted with another (the style sheet's,
/// 13 px), and it replaces the last visible line of a cell that is a line short by
/// "1.5052e+06 ± ..."; this delegate has no elision at all and wraps at the spaces.
class ResultCellDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    static constexpr int kPadX = 4;   // each side
    static constexpr int kPadY = 3;   // above and below
    static constexpr int kSlack = 2;  // a pixel or two the layout and the painter may differ by

    /// Height of the cell @p index laid out in a column @p columnWidth wide. @p base
    /// is the font and palette of the view; the item's own font (a bold name) wins.
    int heightFor(const QStyleOptionViewItem &base, const QModelIndex &index, int columnWidth) const
    {
        QStyleOptionViewItem opt = base;
        initStyleOption(&opt, index);
        const QFontMetrics fm(opt.font);
        const int room = std::max(1, columnWidth - 2 * kPadX - kSlack);
        const int text = fm.boundingRect(QRect(0, 0, room, 100000),
                                         Qt::TextWordWrap | Qt::AlignLeft, opt.text).height();
        return std::max(text, fm.lineSpacing()) + 2 * kPadY + kSlack;
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QFontMetrics fm(opt.font);
        // The header asks for a column's width with no room given: the text on a line.
        const int width = fm.horizontalAdvance(opt.text) + 2 * kPadX + 2 * kSlack;
        const int rows = opt.rect.width() > 0 ? heightFor(option, index, opt.rect.width())
                                              : fm.lineSpacing() + 2 * kPadY + kSlack;
        return QSize(width, rows);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QString text = opt.text;
        opt.text.clear();   // the style paints the cell's background and grid, not the text
        const QWidget *owner = opt.widget;
        (owner ? owner->style() : QApplication::style())
                ->drawControl(QStyle::CE_ItemViewItem, &opt, painter, owner);
        painter->save();
        painter->setClipRect(option.rect);
        painter->setFont(opt.font);
        painter->setPen(opt.palette.color(QPalette::Text));
        painter->drawText(option.rect.adjusted(kPadX, kPadY, -kPadX, -kPadY),
                          Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignVCenter, text);
        painter->restore();
    }
};

/// A combo that shows what it holds: it asks for the width of its longest choice,
/// so a row in the Inspector wraps rather than leave it a few characters ("Line"
/// for "Linear").
void showWholeChoices(QComboBox *combo)
{
    combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    combo->setMinimumContentsLength(0);
    combo->ensurePolished();
    combo->setMinimumWidth(combo->sizeHint().width());
}

}   // namespace

LineFitSettings::LineFitSettings(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    m_source = new QLabel(this);
    m_source->setWordWrap(true);
    m_source->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(m_source);

    // Label above or beside the field, whichever fits the Inspector's column: the
    // one-line "Components [n]  Baseline [combo]" strip cut "Components" and shrank
    // the combo to "Line".
    auto *top = new QFormLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setHorizontalSpacing(8);
    top->setVerticalSpacing(4);
    top->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    top->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_count = new QSpinBox(this);
    m_count->setRange(1, lf::kMaxComponents);
    m_count->setValue(2);
    m_count->setToolTip(u"How many lines are fitted together, 1 to %1."_s.arg(lf::kMaxComponents));
    top->addRow(u"Components"_s, m_count);
    m_baseline = new QComboBox(this);
    m_baseline->addItem(u"None"_s, u"none"_s);
    m_baseline->addItem(u"Constant"_s, u"constant"_s);
    m_baseline->addItem(u"Linear"_s, u"linear"_s);
    m_baseline->setCurrentIndex(2);
    m_baseline->setToolTip(u"A flat or sloping continuum fitted with the lines."_s);
    showWholeChoices(m_baseline);
    top->addRow(u"Baseline"_s, m_baseline);
    layout->addLayout(top);

    for (int i = 0; i < lf::kMaxComponents; ++i) {
        Row &row = m_rows[i];
        row.frame = new QFrame(this);
        row.frame->setFrameShape(QFrame::StyledPanel);
        auto *col = new QVBoxLayout(row.frame);
        col->setContentsMargins(6, 4, 6, 4);
        col->setSpacing(3);

        auto *head = new QHBoxLayout;
        head->setSpacing(6);
        auto *title = new QLabel(u"<b>Line %1</b>"_s.arg(i + 1), row.frame);
        head->addWidget(title);
        row.type = new QComboBox(row.frame);
        row.type->addItem(u"Gaussian"_s, u"gaussian"_s);
        row.type->addItem(u"Lorentzian"_s, u"lorentzian"_s);
        showWholeChoices(row.type);
        head->addWidget(row.type, 1);
        row.pick = new QPushButton(u"Drag range"_s, row.frame);
        row.pick->setCheckable(true);
        row.pick->setToolTip(
                u"Drag a span across this line on the profile: the fit starts its centre, "
                u"width and height from the data inside it. Without one, or typed values, "
                u"the lines are found automatically."_s);
        head->addWidget(row.pick);
        col->addLayout(head);

        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(6);
        grid->setVerticalSpacing(2);
        const auto field = [&](int r, const QString &name, QPointer<QLineEdit> &edit,
                               QPointer<QCheckBox> &fix) {
            grid->addWidget(new QLabel(name, row.frame), r, 0);
            edit = new QLineEdit(row.frame);
            edit->setPlaceholderText(u"auto"_s);
            edit->setClearButtonEnabled(true);
            grid->addWidget(edit, r, 1);
            fix = new QCheckBox(u"fix"_s, row.frame);
            fix->setToolTip(u"Hold this value instead of fitting it."_s);
            grid->addWidget(fix, r, 2);
        };
        field(0, u"Centre"_s, row.center, row.fixCenter);
        field(1, u"FWHM"_s, row.fwhm, row.fixFwhm);
        field(2, u"Peak"_s, row.amplitude, row.fixAmplitude);
        grid->setColumnStretch(1, 1);
        col->addLayout(grid);

        row.range = new QLabel(row.frame);
        row.range->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
        row.range->setVisible(false);
        col->addWidget(row.range);
        layout->addWidget(row.frame);

        QObject::connect(row.pick, &QPushButton::toggled, this, [this, i](bool on) {
            // One drag at a time: asking for another lets go of the first.
            emit pickRequested(i, on);
        });
        const auto changed = [this]() { this->refreshButtons(); };
        QObject::connect(row.fixCenter, &QCheckBox::toggled, this, changed);
        QObject::connect(row.fixFwhm, &QCheckBox::toggled, this, changed);
        QObject::connect(row.fixAmplitude, &QCheckBox::toggled, this, changed);
    }

    // Fit lines across the column; Clear and Save beside each other under it. Three
    // buttons on one line were wider than the Inspector ("Save table…" was cut).
    auto *buttons = new QGridLayout;
    buttons->setHorizontalSpacing(6);
    buttons->setVerticalSpacing(4);
    m_fit = new QPushButton(u"Fit lines"_s, this);
    m_clear = new QPushButton(u"Clear fit"_s, this);
    m_save = new QPushButton(u"Save table…"_s, this);
    m_save->setToolTip(u"The component table as CSV, with the dataset, region, channel "
                       u"range and rest frequency it came from."_s);
    buttons->addWidget(m_fit, 0, 0, 1, 2);
    buttons->addWidget(m_clear, 1, 0);
    buttons->addWidget(m_save, 1, 1);
    layout->addLayout(buttons);

    // The residual strip under the profile: on by default, and the choice stays (#1026).
    m_showResidual = new QCheckBox(u"Show residual"_s, this);
    m_showResidual->setToolTip(u"The data minus the fit, in a strip under the profile. Clear it "
                               u"and the profile takes the room back."_s);
    m_showResidual->setChecked(QSettings().value(u"lineFit/showResidual"_s, true).toBool());
    layout->addWidget(m_showResidual);

    m_summary = new QLabel(this);
    m_summary->setWordWrap(true);
    m_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_summary);
    m_warning = new QLabel(this);
    m_warning->setWordWrap(true);
    m_warning->setStyleSheet(u"color:#e6a23c;"_s);
    m_warning->setVisible(false);
    layout->addWidget(m_warning);

    // The result: read-only. One block of rows per component, "quantity | value
    // ± error": six columns of "1.5066e+06 ± 1.2e+03" were 680 px wide, and the
    // Inspector has 260. A line's name spans a row of its own above its numbers.
    m_table = new QTableWidget(0, 2, this);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // A value ± error is shown whole: it wraps at the spaces round the ± onto a
    // second line, and the row grows to hold it; the view never replaces the end
    // of a cell by "..." (it did, "1.5052e+06 ± ...", whenever a row was a line short).
    m_table->setWordWrap(true);
    m_table->setTextElideMode(Qt::ElideNone);
    // The theme pads a cell 8 px each side (32 of the 256 px this table has): the
    // cells are drawn and measured by this delegate, with a padding of its own.
    m_table->setItemDelegate(new ResultCellDelegate(m_table));
    m_table->setVisible(false);
    m_table->viewport()->installEventFilter(this);
    layout->addWidget(m_table);

    QObject::connect(m_count, qOverload<int>(&QSpinBox::valueChanged), this,
                     [this](int) { this->refreshRows(); });
    QObject::connect(m_fit, &QPushButton::clicked, this, &LineFitSettings::fitRequested);
    QObject::connect(m_clear, &QPushButton::clicked, this, &LineFitSettings::clearRequested);
    QObject::connect(m_save, &QPushButton::clicked, this, &LineFitSettings::saveRequested);
    QObject::connect(m_showResidual, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(u"lineFit/showResidual"_s, on);
        emit showResidualChanged(on);
    });
    refreshRows();
    refreshButtons();
}

bool LineFitSettings::showResidual() const
{
    return !m_showResidual || m_showResidual->isChecked();
}

double LineFitSettings::typed(const QLineEdit *edit, bool *ok)
{
    *ok = true;
    const QString text = edit ? edit->text().trimmed() : QString();
    if (text.isEmpty())
        return lf::kUnset;
    const double v = QLocale::c().toDouble(text, ok);
    if (!*ok || !std::isfinite(v)) {
        *ok = false;
        return lf::kUnset;
    }
    return v;
}

lf::MultiFitSpec LineFitSettings::spec() const
{
    lf::MultiFitSpec out;
    out.baseline = m_baseline->currentData().toString();
    for (int i = 0; i < m_count->value(); ++i) {
        const Row &row = m_rows[i];
        lf::ComponentSpec c;
        c.type = row.type->currentData().toString();
        bool ok = true;
        c.center = typed(row.center, &ok);
        c.fwhm = typed(row.fwhm, &ok);
        c.amplitude = typed(row.amplitude, &ok);
        c.fixCenter = row.fixCenter->isChecked();
        c.fixFwhm = row.fixFwhm->isChecked();
        c.fixAmplitude = row.fixAmplitude->isChecked();
        c.rangeLo = row.lo;
        c.rangeHi = row.hi;
        out.components.append(c);
    }
    return out;
}

QString LineFitSettings::inputProblem() const
{
    for (int i = 0; i < m_count->value(); ++i) {
        const Row &row = m_rows[i];
        bool ok = true;
        typed(row.center, &ok);
        bool ok2 = true;
        typed(row.fwhm, &ok2);
        bool ok3 = true;
        typed(row.amplitude, &ok3);
        if (!ok || !ok2 || !ok3)
            return u"Line %1: type plain numbers (a decimal point, no units), or leave "
                   u"the box empty."_s.arg(i + 1);
    }
    return lf::specProblem(spec());
}

void LineFitSettings::setSourceText(const QString &text)
{
    if (m_source)
        m_source->setText(text);
}

void LineFitSettings::setAxisLabels(const QString &xLabel, const QString &yLabel)
{
    // Centre, width and range are values ON an axis. After a switch between
    // velocity, frequency and channels they would be read in the wrong unit,
    // so they go; the peak is an intensity and stays.
    const bool axisChanged = !m_xLabel.isEmpty() && m_xLabel != xLabel;
    m_xLabel = xLabel;
    m_yLabel = yLabel;
    if (axisChanged) {
        for (int i = 0; i < lf::kMaxComponents; ++i) {
            Row &row = m_rows[i];
            row.lo = row.hi = lf::kUnset;
            showRange(i);
            row.center->clear();
            row.fwhm->clear();
            row.fixCenter->setChecked(false);
            row.fixFwhm->setChecked(false);
        }
    }
    // The boxes take values in the axis the profile shows.
    const QString xu = unitOf(xLabel);
    const QString yu = unitOf(yLabel);
    for (Row &row : m_rows) {
        row.center->setToolTip(withUnit(u"Line centre"_s, xu));
        row.fwhm->setToolTip(withUnit(u"Full width at half maximum"_s, xu));
        row.amplitude->setToolTip(withUnit(u"Height of the line above the baseline"_s, yu));
    }
}

void LineFitSettings::setAvailable(bool available, const QString &reason)
{
    m_available = available;
    m_fit->setToolTip(available ? QString() : reason);
    refreshButtons();
}

void LineFitSettings::setBusy(bool busy)
{
    m_busy = busy;
    m_fit->setText(busy ? u"Fitting…"_s : u"Fit lines"_s);
    refreshButtons();
}

void LineFitSettings::setHasFit(bool hasFit)
{
    m_hasFit = hasFit;
    refreshButtons();
}

void LineFitSettings::refreshButtons()
{
    m_fit->setEnabled(m_available && !m_busy);
    m_clear->setEnabled(m_hasFit);
    m_save->setEnabled(m_hasFit && m_table->rowCount() > 0);
    for (int i = 0; i < lf::kMaxComponents; ++i) {
        Row &row = m_rows[i];
        // A fixed value is only a value when something is typed in it.
        const auto mark = [](QLineEdit *e, QCheckBox *f) {
            const bool bad = f->isChecked() && e->text().trimmed().isEmpty();
            e->setStyleSheet(bad ? u"border:1px solid #d9534f;"_s : QString());
        };
        mark(row.center, row.fixCenter);
        mark(row.fwhm, row.fixFwhm);
        mark(row.amplitude, row.fixAmplitude);
    }
}

void LineFitSettings::refreshRows()
{
    for (int i = 0; i < lf::kMaxComponents; ++i)
        m_rows[i].frame->setVisible(i < m_count->value());
    // A line that is no longer shown cannot keep the drag.
    if (m_picking >= m_count->value())
        emit pickRequested(m_picking, false);
}

void LineFitSettings::setRange(int index, double lo, double hi)
{
    if (index < 0 || index >= lf::kMaxComponents)
        return;
    m_rows[index].lo = std::min(lo, hi);
    m_rows[index].hi = std::max(lo, hi);
    showRange(index);
}

void LineFitSettings::showRange(int index)
{
    Row &row = m_rows[index];
    const bool has = std::isfinite(row.lo) && std::isfinite(row.hi);
    row.range->setVisible(has);
    if (has)
        row.range->setText(u"Range %1 to %2 %3"_s.arg(row.lo, 0, 'g', 8)
                                   .arg(row.hi, 0, 'g', 8)
                                   .arg(unitOf(m_xLabel)));
}

void LineFitSettings::setPicking(int index)
{
    m_picking = index;
    for (int i = 0; i < lf::kMaxComponents; ++i) {
        const QSignalBlocker blocker(m_rows[i].pick);
        m_rows[i].pick->setChecked(i == index);
        // Short: the button shares a row with the line's name and its shape, and
        // "Drag on the profile…" was wider than the whole column.
        m_rows[i].pick->setText(i == index ? u"Dragging…"_s : u"Drag range"_s);
    }
}

bool LineFitSettings::hasResult() const
{
    return m_table && m_table->rowCount() > 0;
}

void LineFitSettings::clearResult()
{
    m_table->setRowCount(0);
    m_table->setVisible(false);
    m_summary->clear();
    m_warning->setVisible(false);
    refreshButtons();
}

void LineFitSettings::setResult(const lf::MultiFitResult &r)
{
    if (!r.valid) {
        clearResult();
        m_summary->setText(r.error);
        return;
    }
    const QString xu = unitOf(m_xLabel);
    const QString yu = unitOf(m_yLabel);
    const QString fluxUnit = yu.isEmpty() || xu.isEmpty() ? QString() : u"%1 %2"_s.arg(yu, xu);
    constexpr int kRowsPerLine = 5;   // the line's name, centre, FWHM, peak, flux
    m_table->clearSpans();
    m_table->setRowCount(int(r.components.size()) * kRowsPerLine);
    const auto cell = [&](int row, int col, const QString &text, bool bold = false) {
        auto *item = new QTableWidgetItem(text);
        item->setFlags(Qt::ItemIsEnabled);
        if (bold) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
        m_table->setItem(row, col, item);
    };
    for (int i = 0; i < r.components.size(); ++i) {
        const lf::ComponentResult &c = r.components.at(i);
        const int top = i * kRowsPerLine;
        m_table->setSpan(top, 0, 1, 2);
        cell(top, 0, u"Line %1, %2"_s.arg(i + 1).arg(lf::componentTypeLabel(c.type)),
             /*bold=*/true);
        cell(top + 1, 0, withUnit(u"Centre"_s, xu));
        cell(top + 1, 1, lf::valueWithError(c.center, c.centerErr, c.fixedCenter));
        cell(top + 2, 0, withUnit(u"FWHM"_s, xu));
        cell(top + 2, 1, lf::valueWithError(c.fwhm, c.fwhmErr, c.fixedFwhm));
        cell(top + 3, 0, withUnit(u"Peak"_s, yu));
        cell(top + 3, 1, lf::valueWithError(c.peak, c.peakErr, c.fixedAmplitude));
        cell(top + 4, 0, withUnit(u"Flux"_s, fluxUnit));
        cell(top + 4, 1, lf::valueWithError(c.integratedFlux, c.integratedFluxErr, false));
    }
    m_table->setVisible(true);
    m_table->resizeColumnToContents(0);
    fitTableHeight();
    m_summary->setText(lf::fitSummary(r));
    m_warning->setText(r.warning);
    m_warning->setVisible(!r.warning.trimmed().isEmpty());
    refreshButtons();
}

void LineFitSettings::fitTableHeight()
{
    // The table never scrolls: the Inspector does. Each row is as tall as its
    // text wrapped to the width its column has, and the table as its rows. The
    // widths are worked out here (the value column is what the viewport has left
    // after the first column) and not asked of QTableView::resizeRowsToContents:
    // the header's section sizes lag behind the viewport when the table has just
    // been shown or resized, and a value measured at the old, wider size kept one
    // line and read "1.5553e+06 ± ..." in the narrower column.
    const int viewportWidth = m_table->viewport()->width();
    const int firstWidth = m_table->columnWidth(0);
    m_fittedFor = QSize(viewportWidth, firstWidth);
    // The view's font and palette, as the delegate is given them when it paints.
    QStyleOptionViewItem base;
    base.initFrom(m_table);
    base.font = m_table->font();
    base.widget = m_table;
    const auto *delegate = static_cast<const ResultCellDelegate *>(m_table->itemDelegate());
    int height = 2 * m_table->frameWidth();
    for (int row = 0; row < m_table->rowCount(); ++row) {
        int rowHeight = m_table->fontMetrics().lineSpacing() + 2 * ResultCellDelegate::kPadY;
        for (int col = 0; col < m_table->columnCount(); ++col) {
            const QTableWidgetItem *item = m_table->item(row, col);
            if (!item || item->text().isEmpty())
                continue;
            const int room = m_table->columnSpan(row, col) > 1
                    ? viewportWidth
                    : (col == 0 ? firstWidth : viewportWidth - firstWidth);
            rowHeight = std::max(
                    rowHeight, delegate->heightFor(base, m_table->model()->index(row, col), room));
        }
        m_table->setRowHeight(row, rowHeight);
        height += rowHeight;
    }
    if (m_table->height() != height)
        m_table->setFixedHeight(height);
}

bool LineFitSettings::eventFilter(QObject *watched, QEvent *event)
{
    // The table takes its final width after the result is set (it is shown, then
    // laid out): the rows are fitted again for the width it really has.
    if (m_table && watched == m_table->viewport() && event->type() == QEvent::Resize
        && m_table->isVisible() && m_table->rowCount() > 0
        && m_fittedFor != QSize(m_table->viewport()->width(), m_table->columnWidth(0)))
        fitTableHeight();
    return QWidget::eventFilter(watched, event);
}

void LineFitSettings::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // A value wraps differently at another width, and its row with it.
    if (m_table && m_table->isVisible() && m_table->rowCount() > 0)
        fitTableHeight();
}

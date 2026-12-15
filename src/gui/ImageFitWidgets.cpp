// ImageFitWidgets.cpp
// See ImageFitWidgets.h.

#include "ImageFitWidgets.h"
#include "FileSheet.h"

#include "theme/VisivoTheme.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QStyleOptionViewItem>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

using namespace Qt::StringLiterals;
namespace imf = visivo::imagefit;

namespace {

constexpr int kColumns = 6;
/// Room a cell editor needs around its text (frame, padding, cursor), in pixels.
constexpr int kEditorPadding = 24;
/// The value a cell was filled with, at full precision: the cell shows fewer digits
/// so that six columns fit the Inspector.
constexpr int kFullValueRole = Qt::UserRole;
/// Is the value held fixed in the fit (a bool)? A tick in every cell would leave
/// each column too narrow for its number, so the state is a menu entry on the cell.
constexpr int kFixedRole = Qt::UserRole + 1;

/// The table's font sizes: as large as its six columns can show whole in the
/// room the Inspector gives them, and no smaller than the smallest still legible.
constexpr int kTableFontMax = 11;
constexpr int kTableFontMin = 8;
constexpr int kTableFitSlack = 6;

/// The table's look at a cell font of @p px pixels (headers one pixel less). The
/// theme's table padding (made for wide tables) is cut to a pixel, or neither
/// "Major" nor a five-digit number fits.
QString tableStyle(int px)
{
    return u"QTableView { font-size: %1px; }"
           u"QTableView::item { padding: 0px 1px; }"
           u"QHeaderView::section { padding: 2px 1px; font-size: %2px; letter-spacing: 0; }"_s
            .arg(px)
            .arg(px - 1);
}

/// A number in a cell, in the C locale on both sides: a system-locale "0,5"
/// would read back as 0. Four significant digits: what six columns of the
/// Inspector can show whole (the hidden digits stay in kFullValueRole and in the
/// tooltip). A small or large magnitude goes to a short scientific form with no
/// padded exponent ("1.235e-4"): Qt's "0.0001235" and "1.235e-04" are wider than
/// the cell and were elided in the middle ("0...76").
QString cellText(double v)
{
    if (!std::isfinite(v))
        return {};
    const double a = std::abs(v);
    if (a == 0.0 || (a >= 0.01 && a < 1e4))
        return QLocale::c().toString(v, 'g', 4);
    const QString padded = QLocale::c().toString(v, 'e', 3);   // 1.235e-04
    const qsizetype at = padded.indexOf(u'e');
    QString mantissa = padded.left(at);
    if (mantissa.contains(u'.')) {
        while (mantissa.endsWith(u'0'))
            mantissa.chop(1);
        if (mantissa.endsWith(u'.'))
            mantissa.chop(1);
    }
    return mantissa + u"e"_s + QString::number(padded.mid(at + 1).toInt());
}

/// What the user typed, or the full-precision value the cell was filled with
/// while its text is still the one shown for it (an edit wins over the hidden digits).
double cellValue(const QTableWidgetItem *item)
{
    if (!item || item->text().trimmed().isEmpty())
        return imf::nan();
    const QVariant full = item->data(kFullValueRole);
    if (full.isValid() && item->text() == cellText(full.toDouble()))
        return full.toDouble();
    bool ok = false;
    const double v = QLocale::c().toDouble(item->text().trimmed(), &ok);
    return ok && std::isfinite(v) ? v : imf::nan();
}

/// What the cell's tooltip says: the value with all its digits (the text shows
/// four) and, for a value held fixed, that it is.
QString cellTip(const QTableWidgetItem *item)
{
    QStringList lines;
    const QVariant full = item->data(kFullValueRole);
    if (full.isValid())
        lines << u"Value: %1"_s.arg(QLocale::c().toString(full.toDouble(), 'g', 12));
    if (item->data(kFixedRole).toBool())
        lines << u"Held fixed in the fit (right-click to release)"_s;
    return lines.join(u'\n');
}

/// A cell that is held fixed reads differently from the others: italic, on a tint.
void showFixed(QTableWidgetItem *item, bool fixed)
{
    item->setData(kFixedRole, fixed);
    QFont f = item->font();
    f.setItalic(fixed);
    item->setFont(f);
    QColor tint = QApplication::palette().color(QPalette::Highlight);
    tint.setAlpha(70);
    item->setBackground(fixed ? QBrush(tint) : QBrush());
    item->setToolTip(cellTip(item));
}

/// value ± error, with the error to two significant figures and the value to
/// the same decimal place. ``onLimit``: the fit sat on a limit, so the error is
/// absent by design (not missing), and the cell says so.
QString withError(const imf::Measured &m, int minDecimals = 0, bool onLimit = false)
{
    if (!std::isfinite(m.value))
        return u"-"_s;
    if (!m.hasError() && onLimit)
        return QLocale::c().toString(m.value, 'g', 6) + u" (at limit)"_s;
    if (!m.hasError() || m.err <= 0.0)
        return m.hasError() ? QLocale::c().toString(m.value, 'g', 6) + u" (fixed)"_s
                            : QLocale::c().toString(m.value, 'g', 6);
    const int lead = static_cast<int>(std::floor(std::log10(m.err)));
    const int decimals = std::max(minDecimals, 1 - lead);
    return u"%1 ± %2"_s.arg(QLocale::c().toString(m.value, 'f', std::min(decimals, 12)),
                            QLocale::c().toString(m.err, 'f', std::min(decimals, 12)));
}

/// Edits a value cell. The editor opens on the full value, so what the user sees
/// while typing is what is stored; and ANY commit replaces the stored value with
/// what was typed, even text identical to the short form on display (which Qt
/// reports as no change at all).
class ValueDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void setEditorData(QWidget *editor, const QModelIndex &index) const override
    {
        QStyledItemDelegate::setEditorData(editor, index);
        const QVariant full = index.data(kFullValueRole);
        if (auto *edit = qobject_cast<QLineEdit *>(editor); edit && full.isValid())
            edit->setText(QLocale::c().toString(full.toDouble(), 'g', 12));
    }

    /// The editor shows the full value, which is longer than the cell: it opens
    /// as wide as that text needs (inside the table), or its first digits scroll
    /// out of sight at the left.
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const override
    {
        QRect r = option.rect;
        const QVariant full = index.data(kFullValueRole);
        if (qobject_cast<QLineEdit *>(editor) && full.isValid()) {
            const QString text = QLocale::c().toString(full.toDouble(), 'g', 12);
            const int room = editor->parentWidget() ? editor->parentWidget()->width() : r.width();
            // The text in the EDITOR's font (the theme sets a larger one than the
            // cell's), plus its frame and padding as its own style states them.
            editor->ensurePolished();
            QStyleOptionFrame frame;
            frame.initFrom(editor);
            frame.lineWidth = editor->style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &frame, editor);
            const QFontMetrics fm = editor->fontMetrics();
            const QSize box = editor->style()->sizeFromContents(
                    QStyle::CT_LineEdit, &frame, QSize(fm.horizontalAdvance(text), fm.height()),
                    editor);
            const int want = std::max(box.width(), fm.horizontalAdvance(text) + kEditorPadding);
            r.setWidth(std::min(std::max(want, r.width()), std::max(room, r.width())));
            if (r.right() >= room)
                r.moveRight(room - 1);
            if (r.left() < 0)
                r.moveLeft(0);
            // A table narrower than the number: at least show where it starts (the
            // view selects all text once it has shown the editor, which scrolls to the end).
            if (r.width() < want)
                if (auto *edit = qobject_cast<QLineEdit *>(editor))
                    QTimer::singleShot(0, edit, [edit] { edit->home(false); });
        }
        editor->setGeometry(r);
    }

    void setModelData(QWidget *editor, QAbstractItemModel *model,
                      const QModelIndex &index) const override
    {
        auto *edit = qobject_cast<QLineEdit *>(editor);
        if (!edit) {
            QStyledItemDelegate::setModelData(editor, model, index);
            return;
        }
        const QString typed = edit->text().trimmed();
        bool ok = false;
        const double v = QLocale::c().toDouble(typed, &ok);
        if (!ok || !std::isfinite(v)) {
            model->setData(index, typed, Qt::EditRole);
            model->setData(index, QVariant(), kFullValueRole);
            return;
        }
        // The text first: the model's change handler drops a hidden value that
        // no longer matches it, and the typed one is stored right after.
        model->setData(index, cellText(v), Qt::EditRole);
        model->setData(index, v, kFullValueRole);
    }
};

}   // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

ImageFitSettings::ImageFitSettings(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    // The four steps, numbered where they are done (issue #863): the tool was a form
    // of fields with no order, and nobody knew where to start.
    m_source = new QLabel(this);
    m_source->setWordWrap(true);
    m_source->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(m_source);
    layout->addWidget(VisivoTheme::makeSectionLabel(u"1  Draw an area region"_s, this));
    m_region = new QLabel(this);
    m_region->setWordWrap(true);
    m_region->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(m_region);

    layout->addWidget(VisivoTheme::makeSectionLabel(u"2  Add or pick components"_s, this));
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(4);
    m_auto = new QSpinBox(this);
    m_auto->setRange(1, imf::kMaxComponents);
    m_auto->setValue(1);
    m_auto->setToolTip(u"With no component listed below, the fit starts from this many of "
                       u"the brightest peaks of the region."_s);
    form->addRow(u"Brightest peaks"_s, m_auto);
    m_background = new QComboBox(this);
    m_background->addItem(u"None"_s, u"none"_s);
    m_background->addItem(u"Constant"_s, u"constant"_s);
    m_background->addItem(u"Plane"_s, u"plane"_s);
    m_background->setToolTip(u"A background fitted with the components: none, a constant, or a "
                             u"plane (a constant and a slope in x and y)."_s);
    form->addRow(u"Background"_s, m_background);
    m_errors = new QComboBox(this);
    m_errors->addItem(u"Image noise (slower)"_s, u"empirical"_s);
    m_errors->addItem(u"Fit covariance"_s, u"covariance"_s);
    m_errors->setToolTip(u"Image noise: the fitted model is injected into source-free parts "
                         u"of the image and refitted, so the errors follow the real, "
                         u"beam-correlated noise.\nFit covariance: quick, but it assumes "
                         u"independent pixels and is too small on interferometric images."_s);
    form->addRow(u"Errors from"_s, m_errors);
    layout->addLayout(form);

    m_table = new QTableWidget(0, kColumns, this);
    // The Inspector is about 264 px wide: six equal columns of ~40 px. Two-line headers,
    // no row-number column, and the theme's table padding (made for wide tables) cut to a
    // pixel, or neither "Major" nor a five-digit number fits.
    m_table->setHorizontalHeaderLabels({ u"x\n(px)"_s, u"y\n(px)"_s, u"Peak"_s, u"Major\n(\")"_s,
                                         u"Minor\n(\")"_s, u"PA\n(°)"_s });
    m_table->setStyleSheet(tableStyle(m_tableFontPx));
    m_table->viewport()->installEventFilter(this);

    m_table->verticalHeader()->hide();
    m_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Each column is as wide as its header and cells need (a scientific form such as
    // "1.235e-4" is wider than an equal share of 40 px), the last one takes what is left.
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(kColumns - 1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setTextElideMode(Qt::ElideNone);
    m_table->setTextElideMode(Qt::ElideMiddle);
    m_table->setItemDelegate(new ValueDelegate(m_table));
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(m_table, &QTableWidget::customContextMenuRequested, this,
                     [this](const QPoint &pos) {
        const QTableWidgetItem *under = m_table->itemAt(pos);
        if (!under)
            return;
        // The cell under the pointer, or every selected cell when it is one of them.
        // Kept as indexes: the menu runs events, and a fit that ends meanwhile
        // replaces the rows.
        QList<QPersistentModelIndex> cells;
        const QModelIndexList selected = m_table->selectionModel()->selectedIndexes();
        const QModelIndex hit = m_table->indexFromItem(under);
        if (selected.contains(hit)) {
            for (const QModelIndex &i : selected)
                cells.append(QPersistentModelIndex(i));
        } else {
            cells.append(QPersistentModelIndex(hit));
        }
        const auto itemOf = [this](const QPersistentModelIndex &i) {
            return i.isValid() ? m_table->item(i.row(), i.column()) : nullptr;
        };
        bool allFixed = true;
        for (const QPersistentModelIndex &i : std::as_const(cells))
            if (const QTableWidgetItem *c = itemOf(i))
                allFixed = allFixed && c->data(kFixedRole).toBool();
        QMenu menu(m_table);
        QAction *hold = menu.addAction(u"Hold fixed in the fit"_s);
        hold->setCheckable(true);
        hold->setChecked(allFixed);
        if (menu.exec(m_table->viewport()->mapToGlobal(pos)) != hold)
            return;
        for (const QPersistentModelIndex &i : std::as_const(cells))
            if (QTableWidgetItem *c = itemOf(i))
                showFixed(c, !allFixed);
    });
    // An edit replaces the value the cell was filled with, whatever it is edited to.
    QObject::connect(m_table, &QTableWidget::itemChanged, this, [](QTableWidgetItem *item) {
        const QVariant full = item->data(kFullValueRole);
        if (full.isValid() && item->text() != cellText(full.toDouble()))
            item->setData(kFullValueRole, QVariant());
        // The tooltip holds the full value: it follows an edit (only when it
        // changed, as setting it raises this signal again).
        if (const QString tip = cellTip(item); tip != item->toolTip())
            item->setToolTip(tip);
    });
    // The font follows the room and the text: refitted when either changes.
    const auto refit = [this]() { queueFontFit(); };
    QObject::connect(m_table->model(), &QAbstractItemModel::rowsInserted, this, refit);
    QObject::connect(m_table->model(), &QAbstractItemModel::rowsRemoved, this, refit);
    QObject::connect(m_table->model(), &QAbstractItemModel::dataChanged, this, refit);
    m_table->verticalHeader()->setDefaultSectionSize(22);
    m_table->setMinimumHeight(110);
    m_table->setToolTip(u"The components to start from. Leave a cell empty to let the fit choose "
                        u"it (the peak from the pixel, the sizes from the beam). Right-click a "
                        u"cell to hold that value fixed (shown in italics). After a fit the "
                        u"table holds its result, so "
                        u"Fit again refits from it."_s);
    layout->addWidget(m_table);

    // Buttons never narrower than their text, and in rows that fit the Inspector.
    const auto roomy = [](QPushButton *b) {
        b->setMinimumWidth(b->sizeHint().width());
        return b;
    };
    auto *rowButtons = new QGridLayout;
    rowButtons->setSpacing(4);
    auto *fromPoints = roomy(new QPushButton(u"From points"_s, this));
    fromPoints->setToolTip(u"Add a component at every point region drawn on the image."_s);
    auto *add = roomy(new QPushButton(u"Add"_s, this));
    auto *remove = roomy(new QPushButton(u"Remove"_s, this));
    auto *clear = roomy(new QPushButton(u"Clear"_s, this));
    rowButtons->addWidget(fromPoints, 0, 0, 1, 3);
    rowButtons->addWidget(add, 1, 0);
    rowButtons->addWidget(remove, 1, 1);
    rowButtons->addWidget(clear, 1, 2);
    rowButtons->setColumnStretch(0, 1);
    rowButtons->setColumnStretch(1, 1);
    rowButtons->setColumnStretch(2, 1);
    layout->addLayout(rowButtons);

    layout->addWidget(VisivoTheme::makeSectionLabel(u"3  Fit"_s, this));
    auto *buttons = new QGridLayout;
    buttons->setSpacing(4);
    m_run = new QPushButton(u"Fit"_s, this);
    m_keep = new QPushButton(u"Keep as regions"_s, this);
    m_keep->setToolTip(u"Keep the fitted ellipses as ordinary regions: the next fit leaves "
                       u"them alone."_s);
    m_show = new QPushButton(u"Table"_s, this);
    m_show->setToolTip(u"Show the table of the last fit."_s);
    roomy(m_keep);
    roomy(m_show);
    buttons->addWidget(m_run, 0, 0, 1, 2);
    buttons->setColumnStretch(0, 1);
    buttons->setColumnStretch(1, 1);
    layout->addLayout(buttons);
    layout->addWidget(VisivoTheme::makeSectionLabel(u"4  Keep as regions"_s, this));
    auto *after = new QGridLayout;
    after->setSpacing(4);
    after->addWidget(m_keep, 0, 0);
    after->addWidget(m_show, 0, 1);
    after->setColumnStretch(0, 1);
    after->setColumnStretch(1, 1);
    layout->addLayout(after);

    m_hint = new QLabel(this);
    m_hint->setWordWrap(true);
    m_hint->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(m_hint);
    m_result = new QLabel(this);
    m_result->setWordWrap(true);
    layout->addWidget(m_result);
    setHasRun(false);

    QObject::connect(m_run, &QPushButton::clicked, this, &ImageFitSettings::runRequested);
    QObject::connect(m_keep, &QPushButton::clicked, this, &ImageFitSettings::keepRegionsRequested);
    QObject::connect(m_show, &QPushButton::clicked, this, &ImageFitSettings::showTableRequested);
    QObject::connect(fromPoints, &QPushButton::clicked, this,
                     &ImageFitSettings::addPointRegionsRequested);
    QObject::connect(add, &QPushButton::clicked, this, [this]() {
        if (m_table && m_table->rowCount() < imf::kMaxComponents)
            appendRow({});
    });
    QObject::connect(remove, &QPushButton::clicked, this, [this]() {
        if (m_table && m_table->currentRow() >= 0)
            m_table->removeRow(m_table->currentRow());
    });
    QObject::connect(clear, &QPushButton::clicked, this, [this]() {
        if (m_table)
            m_table->setRowCount(0);
    });
    QObject::connect(m_background, &QComboBox::currentIndexChanged, this, [this]() { refreshRun(); });
}

void ImageFitSettings::queueFontFit()
{
    if (m_fontFitQueued)
        return;
    m_fontFitQueued = true;
    QTimer::singleShot(0, this, [this]() {
        m_fontFitQueued = false;
        fitTableFont();
    });
}

void ImageFitSettings::fitTableFont()
{
    // The columns are as wide as their header and cells need, so the table is as
    // wide as the sum. The Inspector gives it a fixed width and font metrics differ
    // between platforms (hinted advances are wider on Linux): the font steps down
    // until the sum fits, instead of the last columns being squeezed and cut.
    if (!m_table || m_fittingFont || !m_table->isVisible())
        return;
    const int room = m_table->viewport()->width();
    if (room <= 0)
        return;
    m_fittingFont = true;
    QHeaderView *header = m_table->horizontalHeader();
    for (int px = kTableFontMax; px >= kTableFontMin; --px) {
        if (px != m_tableFontPx) {
            m_tableFontPx = px;
            m_table->setStyleSheet(tableStyle(px));
        }
        QStyleOptionViewItem option;
        option.initFrom(m_table);
        option.widget = m_table;
        option.font = m_table->font();
        int need = 0;
        for (int c = 0; c < m_table->columnCount(); ++c) {
            int widest = header->sectionSizeHint(c);
            for (int r = 0; r < m_table->rowCount(); ++r)
                widest = std::max(widest, m_table->itemDelegate()
                                                  ->sizeHint(option, m_table->model()->index(r, c))
                                                  .width());
            need += widest;
        }
        // A few pixels of slack: the widths the table really takes differ from
        // the delegate's hints by a pixel or two (frame, grid, rounding).
        if (need + kTableFitSlack <= room)
            break;
    }
    m_fittingFont = false;
}

bool ImageFitSettings::eventFilter(QObject *watched, QEvent *event)
{
    if (m_table && watched == m_table->viewport()
        && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
        queueFontFit();
    return QWidget::eventFilter(watched, event);
}

void ImageFitSettings::appendRow(const imf::Guess &g)
{
    if (!m_table)
        return;
    m_filling = true;
    const int row = m_table->rowCount();
    m_table->insertRow(row);
    const double values[kColumns] = { g.x, g.y, g.peak, g.majorArcsec, g.minorArcsec, g.paDeg };
    for (int c = 0; c < kColumns; ++c) {
        auto *item = new QTableWidgetItem(cellText(values[c]));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
        if (std::isfinite(values[c]))
            item->setData(kFullValueRole, values[c]);
        m_table->setItem(row, c, item);
        showFixed(item, g.fixed[static_cast<std::size_t>(c)]);
    }
    m_filling = false;
}

QList<imf::Guess> ImageFitSettings::guesses() const
{
    QList<imf::Guess> out;
    if (!m_table)
        return out;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        imf::Guess g;
        g.x = cellValue(m_table->item(r, 0));
        g.y = cellValue(m_table->item(r, 1));
        g.peak = cellValue(m_table->item(r, 2));
        g.majorArcsec = cellValue(m_table->item(r, 3));
        g.minorArcsec = cellValue(m_table->item(r, 4));
        g.paDeg = cellValue(m_table->item(r, 5));
        for (int c = 0; c < kColumns; ++c) {
            const auto *item = m_table->item(r, c);
            g.fixed[static_cast<std::size_t>(c)] = item && item->data(kFixedRole).toBool();
        }
        out.append(g);
    }
    return out;
}

int ImageFitSettings::autoComponents() const { return m_auto ? m_auto->value() : 1; }

imf::Background ImageFitSettings::background() const
{
    imf::Background b;
    if (m_background)
        b.kind = m_background->currentData().toString();
    // A refit starts from the previous background (setBackground).
    b.c0 = m_lastBackground.c0;
    b.cx = m_lastBackground.cx;
    b.cy = m_lastBackground.cy;
    if (b.kind != m_lastBackground.kind)
        b.c0 = b.cx = b.cy = imf::nan();
    return b;
}

QString ImageFitSettings::errorMethod() const
{
    return m_errors ? m_errors->currentData().toString() : u"empirical"_s;
}

void ImageFitSettings::setGuesses(const QList<imf::Guess> &guesses)
{
    if (m_table)
        m_table->setRowCount(0);
    appendGuesses(guesses);
}

void ImageFitSettings::appendGuesses(const QList<imf::Guess> &guesses)
{
    for (const imf::Guess &g : guesses) {
        if (m_table && m_table->rowCount() >= imf::kMaxComponents)
            break;
        appendRow(g);
    }
}

void ImageFitSettings::setBackground(const imf::Background &background)
{
    m_lastBackground = background;
    if (!m_background)
        return;
    const int i = m_background->findData(background.kind);
    if (i >= 0)
        m_background->setCurrentIndex(i);
}

void ImageFitSettings::rescaleBrightness(double factor)
{
    QList<imf::Guess> guesses = this->guesses();
    imf::scaleBrightnesses(guesses, m_lastBackground, factor);
    if (!guesses.isEmpty())
        setGuesses(guesses);
}

void ImageFitSettings::setSourceText(const QString &text)
{
    if (m_source)
        m_source->setText(text);
}

void ImageFitSettings::setRegionText(const QString &text)
{
    if (m_region)
        m_region->setText(text);
}

void ImageFitSettings::setAvailable(bool available, const QString &reason)
{
    m_available = available;
    if (m_hint)
        m_hint->setText(available ? QString() : reason);
    // The reason is also the button's tooltip, as every greyed command's is (issue #863).
    if (m_run)
        m_run->setToolTip(available ? QString() : reason);
    refreshRun();
}

void ImageFitSettings::setBusy(bool busy)
{
    m_busy = busy;
    if (m_run)
        m_run->setText(busy ? u"Fitting…"_s : u"Fit"_s);
    refreshRun();
}

void ImageFitSettings::setResultText(const QString &text)
{
    if (m_result)
        m_result->setText(text);
}

void ImageFitSettings::setHasRun(bool hasRun)
{
    m_hasRun = hasRun;
    if (m_keep)
        m_keep->setEnabled(hasRun);
    if (m_show)
        m_show->setEnabled(hasRun);
}

void ImageFitSettings::refreshRun()
{
    if (m_run)
        m_run->setEnabled(m_available && !m_busy);
}

// ── Results ──────────────────────────────────────────────────────────────────

ImageFitResultsWindow::ImageFitResultsWindow(const imf::Result &result, const QString &title,
                                             const QList<QPair<QString, QString>> &provenance,
                                             QWidget *parent)
    : QWidget(parent, Qt::Window), m_result(result), m_provenance(provenance)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(title);
    resize(1100, 320);
    // The maps belong to the products; the table needs only the numbers.
    m_result.model.clear();
    m_result.residual.clear();

    auto *layout = new QVBoxLayout(this);
    auto *summary = new QLabel(imf::summary(m_result), this);
    layout->addWidget(summary);
    const QString method = m_result.errorMethod == u"empirical"_s
            ? u"Errors: measured on the image's own noise (%1 refits)."_s.arg(m_result.errorTrials)
            : u"Errors: from the fit covariance, which assumes independent pixels and is "
              u"too small on interferometric images."_s;
    auto *methodLabel = new QLabel(method, this);
    methodLabel->setWordWrap(true);
    methodLabel->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(methodLabel);

    const bool beam = m_result.hasBeam;
    QStringList headers{ u"#"_s, u"Position (px)"_s, u"Position (%1)"_s.arg(m_result.frame.isEmpty()
                                                                            ? u"world"_s
                                                                            : m_result.frame),
                         u"Peak (%1)"_s.arg(m_result.bunit), u"Flux (%1)"_s.arg(m_result.fluxUnit),
                         u"Major FWHM (\")"_s, u"Minor FWHM (\")"_s, u"PA (°)"_s };
    if (beam)
        headers << u"Deconv. major (\")"_s << u"Deconv. minor (\")"_s << u"Deconv. PA (°)"_s;
    auto *table = new QTableWidget(m_result.components.size(), headers.size(), this);
    table->setHorizontalHeaderLabels(headers);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setTextElideMode(Qt::ElideNone);
    table->verticalHeader()->hide();
    for (int i = 0; i < m_result.components.size(); ++i) {
        const imf::Component &c = m_result.components.at(i);
        const auto set = [table, i](int col, const QString &text) {
            table->setItem(i, col, new QTableWidgetItem(text));
        };
        set(0, QString::number(i + 1));
        // An error left out because the fit sat on a limit says so in its cell.
        const bool lim = !c.atLimit.isEmpty();
        set(1, u"%1, %2"_s.arg(withError(c.x, 2, lim), withError(c.y, 2, lim)));
        set(2, std::isfinite(c.lonDeg)
                       ? u"%1, %2"_s.arg(QLocale::c().toString(c.lonDeg, 'f', 6),
                                          QLocale::c().toString(c.latDeg, 'f', 6))
                       : u"-"_s);
        set(3, withError(c.peak, 0, lim));
        set(4, withError(c.flux, 0, lim));
        set(5, withError(c.major, 2, lim));
        set(6, withError(c.minor, 2, lim));
        set(7, withError(c.pa, 1, lim));
        if (lim) {
            const QString why = u"The fit ended on a limit (%1), so it did not converge on a "
                                u"source there: a value on a limit has no error, and the "
                                u"errors of a component whose width is on its limit are not "
                                u"given."_s.arg(imf::atLimitText(c));
            for (int col : { 1, 3, 4, 5, 6, 7 })
                table->item(i, col)->setToolTip(why);
        }
        if (beam) {
            const imf::Deconvolved &d = c.deconvolved;
            if (!d.known) {
                set(8, u"-"_s);
                set(9, u"-"_s);
                set(10, u"-"_s);
            } else if (!d.resolved) {
                // A point source at this resolution: the number is what the data allow.
                // At a fit limit there are no deconvolution draws, so no upper limit.
                set(8, std::isfinite(d.majorUpper)
                               ? u"0 (unresolved), < %1 at 95%"_s.arg(
                                         QLocale::c().toString(d.majorUpper, 'g', 3))
                               : u"0 (unresolved), no upper limit (at fit limit)"_s);
                set(9, u"-"_s);
                set(10, u"-"_s);
            } else {
                set(8, withError(d.major, 2, lim));
                set(9, withError(d.minor, 2, lim));
                set(10, withError(d.pa, 1, lim));
            }
        }
    }
    layout->addWidget(table, 1);

    QStringList notes = m_result.notes;
    if (!m_result.converged)
        notes << u"The optimiser stopped before converging: refit from this result, or start closer."_s;
    if (!notes.isEmpty()) {
        auto *notesLabel = new QLabel(notes.join(u"\n"_s), this);
        notesLabel->setWordWrap(true);
        layout->addWidget(notesLabel);
    }

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *keep = new QPushButton(u"Keep ellipses as regions"_s, this);
    auto *csv = new QPushButton(u"Export CSV…"_s, this);
    buttons->addWidget(keep);
    buttons->addWidget(csv);
    layout->addLayout(buttons);
    QObject::connect(keep, &QPushButton::clicked, this, &ImageFitResultsWindow::keepRegionsRequested);
    QObject::connect(csv, &QPushButton::clicked, this, &ImageFitResultsWindow::exportCsv);
}

void ImageFitResultsWindow::exportCsv()
{
    const QString path = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile,
            u"Export the fit as CSV"_s,
            u"image_fit.csv"_s, u"CSV (*.csv)"_s);
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        QMessageBox::warning(this, windowTitle(),
                             u"%1 could not be written: %2"_s.arg(path, file.errorString()));
        return;
    }
    QTextStream out(&file);
    out << imf::toCsv(m_result, m_provenance);
}

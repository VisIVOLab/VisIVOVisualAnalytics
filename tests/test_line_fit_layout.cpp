// test_line_fit_layout.cpp
// The spectral line fit's settings block in the right Inspector (issue #492): at the
// width the Inspector gives a tool block, with all eight components shown and a
// result in the table, nothing is cut. The Components label read "Component:", the
// Baseline combo "Line" and the results table ran past the right edge with a scroll
// bar of its own.
//
// The Inspector's Parameters page is a scroll area that never scrolls sideways and
// gives its page the viewport's width, whatever the controls ask for, so a control
// that needs more than the column gets is clipped, not reached. The host below is
// that scroll area; clipped() lists what does not fit in it:
//   - a label that cannot wrap and is wider than its box, or a wrapped one taller
//     than its box;
//   - a button or check box whose size hint is wider than its box;
//   - a combo with a choice wider than the room the style gives its text;
//   - a line edit whose text or placeholder is wider than its field;
//   - a table with a column cut, a header text cut, or a scroll bar;
//   - any control that reaches past the block's right edge.
//
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "LineFitRequest.h"
#include "LineFitSettings.h"
#include "theme/VisivoTheme.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtTest/QtTest>

#include <algorithm>

namespace lf = visivo::linefit;

namespace {

// The Inspector's tool block at its narrowest: 320 px, less the dock's margins, the
// tab, the page's 4 px margins and the scroll bar.
constexpr int kBlockWidth = 264;
constexpr int kPageMargin = 4;

class InspectorHost : public QScrollArea
{
public:
    InspectorHost(QWidget *block, int blockWidth)
    {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(kPageMargin, 8, kPageMargin, 4);
        layout->addWidget(block);
        layout->addStretch(1);
        // As InspectorPanel's fitPageToViewportWidth(): the page takes no minimum
        // width from what is in it.
        page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setWidget(page);
        resize(blockWidth + 2 * kPageMargin, 3000);
    }
};

QString nameOf(const QWidget *w)
{
    QString text;
    if (const auto *l = qobject_cast<const QLabel *>(w))
        text = l->text();
    else if (const auto *b = qobject_cast<const QAbstractButton *>(w))
        text = b->text();
    else if (const auto *c = qobject_cast<const QComboBox *>(w))
        text = c->currentText();
    else if (const auto *e = qobject_cast<const QLineEdit *>(w))
        text = e->text().isEmpty() ? e->placeholderText() : e->text();
    return QStringLiteral("%1 \"%2\"").arg(QString::fromLatin1(w->metaObject()->className()),
                                           text.left(40));
}

QStringList clipped(QWidget *block)
{
    QStringList out;
    const auto add = [&](const QWidget *w, const QString &why) {
        out << QStringLiteral("%1: %2").arg(nameOf(w), why);
    };
    for (QWidget *w : block->findChildren<QWidget *>()) {
        if (!w->isVisibleTo(block))
            continue;
        bool insideTable = false;
        for (QWidget *p = w->parentWidget(); p && p != block; p = p->parentWidget())
            if (qobject_cast<QAbstractItemView *>(p)) {
                insideTable = true;
                break;
            }
        if (!insideTable) {
            const QRect r(w->mapTo(block, QPoint(0, 0)), w->size());
            if (r.right() > block->rect().right())
                add(w, QStringLiteral("reaches %1 px past the block")
                               .arg(r.right() - block->rect().right()));
        }

        if (const auto *label = qobject_cast<const QLabel *>(w)) {
            if (label->text().isEmpty())
                continue;
            if (label->wordWrap()) {
                if (label->height() + 1 < label->heightForWidth(label->width()))
                    add(w, QStringLiteral("wrapped text taller than its box"));
            } else if (label->sizeHint().width() > label->width()) {
                add(w, QStringLiteral("hint %1 px, box %2 px")
                               .arg(label->sizeHint().width()).arg(label->width()));
            }
        } else if (const auto *button = qobject_cast<const QAbstractButton *>(w)) {
            if (!button->text().isEmpty() && button->sizeHint().width() > button->width())
                add(w, QStringLiteral("hint %1 px, box %2 px")
                               .arg(button->sizeHint().width()).arg(button->width()));
        } else if (const auto *combo = qobject_cast<const QComboBox *>(w)) {
            QStyleOptionComboBox opt;
            opt.initFrom(combo);
            opt.frame = combo->hasFrame();
            const QRect field = combo->style()->subControlRect(
                    QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, combo);
            const QFontMetrics fm(combo->font());
            for (int i = 0; i < combo->count(); ++i)
                if (fm.horizontalAdvance(combo->itemText(i)) > field.width())
                    add(w, QStringLiteral("choice \"%1\" %2 px, room for the text %3 px")
                                   .arg(combo->itemText(i))
                                   .arg(fm.horizontalAdvance(combo->itemText(i)))
                                   .arg(field.width()));
        } else if (const auto *edit = qobject_cast<const QLineEdit *>(w)) {
            if (qobject_cast<QAbstractSpinBox *>(edit->parentWidget())
                || qobject_cast<QComboBox *>(edit->parentWidget()))
                continue;
            const QFontMetrics fm(edit->font());
            // What is left of the box once the style's frame and padding are taken:
            // QLineEdit's size hint is 17 "x" plus exactly that.
            const int chrome = edit->sizeHint().width()
                    - 17 * fm.horizontalAdvance(QLatin1Char('x'));
            // The clear button is drawn over the text once there is some.
            const int clear = edit->isClearButtonEnabled() && !edit->text().isEmpty() ? 24 : 0;
            const QString shown = edit->text().isEmpty() ? edit->placeholderText() : edit->text();
            if (fm.horizontalAdvance(shown) > edit->width() - chrome - clear)
                add(w, QStringLiteral("text %1 px, room %2 px")
                               .arg(fm.horizontalAdvance(shown))
                               .arg(edit->width() - chrome - clear));
        } else if (const auto *table = qobject_cast<const QTableView *>(w)) {
            const QHeaderView *header = table->horizontalHeader();
            int sum = 0;
            for (int i = 0; i < header->count(); ++i) {
                if (header->isSectionHidden(i))
                    continue;
                sum += header->sectionSize(i);
                if (header->sectionSize(i) < header->sectionSizeHint(i))
                    add(w, QStringLiteral("column %1 is %2 px, its content needs %3 px")
                                   .arg(i).arg(header->sectionSize(i))
                                   .arg(header->sectionSizeHint(i)));
            }
            if (sum > table->viewport()->width())
                add(w, QStringLiteral("columns %1 px, viewport %2 px")
                               .arg(sum).arg(table->viewport()->width()));
            // The table's own measure of a cell: the delegate's size hint at the width
            // the cell really has. A row shorter than that elides the last visible
            // line ("1.5052e+06 ± ...") or cuts it. Elision must be off besides, so a
            // value is never replaced by dots, whatever the style's margins are.
            if (table->textElideMode() != Qt::ElideNone)
                add(w, QStringLiteral("cells may elide their text"));
            if (const auto *items = qobject_cast<const QTableWidget *>(table)) {
                for (int row = 0; row < items->rowCount(); ++row) {
                    for (int col = 0; col < items->columnCount(); ++col) {
                        const QTableWidgetItem *item = items->item(row, col);
                        if (!item || item->text().isEmpty())
                            continue;
                        int room = 0;
                        for (int c = col; c < col + items->columnSpan(row, col); ++c)
                            room += items->columnWidth(c);
                        const QModelIndex index = items->model()->index(row, col);
                        // As the view builds it: with the widget (the style sheet's padding)
                        // and WrapText (without it the hint is the text on one line, and an
                        // undersized row passes).
                        QStyleOptionViewItem opt;
                        opt.initFrom(items);
                        opt.widget = items;
                        opt.features |= QStyleOptionViewItem::WrapText;
                        opt.textElideMode = Qt::ElideNone;
                        opt.rect = QRect(0, 0, room, items->rowHeight(row));
                        const QSize need = items->itemDelegateForIndex(index)->sizeHint(opt, index);
                        if (need.height() > items->rowHeight(row))
                            add(w, QStringLiteral("cell \"%1\" is shown in %2 px, the delegate "
                                                  "needs %3 px at %4 px wide")
                                           .arg(item->text()).arg(items->rowHeight(row))
                                           .arg(need.height()).arg(room));
                    }
                }
            }
            if (table->horizontalScrollBar()->isVisible())
                add(w, QStringLiteral("horizontal scroll bar"));
            if (table->verticalScrollBar()->isVisible())
                add(w, QStringLiteral("vertical scroll bar"));
        }
    }
    return out;
}

/// A fit of @p count components, the longest text it can show: fixed values, a
/// value with its error, units on every column.
lf::MultiFitResult longResult(int count)
{
    lf::MultiFitResult r;
    r.valid = true;
    r.chi2 = 1234.5678;
    r.dof = 345;
    r.reducedChi2 = 3.58;
    r.rms = 0.000512345;
    for (int i = 0; i < count; ++i) {
        lf::ComponentResult c;
        c.type = i % 2 ? QStringLiteral("lorentzian") : QStringLiteral("gaussian");
        c.center = 1.5066e6 + 5.0e4 * i;
        c.centerErr = 1.2e3;
        if (i == 0) {   // the long one seen in the app: "1.5553e+06 ± 1e+04"
            c.center = 1.5553e6;
            c.centerErr = 1.0e4;
        }
        if (i == 1) {   // longer still, both with their full digits
            c.center = 1.55534567e6;
            c.centerErr = 1.23456e4;
        }
        c.fwhm = 8.1234e4;
        c.fwhmErr = 2.5e3;
        c.peak = 0.0071234;
        c.peakErr = 0.00012;
        c.integratedFlux = 612.3456;
        c.integratedFluxErr = 21.5;
        c.fixedFwhm = i == 1;
        r.components.append(c);
    }
    return r;
}

QString problemsAt(int width, int count, bool withResult, const QString &baseline)
{
    auto *block = new LineFitSettings;
    block->setAxisLabels(QStringLiteral("Velocity (m/s)"), QStringLiteral("Flux density (Jy/beam)"));
    block->setSourceText(QStringLiteral("Spectrum of the pixel at (459, 300), channels 1-109, "
                                        "rest frequency 1.420405752 GHz"));
    InspectorHost host(block, width);
    host.show();
    (void)QTest::qWaitForWindowExposed(&host);
    if (auto *combo = block->findChild<QComboBox *>()) {
        const int index = combo->findText(baseline);
        if (index >= 0)
            combo->setCurrentIndex(index);
    }
    if (auto *spin = block->findChild<QSpinBox *>())
        spin->setValue(count);
    block->setPicking(0);   // "Dragging…": the other text a button there shows
    if (withResult) {
        block->setResult(longResult(count));
        if (!block->hasResult())
            return QStringLiteral("no result in the table");
    }
    QTest::qWait(50);   // the layout settles over a few passes as the contents change
    return clipped(block).join(QStringLiteral("\n"));
}

}   // namespace

class TestLineFitLayout : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { VisivoTheme::applyTo(qApp); }

    void blockFits_data()
    {
        // Every width the Inspector can be dragged to, not two: where a row wraps
        // depends on the width.
        QTest::addColumn<int>("width");
        for (int width = kBlockWidth; width <= 640 - 56; width += 8)
            QTest::newRow(qPrintable(QString::number(width))) << width;
    }
    void blockFits()
    {
        QFETCH(int, width);
        // The widest text: eight lines, a result for each, the longest baseline name.
        const QString problems = problemsAt(width, lf::kMaxComponents, true,
                                            QStringLiteral("Constant"));
        QVERIFY2(problems.isEmpty(), qPrintable(problems));
    }

    void blockFitsWithTwoComponents_data() { blockFits_data(); }
    void blockFitsWithTwoComponents()
    {
        QFETCH(int, width);
        const QString problems = problemsAt(width, 2, true, QStringLiteral("Linear"));
        QVERIFY2(problems.isEmpty(), qPrintable(problems));
    }

    // CI draws with wider fonts than a Mac: the same table, with the application font 15 %
    // and 20 % larger and in a monospace face (a "1.5052e+06 ± 1.2e+03" is wider in each),
    // must still show every cell whole.
    void resultCellsAreWholeInWiderFonts_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("face");   // 0 = the Mac's font scaled, 1 = monospace
        QTest::addColumn<double>("scale");
        for (int width = kBlockWidth; width <= 640 - 56; width += 16) {
            QTest::addRow("wider15-%d", width) << width << 0 << 1.15;
            QTest::addRow("wider20-%d", width) << width << 0 << 1.20;
            QTest::addRow("monospace-%d", width) << width << 1 << 1.0;
        }
    }
    void resultCellsAreWholeInWiderFonts()
    {
        QFETCH(int, width);
        QFETCH(int, face);
        QFETCH(double, scale);
        const QFont original = QApplication::font();
        QFont font = original;
        if (face == 1)
            font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        font.setPointSizeF(original.pointSizeF() * scale);
        QApplication::setFont(font);
        const QString problems = problemsAt(width, lf::kMaxComponents, true,
                                            QStringLiteral("Constant"));
        QApplication::setFont(original);
        QVERIFY2(problems.isEmpty(), qPrintable(problems));
    }

    void theCheckSeesAClippedBlock()
    {
        // The measure itself: a label too long for the column is reported, so a
        // pass above means something.
        auto *block = new QWidget;
        auto *layout = new QVBoxLayout(block);
        layout->addWidget(new QLabel(QStringLiteral(
                "A label far too long to fit in a column that is two hundred and sixty px")));
        InspectorHost host(block, kBlockWidth);
        host.show();
        (void)QTest::qWaitForWindowExposed(&host);
        QTest::qWait(20);
        QVERIFY(!clipped(block).isEmpty());
    }
};

QTEST_MAIN(TestLineFitLayout)
#include "test_line_fit_layout.moc"

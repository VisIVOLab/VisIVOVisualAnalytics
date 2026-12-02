// test_image_fit_layout.cpp
// The 2-D Gaussian component fit's Inspector block and its results table, laid
// out at the width of the Inspector (about 264 px): no header text, no cell and
// no button may be cut. Laid out under the application's own theme, whose table
// and header padding is what made the Inspector table too wide once (a test
// with the bare Qt style passed while the real app showed "ajo" for "Major").
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "ImageFitWidgets.h"
#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QFontMetrics>
#include <QHeaderView>
#include <QLineEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QtTest/QtTest>

#include <algorithm>

using namespace Qt::StringLiterals;
namespace imf = visivo::imagefit;

namespace {

constexpr int kInspectorWidth = 264;

/// Every header section is at least as wide as its text needs, line by line.
void verifyHeaders(QTableWidget *table)
{
    QHeaderView *header = table->horizontalHeader();
    for (int i = 0; i < table->columnCount(); ++i) {
        const QString text = table->horizontalHeaderItem(i)->text();
        const QFontMetrics fm(header->font());
        int widest = 0;
        for (const QString &line : text.split(u'\n'))
            widest = std::max(widest, fm.horizontalAdvance(line));
        const QString what = u"header %1 \"%2\": section %3 px, text %4 px"_s.arg(
                QString::number(i), text, QString::number(header->sectionSize(i)),
                QString::number(widest));
        const int margin = header->style()->pixelMetric(QStyle::PM_HeaderMargin, nullptr, header);
        QVERIFY2(header->sectionSize(i) >= widest + 2 * margin, qPrintable(what));
        // The style's own measure, with the theme's section padding and font.
        QVERIFY2(header->sectionSize(i) >= header->sectionSizeHint(i), qPrintable(what));
        QVERIFY2(header->textElideMode() == Qt::ElideNone, qPrintable(what));
    }
}

/// The width the delegate asks for the widest cell of a column, with the theme's
/// item padding and the check box if the cell has one.
int widestCell(QTableWidget *table, int column)
{
    QStyleOptionViewItem option;
    option.initFrom(table);
    option.widget = table;
    option.font = table->font();
    int widest = 0;
    for (int r = 0; r < table->rowCount(); ++r)
        widest = std::max(widest, table->itemDelegate()
                                          ->sizeHint(option, table->model()->index(r, column))
                                          .width());
    return widest;
}

/// Every cell of the editable table shows its text whole and the last column ends
/// inside the viewport: nothing is cut at the right edge or scrolled away.
void verifyCells(QTableWidget *table)
{
    QVERIFY2(!table->horizontalScrollBar()->isVisible(), "the table scrolls sideways");
    int right = 0;
    for (int c = 0; c < table->columnCount(); ++c) {
        right += table->columnWidth(c);
        const QString what = u"column %1: %2 px, its cells need %3"_s.arg(
                QString::number(c), QString::number(table->columnWidth(c)),
                QString::number(widestCell(table, c)));
        QVERIFY2(table->columnWidth(c) >= widestCell(table, c), qPrintable(what));
    }
    const QString what = u"columns end at %1 px, the viewport is %2"_s.arg(
            QString::number(right), QString::number(table->viewport()->width()));
    QVERIFY2(right <= table->viewport()->width(), qPrintable(what));
    QVERIFY2(!table->verticalHeader()->isVisible(), "the row-number column takes width");
}

void verifyButtons(QWidget *host)
{
    for (QPushButton *b : host->findChildren<QPushButton *>()) {
        const QString what = u"button \"%1\" is %2 px, needs %3"_s.arg(
                b->text(), QString::number(b->width()), QString::number(b->sizeHint().width()));
        QVERIFY2(b->width() >= b->sizeHint().width(), qPrintable(what));
        QVERIFY2(host->rect().contains(b->geometry()), qPrintable(what));
    }
}

}   // namespace

class TestImageFitLayout : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { VisivoTheme::applyDarkTo(qApp); }
    void inspectorBlockFitsTheInspectorWidth();
    void inspectorBlockFitsInTheLightTheme();
    void resultsTableShowsItsHeadersAndFlagsAFitLimit();
    void smallAndLargeValuesShowFourDigitsWhole();
    void cellEditorShowsTheStartOfTheNumber();
    void cellEditorShowsAFourDigitPeakWhole();
    void tableFitsWithWiderFontMetrics();
};

namespace {

void checkInspectorBlock()
{
    ImageFitSettings block;
    imf::Guess g;
    g.x = 127.6875;
    g.y = 3.1203;
    g.peak = 1062.848;
    g.majorArcsec = 2557.33;
    g.minorArcsec = 2557.33;
    g.paDeg = 61.48;
    imf::Guess negative = g;   // a residual-sized peak and a large position angle
    negative.peak = -1062.848;
    negative.paDeg = 178.25;
    g.fixed[0] = true;
    block.setGuesses({ g, negative });
    block.setSourceText(u"this image"_s);
    block.resize(kInspectorWidth, 640);
    block.show();
    QApplication::processEvents();

    QVERIFY2(block.minimumSizeHint().width() <= kInspectorWidth,
             qPrintable(u"the block needs %1 px"_s.arg(block.minimumSizeHint().width())));
    auto *table = block.findChild<QTableWidget *>();
    QVERIFY(table);
    verifyHeaders(table);
    verifyCells(table);
    verifyButtons(&block);
    // A value held fixed is read back as fixed, and the full precision survives
    // the shorter text shown in the cell.
    const QList<imf::Guess> back = block.guesses();
    QCOMPARE(back.size(), 2);
    QVERIFY(back[0].fixed[0]);
    QVERIFY(!back[1].fixed[0]);
    QCOMPARE(back[0].x, 127.6875);
    QCOMPARE(back[1].peak, -1062.848);
    // An edit replaces the hidden digits for good, even when it goes back to the
    // text the cell showed before.
    auto *cell = table->item(0, 0);
    cell->setText(u"128"_s);
    QCOMPARE(block.guesses()[0].x, 128.0);
    cell->setText(u"127.7"_s);
    QCOMPARE(block.guesses()[0].x, 127.7);
    QVERIFY(block.guesses()[0].fixed[0]);   // the edit leaves the fixed state alone

    // Typing into the editor: text equal to the short form on display is no
    // change for Qt, yet it is what the user meant.
    block.setGuesses({ g });   // 127.6875, shown as 127.7, x held fixed
    table = block.findChild<QTableWidget *>();
    table->setCurrentCell(0, 0);
    table->editItem(table->item(0, 0));
    auto *editor = table->findChild<QLineEdit *>();
    QVERIFY(editor);
    QCOMPARE(editor->text(), u"127.6875"_s);   // the editor opens on the full value
    editor->selectAll();
    QTest::keyClicks(editor, u"127.7"_s);
    QTest::keyClick(editor, Qt::Key_Return);
    QApplication::processEvents();   // the delegate commits through a queued call
    QCOMPARE(block.guesses()[0].x, 127.7);
    QVERIFY(block.guesses()[0].fixed[0]);
    // Committing the editor untouched keeps the value too.
    table->editItem(table->item(0, 0));
    editor = table->findChild<QLineEdit *>();
    QVERIFY(editor);
    QTest::keyClick(editor, Qt::Key_Return);
    QApplication::processEvents();   // the delegate commits through a queued call
    QCOMPARE(block.guesses()[0].x, 127.7);
    QCOMPARE(table->item(0, 0)->text(), u"127.7"_s);
}

}   // namespace

void TestImageFitLayout::inspectorBlockFitsTheInspectorWidth()
{
    checkInspectorBlock();
}

void TestImageFitLayout::inspectorBlockFitsInTheLightTheme()
{
    VisivoTheme::applyLightTo(qApp);
    checkInspectorBlock();
    VisivoTheme::applyDarkTo(qApp);
}

void TestImageFitLayout::resultsTableShowsItsHeadersAndFlagsAFitLimit()
{
    imf::Result r;
    r.valid = true;
    r.converged = true;
    r.errorMethod = u"empirical"_s;
    r.errorTrials = 60;
    r.bunit = u"MJy/sr"_s;
    r.fluxUnit = u"MJy/sr*pixel^2"_s;
    r.frame = u"galactic"_s;
    r.hasBeam = true;
    imf::Component c;
    c.x.value = 127.687;
    c.y.value = 3.12;
    c.peak.value = 1062.8;
    c.flux.value = 2.18e8;
    c.major.value = c.minor.value = 2557.33;
    c.pa.value = 61.48;
    c.lonDeg = 39.937;
    c.latDeg = -0.1448;
    c.atLimit = { u"major"_s, u"minor"_s };
    c.deconvolved.known = true;
    r.components.append(c);
    r.notes << u"component 1: major and minor width at the fit limit"_s;

    ImageFitResultsWindow window(r, u"fit"_s, {});
    window.setAttribute(Qt::WA_DeleteOnClose, false);
    window.show();
    QApplication::processEvents();
    auto *table = window.findChild<QTableWidget *>();
    QVERIFY(table);
    verifyHeaders(table);
    verifyButtons(&window);
    // A value on a limit says so where its error would be, with the reason.
    for (int col : { 3, 5, 6 }) {
        QVERIFY2(table->item(0, col)->text().contains(u"at limit"_s),
                 qPrintable(table->item(0, col)->text()));
        QVERIFY(table->item(0, col)->toolTip().contains(u"major width, minor width"_s));
    }
}

void TestImageFitLayout::smallAndLargeValuesShowFourDigitsWhole()
{
    // A residual-sized peak (0.000123476 in the cube window) used to read
    // "0...76": four digits in the cell's own width, in scientific form.
    ImageFitSettings block;
    imf::Guess g;
    g.x = 129.4;
    g.y = 163.8;
    g.peak = 0.000123476;
    g.majorArcsec = 423.9;
    g.minorArcsec = 342.8;
    g.paDeg = 1.064;
    imf::Guess big = g;
    big.peak = 98765.4;
    big.x = 12345.6;
    imf::Guess negative = g;
    negative.peak = -2.5e-5;
    block.setGuesses({ g, big, negative });
    block.resize(kInspectorWidth, 640);
    block.show();
    QApplication::processEvents();
    auto *table = block.findChild<QTableWidget *>();
    QVERIFY(table);
    QCOMPARE(table->item(0, 2)->text(), u"1.235e-4"_s);
    QCOMPARE(table->item(1, 2)->text(), u"9.877e4"_s);
    QCOMPARE(table->item(1, 0)->text(), u"1.235e4"_s);
    QCOMPARE(table->item(2, 2)->text(), u"-2.5e-5"_s);
    QCOMPARE(table->item(0, 0)->text(), u"129.4"_s);   // ordinary values stay plain
    // The full value is in the tooltip, and the digits survive the short text.
    QVERIFY2(table->item(0, 2)->toolTip().contains(u"0.000123476"_s),
             qPrintable(table->item(0, 2)->toolTip()));
    QCOMPARE(block.guesses()[0].peak, 0.000123476);
    // Every cell shows its text whole: no cell is elided at the Inspector width.
    verifyHeaders(table);
    verifyCells(table);
    // An edit moves the tooltip with it.
    table->item(0, 2)->setText(u"3"_s);
    QVERIFY2(!table->item(0, 2)->toolTip().contains(u"0.000123476"_s),
             qPrintable(table->item(0, 2)->toolTip()));
}

void TestImageFitLayout::cellEditorShowsTheStartOfTheNumber()
{
    // The editor opens on the full value (920.382979263), longer than the cell:
    // it is as wide as its text needs, so the first digits are not scrolled out
    // at the left, and it stays inside the table.
    ImageFitSettings block;
    imf::Guess g;
    g.x = 129.4;
    g.y = 163.8;
    g.peak = 920.382979263;
    g.majorArcsec = 423.9;
    g.minorArcsec = 342.8;
    g.paDeg = 1.0640000001;
    block.setGuesses({ g });
    block.resize(kInspectorWidth, 640);
    block.show();
    QApplication::processEvents();
    auto *table = block.findChild<QTableWidget *>();
    QVERIFY(table);
    // The first, the peak and the last column: the editor must leave the table
    // neither at the right edge nor at the left.
    for (int column : { 0, 2, 5 }) {
        table->setCurrentCell(0, column);
        table->editItem(table->item(0, column));
        QApplication::processEvents();
        // The editor now open (the one of the column before is only hidden).
        QLineEdit *editor = nullptr;
        for (auto *candidate : table->findChildren<QLineEdit *>())
            if (candidate->isVisible())
                editor = candidate;
        QVERIFY(editor);
        QCOMPARE(editor->text(), column == 2 ? u"920.382979263"_s
                                             : column == 0 ? u"129.4"_s : u"1.0640000001"_s);
        const int needs = editor->fontMetrics().horizontalAdvance(editor->text());
        const QString what = u"column %1: editor \"%2\" is %3 px (text area %4), its text needs %5 px"_s
                                     .arg(QString::number(column), editor->text(),
                                          QString::number(editor->width()),
                                          QString::number(editor->contentsRect().width()),
                                          QString::number(needs));
        QVERIFY2(editor->contentsRect().width() >= needs, qPrintable(what));
        QVERIFY2(editor->geometry().left() >= 0, qPrintable(what));
        QVERIFY2(editor->geometry().right() <= table->viewport()->width(), qPrintable(what));
        QTest::keyClick(editor, Qt::Key_Escape);
        QApplication::processEvents();
    }
}

void TestImageFitLayout::cellEditorShowsAFourDigitPeakWhole()
{
    // The Peak of 1134.19778539 opened as "34.19778539" in the app: the theme's
    // editor (13 px, padding 6 10, a frame) is bigger than the table's cell font,
    // and a width worked out from the cell font is too short for it. What the user
    // sees is the text from the left edge of the editor, and all of it.
    for (const bool wide : { false, true }) {
        ImageFitSettings block;
        imf::Guess g;
        g.x = 129.4;
        g.y = 163.8;
        g.peak = 1134.19778539;
        g.majorArcsec = 423.9;
        g.minorArcsec = 342.8;
        g.paDeg = 1.0;
        block.setGuesses({ g });
        const QString saved = qApp->styleSheet();
        const auto restore = qScopeGuard([&saved]() { qApp->setStyleSheet(saved); });
        if (wide)   // wider glyphs, as the Linux CI renders them
            qApp->setStyleSheet(saved
                                + u"QLineEdit, QTableView { font-family: 'Courier New', Courier, monospace; }"_s);
        block.resize(kInspectorWidth, 640);
        block.show();
        QApplication::processEvents();
        auto *table = block.findChild<QTableWidget *>();
        QVERIFY(table);
        table->setCurrentCell(0, 2);
        table->editItem(table->item(0, 2));
        QApplication::processEvents();
        QLineEdit *editor = nullptr;
        for (auto *candidate : table->findChildren<QLineEdit *>())
            if (candidate->isVisible())
                editor = candidate;
        QVERIFY(editor);
        QCOMPARE(editor->text(), u"1134.19778539"_s);
        const QString what = u"%1: editor %2 px wide, cursor at %3, first visible char %4"_s
                                     .arg(wide ? u"wide font"_s : u"theme font"_s,
                                          QString::number(editor->width()),
                                          QString::number(editor->cursorPosition()),
                                          QString::number(editor->cursorPositionAt(
                                                  QPoint(editor->contentsRect().left() + 1,
                                                         editor->height() / 2))));
        // The text is scrolled to its start, or it all fits (then it is not scrolled).
        QVERIFY2(editor->cursorPositionAt(QPoint(editor->contentsRect().left() + 1,
                                                 editor->height() / 2)) == 0,
                 qPrintable(what));
        QTest::keyClick(editor, Qt::Key_Escape);
        QApplication::processEvents();
    }
}

void TestImageFitLayout::tableFitsWithWiderFontMetrics()
{
    // Hinted advances are wider on Linux than the macOS ones the widths above were
    // measured with (the CI run showed the last column squeezed to 35 px of the 38
    // its cells need). A monospace family, about 20% wider than Lato, stands in for
    // them: the table steps its font down until its columns fit, rather than cut the
    // last ones.
    // The theme sets the family in the application style sheet, so the stand-in goes
    // there too (the table's own sheet sets sizes only).
    const QString saved = qApp->styleSheet();
    qApp->setStyleSheet(saved
                        + u" QTableView, QHeaderView, QTableView QLineEdit "
                          u"{ font-family: 'Courier New', Courier, monospace; }"_s);
    {
        ImageFitSettings block;
        imf::Guess g;
        g.x = 12345.6;
        g.y = 163.8;
        g.peak = 0.000123476;
        g.majorArcsec = 423.9;
        g.minorArcsec = 342.8;
        g.paDeg = 178.25;
        imf::Guess negative = g;
        negative.peak = -2.5e-5;
        block.setGuesses({ g, negative });
        block.resize(kInspectorWidth, 640);
        block.show();
        QApplication::processEvents();
        QApplication::processEvents();   // the font fit is queued behind the layout
        auto *table = block.findChild<QTableWidget *>();
        QVERIFY(table);
        verifyHeaders(table);
        verifyCells(table);
        // It needed a smaller font to do so (else the stand-in is not wider).
        QVERIFY2(table->font().pixelSize() < 11,
                 qPrintable(u"cell font %1 px"_s.arg(table->font().pixelSize())));
    }
    qApp->setStyleSheet(saved);
}

QTEST_MAIN(TestImageFitLayout)
#include "test_image_fit_layout.moc"

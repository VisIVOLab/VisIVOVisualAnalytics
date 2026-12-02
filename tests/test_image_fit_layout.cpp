// test_image_fit_layout.cpp
// The 2-D Gaussian component fit's Inspector block and its results table, laid
// out at the width of the Inspector (about 264 px): no header text and no button
// may be cut. A process of its own: it needs QtWidgets, which VisIVOTests does
// not link.

#include "ImageFitWidgets.h"

#include <QApplication>
#include <QFontMetrics>
#include <QHeaderView>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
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
        QVERIFY2(header->textElideMode() == Qt::ElideNone, qPrintable(what));
    }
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
    void inspectorBlockFitsTheInspectorWidth();
    void resultsTableShowsItsHeadersAndFlagsAFitLimit();
};

void TestImageFitLayout::inspectorBlockFitsTheInspectorWidth()
{
    ImageFitSettings block;
    imf::Guess g;
    g.x = 127.6875;
    g.y = 3.1203;
    g.peak = 1062.848;
    g.majorArcsec = 2557.33;
    g.minorArcsec = 2557.33;
    g.paDeg = 61.48;
    block.setGuesses({ g });
    block.setSourceText(u"this image"_s);
    block.resize(kInspectorWidth, 640);
    block.show();
    QApplication::processEvents();

    QVERIFY2(block.minimumSizeHint().width() <= kInspectorWidth,
             qPrintable(u"the block needs %1 px"_s.arg(block.minimumSizeHint().width())));
    auto *table = block.findChild<QTableWidget *>();
    QVERIFY(table);
    verifyHeaders(table);
    verifyButtons(&block);
    QVERIFY(!table->horizontalScrollBar()->isVisible());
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

QTEST_MAIN(TestImageFitLayout)
#include "test_image_fit_layout.moc"

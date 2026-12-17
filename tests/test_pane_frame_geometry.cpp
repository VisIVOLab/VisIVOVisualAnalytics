// test_pane_frame_geometry.cpp
// What the chrome around a pane never moves (#980). Arming a pointer tool gives the pane an amber
// border: the picture inside must not shift or shrink by it. And the 3-D pane's colour-bar column,
// over or beside the view, never stands above the channel strip along the bottom. A process of
// its own: it needs QtWidgets, which VisIVOTests does not link.

#include "ColourBarColumn.h"
#include "PaneGrid.h"
#include "VolumeColorbar.h"

#include <QFrame>
#include <QTest>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

class TestPaneFrameGeometry : public QObject
{
    Q_OBJECT

private slots:
    void armingAPaneLeavesItsContentWhereItWas();
    void theColourBarColumnNeverStandsAboveTheChannelStrip();
    void aWidePaneHasItsBarAtTheEdge();
};

void TestPaneFrameGeometry::armingAPaneLeavesItsContentWhereItWas()
{
    // A pane as PaneGrid builds it: the frame (paneFrame) with a layout holding the view.
    QWidget top;
    top.resize(640, 480);
    auto *frame = new QFrame(&top);
    frame->setObjectName(u"paneFrame"_s);
    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(0, 0, 0, 0);   // as PaneGrid and ResultPlotRow build it
    layout->setSpacing(0);
    auto *view = new QWidget(frame);
    layout->addWidget(view, 1);
    frame->setGeometry(0, 0, 640, 480);
    top.show();
    QVERIFY(QTest::qWaitForWindowExposed(&top));

    const auto contentRect = [&]() {
        QCoreApplication::processEvents();
        frame->layout()->activate();
        return QRect(view->mapTo(&top, QPoint(0, 0)), view->size());
    };
    PaneGrid::styleChrome(frame, nullptr, nullptr, /*active=*/false, /*armed=*/false);
    const QRect idle = contentRect();
    // The content size before this change: a 1 px border and a 1 px layout margin, 2 px a side.
    QCOMPARE(idle, QRect(2, 2, 640 - 4, 480 - 4));
    // Every state the frame can be in: the content's rectangle is the same, to the pixel.
    for (const bool active : { false, true }) {
        for (const bool armed : { true, false, true }) {
            PaneGrid::styleChrome(frame, nullptr, nullptr, active, armed);
            const QRect now = contentRect();
            QVERIFY2(now == idle, qPrintable(u"active=%1 armed=%2: %3x%4 at %5,%6 instead of %7x%8 at %9,%10"_s
                                                     .arg(active).arg(armed).arg(now.width()).arg(now.height())
                                                     .arg(now.x()).arg(now.y()).arg(idle.width())
                                                     .arg(idle.height()).arg(idle.x()).arg(idle.y())));
        }
    }
}

void TestPaneFrameGeometry::theColourBarColumnNeverStandsAboveTheChannelStrip()
{
    QWidget top;
    top.resize(800, 600);
    auto *topLayout = new QVBoxLayout(&top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    auto *view = new QWidget(&top);
    topLayout->addWidget(view);
    ColourBarColumn *column = ColourBarColumn::wrapOverlay(view);
    QWidget *host = column->parentWidget();
    auto *bar = new VolumeColorbar(host);
    bar->hide();
    bar->attachTo(column);
    VolumeColorbar::Look look;
    look.colours = { QColor(0, 0, 0), QColor(255, 255, 255) };
    look.ticks = { { 0.0, u"0"_s }, { 1.0, u"1.5e-3"_s } };
    look.title = u"K"_s;
    bar->setLook(look);
    bar->setVisible(true);
    // The strip along the bottom of the host, as the cube window's channel slider.
    auto *strip = new QFrame(host);
    strip->setGeometry(10, 400, 100, 28);
    ColourBarColumn::setBottomReserve(column, 48);
    column->keepStripOnTop(strip);

    const auto stripOnTop = [&]() {
        const QObjectList kids = host->children();   // back to front
        return kids.indexOf(strip) > kids.indexOf(column);
    };
    top.show();
    QVERIFY(QTest::qWaitForWindowExposed(&top));
    QVERIFY(stripOnTop());
    // Over the view in a wide pane, beside it in a narrow one, and across every change between:
    // a resize, and a change of the column that is not one of the host.
    bool sawOver = false, sawBeside = false;
    for (const QSize size : { QSize(1600, 600), QSize(420, 600), QSize(1700, 700), QSize(380, 500) }) {
        top.resize(size);
        QCoreApplication::processEvents();
        (column->isBeside() ? sawBeside : sawOver) = true;
        QVERIFY2(stripOnTop(), qPrintable(u"%1x%2"_s.arg(size.width()).arg(size.height())));
        column->raise();   // whatever raised the column last (a refit, a bar's own raise)
        column->refreshMode();
        QVERIFY(stripOnTop());
    }
    QVERIFY(sawOver && sawBeside);
}

void TestPaneFrameGeometry::aWidePaneHasItsBarAtTheEdge()
{
    QWidget top;
    top.resize(800, 600);
    auto *topLayout = new QVBoxLayout(&top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    auto *view = new QWidget(&top);
    topLayout->addWidget(view);
    ColourBarColumn *column = ColourBarColumn::wrapOverlay(view);
    QWidget *host = column->parentWidget();
    auto *bar = new VolumeColorbar(host);
    bar->hide();
    bar->attachTo(column);
    VolumeColorbar::Look look;
    look.colours = { QColor(0, 0, 0), QColor(255, 255, 255) };
    look.ticks = { { 0.0, u"0"_s }, { 1.0, u"1.5e-3"_s } };
    look.title = u"K"_s;
    bar->setLook(look);
    bar->setVisible(true);
    top.show();
    QVERIFY(QTest::qWaitForWindowExposed(&top));
    // A maximised pane, about 2270 px wide: the column's right side is the pane's, with no empty
    // band right of it (the bar stood at 70 % of the width).
    top.resize(2270, 1000);
    QCoreApplication::processEvents();
    QTest::qWait(50);
    QVERIFY(column->isOverlay());
    QVERIFY(!column->isBeside());
    QCOMPARE(column->geometry().right() + 1, host->width());
}

QTEST_MAIN(TestPaneFrameGeometry)
#include "test_pane_frame_geometry.moc"

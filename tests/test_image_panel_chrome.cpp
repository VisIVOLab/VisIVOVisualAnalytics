// test_image_panel_chrome.cpp
// What stands over each panel of the image window (ImagePanelChrome): the header the panes
// of the cube and the particle window have (PaneGrid::makeHeader), placed from the pure
// geometry; its press, its dropdown of layers and its maximise button; the active border;
// and the host of the panel's colour bar. A process of its own: it needs QtWidgets, which
// VisIVOTests does not link.

#include "ImagePanelChrome.h"

#include "PaneGrid.h"
#include "theme/VisivoTheme.h"

#include <QAction>
#include <QFrame>
#include <QMenu>
#include <QPalette>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

using namespace Qt::StringLiterals;
using visivo::panels::PxRect;

namespace {

/// The header that stands at the top left of @p frame.
QWidget *headerAt(QWidget &view, const PxRect &frame)
{
    const auto headers = view.findChildren<QWidget *>(u"paneHeader"_s, Qt::FindDirectChildrenOnly);
    for (QWidget *w : headers)
        if (w->geometry().topLeft() == QPoint(frame.x, frame.y))
            return w;
    return nullptr;
}

/// Two panels side by side in an 800 x 600 view.
void placeTwo(ImagePanelChrome &chrome)
{
    chrome.setCount(2);
    chrome.place(0, { 0, 0, 400, 600 });
    chrome.place(1, { 400, 0, 400, 600 });
}

} // namespace

class TestImagePanelChrome : public QObject
{
    Q_OBJECT
private slots:
    void headerIsTheStripAtTheTopOfTheFrame()
    {
        QWidget view;
        view.resize(800, 600);
        ImagePanelChrome chrome(&view);
        placeTwo(chrome);

        QWidget *header = headerAt(view, { 400, 0, 400, 600 });
        QVERIFY(header);
        QCOMPARE(header->width(), 400);
        QCOMPARE(header->height(), PaneGrid::kHeaderHeight);
        // The bar's host is the body under the header, and lets the mouse through.
        QWidget *host = chrome.barHost(1);
        QVERIFY(host);
        QCOMPARE(host->geometry(),
                 QRect(400, PaneGrid::kHeaderHeight, 400, 600 - PaneGrid::kHeaderHeight));
        QVERIFY(host->testAttribute(Qt::WA_TransparentForMouseEvents));
        const auto frames = view.findChildren<QFrame *>(u"paneFrame"_s);
        QCOMPARE(frames.size(), 2);
        QVERIFY(frames.first()->testAttribute(Qt::WA_TransparentForMouseEvents));
    }

    void anEmptyFrameHidesThePanel()
    {
        QWidget view;
        view.resize(800, 600);
        view.show();
        ImagePanelChrome chrome(&view);
        chrome.setCount(2);
        chrome.place(0, { 0, 0, 800, 600 });
        chrome.place(1, {});   // not on screen while panel 0 is maximised
        QVERIFY(chrome.barHost(0)->isVisible());
        QVERIFY(!chrome.barHost(1)->isVisible());
        // A layout with fewer panels hides the others, all with none.
        chrome.place(1, { 400, 0, 400, 600 });
        QVERIFY(chrome.barHost(1)->isVisible());
        chrome.setCount(1);
        QVERIFY(!chrome.barHost(1)->isVisible());
        chrome.setCount(0);
        QVERIFY(!chrome.barHost(0)->isVisible());
    }

    void aPressOnTheHeaderActivatesThePanel()
    {
        QWidget view;
        view.resize(800, 600);
        view.show();
        ImagePanelChrome chrome(&view);
        placeTwo(chrome);
        QSignalSpy pressed(&chrome, &ImagePanelChrome::panelPressed);
        QWidget *header = headerAt(view, { 400, 0, 400, 600 });
        QVERIFY(header);
        // The empty part of the header, right of the title.
        QTest::mouseClick(header, Qt::LeftButton, Qt::NoModifier, QPoint(250, 10));
        QCOMPARE(pressed.size(), 1);
        QCOMPARE(pressed.first().first().toInt(), 1);
    }

    void theTitleIsADropdownOfTheLayers()
    {
        QWidget view;
        view.resize(800, 600);
        ImagePanelChrome chrome(&view);
        placeTwo(chrome);
        chrome.setLayerNames({ u"PSW.fits"_s, u"PMW.fits"_s, u"PLW.fits"_s });
        chrome.setPanel(1, u"PMW.fits"_s, u"Jy/beam"_s, 1, false);

        QWidget *header = headerAt(view, { 400, 0, 400, 600 });
        QVERIFY(header);
        auto *title = header->findChild<QToolButton *>();
        QVERIFY(title);
        QVERIFY(title->text().startsWith(u"PMW.fits"_s));
        QMenu *menu = title->menu();
        QVERIFY(menu);
        // The list is made when it opens: one entry per layer, the panel's own ticked.
        emit menu->aboutToShow();
        QCOMPARE(menu->actions().size(), 3);
        QVERIFY(!menu->actions()[0]->isChecked());
        QVERIFY(menu->actions()[1]->isChecked());

        QSignalSpy picked(&chrome, &ImagePanelChrome::layerPicked);
        menu->actions()[2]->trigger();
        QCOMPARE(picked.size(), 1);
        QCOMPARE(picked.first()[0].toInt(), 1);
        QCOMPARE(picked.first()[1].toInt(), 2);
    }

    void theMaximiseButtonReportsAndTurnsIntoRestore()
    {
        QWidget view;
        view.resize(800, 600);
        ImagePanelChrome chrome(&view);
        placeTwo(chrome);
        chrome.setPanel(1, u"B"_s, QString(), 0, false);
        QWidget *header = headerAt(view, { 400, 0, 400, 600 });
        QVERIFY(header);
        const QList<QToolButton *> buttons = header->findChildren<QToolButton *>();
        // The title and the maximise button; no pop-out, the panels are viewports of one
        // render window.
        QCOMPARE(buttons.size(), 2);
        QToolButton *maxBtn = buttons.last();
        QSignalSpy maximise(&chrome, &ImagePanelChrome::maximiseToggled);
        maxBtn->click();
        QCOMPARE(maximise.size(), 1);
        QCOMPARE(maximise.first().first().toInt(), 1);
        const QString maximiseTip = maxBtn->toolTip();
        chrome.setPanel(1, u"B"_s, QString(), 0, true);
        QVERIFY(maxBtn->toolTip() != maximiseTip);
    }

    void theBackdropPaintsEverythingButThePlots()
    {
        QWidget view;
        view.resize(800, 600);
        view.show();
        ImagePanelChrome chrome(&view);
        placeTwo(chrome);
        // Two plots, each without its header and its bar's gutter.
        chrome.setPlots({ { 0, 34, 300, 566 }, { 400, 34, 300, 566 } }, QColor(54, 59, 64));
        auto *backdrop = view.findChild<QWidget *>(u"imagePanelBackdrop"_s);
        QVERIFY(backdrop);
        QVERIFY(backdrop->isVisible());
        QCOMPARE(backdrop->geometry(), view.rect());
        const QRegion mask = backdrop->mask();
        QVERIFY(mask.contains(QPoint(10, 10)));      // a header's row
        QVERIFY(mask.contains(QPoint(350, 300)));    // the gutter right of a plot
        QVERIFY(mask.contains(QPoint(0, 0)));
        QVERIFY(!mask.contains(QPoint(100, 300)));   // a plot: the renderer's
        QVERIFY(!mask.contains(QPoint(500, 300)));
        QCOMPARE(backdrop->palette().color(QPalette::Window), QColor(54, 59, 64));
        chrome.setCount(0);
        QVERIFY(!backdrop->isVisible());
    }

    void theActivePanelWearsTheBrandBorder()
    {
        QWidget view;
        view.resize(800, 600);
        ImagePanelChrome chrome(&view);
        placeTwo(chrome);
        const QString brand = QString::fromLatin1(VisivoTheme::kPrimary());
        const QList<QFrame *> frames = view.findChildren<QFrame *>(u"paneFrame"_s);
        QCOMPARE(frames.size(), 2);
        chrome.setActive(1);
        QVERIFY(!frames[0]->styleSheet().contains(brand, Qt::CaseInsensitive));
        QVERIFY(frames[1]->styleSheet().contains(brand, Qt::CaseInsensitive));
        chrome.setActive(0);
        QVERIFY(frames[0]->styleSheet().contains(brand, Qt::CaseInsensitive));
        QVERIFY(!frames[1]->styleSheet().contains(brand, Qt::CaseInsensitive));
    }
};

QTEST_MAIN(TestImagePanelChrome)
#include "test_image_panel_chrome.moc"

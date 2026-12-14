// test_image_panel_chrome.cpp
// What stands over each panel of the image window (ImagePanelChrome): the header the panes
// of the cube and the particle window have (PaneGrid::makeHeader), placed from the pure
// geometry; its press, its dropdown of layers and its maximise button; the active border;
// and the host of the panel's colour bar. A process of its own: it needs QtWidgets, which
// VisIVOTests does not link.

#include "ImagePanelChrome.h"

#include "ColourBarColumn.h"
#include "PaneGrid.h"
#include "VolumeColorbar.h"
#include "theme/VisivoTheme.h"

#include <QAction>
#include <QFrame>
#include <QMenu>
#include <QPalette>
#include <QLabel>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include <algorithm>
#include <cmath>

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


/// What the window does when it lays the panels out (vtkWindowImage::layoutPanels and
/// panelGutterPx): the bars are made in the hosts once the count is set, each frame is
/// placed, the bar's room is asked of its host, and the plots are what the gutter leaves.
///
/// @p earlyGutter >= 0 first runs the pass a render does while the window has set the new
/// layout but not yet the chrome's count (driveVisibility renders in applyPanels): the
/// panels the chrome has are placed and the plots are set, with the old panels' gutter.
/// Returns the gutter.
int layOut(ImagePanelChrome &chrome, const std::vector<PxRect> &frames, int earlyGutter = -1)
{
    constexpr int kInset = 6;
    constexpr double kAxisRoom = 88.0;
    const auto plotsOf = [&frames](int gutter) {
        std::vector<PxRect> plots;
        for (const PxRect &f : frames)
            plots.push_back({ f.x, f.y + PaneGrid::kHeaderHeight, f.w - gutter,
                              f.h - PaneGrid::kHeaderHeight });
        return plots;
    };
    if (earlyGutter >= 0) {
        for (int i = 0; i < static_cast<int>(frames.size()); ++i)
            chrome.place(i, frames[static_cast<std::size_t>(i)]);
        chrome.setPlots(plotsOf(earlyGutter), QColor(54, 59, 64));
    }
    chrome.setCount(static_cast<int>(frames.size()));
    for (int i = 0; i < static_cast<int>(frames.size()); ++i) {
        QWidget *host = chrome.barHost(i);
        if (!host->findChild<VolumeColorbar *>()) {
            auto *bar = new VolumeColorbar(host);
            bar->hide();
            bar->attachTo(host);
            VolumeColorbar::Look look;
            look.colours = { QColor(0, 0, 0), QColor(255, 255, 255) };
            look.ticks = { { 0.0, u"0"_s }, { 1.0, u"1.5e-3"_s } };
            look.title = u"Jy/beam"_s;
            bar->setLook(look);
            bar->setVisible(true);
        }
    }
    int gutter = 0;
    for (int i = 0; i < static_cast<int>(frames.size()); ++i) {
        const PxRect &f = frames[static_cast<std::size_t>(i)];
        chrome.place(i, f);
        QWidget *host = chrome.barHost(i);
        const auto fit = ColourBarColumn::fitToPane(host, f.w, kAxisRoom, 0.0);
        ColourBarColumn::setSpanOnAll(
                host, QPair<int, int>(kInset, std::max(0, f.h - PaneGrid::kHeaderHeight - 2 * kInset)));
        gutter = std::max(gutter, static_cast<int>(std::lround(fit.right)));
    }
    chrome.setPlots(plotsOf(gutter), QColor(54, 59, 64));
    return gutter;
}

/// Each panel's bar is visible and sized inside its host, and its host is above the
/// backdrop in the stacking order.
void verifyBars(QWidget &view, ImagePanelChrome &chrome, int panels)
{
    const QList<QObject *> order = view.children();
    const qsizetype under = order.indexOf(view.findChild<QWidget *>(u"imagePanelBackdrop"_s));
    QVERIFY(under >= 0);
    for (int i = 0; i < panels; ++i) {
        QWidget *host = chrome.barHost(i);
        QVERIFY2(host->isVisible(), qPrintable(u"host %1 visible"_s.arg(i)));
        QVERIFY2(order.indexOf(host) > under, qPrintable(u"host %1 above the backdrop"_s.arg(i)));
        auto *bar = host->findChild<VolumeColorbar *>();
        QVERIFY(bar);
        QVERIFY2(bar->isVisible(), qPrintable(u"bar %1 visible"_s.arg(i)));
        QVERIFY2(bar->width() > 0 && bar->height() > 0, qPrintable(u"bar %1 sized"_s.arg(i)));
        QVERIFY2(host->rect().contains(bar->geometry()),
                 qPrintable(u"bar %1 inside its host"_s.arg(i)));
    }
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

    void thePopOutButtonAsksTheWindowAndTheNoteSaysWhereThePanelWent()
    {
        QWidget view;
        view.resize(800, 600);
        view.show();
        ImagePanelChrome chrome(&view);
        placeTwo(chrome);
        chrome.setPanel(1, u"PMW.fits"_s, u"Jy/beam"_s, 1, false);
        QWidget *header = headerAt(view, { 400, 0, 400, 600 });
        QVERIFY(header);
        QToolButton *pop = nullptr;
        for (auto *b : header->findChildren<QToolButton *>())
            if (b->toolTip() == u"Pop out to a window"_s)
                pop = b;
        QVERIFY(pop);
        QSignalSpy asked(&chrome, &ImagePanelChrome::detachToggled);
        pop->click();
        QCOMPARE(asked.size(), 1);
        QCOMPARE(asked.first().first().toInt(), 1);
        // Out: the button docks, and a note stands over the panel's plot.
        auto noteShown = [&view]() {
            for (auto *l : view.findChildren<QLabel *>(u"imagePanelNote"_s))
                if (l->isVisible())
                    return true;
            return false;
        };
        QVERIFY(!noteShown());
        chrome.setPanel(1, u"PMW.fits"_s, u"Jy/beam"_s, 1, false, /*detached=*/true);
        QCOMPARE(pop->toolTip(), u"Dock back into the window"_s);
        QVERIFY(noteShown());
        chrome.setPanel(1, u"PMW.fits"_s, u"Jy/beam"_s, 1, false, /*detached=*/false);
        QCOMPARE(pop->toolTip(), u"Pop out to a window"_s);
        QVERIFY(!noteShown());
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
        // The title, the maximise button and the pop-out button (#883).
        QCOMPARE(buttons.size(), 3);
        QToolButton *maxBtn = buttons.at(1);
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

    // Going 1 -> 2 -> 4 with the pane toolbar: every panel's bar stands in its gutter, above
    // the backdrop that paints it, as it does when the layout is made at once.
    void everyBarShowsAfterGrowing()
    {
        QWidget view;
        view.resize(1280, 800);
        view.show();
        ImagePanelChrome chrome(&view);
        const std::vector<PxRect> two{ { 0, 0, 638, 800 }, { 642, 0, 638, 800 } };
        const std::vector<PxRect> four{ { 0, 0, 638, 398 }, { 642, 0, 638, 398 },
                                        { 0, 402, 638, 398 }, { 642, 402, 638, 398 } };
        const int gutter = layOut(chrome, two);
        verifyBars(view, chrome, 2);
        // A render between the window's layout change and the chrome's count has already
        // placed the panels the chrome had and set the plots the new layout ends with, so the
        // plots do not change when the new panels are placed.
        layOut(chrome, four, gutter);
        verifyBars(view, chrome, 4);
        // Back to two, then four again, with and without that render.
        layOut(chrome, two);
        verifyBars(view, chrome, 2);
        layOut(chrome, four);
        verifyBars(view, chrome, 4);
        // And at once from none.
        ImagePanelChrome fresh(&view);
        layOut(fresh, four);
        verifyBars(view, fresh, 4);
    }
};

QTEST_MAIN(TestImagePanelChrome)
#include "test_image_panel_chrome.moc"

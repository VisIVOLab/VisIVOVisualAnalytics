// test_pane_row_detach.cpp
// The spectrum row under the pane grid pops out into a window of its own like a pane does
// (#1025): the same placeholder and Bring back, the same docking by the button, the window's
// close or the row being shut. A process of its own: it needs QtWidgets.

#include "PaneGrid.h"

#include <QCloseEvent>
#include <QSignalSpy>
#include <QSplitter>
#include <QTest>
#include <QToolButton>
#include <QWidget>
#include <QWindow>

using namespace Qt::StringLiterals;

class TestPaneRowDetach : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void theRowHasThePopOutButton();
    void poppingOutLeavesAPlaceholderInTheRowsPlace();
    void theButtonDocksItBack();
    void closingTheWindowDocksIt();
    void shuttingTheRowDocksItFirst();
    void theWindowIsNoNarrowerThanTheRowWas();
    void closingTheTitleBarLeavesTheRowOnScreen();
    void theCrossInTheWindowShutsItAndItOpensUnderThePanes();
    void aMaximisedRowIsNotPoppedOutAndAPoppedOutOneIsNotMaximised();

private:
    QWidget *m_owner{ nullptr };
    QSplitter *m_outer{ nullptr };
    QSplitter *m_main{ nullptr };
    PaneGrid *m_grid{ nullptr };
};

void TestPaneRowDetach::init()
{
    m_owner = new QWidget;
    m_outer = new QSplitter(Qt::Vertical, m_owner);
    m_main = new QSplitter(Qt::Horizontal);
    m_outer->addWidget(m_main);
    m_grid = new PaneGrid(m_main, m_owner, m_owner);
    m_grid->build();
    m_grid->buildRow(m_outer);
    m_owner->resize(800, 600);
    m_owner->show();
    m_grid->setRowVisible(true);
    m_outer->setSizes({ 400, 200 });
}

void TestPaneRowDetach::cleanup()
{
    delete m_owner;
    m_owner = nullptr;
}

void TestPaneRowDetach::theRowHasThePopOutButton()
{
    const PaneGrid::Slot &row = m_grid->row();
    QVERIFY(row.detachBtn);
    QCOMPARE(row.detachBtn->text(), u"⤴"_s);
}

void TestPaneRowDetach::poppingOutLeavesAPlaceholderInTheRowsPlace()
{
    const PaneGrid::Slot &row = m_grid->row();
    const QList<int> before = m_outer->sizes();
    QSignalSpy spy(m_grid, &PaneGrid::rowDetachedChanged);
    QVERIFY(m_grid->detachRow());
    QVERIFY(m_grid->rowDetached());
    QCOMPARE(spy.count(), 1);
    QVERIFY(row.detachedWindow);
    QVERIFY(row.detachedWindow->isAncestorOf(row.frame));
    QVERIFY(row.placeholder);
    QCOMPARE(m_outer->indexOf(row.placeholder), 1);   // the row's own cell: nothing re-flows
    QCOMPARE(m_outer->count(), 2);
    QCOMPARE(m_outer->sizes(), before);
    QCOMPARE(row.detachBtn->text(), u"⤵"_s);
    // Out already: refused.
    QVERIFY(!m_grid->detachRow());
    QCOMPARE(spy.count(), 1);
}

void TestPaneRowDetach::theButtonDocksItBack()
{
    const PaneGrid::Slot &row = m_grid->row();
    const QList<int> before = m_outer->sizes();
    row.detachBtn->click();
    QVERIFY(m_grid->rowDetached());
    row.detachBtn->click();
    QVERIFY(!m_grid->rowDetached());
    QCOMPARE(m_outer->indexOf(row.frame), 1);
    QCOMPARE(m_outer->count(), 2);
    QCOMPARE(m_outer->sizes(), before);
    QCOMPARE(row.detachBtn->text(), u"⤴"_s);
    QVERIFY(!row.detachedWindow);
    // Idempotent: a stray second dock changes nothing.
    QVERIFY(!m_grid->dockRow());
}

void TestPaneRowDetach::closingTheWindowDocksIt()
{
    const PaneGrid::Slot &row = m_grid->row();
    QVERIFY(m_grid->detachRow());
    QPointer<QWidget> win = row.detachedWindow;
    QVERIFY(win);
    QVERIFY(win->close());   // the filter docks the row and swallows the close
    QVERIFY(!m_grid->rowDetached());
    QCOMPARE(m_outer->indexOf(row.frame), 1);
}

void TestPaneRowDetach::theWindowIsNoNarrowerThanTheRowWas()
{
    m_outer->resize(760, 600);   // wider than the 640 of a small pop-out
    QTest::qWait(0);
    const PaneGrid::Slot &row = m_grid->row();
    const int inGrid = row.frame->width();
    QVERIFY(inGrid > 640);
    QVERIFY(m_grid->detachRow());
    QVERIFY(row.detachedWindow->width() >= inGrid);
}

void TestPaneRowDetach::shuttingTheRowDocksItFirst()
{
    const PaneGrid::Slot &row = m_grid->row();
    QVERIFY(m_grid->detachRow());
    m_grid->setRowVisible(false);
    QVERIFY(!m_grid->rowDetached());
    QVERIFY(!m_grid->rowVisible());
    QCOMPARE(m_outer->indexOf(row.frame), 1);   // back in its place, not left in a hidden window
    m_grid->setRowVisible(true);
    QVERIFY(m_grid->rowVisible());
}

void TestPaneRowDetach::closingTheTitleBarLeavesTheRowOnScreen()
{
    const PaneGrid::Slot &row = m_grid->row();
    const QList<int> before = m_outer->sizes();
    for (int cycle = 0; cycle < 3; ++cycle) {
        QVERIFY(m_grid->detachRow());
        QPointer<QWidget> win = row.detachedWindow;
        QVERIFY(win && win->windowHandle());
        // Through the QWindow, as the window system's close button goes.
        win->windowHandle()->close();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!win);
        QVERIFY(!m_grid->rowDetached());
        QVERIFY(m_grid->rowVisible());
        QVERIFY(row.frame->isVisible());
        QCOMPARE(m_outer->indexOf(row.frame), 1);
        QCOMPARE(m_outer->sizes(), before);
    }
}

void TestPaneRowDetach::theCrossInTheWindowShutsItAndItOpensUnderThePanes()
{
    const PaneGrid::Slot &row = m_grid->row();
    // As the cube window answers the ✕.
    connect(m_grid, &PaneGrid::rowCloseRequested, m_grid, [this]() { m_grid->setRowVisible(false); });
    QToolButton *cross = nullptr;
    const auto buttons = row.header->findChildren<QToolButton *>();
    for (QToolButton *b : buttons)
        if (b->text() == u"✕"_s)
            cross = b;
    QVERIFY(cross);
    for (int cycle = 0; cycle < 3; ++cycle) {
        QVERIFY(m_grid->detachRow());
        QPointer<QWidget> win = row.detachedWindow;
        cross->click();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!win);
        QVERIFY(row.frame);   // the window took nothing with it
        QVERIFY(!m_grid->rowDetached());
        QVERIFY(!m_grid->rowVisible());
        QVERIFY(!row.frame->isVisible());

        m_grid->setRowVisible(true);
        QCoreApplication::processEvents();
        QVERIFY(m_grid->rowVisible());
        QVERIFY(row.frame->isVisible());
        QCOMPARE(row.frame->window(), m_owner);
        QCOMPARE(m_outer->indexOf(row.frame), 1);
        QVERIFY(m_outer->sizes().at(1) > 0);
        QCOMPARE(row.detachBtn->text(), u"⤴"_s);
    }
}

void TestPaneRowDetach::aMaximisedRowIsNotPoppedOutAndAPoppedOutOneIsNotMaximised()
{
    m_grid->setRowMaximised(true);
    QVERIFY(m_grid->rowMaximised());
    QVERIFY(!m_grid->detachRow());
    m_grid->setRowMaximised(false);
    QVERIFY(m_grid->detachRow());
    m_grid->setRowMaximised(true);   // nothing to fill: refused
    QVERIFY(!m_grid->rowMaximised());
    QVERIFY(!m_grid->row().maxBtn->isEnabled());
    QVERIFY(m_grid->dockRow());
    QVERIFY(m_grid->row().maxBtn->isEnabled());
}

QTEST_MAIN(TestPaneRowDetach)
#include "test_pane_row_detach.moc"

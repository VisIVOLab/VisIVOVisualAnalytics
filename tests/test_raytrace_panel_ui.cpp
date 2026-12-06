// test_raytrace_panel_ui.cpp
// The ray-traced settings of the particle window's left dock (issue #740):
//   - every choice of every combo box in the panel is drawn in the open popup,
//     not blank (the Mode list showed its second choice empty);
//   - the dock's column scrolls: a page taller than the room it is given is
//     reached with the scroll bar, down to the Render Still button.
// The blank choice was the theme's: a combo made compact for a dock (2 px of padding)
// got a popup list too short for its rows, so every dock combo is checked here, not
// only this panel's.
//
// The window itself cannot be made here (no VTK view, no backend), so the panel
// is mounted the way vtkWindowCatalogue3D mounts it: in a CollapsibleSection of a
// page that WorkspaceChrome hosts in makeDockColumn(), fitted by
// fitControlsToColumn(), under the application's theme.
//
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "RaytraceSettingsPanel.h"
#include "theme/DockWidgets.h"
#include "theme/VisivoTheme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QImage>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTest>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace {

/// The left dock's column as WorkspaceChrome builds it, holding the panel in its
/// section the way the particle window does.
struct DockWithPanel
{
    explicit DockWithPanel(int height)
    {
        container.setFixedSize(VisivoTheme::kLeftDockWidth, height);
        auto *box = new QVBoxLayout(&container);
        box->setContentsMargins(0, 0, 0, 0);
        scroll = visivo::dock::makeDockColumn(&container, &pageLayout);
        box->addWidget(scroll, 1);
        auto *page = new QWidget;
        auto *pageBox = new QVBoxLayout(page);
        pageBox->setContentsMargins(0, 0, 0, 0);
        auto *section = new visivo::dock::CollapsibleSection(u"RAY-TRACED"_s, true, false, page);
        panel = new RaytraceSettingsPanel({ u"mass"_s, u"density"_s, u"hsml"_s }, u"hsml"_s);
        section->contentLayout()->addWidget(panel);
        action = new QPushButton(u"Render Still"_s);
        section->contentLayout()->addWidget(action);
        pageBox->addWidget(section);
        visivo::dock::fitControlsToColumn(page);
        pageLayout->insertWidget(pageLayout->count() - 1, page);
        container.show();
        QApplication::processEvents();
    }

    QWidget container;
    QScrollArea *scroll{ nullptr };
    QVBoxLayout *pageLayout{ nullptr };
    RaytraceSettingsPanel *panel{ nullptr };
    QPushButton *action{ nullptr };
};

/// How much ink (distance from the row's own background) a row of the open popup has.
double rowInk(QComboBox *combo, int row)
{
    QAbstractItemView *view = combo->view();
    const QImage img = view->viewport()->grab().toImage();
    const QRect r = view->visualRect(combo->model()->index(row, 0)).adjusted(8, 2, -8, -2);
    // A row the list does not show at all (scrolled away) has no ink.
    if (!r.isValid() || r.isEmpty() || r.bottom() >= img.height())
        return -1.0;
    const QColor bg = img.pixelColor(qMin(r.left() + 1, img.width() - 1),
                                     qMin(r.top() + 1, img.height() - 1));
    double ink = 0.0;
    for (int y = qMax(0, r.top()); y <= qMin(img.height() - 1, r.bottom()); ++y)
        for (int x = qMax(0, r.left()); x <= qMin(img.width() - 1, r.right()); ++x) {
            const QColor c = img.pixelColor(x, y);
            ink = qMax(ink, qAbs(c.redF() - bg.redF()) + qAbs(c.greenF() - bg.greenF())
                                    + qAbs(c.blueF() - bg.blueF()));
        }
    return ink;
}

/// Opens each visible combo under @p root; says which choice is drawn blank, "" if none.
QString blankChoice(QWidget *root, QWidget *shownIn)
{
    const auto combos = root->findChildren<QComboBox *>();
    for (QComboBox *combo : combos) {
        // The panel's rows that do not apply are hidden: a hidden combo has no popup.
        if (!combo->isVisibleTo(shownIn))
            continue;
        for (int i = 0; i < combo->count(); ++i)
            if (combo->itemText(i).trimmed().isEmpty())
                return u"a choice has no text (%1)"_s.arg(i);
        combo->showPopup();
        QApplication::processEvents();
        for (int i = 0; i < combo->count(); ++i) {
            if (rowInk(combo, i) > 0.1)
                continue;
            const QString what = u"combo \"%1\" (%2 choices): choice %3 \"%4\" is blank"_s
                                         .arg(combo->itemText(0))
                                         .arg(combo->count())
                                         .arg(i)
                                         .arg(combo->itemText(i));
            combo->hidePopup();
            return what;
        }
        combo->hidePopup();
        QApplication::processEvents();
    }
    return QString();
}

} // namespace

class TestRaytracePanelUi : public QObject
{
    Q_OBJECT

private slots:
    void everyChoiceOfEveryComboIsDrawn_data()
    {
        QTest::addColumn<bool>("projected");
        QTest::addColumn<bool>("more");
        QTest::newRow("3-D light") << false << false;
        QTest::newRow("3-D light, more settings") << false << true;
        QTest::newRow("projected map") << true << false;
        QTest::newRow("projected map, more settings") << true << true;
    }

    void everyChoiceOfEveryComboIsDrawn()
    {
        QFETCH(bool, projected);
        QFETCH(bool, more);
        DockWithPanel dock(900);
        dock.panel->setProjected(projected);
        if (more)
            for (QToolButton *b : dock.panel->findChildren<QToolButton *>())
                if (b->isCheckable())
                    b->setChecked(true);
        QApplication::processEvents();
        QVERIFY(dock.panel->findChildren<QComboBox *>().size() >= 6);
        const QString blank = blankChoice(dock.panel, &dock.container);
        QVERIFY2(blank.isEmpty(), qPrintable(blank));
    }

    void aDockComboOfAnyLengthDrawsEveryChoice_data()
    {
        QTest::addColumn<int>("count");
        for (int n : { 2, 3, 4, 5, 8 })
            QTest::newRow(qPrintable(QString::number(n))) << n;
    }

    void aDockComboOfAnyLengthDrawsEveryChoice()
    {
        QFETCH(int, count);
        QWidget host;
        auto *box = new QVBoxLayout(&host);
        auto *combo = new QComboBox;
        for (int i = 0; i < count; ++i)
            combo->addItem(u"Choice %1"_s.arg(i));
        box->addWidget(combo);
        // As every combo of a dock is made: compact, fitted to the column.
        visivo::dock::fitControlsToColumn(&host);
        host.show();
        QApplication::processEvents();
        const QString blank = blankChoice(&host, &host);
        QVERIFY2(blank.isEmpty(), qPrintable(blank));
    }

    void aDockComboListIsAsWideAsItsLongestChoice()
    {
        // The lists drop below the field and would be only as wide as it: a choice longer
        // than the field was cut ("Automatic (the run's, else cubic spline)").
        QWidget host;
        auto *box = new QVBoxLayout(&host);
        auto *combo = new QComboBox;
        const QString longest = u"Automatic (the run's, else cubic spline)"_s;
        combo->addItem(longest);
        combo->addItem(u"Wendland C6"_s);
        box->addWidget(combo);
        visivo::dock::fitControlsToColumn(&host);
        host.setFixedWidth(VisivoTheme::kLeftDockWidth - 100);
        host.show();
        QApplication::processEvents();
        combo->showPopup();
        QApplication::processEvents();
        const int text = combo->view()->fontMetrics().horizontalAdvance(longest);
        QVERIFY2(combo->width() < text, "the field is narrower than the choice");
        QVERIFY2(combo->view()->viewport()->width() >= text,
                 qPrintable(u"list %1 px, text %2 px"_s.arg(combo->view()->viewport()->width())
                                    .arg(text)));
    }

    void aListAtTheScreensRightEdgeMovesLeftToShowTheChoice()
    {
        // A right-hand dock (the Inspector) or a floating one: the list has room on its
        // left only, so it is moved there rather than cut at the edge.
        QWidget host;
        auto *box = new QVBoxLayout(&host);
        auto *combo = new QComboBox;
        const QString longest = u"Automatic (the run's, else cubic spline)"_s;
        combo->addItem(longest);
        combo->addItem(u"Wendland C6"_s);
        box->addWidget(combo);
        visivo::dock::fitControlsToColumn(&host);
        host.setFixedWidth(VisivoTheme::kLeftDockWidth - 100);
        const QRect room = host.screen()->availableGeometry();
        host.move(room.right() - host.width() - 8, room.top() + 100);
        host.show();
        QApplication::processEvents();
        combo->showPopup();
        QApplication::processEvents();
        QWidget *popup = combo->view()->window();
        const int text = combo->view()->fontMetrics().horizontalAdvance(longest);
        QVERIFY2(combo->view()->viewport()->width() >= text,
                 qPrintable(u"list %1 px, text %2 px"_s.arg(combo->view()->viewport()->width())
                                    .arg(text)));
        QVERIFY2(popup->frameGeometry().right() <= room.right(), "the list ends on the screen");
        QVERIFY2(popup->frameGeometry().left() >= room.left(), "the list starts on the screen");
    }

    void aChoiceWiderThanTheScreenStillGivesAListOnTheScreen()
    {
        QWidget host;
        auto *box = new QVBoxLayout(&host);
        auto *combo = new QComboBox;
        combo->addItem(QString(1000, QLatin1Char('W')));
        box->addWidget(combo);
        visivo::dock::fitControlsToColumn(&host);
        host.setFixedWidth(VisivoTheme::kLeftDockWidth - 100);
        const QRect room = host.screen()->availableGeometry();
        host.move(room.right() - host.width() - 8, room.top() + 100);
        host.show();
        QApplication::processEvents();
        combo->showPopup();
        QApplication::processEvents();
        QTest::qWait(20);   // Qt may place the list once more after the show
        const QRect frame = combo->view()->window()->frameGeometry();
        QVERIFY2(frame.left() >= room.left() && frame.right() <= room.right(),
                 qPrintable(u"list %1..%2, screen %3..%4"_s.arg(frame.left()).arg(frame.right())
                                    .arg(room.left()).arg(room.right())));
    }

    void aComboInADialogGetsAListAsWideAsItsLongestChoice()
    {
        // Not a dock: the theme's lists apply to every combo, and so does the widening.
        QDialog dialog;
        auto *box = new QVBoxLayout(&dialog);
        auto *combo = new QComboBox;
        combo->setMinimumContentsLength(12);
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        const QString longest = u"Hi-GAL compact sources, 70 to 500 micron, band-merged"_s;
        combo->addItem(u"Short"_s);
        combo->addItem(longest);
        box->addWidget(combo);
        dialog.show();
        QApplication::processEvents();
        combo->showPopup();
        QApplication::processEvents();
        const int text = combo->view()->fontMetrics().horizontalAdvance(longest);
        QVERIFY2(combo->width() < text, "the field is narrower than the choice");
        QVERIFY2(combo->view()->viewport()->width() >= text,
                 qPrintable(u"list %1 px, text %2 px"_s.arg(combo->view()->viewport()->width())
                                    .arg(text)));
    }

    void aShortDockScrollsDownToTheAction()
    {
        // Short enough that the page cannot fit: what a Catalogue table docked
        // under the window leaves of the column.
        DockWithPanel dock(260);
        QScrollBar *bar = dock.scroll->verticalScrollBar();
        QVERIFY2(bar->maximum() > 0, "the column has something to scroll to");
        bar->setValue(bar->maximum());
        QApplication::processEvents();
        const QPoint at = dock.action->mapTo(dock.scroll->viewport(), QPoint(0, 0));
        const QRect inView(QPoint(0, 0), dock.scroll->viewport()->size());
        QVERIFY2(inView.contains(QRect(at, dock.action->size())),
                 "Render Still is in view at the bottom of the column");
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    VisivoTheme::applyDarkTo(&app);
    TestRaytracePanelUi test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_raytrace_panel_ui.moc"

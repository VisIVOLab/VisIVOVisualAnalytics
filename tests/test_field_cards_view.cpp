// test_field_cards_view.cpp
// The cube window's FIELDS list (#825), built offscreen: FieldCardModel drawn by the
// image window's LayerCardDelegate. Checks that the one delegate answers the clicks of
// both lists: the visibility tick shows or hides a field, the x on a removable card asks
// for its removal, this window's own variable has no x, and a click on the body only
// selects. A process of its own because it links QtWidgets and VTK (the colour map
// strips), which the main suite deliberately does not.

#include "FieldCardModel.h"
#include "LayerCardDelegate.h"
#include "LayerCardGeometry.h"

#include <QApplication>
#include <QImage>
#include <QListView>
#include <QScrollBar>
#include <QSet>
#include <QSignalSpy>
#include <QTest>

using visivo::fields::FieldCard;
using visivo::fields::FieldCardModel;

namespace {

QList<FieldCard> cards()
{
    FieldCard main;
    main.name = QStringLiteral("rho");
    main.colourMap = QStringLiteral("Viridis");
    main.removable = false;
    main.tag = QStringLiteral("main");
    FieldCard prs;
    prs.name = QStringLiteral("prs");
    prs.colourMap = QStringLiteral("PureCyan");
    FieldCard vx;
    vx.name = QStringLiteral("vx1");
    vx.colourMap = QStringLiteral("PureMagenta");
    return { main, prs, vx };
}

/// The list as the FIELDS section builds it.
struct Fixture
{
    QListView view;
    FieldCardModel *model{ nullptr };
    LayerCardDelegate *delegate{ nullptr };

    Fixture()
    {
        model = new FieldCardModel(&view);
        model->setCards(cards());
        view.setModel(model);
        delegate = new LayerCardDelegate(&view);
        view.setItemDelegate(delegate);
        view.setSpacing(0);
        view.setUniformItemSizes(true);
        view.setFrameShape(QFrame::NoFrame);
        view.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        view.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        view.setFixedSize(300, 3 * visivo::LayerCardMetrics{}.height + 4);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
    }
    QRect cardOf(int row) const
    {
        return view.visualRect(model->index(row)).adjusted(4, 2, -4, -2);
    }
};

}   // namespace

class TestFieldCardsView : public QObject
{
    Q_OBJECT

private slots:
    void theCardsAreAsWideAsTheListAndStackWithoutScrolling();
    void theXOfARemovableCardAsksForItsRemoval();
    void theWindowsOwnVariableHasNoRemoveButton();
    void theTickShowsOrHidesTheField();
    void aClickOnTheBodyOnlySelects();
    void theXIsDrawnOnRemovableCardsOnly();
};

void TestFieldCardsView::theCardsAreAsWideAsTheListAndStackWithoutScrolling()
{
    Fixture f;
    const int h = visivo::LayerCardMetrics{}.height;
    for (int i = 0; i < 3; ++i) {
        const QRect r = f.view.visualRect(f.model->index(i));
        QCOMPARE(r.height(), h);
        QCOMPARE(r.top(), i * h);
        QVERIFY(r.width() <= f.view.viewport()->width());
    }
    QVERIFY(!f.view.verticalScrollBar()->isVisible());
}

void TestFieldCardsView::theXOfARemovableCardAsksForItsRemoval()
{
    Fixture f;
    QSignalSpy removed(f.delegate, &LayerCardDelegate::removeRequested);
    const QRect card = f.cardOf(1);
    const QPoint x = visivo::layerRemoveRect(card).center();
    QTest::mouseClick(f.view.viewport(), Qt::LeftButton, {}, x);
    QCOMPARE(removed.count(), 1);
    const QModelIndex asked = removed.first().first().toModelIndex();
    QCOMPARE(f.model->nameAt(asked.row()), QStringLiteral("prs"));
    // The click did not tick or untick the card.
    QCOMPARE(f.model->index(1).data(Qt::CheckStateRole).value<Qt::CheckState>(), Qt::Checked);
}

void TestFieldCardsView::theWindowsOwnVariableHasNoRemoveButton()
{
    Fixture f;
    QSignalSpy removed(f.delegate, &LayerCardDelegate::removeRequested);
    const QRect card = f.cardOf(0);
    QTest::mouseClick(f.view.viewport(), Qt::LeftButton, {}, visivo::layerRemoveRect(card).center());
    QCOMPARE(removed.count(), 0);
}

void TestFieldCardsView::theTickShowsOrHidesTheField()
{
    Fixture f;
    QStringList told;
    f.model->onShownChanged = [&told](const QString &name, bool on) {
        told << name + (on ? QStringLiteral(":on") : QStringLiteral(":off"));
    };
    const QRect card = f.cardOf(2);
    QTest::mouseClick(f.view.viewport(), Qt::LeftButton, {}, visivo::layerCheckboxRect(card).center());
    QCOMPARE(told, QStringList{ QStringLiteral("vx1:off") });
    QTest::mouseClick(f.view.viewport(), Qt::LeftButton, {}, visivo::layerCheckboxRect(card).center());
    QCOMPARE(told, (QStringList{ QStringLiteral("vx1:off"), QStringLiteral("vx1:on") }));
}

void TestFieldCardsView::aClickOnTheBodyOnlySelects()
{
    Fixture f;
    QSignalSpy removed(f.delegate, &LayerCardDelegate::removeRequested);
    QStringList told;
    f.model->onShownChanged = [&told](const QString &name, bool) { told << name; };
    const QRect card = f.cardOf(1);
    // The colour strip, middle of the card.
    QTest::mouseClick(f.view.viewport(), Qt::LeftButton, {},
                      QPoint(card.center().x(), card.bottom() - 10));
    QCOMPARE(f.view.currentIndex().row(), 1);
    QCOMPARE(removed.count(), 0);
    QVERIFY(told.isEmpty());
}

void TestFieldCardsView::theXIsDrawnOnRemovableCardsOnly()
{
    Fixture f;
    // No tag word on the first card, which would be drawn in that corner.
    QList<FieldCard> list = cards();
    list[0].tag.clear();
    f.model->setCards(list);
    QImage img = f.view.grab().toImage();
    // Pixels of the x's box and of the same box on the card of the window's own variable:
    // the first holds the glyph's strokes (more than one colour), the second only the card.
    const auto distinctColours = [&](const QRect &box) {
        QSet<QRgb> colours;
        for (int y = box.top(); y <= box.bottom(); ++y)
            for (int x = box.left(); x <= box.right(); ++x)
                colours.insert(img.pixel(x, y));
        return colours.size();
    };
    const int withX = distinctColours(visivo::layerRemoveRect(f.cardOf(1)));
    const int without = distinctColours(visivo::layerRemoveRect(f.cardOf(0)));
    QVERIFY2(withX > 1, "a removable card draws its x");
    QCOMPARE(without, 1);
}

QTEST_MAIN(TestFieldCardsView)
#include "test_field_cards_view.moc"

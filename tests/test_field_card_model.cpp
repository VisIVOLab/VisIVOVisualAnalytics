// test_field_card_model.cpp
// Unit tests for FieldCardModel (#825): the rows of the cube window's FIELDS card
// list. The card is the image window's layer card; what is checked here is what the
// shared delegate reads from this model.

#include "TestFieldCardModel.h"

#include "FieldCardModel.h"
#include "LayerCardRoles.h"

#include <QItemSelectionModel>
#include <QMimeData>
#include <QSignalSpy>
#include <QTest>

#include <memory>

using visivo::fields::FieldCard;
using visivo::fields::FieldCardModel;
namespace lc = visivo::layercard;

namespace {
QList<FieldCard> threeCards()
{
    FieldCard main;
    main.name = QStringLiteral("rho");
    main.colourMap = QStringLiteral("Viridis");
    main.scale = 1;
    main.opacity = 0.8;
    main.removable = false;
    main.tag = QStringLiteral("main");
    FieldCard prs;
    prs.name = QStringLiteral("prs");
    prs.colourMap = QStringLiteral("PureCyan");
    prs.movable = true;
    FieldCard vx;
    vx.name = QStringLiteral("vx1");
    vx.colourMap = QStringLiteral("PureMagenta");
    vx.shown = false;
    vx.movable = true;
    return { main, prs, vx };
}

// A pane's own variable and three fields added: the lists of the reorder tests.
QList<FieldCard> fourCards()
{
    QList<FieldCard> cards = threeCards();
    FieldCard tr;
    tr.name = QStringLiteral("tr1");
    tr.colourMap = QStringLiteral("PureYellow");
    tr.movable = true;
    cards << tr;
    return cards;
}

QStringList namesOf(const FieldCardModel &model)
{
    QStringList out;
    for (int i = 0; i < model.rowCount(); ++i)
        out << model.nameAt(i);
    return out;
}

QStringList names(const char *a, const char *b, const char *c, const char *d)
{
    return { QLatin1String(a), QLatin1String(b), QLatin1String(c), QLatin1String(d) };
}
}   // namespace

void TestFieldCardModel::theWindowsOwnFieldIsTheFirstCardAndCannotBeRemoved()
{
    FieldCardModel model;
    model.setCards(threeCards());
    QCOMPARE(model.rowCount(), 3);
    QCOMPARE(model.nameAt(0), QStringLiteral("rho"));
    QVERIFY(!model.index(0).data(lc::Removable).toBool());
    QVERIFY(model.index(1).data(lc::Removable).toBool());
    QVERIFY(model.index(2).data(lc::Removable).toBool());
}

void TestFieldCardModel::everyCardAnswersTheRolesTheDelegateReads()
{
    FieldCardModel model;
    model.setCards(threeCards());
    const QModelIndex first = model.index(0);
    QCOMPARE(first.data(Qt::DisplayRole).toString(), QStringLiteral("rho"));
    QCOMPARE(first.data(lc::ColourMap).toString(), QStringLiteral("Viridis"));
    QCOMPARE(first.data(lc::Scale).toInt(), 1);
    QCOMPARE(first.data(lc::Opacity).toDouble(), 0.8);
    QCOMPARE(first.data(lc::Tag).toString(), QStringLiteral("main"));
    QCOMPARE(first.data(Qt::CheckStateRole).value<Qt::CheckState>(), Qt::Checked);
    QCOMPARE(model.index(2).data(Qt::CheckStateRole).value<Qt::CheckState>(), Qt::Unchecked);
    QVERIFY(model.index(1).data(lc::Tag).toString().isEmpty());
}

void TestFieldCardModel::aCardOfThisModelHasNoBlendTick()
{
    // The delegate draws the Blend tick only where the model answers this role.
    FieldCardModel model;
    model.setCards(threeCards());
    QVERIFY(!model.index(1).data(lc::BlendTick).isValid());
}

void TestFieldCardModel::ticking_aCardTellsTheWindowOnce()
{
    FieldCardModel model;
    model.setCards(threeCards());
    QStringList told;
    model.onShownChanged = [&told](const QString &name, bool on) {
        told << name + (on ? QStringLiteral(":on") : QStringLiteral(":off"));
    };
    QVERIFY(model.setData(model.index(1), Qt::Unchecked, Qt::CheckStateRole));
    // The same state again is not a change.
    QVERIFY(model.setData(model.index(1), Qt::Unchecked, Qt::CheckStateRole));
    QVERIFY(model.setData(model.index(2), Qt::Checked, Qt::CheckStateRole));
    QCOMPARE(told, (QStringList{ QStringLiteral("prs:off"), QStringLiteral("vx1:on") }));
    QCOMPARE(model.index(1).data(Qt::CheckStateRole).value<Qt::CheckState>(), Qt::Unchecked);
    // Other roles are not editable through the list.
    QVERIFY(!model.setData(model.index(1), QStringLiteral("x"), Qt::DisplayRole));
}

void TestFieldCardModel::refreshingInPlaceKeepsTheRowsAndTellsTheView()
{
    FieldCardModel model;
    model.setCards(threeCards());
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    QList<FieldCard> cards = threeCards();
    cards[1].colourMap = QStringLiteral("PureGreen");
    cards[1].opacity = 0.25;
    model.updateCards(cards);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(reset.count(), 0);
    QCOMPARE(model.index(1).data(lc::ColourMap).toString(), QStringLiteral("PureGreen"));
    QCOMPARE(model.index(1).data(lc::Opacity).toDouble(), 0.25);
}

void TestFieldCardModel::refreshingWithAnotherNumberOfCardsResets()
{
    FieldCardModel model;
    model.setCards(threeCards());
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    QList<FieldCard> cards = threeCards();
    cards.removeLast();   // a field was removed
    model.updateCards(cards);
    QCOMPARE(reset.count(), 1);
    QCOMPARE(model.rowCount(), 2);
}

void TestFieldCardModel::aCardIsFoundByName()
{
    FieldCardModel model;
    model.setCards(threeCards());
    QCOMPARE(model.rowOf(QStringLiteral("vx1")), 2);
    QCOMPARE(model.rowOf(QStringLiteral("nope")), -1);
    QCOMPARE(model.nameAt(5), QString());
    QCOMPARE(model.nameAt(-1), QString());
}

void TestFieldCardModel::theRolesAreTheOnesLayerListModelAnswersToo()
{
    // LayerListModel::BlendTickRole is the value the image window's delegate always used:
    // moving it into the shared roles must not move it.
    QCOMPARE(int(lc::BlendTick), int(Qt::UserRole) + 1);
    QVERIFY(lc::ColourMap != lc::Scale && lc::Scale != lc::Opacity && lc::Opacity != lc::Tag
            && lc::Tag != lc::Removable);
}

void TestFieldCardModel::onlyTheCardsMarkedMovableCanBeDragged()
{
    FieldCardModel model;
    model.setCards(threeCards());
    QVERIFY(!(model.flags(model.index(0)) & Qt::ItemIsDragEnabled));
    QVERIFY(model.flags(model.index(1)) & Qt::ItemIsDragEnabled);
    QVERIFY(model.flags(model.index(2)) & Qt::ItemIsDragEnabled);
    QVERIFY(model.flags(QModelIndex()) & Qt::ItemIsDropEnabled);
    // The window's own view keeps no order: nothing of it is movable, so it takes no drop.
    QList<FieldCard> own = threeCards();
    for (FieldCard &c : own)
        c.movable = false;
    model.setCards(own);
    QVERIFY(!(model.flags(model.index(1)) & Qt::ItemIsDragEnabled));
    QVERIFY(!(model.flags(QModelIndex()) & Qt::ItemIsDropEnabled));
    QVERIFY(!model.moveCard(1, 3));
}

void TestFieldCardModel::theFirstCardStaysFirst()
{
    const QList<FieldCard> cards = fourCards();
    // Nothing goes above the pane's own variable, and it does not move itself.
    QVERIFY(!visivo::fields::canMoveCard(cards, 2, 0));
    QVERIFY(!visivo::fields::canMoveCard(cards, 0, 3));
    // A card's own place (before itself, or before the next card) is not a move.
    QVERIFY(!visivo::fields::canMoveCard(cards, 2, 2));
    QVERIFY(!visivo::fields::canMoveCard(cards, 2, 3));
    // The others go anywhere below it.
    QVERIFY(visivo::fields::canMoveCard(cards, 3, 1));
    QVERIFY(visivo::fields::canMoveCard(cards, 1, 4));
    QVERIFY(!visivo::fields::canMoveCard(cards, 1, 5));
    QVERIFY(!visivo::fields::canMoveCard(cards, -1, 2));
}

void TestFieldCardModel::movingACardReordersTheRowsAndKeepsItsState()
{
    FieldCardModel model;
    model.setCards(fourCards());
    QSignalSpy moved(&model, &QAbstractItemModel::rowsMoved);
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    QStringList toldOrder;
    QString toldMoved;
    int told = 0;
    model.onOrderChanged = [&](const QStringList &order, const QString &card) {
        toldOrder = order;
        toldMoved = card;
        ++told;
    };
    // vx1 (row 2, unticked) goes in front of prs (row 1).
    QVERIFY(model.moveCard(2, 1));
    QCOMPARE(namesOf(model), names("rho", "vx1", "prs", "tr1"));
    QCOMPARE(moved.count(), 1);
    QCOMPARE(reset.count(), 0);   // a move, not a reset: the view keeps its selection
    QCOMPARE(told, 1);
    QCOMPARE(toldOrder, names("rho", "vx1", "prs", "tr1"));
    QCOMPARE(toldMoved, QStringLiteral("vx1"));
    // Its tick, its map and its tag travel with the card.
    const QModelIndex vx = model.index(model.rowOf(QStringLiteral("vx1")));
    QCOMPARE(vx.data(Qt::CheckStateRole).value<Qt::CheckState>(), Qt::Unchecked);
    QCOMPARE(vx.data(lc::ColourMap).toString(), QStringLiteral("PureMagenta"));
    QCOMPARE(model.index(0).data(lc::Tag).toString(), QStringLiteral("main"));
    // Down the list: the insert-before row is past the card, the card lands before it.
    QVERIFY(model.moveCard(1, 4));
    QCOMPARE(namesOf(model), names("rho", "prs", "tr1", "vx1"));
    // A refused move changes nothing and tells no one.
    told = 0;
    QVERIFY(!model.moveCard(3, 0));
    QVERIFY(!model.moveCard(3, 4));
    QCOMPARE(namesOf(model), names("rho", "prs", "tr1", "vx1"));
    QCOMPARE(told, 0);
}

void TestFieldCardModel::theSelectedFieldStaysTheSameFieldWhenCardsMove()
{
    FieldCardModel model;
    model.setCards(fourCards());
    QItemSelectionModel selection(&model);
    selection.setCurrentIndex(model.index(1), QItemSelectionModel::ClearAndSelect);
    QCOMPARE(model.nameAt(selection.currentIndex().row()), QStringLiteral("prs"));
    // Another card is dragged above it, and then prs itself is moved.
    QVERIFY(model.moveCard(3, 1));
    QCOMPARE(model.nameAt(selection.currentIndex().row()), QStringLiteral("prs"));
    QCOMPARE(selection.currentIndex().row(), 2);
    QVERIFY(model.moveCard(2, 4));
    QCOMPARE(model.nameAt(selection.currentIndex().row()), QStringLiteral("prs"));
    QCOMPARE(selection.currentIndex().row(), 3);
    // The tick and the lookup by name still reach the same card.
    QString tickedName;
    model.onShownChanged = [&tickedName](const QString &name, bool) { tickedName = name; };
    QVERIFY(model.setData(selection.currentIndex(), Qt::Unchecked, Qt::CheckStateRole));
    QCOMPARE(tickedName, QStringLiteral("prs"));
    QCOMPARE(model.rowOf(QStringLiteral("prs")), 3);
}

void TestFieldCardModel::aDropMovesTheCardAndRefusesAboveTheFirst()
{
    FieldCardModel model;
    model.setCards(fourCards());
    QStringList told;
    model.onOrderChanged = [&told](const QStringList &order, const QString &) { told = order; };
    const auto dragOf = [&model](int row) {
        return std::unique_ptr<QMimeData>(model.mimeData({ model.index(row) }));
    };
    QVERIFY(model.mimeTypes().contains(QStringLiteral("application/x-visivo-fieldcard")));
    // Between two cards: the row is the insert-before position.
    auto data = dragOf(3);
    QVERIFY(model.canDropMimeData(data.get(), Qt::MoveAction, 1, 0, QModelIndex()));
    QVERIFY(model.dropMimeData(data.get(), Qt::MoveAction, 1, 0, QModelIndex()));
    QCOMPARE(namesOf(model), names("rho", "tr1", "prs", "vx1"));
    QCOMPARE(told, names("rho", "tr1", "prs", "vx1"));
    // On a card: in front of it.
    data = dragOf(1);
    QVERIFY(model.dropMimeData(data.get(), Qt::MoveAction, -1, -1, model.index(3)));
    QCOMPARE(namesOf(model), names("rho", "prs", "tr1", "vx1"));
    // In the empty space under the list: the end.
    data = dragOf(1);
    QVERIFY(model.dropMimeData(data.get(), Qt::MoveAction, -1, -1, QModelIndex()));
    QCOMPARE(namesOf(model), names("rho", "tr1", "vx1", "prs"));
    // Above the pane's own variable, or onto it: refused, nothing moves.
    data = dragOf(2);
    QVERIFY(!model.canDropMimeData(data.get(), Qt::MoveAction, 0, 0, QModelIndex()));
    QVERIFY(!model.dropMimeData(data.get(), Qt::MoveAction, -1, -1, model.index(0)));
    QCOMPARE(namesOf(model), names("rho", "tr1", "vx1", "prs"));
    // The own variable cannot be dragged at all, and a copy is not a move.
    data = dragOf(0);
    QVERIFY(!model.canDropMimeData(data.get(), Qt::MoveAction, 3, 0, QModelIndex()));
    data = dragOf(2);
    QVERIFY(!model.canDropMimeData(data.get(), Qt::CopyAction, 1, 0, QModelIndex()));
    // Foreign data is not ours.
    QMimeData other;
    other.setText(QStringLiteral("x"));
    QVERIFY(!model.canDropMimeData(&other, Qt::MoveAction, 1, 0, QModelIndex()));
}

// test_field_card_model.cpp
// Unit tests for FieldCardModel (#825): the rows of the cube window's FIELDS card
// list. The card is the image window's layer card; what is checked here is what the
// shared delegate reads from this model.

#include "TestFieldCardModel.h"

#include "FieldCardModel.h"
#include "LayerCardRoles.h"

#include <QSignalSpy>
#include <QTest>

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
    FieldCard vx;
    vx.name = QStringLiteral("vx1");
    vx.colourMap = QStringLiteral("PureMagenta");
    vx.shown = false;
    return { main, prs, vx };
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

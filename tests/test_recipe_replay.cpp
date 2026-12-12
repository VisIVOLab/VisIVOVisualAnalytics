// test_recipe_replay.cpp - see TestRecipeReplay.h.

#include "TestRecipeReplay.h"

#include "app/ProductRecipe.h"
#include "app/ProductRegistry.h"
#include "app/RecipeReplay.h"

#include <QJsonArray>
#include <QTest>

using namespace Qt::StringLiterals;
namespace rec = visivo::recipe;

namespace {

QJsonObject recipeWith(const QJsonArray &steps, const QString &path = u"/data/cube.fits"_s)
{
    return QJsonObject{
        { u"schema"_s, u"visivo-recipe/1"_s },
        { u"product"_s, QJsonObject{ { u"label"_s, u"Spectrum"_s }, { u"replay"_s, steps } } },
        { u"dataset"_s, QJsonObject{ { u"label"_s, u"cube"_s }, { u"path"_s, path } } } };
}

QJsonObject step(const QString &route, const QJsonObject &request = {}, const QString &body = {})
{
    QJsonObject s{ { u"route"_s, route } };
    if (!request.isEmpty())
        s.insert(u"request"_s, request);
    if (!body.isEmpty())
        s.insert(u"body"_s, body);
    return s;
}

}   // namespace

void TestRecipeReplay::aRecipeRecordedByTheAppIsReadBack()
{
    // What the Inspector exports, read by what replays it: one contract.
    AnalysisProduct p;
    p.productId = u"p1"_s;
    p.kind = u"spectrum"_s;
    p.label = u"Probe spectrum"_s;
    p.parentKey = u"/data/cube.fits"_s;
    p.parentLabel = u"cube"_s;
    p.replay = { ReplayStep{ u"/v1/spectral/probe"_s,
                             { { u"dataset_id"_s, u"ds_old"_s }, { u"x"_s, 12.0 }, { u"y"_s, 7.0 } },
                             {} } };
    const rec::Plan plan = rec::parseRecipe(
            visivo::productRecipe(p, u"VisIVO test"_s, u"2026-12-11T00:00:00Z"_s));
    QVERIFY2(plan.valid, qPrintable(plan.error));
    QCOMPARE(plan.datasetPath, u"/data/cube.fits"_s);
    QCOMPARE(plan.steps.size(), 1);
    QCOMPARE(plan.replayable(), 1);
    QCOMPARE(plan.steps.first().request.value(u"x"_s).toDouble(), 12.0);
}

void TestRecipeReplay::stepsAreClassifiedByWhatTheyNeed()
{
    const rec::Plan plan = rec::parseRecipe(recipeWith(QJsonArray{
            step(u"/v1/spectral/region"_s, { { u"dataset_id"_s, u"x"_s } }),
            step(u"/v1/spectral/linefit"_s, { { u"model"_s, u"gauss"_s } }, u"values: previous"_s),
            step(u"/v1/cube/kinematic_select_bin"_s, { { u"seed"_s, 1 } }),
            step(u"/v1/cube/mask_apply_bin"_s, { { u"mode"_s, u"keep"_s } }, u"the mask"_s),
            step(u"/v1/photometry/image_fit/{dataset_id}"_s, { { u"n"_s, 1 } }),
            step(u"/v1/something/new"_s) }));
    QVERIFY(plan.valid);
    QCOMPARE(plan.steps.at(0).kind, rec::StepKind::Replayable);
    QCOMPARE(plan.steps.at(1).kind, rec::StepKind::NeedsPreviousAnswer);
    QCOMPARE(plan.steps.at(2).kind, rec::StepKind::NeedsMask);
    QCOMPARE(plan.steps.at(3).kind, rec::StepKind::NeedsMask);
    QCOMPARE(plan.steps.at(4).kind, rec::StepKind::Replayable);
    QCOMPARE(plan.steps.at(5).kind, rec::StepKind::UnknownRoute);
    QCOMPARE(plan.replayable(), 2);
    for (const rec::Step &s : plan.steps)
        QCOMPARE(s.kind == rec::StepKind::Replayable, s.reason.isEmpty());
}

void TestRecipeReplay::aRouteThatIsNotOursIsRefused()
{
    // A recipe is a file somebody sent: it must not make the app post anywhere else.
    for (const QString &route : { u"http://evil.example/v1/x"_s, u"/v1/../admin"_s,
                                  u"//evil.example/v1/x"_s, u"v1/spectral/probe"_s,
                                  u"/v1/spectral/probe?x=1"_s, QString() }) {
        const rec::Plan plan = rec::parseRecipe(recipeWith(QJsonArray{ step(route) }));
        QVERIFY(plan.valid);
        QCOMPARE(plan.steps.first().kind, rec::StepKind::Invalid);
        QCOMPARE(plan.replayable(), 0);
    }
}

void TestRecipeReplay::theCallIsBuiltAgainstTheDatasetThatWasOpened()
{
    const rec::Plan plan = rec::parseRecipe(recipeWith(QJsonArray{
            step(u"/v1/spectral/probe"_s,
                 { { u"dataset_id"_s, u"ds_old"_s }, { u"x"_s, 3.0 } }),
            step(u"/v1/photometry/image_fit/{dataset_id}"_s, { { u"component_count"_s, 2 } }) }));
    const rec::Step &probe = plan.steps.at(0);
    QCOMPARE(rec::resolvedRoute(probe, u"ds_new"_s), u"/v1/spectral/probe"_s);
    const QJsonObject request = rec::resolvedRequest(probe, u"ds_new"_s);
    QCOMPARE(request.value(u"dataset_id"_s).toString(), u"ds_new"_s);
    QCOMPARE(request.value(u"x"_s).toDouble(), 3.0);
    const rec::Step &fit = plan.steps.at(1);
    QCOMPARE(rec::resolvedRoute(fit, u"ds_new"_s), u"/v1/photometry/image_fit/ds_new"_s);
    // A request with no dataset_id of its own is not given one.
    QVERIFY(!rec::resolvedRequest(fit, u"ds_new"_s).contains(u"dataset_id"_s));
}

void TestRecipeReplay::aFileThatIsNotARecipeIsRefusedWithTheReason()
{
    QVERIFY(!rec::parseRecipe(QJsonObject{}).valid);
    QVERIFY(rec::parseRecipe(QJsonObject{ { u"schema"_s, u"other/9"_s } }).error.contains(u"other/9"_s));
    QVERIFY(!rec::parseRecipe(recipeWith(QJsonArray{ step(u"/v1/spectral/probe"_s) }, QString())).valid);
    QVERIFY(!rec::parseRecipe(recipeWith(QJsonArray{})).valid);   // a measurement: nothing to replay
    QJsonObject vbt = recipeWith(QJsonArray{ step(u"/v1/spectral/probe"_s) });
    QJsonObject dataset = vbt.value(u"dataset"_s).toObject();
    dataset.insert(u"byte_order"_s, u"little"_s);
    vbt.insert(u"dataset"_s, dataset);
    QVERIFY(rec::parseRecipe(vbt).error.contains(u"byte order"_s));
}

void TestRecipeReplay::theConfirmationListsEveryStepAndWhyOnesAreLeftOut()
{
    const rec::Plan plan = rec::parseRecipe(recipeWith(QJsonArray{
            step(u"/v1/spectral/probe"_s), step(u"/v1/cube/mask_apply_bin"_s) }));
    const QString text = rec::confirmationText(plan);
    QVERIFY(text.contains(u"1. /v1/spectral/probe"_s));
    QVERIFY(text.contains(u"2. /v1/cube/mask_apply_bin  (not replayed:"_s));
    QVERIFY(text.contains(u"/data/cube.fits"_s));
    QCOMPARE(rec::summarise(QJsonObject{ { u"n"_s, 3 }, { u"values"_s, QJsonArray{ 1, 2 } } }),
             u"n: 3, values: 2 values"_s);
}

#ifndef RECIPEREPLAY_H
#define RECIPEREPLAY_H

// RecipeReplay — what File > Replay Recipe… does with a `visivo-recipe/1` file
// (ProductRecipe.h), kept out of the window so it is testable without a widget:
// read the recipe into a plan, say which steps can be replayed by posting their
// recorded request to the backend and which cannot (and why), and build the call
// for each step against the dataset the replay opened.
//
// A recipe step is a route and the request the client sent it. Three kinds of
// step cannot be replayed from the record alone: those that took a mask or a
// selection as bytes (the record names them, it does not carry them), those that
// took the previous step's answer (a fit of an extracted spectrum), and routes
// this version does not know. They are listed with their reason, never skipped
// in silence.

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace visivo::recipe {

enum class StepKind
{
    Replayable,           ///< a JSON request that stands on its own
    NeedsPreviousAnswer,  ///< takes what the step before it returned
    NeedsMask,            ///< takes a mask or selection sent as bytes
    UnknownRoute,         ///< not a route this version replays
    Invalid,              ///< not a route at all: refused
};

struct Step
{
    QString route;           ///< as recorded, `{dataset_id}` unresolved
    QJsonObject request;
    QString body;            ///< what travelled as bytes, in words
    StepKind kind{ StepKind::Invalid };
    QString reason;          ///< why it is not replayed; empty for a replayable step
};

struct Plan
{
    bool valid{ false };
    QString error;
    QString datasetPath;     ///< opened again on the backend
    QString datasetLabel;
    QString productLabel;
    QString caveat;          ///< the recipe's own `replay_caveat`
    QList<Step> steps;

    int replayable() const
    {
        int n = 0;
        for (const Step &s : steps)
            n += s.kind == StepKind::Replayable ? 1 : 0;
        return n;
    }
};

namespace detail {

inline bool isRouteText(const QString &route)
{
    // A recipe is a file somebody sent: the route is posted to the user's own
    // backend, and only ever a path of its API.
    static const QRegularExpression ok(QStringLiteral("^/v1/[A-Za-z0-9_./{}-]+$"));
    return ok.match(route).hasMatch() && !route.contains(QStringLiteral(".."))
            && !route.contains(QStringLiteral("//"));
}

/// The routes whose recorded request is a complete JSON call on a dataset.
inline bool isStandAloneRoute(const QString &route)
{
    static const QStringList routes{
        QStringLiteral("/v1/spectral/region"),
        QStringLiteral("/v1/spectral/probe"),
        QStringLiteral("/v1/photometry/image_fit/{dataset_id}"),
        QStringLiteral("/v1/cosmology/angular_power/{dataset_id}"),
        QStringLiteral("/v1/analysis/skeleton/{dataset_id}"),
    };
    return routes.contains(route);
}

} // namespace detail

inline Step classify(Step step)
{
    if (!detail::isRouteText(step.route)) {
        step.kind = StepKind::Invalid;
        step.reason = QStringLiteral("not a route of the VisIVO API; it is not posted");
    } else if (step.route.endsWith(QStringLiteral("_bin"))) {
        step.kind = StepKind::NeedsMask;
        step.reason = QStringLiteral("it takes a mask or selection that the recipe describes "
                                     "but does not carry");
    } else if (step.route == QStringLiteral("/v1/spectral/linefit")) {
        step.kind = StepKind::NeedsPreviousAnswer;
        step.reason = QStringLiteral("it fits the spectrum the step before it returned");
    } else if (detail::isStandAloneRoute(step.route)) {
        step.kind = StepKind::Replayable;
        step.reason.clear();
    } else {
        step.kind = StepKind::UnknownRoute;
        step.reason = QStringLiteral("this version does not replay that route");
    }
    return step;
}

/// Reads a recipe (the JSON object of a file) into a plan. Invalid with the
/// reason when it is not a `visivo-recipe/1` or names no dataset to start from.
inline Plan parseRecipe(const QJsonObject &recipe)
{
    Plan plan;
    const QString schema = recipe.value(QStringLiteral("schema")).toString();
    if (schema != QStringLiteral("visivo-recipe/1")) {
        plan.error = schema.isEmpty()
                ? QStringLiteral("This is not a VisIVO recipe (it has no \"schema\").")
                : QStringLiteral("The recipe is of a kind this version does not read: %1.")
                          .arg(schema);
        return plan;
    }
    const QJsonObject dataset = recipe.value(QStringLiteral("dataset")).toObject();
    plan.datasetPath = dataset.value(QStringLiteral("path")).toString();
    plan.datasetLabel = dataset.value(QStringLiteral("label")).toString();
    const QJsonObject product = recipe.value(QStringLiteral("product")).toObject();
    plan.productLabel = product.value(QStringLiteral("label")).toString();
    plan.caveat = product.value(QStringLiteral("replay_caveat")).toString();
    if (plan.datasetPath.isEmpty()) {
        plan.error = QStringLiteral("The recipe does not say which dataset it was made from.");
        return plan;
    }
    // A VBT is opened with the byte order it was read in: the replay opens a plain dataset.
    if (!dataset.value(QStringLiteral("byte_order")).toString().isEmpty()) {
        plan.error = QStringLiteral("The recipe is of a VBT table read in a given byte order; "
                                    "replaying those is not supported yet.");
        return plan;
    }
    for (const QJsonValue &value : product.value(QStringLiteral("replay")).toArray()) {
        const QJsonObject o = value.toObject();
        Step step;
        step.route = o.value(QStringLiteral("route")).toString();
        step.request = o.value(QStringLiteral("request")).toObject();
        step.body = o.value(QStringLiteral("body")).toString();
        plan.steps.append(classify(step));
    }
    if (plan.steps.isEmpty()) {
        plan.error = QStringLiteral("The recipe records no service call to replay (a "
                                    "measurement made in the client has none).");
        return plan;
    }
    plan.valid = true;
    return plan;
}

/// The step's route with the new dataset id in place of the placeholder.
inline QString resolvedRoute(const Step &step, const QString &datasetId)
{
    QString route = step.route;
    route.replace(QStringLiteral("{dataset_id}"), datasetId);
    return route;
}

/// The step's request against the dataset the replay opened: the recorded
/// `dataset_id` (the session that made the product is gone) is replaced.
inline QJsonObject resolvedRequest(const Step &step, const QString &datasetId)
{
    QJsonObject request = step.request;
    if (request.contains(QStringLiteral("dataset_id")))
        request.insert(QStringLiteral("dataset_id"), datasetId);
    return request;
}

/// What the confirmation lists before anything is sent.
inline QString confirmationText(const Plan &plan)
{
    QStringList lines;
    lines << QStringLiteral("Dataset: %1").arg(plan.datasetLabel.isEmpty() ? plan.datasetPath
                                                                           : plan.datasetLabel);
    lines << QStringLiteral("It is opened again on the backend in use, from %1.")
                     .arg(plan.datasetPath);
    lines << QString();
    int number = 0;
    for (const Step &s : plan.steps) {
        ++number;
        lines << (s.kind == StepKind::Replayable
                          ? QStringLiteral("%1. %2").arg(number).arg(s.route)
                          : QStringLiteral("%1. %2  (not replayed: %3)")
                                    .arg(number)
                                    .arg(s.route, s.reason));
    }
    if (!plan.caveat.isEmpty())
        lines << QString() << QStringLiteral("Note in the recipe: %1").arg(plan.caveat);
    return lines.join(QLatin1Char('\n'));
}

/// One line for what a step answered: its scalar fields, and the size of its lists.
inline QString summarise(const QJsonObject &answer, int maxFields = 6)
{
    QStringList parts;
    for (auto it = answer.constBegin(); it != answer.constEnd() && parts.size() < maxFields;
         ++it) {
        const QJsonValue &v = it.value();
        if (v.isArray())
            parts << QStringLiteral("%1: %2 values").arg(it.key()).arg(v.toArray().size());
        else if (v.isObject())
            parts << QStringLiteral("%1: {…}").arg(it.key());
        else if (v.isDouble())
            parts << QStringLiteral("%1: %2").arg(it.key()).arg(v.toDouble(), 0, 'g', 6);
        else if (v.isBool())
            parts << QStringLiteral("%1: %2").arg(it.key(), v.toBool() ? QStringLiteral("true")
                                                                      : QStringLiteral("false"));
        else if (v.isString())
            parts << QStringLiteral("%1: %2").arg(it.key(), v.toString().left(60));
    }
    return parts.join(QStringLiteral(", "));
}

} // namespace visivo::recipe

#endif // RECIPEREPLAY_H

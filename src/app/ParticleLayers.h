#ifndef ParticleLayers_h
#define ParticleLayers_h

// ParticleLayers.h
// Several components of one snapshot in one picture (issue #394): the layers a
// view holds, as POST /v1/particle_layers/preview and /v1/tasks/particle_layers
// take them (backend/app/routers/particle_layers.py, docs/technical/backend-api/
// particle-layers.md). One layer per particle type (gas, dark matter, stars,
// black holes as markers), each with its own quantity, colour map, brightness
// scale, intensity, composite rule and visibility. The list order is the
// drawing order, back to front.
//
// What lives here, free of widgets so the unit tests reach it: the layer and the
// list (add, remove, move; at most kMaxLayers), the request they make, the
// brightness windows the backend measures and the client sends back (a window
// measured on a draft is measured again on the full picture), the sample each
// layer draws while the view moves, the presets, and the layers as a session
// keeps them (a saved look is the same JSON).

#include "DatasetName.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace visivo::particlelayers {

/// The backend takes at most this many layers (ParticleLayersRequest).
inline constexpr int kMaxLayers = 16;

/// Particles a layer draws while the view moves: the whole budget shared by the
/// visible particle layers, so three components cost as much as one, bounded
/// either way. The backend's own floor is 1000.
inline constexpr int kDraftTotal = 1200000;
inline constexpr int kDraftMin = 20000;
inline constexpr int kDraftMax = 600000;

/// A brightness window: the column density (or the quantity) at the bottom and
/// the top of a layer's colours.
struct Window
{
    double bottom{ 0.0 };
    double top{ 0.0 };
    bool operator==(const Window &o) const { return bottom == o.bottom && top == o.top; }
};
using OptWindow = std::optional<Window>;

inline bool validWindow(double bottom, double top)
{
    return std::isfinite(bottom) && std::isfinite(top) && top > bottom;
}

inline OptWindow windowOf(const QJsonValue &value)
{
    const QJsonArray a = value.toArray();
    if (a.size() != 2 || !a.at(0).isDouble() || !a.at(1).isDouble())
        return std::nullopt;
    const double bottom = a.at(0).toDouble();
    const double top = a.at(1).toDouble();
    return validWindow(bottom, top) ? OptWindow(Window{ bottom, top }) : std::nullopt;
}

inline QJsonArray toJson(const Window &w)
{
    return QJsonArray{ w.bottom, w.top };
}

/// Which particles a component is: a Gadget particle type or a RAMSES family,
/// read from the component's reference ("<file>::gadget-type=4").
struct Source
{
    int gadgetType{ -1 };
    QString family;
    bool valid() const { return gadgetType >= 0 || !family.isEmpty(); }
    bool operator==(const Source &o) const
    {
        return gadgetType == o.gadgetType && family == o.family;
    }
};

inline Source sourceOfReference(const QString &reference)
{
    Source s;
    const int at = reference.lastIndexOf(visivo::gadgetTypeSeparator());
    if (at >= 0) {
        bool ok = false;
        const int type = reference.mid(at + visivo::gadgetTypeSeparator().size()).toInt(&ok);
        if (ok && type >= 0 && type <= 5)   // the backend's range
            s.gadgetType = type;
        return s;
    }
    const int fam = reference.lastIndexOf(visivo::ramsesFamilySeparator());
    if (fam >= 0) {
        s.family = reference.mid(fam + visivo::ramsesFamilySeparator().size());
        return s;
    }
    // A family of a Tipsy file (#553): gas, dark, star; the backend's layers
    // take the same "family" name.
    const int tipsy = reference.lastIndexOf(visivo::tipsyFamilySeparator());
    if (tipsy >= 0) {
        s.family = reference.mid(tipsy + visivo::tipsyFamilySeparator().size());
        return s;
    }
    // A family of a Hecuba store (#553): the same names.
    const int hecuba = reference.lastIndexOf(visivo::hecubaFamilySeparator());
    if (hecuba >= 0)
        s.family = reference.mid(hecuba + visivo::hecubaFamilySeparator().size());
    return s;
}

/// Black holes (and RAMSES sink particles) are few and heavy: markers sized by
/// mass, not light.
inline bool isMarkerSource(const Source &s)
{
    return s.gadgetType == 5 || s.family == QLatin1String("sinks");
}

/// The look a layer starts with when no preset is at hand (a backend older than
/// the preset route): one distinct, valid style per particle type.
inline QJsonObject fallbackStyle(const Source &s)
{
    const auto emission = [](const QJsonValue &colormap, double intensity) {
        return QJsonObject{ { QStringLiteral("colormap"), colormap },
                            { QStringLiteral("scale"), QStringLiteral("log") },
                            { QStringLiteral("composite"), QStringLiteral("emission") },
                            { QStringLiteral("intensity"), intensity } };
    };
    if (isMarkerSource(s))
        return QJsonObject{ { QStringLiteral("kind"), QStringLiteral("markers") } };
    // The backend's own presets (app/particle_layers.py PRESETS): a map must
    // start dark, since a faint pixel is drawn in its first colours.
    if (s.gadgetType == 0 || s.family == QLatin1String("gas"))
        return emission(QStringLiteral("afmhot"), 1.0);
    if (s.gadgetType == 1 || s.gadgetType == 2 || s.gadgetType == 3 || s.family == QLatin1String("dm")
        || s.family == QLatin1String("dark"))
        return emission(QJsonArray{ QJsonArray{ 0.0, 0.0, 0.0, 0.0 },
                                    QJsonArray{ 0.5, 0.18, 0.26, 0.5 },
                                    QJsonArray{ 1.0, 0.82, 0.88, 1.0 } },
                        0.8);
    return emission(QJsonArray{ QJsonArray{ 0.0, 0.0, 0.0, 0.0 },
                                QJsonArray{ 0.5, 0.75, 0.6, 0.25 },
                                QJsonArray{ 1.0, 1.0, 0.98, 0.9 } },
                    1.0);
}

/// A common look from GET /v1/particle_layers/presets.
struct Preset
{
    QString name;
    QString label;
    int gadgetType{ -1 };   ///< the type it is meant for (a suggestion), -1: any
    QJsonObject layer;      ///< the style fields it sets
};

inline QList<Preset> parsePresets(const QJsonObject &answer)
{
    QList<Preset> out;
    for (const QJsonValue &v : answer.value(QStringLiteral("presets")).toArray()) {
        const QJsonObject o = v.toObject();
        Preset p;
        p.name = o.value(QStringLiteral("name")).toString();
        if (p.name.isEmpty())
            continue;
        p.label = o.value(QStringLiteral("label")).toString(p.name);
        p.gadgetType = o.value(QStringLiteral("gadget_type")).toInt(-1);
        p.layer = o.value(QStringLiteral("layer")).toObject();
        out.append(p);
    }
    return out;
}

/// The preset a new component of @p source starts from: the first one meant for
/// its particle type; -1 when none is.
inline int presetFor(const QList<Preset> &presets, const Source &source)
{
    if (source.gadgetType < 0)
        return -1;
    for (int i = 0; i < presets.size(); ++i)
        if (presets[i].gadgetType == source.gadgetType)
            return i;
    return -1;
}

/// One component in the picture.
struct Layer
{
    QString name;
    /// The component's reference ("<file>::gadget-type=0"): its identity in the
    /// list (a component is in the picture once) and the key of its saved look.
    QString reference;
    Source source;
    QString kind{ QStringLiteral("particles") };   ///< or "markers"
    QJsonValue colormap{ QStringLiteral("Inferno") };   ///< a name, or control points
    QString scale{ QStringLiteral("log") };   ///< log, linear, asinh
    double intensity{ 1.0 };
    bool visible{ true };
    QString composite{ QStringLiteral("emission") };   ///< or "absorption"
    double opacity{ 1.0 };   ///< an absorption layer's optical depth at its top
    QString quantityField;
    bool quantityLog{ false };
    /// Fields the editor does not change but a look carries (filters, radius,
    /// weight, hue foot, the marker's size and colour).
    QJsonObject extra;
    /// The windows the next request sends. Measured by the backend on a frame
    /// and kept so the brightness does not change as the view turns; the user's
    /// choice of one (a saved look) is not a draft.
    OptWindow range;
    OptWindow quantityRange;
    bool rangeDraft{ false };   ///< measured on a sample: measured again on the full picture
    bool quantityDraft{ false };
    qint64 rows{ -1 };   ///< the component's rows, when the backend said (-1: unknown)

    bool isMarkers() const { return kind == QLatin1String("markers"); }

    /// A new scale makes the measured window meaningless: measured again.
    void setScale(const QString &s)
    {
        if (s == scale)
            return;
        scale = s;
        range.reset();
        rangeDraft = false;
    }
    void setQuantity(const QString &field, bool log)
    {
        if (field == quantityField && log == quantityLog)
            return;
        quantityField = field;
        quantityLog = log;
        quantityRange.reset();
        quantityDraft = false;
    }
    void forgetWindows()
    {
        range.reset();
        quantityRange.reset();
        rangeDraft = quantityDraft = false;
    }

    /// The style fields of the layer: what a preset sets and a saved look keeps.
    /// Windows only when they are not drafts.
    QJsonObject style() const
    {
        QJsonObject o = extra;
        o.insert(QStringLiteral("kind"), kind);
        o.insert(QStringLiteral("colormap"), colormap);
        o.insert(QStringLiteral("scale"), scale);
        o.insert(QStringLiteral("composite"), composite);
        o.insert(QStringLiteral("intensity"), intensity);
        o.insert(QStringLiteral("opacity"), opacity);
        o.insert(QStringLiteral("visible"), visible);
        if (!quantityField.isEmpty()) {
            o.insert(QStringLiteral("quantity_field"), quantityField);
            o.insert(QStringLiteral("quantity_log"), quantityLog);
        }
        if (range && !rangeDraft)
            o.insert(QStringLiteral("range"), toJson(*range));
        if (quantityRange && !quantityDraft)
            o.insert(QStringLiteral("quantity_range"), toJson(*quantityRange));
        return o;
    }

    /// Sets the look from @p s: a preset's fields, or a look saved earlier. The
    /// look is replaced, not merged: what @p s does not say goes back to the
    /// default (no quantity, no filters). The component stays.
    void applyStyle(const QJsonObject &s)
    {
        extra = QJsonObject();
        quantityField.clear();
        quantityLog = false;
        forgetWindows();
        kind = QStringLiteral("particles");
        colormap = QStringLiteral("Inferno");
        scale = QStringLiteral("log");
        intensity = 1.0;
        opacity = 1.0;
        composite = QStringLiteral("emission");
        // visible is the user's, not a look's, unless the look says
        for (auto it = s.begin(); it != s.end(); ++it) {
            const QString &key = it.key();
            const QJsonValue &v = it.value();
            if (key == QLatin1String("kind")) {
                kind = v.toString() == QLatin1String("markers") ? QStringLiteral("markers")
                                                                  : QStringLiteral("particles");
            } else if (key == QLatin1String("colormap")) {
                if (v.isString() ? !v.toString().isEmpty() : v.isArray())
                    colormap = v;
            } else if (key == QLatin1String("scale")) {
                const QString sc = v.toString();
                if (sc == QLatin1String("log") || sc == QLatin1String("linear")
                    || sc == QLatin1String("asinh"))
                    scale = sc;
            } else if (key == QLatin1String("composite")) {
                composite = v.toString() == QLatin1String("absorption")
                        ? QStringLiteral("absorption") : QStringLiteral("emission");
            } else if (key == QLatin1String("intensity")) {
                intensity = std::clamp(v.toDouble(1.0), 0.0, 100.0);
            } else if (key == QLatin1String("opacity")) {
                opacity = std::clamp(v.toDouble(1.0), 0.0, 50.0);
            } else if (key == QLatin1String("visible")) {
                visible = v.toBool(true);
            } else if (key == QLatin1String("quantity_field")) {
                quantityField = v.toString();
            } else if (key == QLatin1String("quantity_log")) {
                quantityLog = v.toBool(false);
            } else if (key == QLatin1String("range")) {
                range = windowOf(v);
            } else if (key == QLatin1String("quantity_range")) {
                quantityRange = windowOf(v);
            } else if (key == QLatin1String("name") || key == QLatin1String("gadget_type")
                       || key == QLatin1String("family") || key == QLatin1String("dataset_id")
                       || key == QLatin1String("reference")) {
                // which particles it is, not how it looks
            } else {
                extra.insert(key, v);
            }
        }
        // A window must not outlive the field it measured.
        if (quantityField.isEmpty())
            quantityRange.reset();
    }

    /// The layer as the backend's request takes it. @p full: the request is for
    /// the whole picture, so a window measured on a sample is left out and the
    /// backend measures it on the particles it draws, unless @p keepDraftWindows
    /// (a still that must be as bright as the view it was made from).
    QJsonObject toRequest(bool full, bool keepDraftWindows = false) const
    {
        QJsonObject o = style();
        o.remove(QStringLiteral("range"));
        o.remove(QStringLiteral("quantity_range"));
        o.insert(QStringLiteral("name"), name);
        if (source.gadgetType >= 0)
            o.insert(QStringLiteral("gadget_type"), source.gadgetType);
        else if (!source.family.isEmpty())
            o.insert(QStringLiteral("family"), source.family);
        if (range && !(full && rangeDraft && !keepDraftWindows))
            o.insert(QStringLiteral("range"), toJson(*range));
        if (quantityRange && !quantityField.isEmpty()
            && !(full && quantityDraft && !keepDraftWindows))
            o.insert(QStringLiteral("quantity_range"), toJson(*quantityRange));
        return o;
    }

    /// The layer as a session keeps it: the style (a look) and which component.
    QJsonObject toSession() const
    {
        QJsonObject o = style();
        o.insert(QStringLiteral("name"), name);
        o.insert(QStringLiteral("reference"), reference);
        return o;
    }

    static Layer fromSession(const QJsonObject &o)
    {
        Layer l;
        l.reference = o.value(QStringLiteral("reference")).toString();
        l.name = o.value(QStringLiteral("name")).toString();
        l.source = sourceOfReference(l.reference);
        l.applyStyle(o);
        return l;
    }
};

/// A layer of @p reference, started from @p style when given (a preset or a
/// look), else from the fallback look of its particle type.
inline Layer makeLayer(const QString &name, const QString &reference,
                       const QJsonObject &style = QJsonObject())
{
    Layer l;
    l.name = name;
    l.reference = reference;
    l.source = sourceOfReference(reference);
    l.applyStyle(style.isEmpty() ? fallbackStyle(l.source) : style);
    return l;
}

/// The layers of a view, back to front.
struct LayerSet
{
    QList<Layer> layers;
    double gamma{ 1.0 };
    /// Bumped by whatever makes a window in flight stale (a scale or a quantity
    /// changed, the layers re-measured), so a frame answering an earlier
    /// request is not taken for the present one's windows.
    quint64 revision{ 0 };

    int indexOfReference(const QString &reference) const
    {
        for (int i = 0; i < layers.size(); ++i)
            if (layers[i].reference == reference)
                return i;
        return -1;
    }

    /// Adds a layer in front of the others. Refused (with the reason) when the
    /// component is in the picture already or the list is full.
    bool add(const Layer &layer, QString *why = nullptr)
    {
        if (indexOfReference(layer.reference) >= 0) {
            if (why)
                *why = QStringLiteral("this component is in the picture already");
            return false;
        }
        if (layers.size() >= kMaxLayers) {
            if (why)
                *why = QStringLiteral("a picture holds at most %1 components").arg(kMaxLayers);
            return false;
        }
        layers.append(layer);
        ++revision;
        return true;
    }

    bool remove(int index)
    {
        if (index < 0 || index >= layers.size())
            return false;
        layers.removeAt(index);
        ++revision;
        return true;
    }

    /// Moves a layer to @p to: the drawing order, which absorption depends on.
    bool move(int from, int to)
    {
        if (from < 0 || from >= layers.size() || to < 0 || to >= layers.size() || from == to)
            return false;
        layers.move(from, to);
        ++revision;
        return true;
    }

    int visibleParticleLayers() const
    {
        int n = 0;
        for (const Layer &l : layers)
            if (l.visible && !l.isMarkers())
                ++n;
        return n;
    }

    bool anyVisible() const
    {
        return std::any_of(layers.begin(), layers.end(), [](const Layer &l) { return l.visible; });
    }

    /// The sample each particle layer draws while the view moves.
    int draftBudget() const
    {
        const int n = std::max(1, visibleParticleLayers());
        return std::clamp(kDraftTotal / n, kDraftMin, kDraftMax);
    }

    /// The preview's request body without camera and size. @p full: the whole
    /// picture (no sample); else at most draftBudget() particles per layer.
    QJsonObject request(const QString &datasetId, bool full, bool keepDraftWindows = false) const
    {
        QJsonArray array;
        for (const Layer &l : layers)
            array.append(l.toRequest(full, keepDraftWindows));
        QJsonObject o{ { QStringLiteral("dataset_id"), datasetId },
                       { QStringLiteral("layers"), array },
                       { QStringLiteral("gamma"), gamma } };
        if (!full)
            o.insert(QStringLiteral("max_particles"), draftBudget());
        return o;
    }

    /// A still or a movie: every particle, with the windows the view shows, so
    /// the picture saved is as bright as the one on screen.
    QJsonObject stillRequest(const QString &datasetId) const
    {
        return request(datasetId, true, true);
    }

    /// Takes the windows a frame measured (X-Visivo-Layer-Windows, `[{"range",
    /// "quantity_range"}, ...]`, one entry per layer). A window is taken where
    /// the layer has none; a sample's window is replaced by the full picture's
    /// (it was left out of that request); a sample does not replace another
    /// sample's, so the brightness holds as the view turns. @p draft: the frame
    /// was drawn from a sample. @p requestRevision: the revision the request was
    /// made at; an answer to an older one is dropped. Returns whether any window
    /// changed.
    bool takeWindows(const QJsonArray &windows, bool draft, quint64 requestRevision)
    {
        if (requestRevision != revision || windows.size() != layers.size())
            return false;
        bool changed = false;
        const auto take = [&](OptWindow &mine, bool &mineDraft, const OptWindow &measured) {
            if (!measured)
                return;
            if (!mine || (mineDraft && !draft)) {
                mine = measured;
                mineDraft = draft;
                changed = true;
            }
        };
        for (int i = 0; i < layers.size(); ++i) {
            const QJsonObject w = windows.at(i).toObject();
            Layer &l = layers[i];
            take(l.range, l.rangeDraft, windowOf(w.value(QStringLiteral("range"))));
            if (!l.quantityField.isEmpty())
                take(l.quantityRange, l.quantityDraft,
                     windowOf(w.value(QStringLiteral("quantity_range"))));
        }
        return changed;
    }

    /// Measured windows are forgotten; the next frame measures them again.
    void remeasure()
    {
        for (Layer &l : layers)
            l.forgetWindows();
        ++revision;
    }

    /// A style or a window changed in a way a frame in flight does not know.
    void touch() { ++revision; }

    QJsonObject toSession() const
    {
        QJsonArray array;
        for (const Layer &l : layers)
            array.append(l.toSession());
        return { { QStringLiteral("version"), 1 },
                 { QStringLiteral("gamma"), gamma },
                 { QStringLiteral("layers"), array } };
    }

    /// Tolerant: a layer without a component is dropped, a repeated component
    /// kept once, and the list is cut at kMaxLayers.
    static LayerSet fromSession(const QJsonObject &o)
    {
        LayerSet set;
        set.gamma = std::clamp(o.value(QStringLiteral("gamma")).toDouble(1.0), 0.05, 10.0);
        for (const QJsonValue &v : o.value(QStringLiteral("layers")).toArray()) {
            const Layer l = Layer::fromSession(v.toObject());
            if (l.reference.isEmpty() || !l.source.valid())
                continue;
            set.add(l);
        }
        return set;
    }
};

/// Whether a table of particles offers its components in one picture: the
/// backend knows the snapshot's particle types (a Gadget type or RAMSES family
/// reference) and more than one component is listed.
inline bool offersComponents(const QStringList &componentReferences)
{
    int known = 0;
    for (const QString &r : componentReferences)
        if (sourceOfReference(r).valid())
            ++known;
    return known > 1;
}

/// The words of the sample note under the view: how many particles each layer
/// drew, or that the picture is whole.
inline QString samplingNote(bool full, int perLayer)
{
    if (full)
        return QStringLiteral("every particle");
    return QStringLiteral("a sample of %1 particles per component").arg(perLayer);
}

} // namespace visivo::particlelayers

#endif // ParticleLayers_h

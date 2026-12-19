#pragma once

// ProductPaneDisplay.h
// What the cube window says about a 2-D product pane: the Scale control's
// three segments, and the one-line summary of how the shown product was made
// that the status line carries while the pane is active (issue #404).
//
// No widgets and no VTK, so it can be tested.

#include "app/PhysicalUnits.h"
#include "vtk/LutScale.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace visivo {

/// The segment of the Linear / Log / Sqrt control that shows `mode`. Square and
/// Power are set in the colour-map editor and have no segment; they show as
/// Linear, as the slice's control always has.
inline int scaleSegment(LutScale::Mode mode)
{
    switch (mode) {
    case LutScale::Mode::Log:  return 1;
    case LutScale::Mode::Sqrt: return 2;
    default:                   return 0;
    }
}

/// The stretch a segment of the control stands for.
inline LutScale::Mode scaleForSegment(int segment)
{
    return segment == 1   ? LutScale::Mode::Log
         : segment == 2   ? LutScale::Mode::Sqrt
                          : LutScale::Mode::Linear;
}

/// Whether a cube pane's header shows its colour-map swatch: the slice, a 2-D product
/// and the 3-D view in Volume mode. A surface is one colour and a spectrum has no map,
/// so neither shows it (issue #997).
inline bool paneLutStripShown(bool slice2d, bool product2d, bool view3d, bool volumeMode)
{
    return slice2d || product2d || (view3d && volumeMode);
}

/// A short account of how a product was made, from its label and the recipe
/// it was registered with (the same parameters Inspector › Parameters lists):
/// "Moment 0 · channels 1–512 · mask off". Only the parameters that tell two
/// maps of the same kind apart are kept, and the unit the pixels are in; the rest stay in the
/// Inspector.
inline QString productSummary(const QString &label, const QVariantMap &params)
{
    using namespace Qt::StringLiterals;
    QStringList parts;
    QString name = label.trimmed();
    // Units stay in the tooltip: "FWHM [m.s**-1]" reads "FWHM" here.
    bool labelHadUnit = false;
    if (const qsizetype bracket = name.indexOf(u" ["_s); bracket > 0 && name.endsWith(u']')) {
        name.truncate(bracket);
        labelHadUnit = true;
    }
    if (!name.isEmpty())
        parts << name;
    const auto text = [&params](const QString &key) {
        return params.value(key).toString().trimmed();
    };
    // The method in a word or two. A line-width method repeats the label
    // ("FWHM, moment-2 (fast)" under "FWHM"): keep what follows it,
    // its first word and the first word of the note in brackets, so
    // "moment-2 (fast)". Any other method loses its bracketed note.
    if (const QString method = text(u"Method"_s);
        !method.isEmpty() && !name.contains(method, Qt::CaseInsensitive)) {
        const QString head = name + u", "_s;
        const qsizetype open = method.indexOf(u'(');
        if (!name.isEmpty() && method.startsWith(head, Qt::CaseInsensitive)) {
            const QString rest = method.mid(head.size());
            QString shortForm = rest.section(u' ', 0, 0);
            const qsizetype restOpen = rest.indexOf(u'(');
            if (restOpen >= 0) {
                const QString note = rest.mid(restOpen + 1).section(u')', 0, 0);
                const QString first = note.section(u',', 0, 0).trimmed();
                if (!first.isEmpty() && !shortForm.startsWith(u'('))
                    shortForm += u" ("_s + first + u')';
            }
            if (!shortForm.isEmpty())
                parts << shortForm;
        } else {
            const QString bare = (open > 0 ? method.left(open) : method).trimmed();
            parts << (bare.isEmpty() ? method : bare);
        }
    }
    // An added 2-D map: how it was put on the cube's grid.
    if (const QString resampling = text(u"Resampling"_s); !resampling.isEmpty())
        parts << resampling;
    if (QString channels = text(u"Channels"_s); !channels.isEmpty())
        parts << u"channels "_s + channels.replace(u".."_s, u"–"_s);
    if (params.contains(u"Mask"_s)) {
        const QString mask = text(u"Mask"_s);
        const bool off = mask.isEmpty() || mask == u"none"_s || mask == u"off"_s
                || mask == u"-"_s;
        parts << (off ? u"mask off"_s : u"mask "_s + QString(mask).replace(u">="_s, u"≥"_s));
    }
    if (const QString phi = text(u"φ range"_s); !phi.isEmpty())
        parts << u"φ "_s + phi;
    if (const QString path = text(u"Path"_s); !path.isEmpty())
        parts << u"path "_s + path;
    if (const QString width = text(u"Width"_s); !width.isEmpty())
        parts << u"width "_s + width;
    if (const QString region = text(u"Region"_s); !region.isEmpty())
        parts << u"region "_s + region;
    // What the pixels are in ("-" is the recipe's word for no unit), unless the label already
    // carried it in brackets (those stay in the tooltip).
    if (const QString unit = text(u"Unit"_s); !labelHadUnit && !unit.isEmpty() && unit != u"-"_s)
        parts << visivo::units::prettyUnit(unit);
    return parts.join(u" · "_s);
}

} // namespace visivo

#pragma once

// The short uppercase chip in front of a product row in Session Data, per
// product kind. Widget-free so that it is unit-tested.
//
// The chip is a prefix of the row's text, and a kind without an entry here
// used to get its first four letters: a simulation field ("field") read FIEL.
// Every kind that is longer than four letters and has no abbreviation of its
// own is listed with its whole word; the fallback keeps four.

#include <QHash>
#include <QString>

namespace visivo {

inline QString productBadge(const QString &kind)
{
    using namespace Qt::StringLiterals;
    static const QHash<QString, QString> map{
        { u"moment"_s, u"MOM0"_s },   { u"baseline"_s, u"BASE"_s },
        { u"channelmaps"_s, u"CHAN"_s }, { u"linewidth"_s, u"LINE"_s },
        { u"pv"_s, u"PV"_s },         { u"noise"_s, u"NOISE"_s },
        { u"stack"_s, u"STACK"_s },   { u"spectrum"_s, u"SPEC"_s },
        { u"lasso"_s, u"LASSO"_s },   { u"subcube"_s, u"SUB"_s },
        { u"cubemask"_s, u"MASK"_s },   { u"stackcube"_s, u"STCK"_s },
        { u"quantity"_s, u"QTY"_s },   { u"component"_s, u"TYPE"_s },
        { u"subfind"_s, u"SUBF"_s },   { u"layer"_s, u"LAYER"_s },
        { u"field"_s, u"FIELD"_s },   { u"externalmap"_s, u"MAP"_s },
    };
    const QString b = map.value(kind);
    return b.isEmpty() ? kind.left(4).toUpper() : b;
}

}   // namespace visivo

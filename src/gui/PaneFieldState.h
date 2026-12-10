#ifndef PANEFIELDSTATE_H
#define PANEFIELDSTATE_H

// PaneFieldState.h
// What one pane keeps of the fields added to it (#825): how the pane's own variable takes part
// (its tick, weight and colour bar) and the look of each added field. The data of an added
// field (its dataset, its planes) is the window's record of that variable (SimField), read
// once however many panes use it; only the look is the pane's own, so the same variable can be
// cyan in one pane and magenta in another.

#include "SimField.h"

#include <QPointer>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <memory>
#include <vector>

class VolumeColorbar;

struct PaneFieldState
{
    // The pane's own variable, the first layer.
    bool mainShown{ true };
    double mainOpacity{ 1.0 };
    bool mainBarShown{ true };
    QPointer<VolumeColorbar> mainBar;   ///< its bar while the fields' picture is drawn

    std::vector<std::unique_ptr<FieldLook>> extras;   ///< the fields added, in the order added
    QString detail;                                   ///< the card whose settings the dock shows

    FieldLook *extraNamed(const QString &name) const
    {
        for (const auto &e : extras)
            if (e->name == name)
                return e.get();
        return nullptr;
    }
    /// The added fields in the order @p order gives (see panefields::orderLike), each look kept as
    /// it is. True when the order changed.
    bool reorderTo(const QStringList &order)
    {
        const QStringList before = names();
        std::stable_sort(extras.begin(), extras.end(), [&](const auto &a, const auto &b) {
            return order.indexOf(a->name) < order.indexOf(b->name);
        });
        return names() != before;
    }
    QStringList names() const
    {
        QStringList out;
        for (const auto &e : extras)
            out << e->name;
        return out;
    }
};

#endif   // PANEFIELDSTATE_H

#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include <optional>

namespace visivo {

/// Puts the cutouts of one VLKB inventory back in the order they were asked for.
///
/// "Download & Open (3)" starts three fetches in the order the tree lists the
/// rows, but they finish in whatever order the archive answers. The layers must
/// come out in the SELECTION order (the first row is the viewer's master
/// image, the rest are its layers), and every request has to end as a layer or
/// as an error the user saw: a slot is released only when it, and every slot
/// before it, has finished, and a failed slot is released as "nothing to add"
/// so it cannot hold the rest back.
///
/// Plain data, no widgets: the completions are fed in by whoever performs the
/// fetch, so the order logic is tested with fake completions.
class VlkbLayerOrder
{
public:
    struct Layer
    {
        QString path;   ///< the cutout on the backend
        QString name;   ///< the label the layer should carry
    };

    /// Take the next place in line. Call it when the request is issued, in
    /// selection order, not when the answer arrives.
    int reserve() { return m_issued++; }

    /// Slot @p ticket finished with a cutout. Returns the layers that can now
    /// be added, in selection order (possibly none, if an earlier slot is
    /// still out; possibly several, if this one was the one being waited for).
    QList<Layer> complete(int ticket, const QString &path, const QString &name)
    {
        return settle(ticket, Layer{ path, name });
    }

    /// Slot @p ticket ended without a cutout (the failure has been reported to
    /// the user). Same return value as complete().
    QList<Layer> fail(int ticket) { return settle(ticket, std::nullopt); }

    /// Slots issued and not yet released: still being fetched, or finished but
    /// waiting for an earlier one.
    int outstanding() const { return m_issued - m_released; }

private:
    QList<Layer> settle(int ticket, std::optional<Layer> layer)
    {
        QList<Layer> ready;
        // A ticket that was never issued, or was settled already, is ignored
        // rather than trusted: it would otherwise release a slot twice.
        if (ticket < m_released || ticket >= m_issued || m_settled.contains(ticket))
            return ready;
        m_settled.insert(ticket, std::move(layer));
        while (m_settled.contains(m_released)) {
            const std::optional<Layer> next = m_settled.take(m_released);
            ++m_released;
            if (next)
                ready.append(*next);
        }
        return ready;
    }

    int m_issued{ 0 };
    int m_released{ 0 };
    QHash<int, std::optional<Layer>> m_settled;
};

}   // namespace visivo

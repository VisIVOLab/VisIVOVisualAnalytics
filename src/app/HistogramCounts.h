#ifndef HistogramCounts_h
#define HistogramCounts_h

// HistogramCounts.h
// The value histogram of a cube-stats answer (/v1/analysis/cube-stats): counts
// of a sample of the cube's values in equal bins over the answer's min..max.
// Read here, with no widgets, so it can be tested.

#include <QJsonArray>
#include <QJsonObject>

#include <vector>

namespace visivo {

/// ``histogram_counts``; empty when the backend sent none (an older one, or a
/// cube whose values are all equal) or when one of them is not a number.
inline std::vector<double> parseHistogramCounts(const QJsonObject &answer)
{
    std::vector<double> counts;
    const QJsonArray a = answer.value(QLatin1String("histogram_counts")).toArray();
    counts.reserve(static_cast<std::size_t>(a.size()));
    for (const QJsonValue &v : a) {
        if (!v.isDouble())
            return {};
        counts.push_back(v.toDouble());
    }
    return counts;
}

} // namespace visivo

#endif // HistogramCounts_h

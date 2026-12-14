#ifndef VlkbBandColours_h
#define VlkbBandColours_h

// VlkbBandColours.h
// The colour of each band of a band-merged VLKB source catalogue (#887): the
// defaults the overlay always had, and the ones the user chose, remembered across
// sessions. One place, so the overlay, its Inspector block, the table and the
// publication figure read the same colour. Pure QtCore (tests/test_catalogue_overlays.cpp).

#include <QHash>
#include <QSettings>
#include <QString>

#include <algorithm>
#include <array>
#include <cmath>

namespace visivo::vlkb {

using Rgb = std::array<double, 3>;   ///< 0..1

/// The colour a band has until the user changes it. The band-merged source is white;
/// the others run from violet (21 µm) to magenta (1.1 mm) with wavelength.
inline Rgb defaultBandColour(const QString &band)
{
    if (band == QStringLiteral("ft"))   return { 1.00, 1.00, 1.00 };
    if (band == QStringLiteral("21"))   return { 0.80, 0.30, 0.90 };
    if (band == QStringLiteral("22"))   return { 0.60, 0.35, 0.95 };
    if (band == QStringLiteral("24"))   return { 0.95, 0.35, 0.65 };
    if (band == QStringLiteral("70"))   return { 1.00, 0.30, 0.30 };
    if (band == QStringLiteral("160"))  return { 1.00, 0.60, 0.10 };
    if (band == QStringLiteral("250"))  return { 1.00, 0.92, 0.25 };
    if (band == QStringLiteral("350"))  return { 0.35, 0.95, 0.45 };
    if (band == QStringLiteral("500"))  return { 0.45, 0.65, 1.00 };
    if (band == QStringLiteral("870"))  return { 0.20, 0.85, 0.85 };
    if (band == QStringLiteral("1100")) return { 0.95, 0.45, 0.95 };
    return { 0.90, 0.90, 0.90 };
}

/// The 8-bit colour the overlay draws and the swatch shows: rounded, in one place, so the
/// two never differ by one level.
inline std::array<unsigned char, 3> toBytes(const Rgb &c)
{
    const auto byte = [](double v) {
        return static_cast<unsigned char>(std::clamp(int(std::lround(v * 255.0)), 0, 255));
    };
    return { byte(c[0]), byte(c[1]), byte(c[2]) };
}

/// "#rrggbb" of a colour, and back; false for anything else.
inline QString toHex(const Rgb &c)
{
    const auto byte = [](double v) { return std::clamp(int(std::lround(v * 255.0)), 0, 255); };
    return QStringLiteral("#%1%2%3")
            .arg(byte(c[0]), 2, 16, QLatin1Char('0'))
            .arg(byte(c[1]), 2, 16, QLatin1Char('0'))
            .arg(byte(c[2]), 2, 16, QLatin1Char('0'));
}
inline bool fromHex(const QString &hex, Rgb &out)
{
    if (hex.size() != 7 || hex.at(0) != QLatin1Char('#'))
        return false;
    Rgb c{};
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        const int v = hex.mid(1 + 2 * i, 2).toInt(&ok, 16);
        if (!ok)
            return false;
        c[std::size_t(i)] = v / 255.0;
    }
    out = c;
    return true;
}

/// The user's choices over the defaults.
class BandColours
{
public:
    Rgb colour(const QString &band) const
    {
        Rgb c;
        const auto it = m_custom.constFind(band);
        if (it != m_custom.cend() && fromHex(it.value(), c))
            return c;
        return defaultBandColour(band);
    }
    bool isCustom(const QString &band) const { return m_custom.contains(band); }
    bool hasCustom() const { return !m_custom.isEmpty(); }
    /// A colour equal to the default is the default: nothing is kept for it.
    void set(const QString &band, const Rgb &c)
    {
        if (toHex(c) == toHex(defaultBandColour(band)))
            m_custom.remove(band);
        else
            m_custom.insert(band, toHex(c));
    }
    /// Back to the default of one band, or of all when @p band is empty.
    void reset(const QString &band = QString())
    {
        if (band.isEmpty())
            m_custom.clear();
        else
            m_custom.remove(band);
    }

    static QString settingsGroup() { return QStringLiteral("catalogue/vlkbBandColours"); }

    /// Read what an earlier session saved. Anything unreadable is left out.
    static BandColours load(QSettings &settings)
    {
        BandColours out;
        settings.beginGroup(settingsGroup());
        const QStringList keys = settings.childKeys();
        for (const QString &band : keys) {
            Rgb c;
            const QString hex = settings.value(band).toString();
            if (fromHex(hex, c))
                out.m_custom.insert(band, hex);
        }
        settings.endGroup();
        return out;
    }
    /// Write only the changed bands: a band at its default leaves no key behind.
    void save(QSettings &settings) const
    {
        settings.remove(settingsGroup());
        settings.beginGroup(settingsGroup());
        for (auto it = m_custom.cbegin(); it != m_custom.cend(); ++it)
            settings.setValue(it.key(), it.value());
        settings.endGroup();
    }

private:
    QHash<QString, QString> m_custom;   ///< band tag -> "#rrggbb"
};

}   // namespace visivo::vlkb

#endif   // VlkbBandColours_h

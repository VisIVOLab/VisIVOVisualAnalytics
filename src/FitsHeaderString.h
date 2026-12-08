#pragma once
// FitsHeaderString.h
// Assemble a FITS header STRING from the 80-character card images a backend
// hands over (``/v1/files/header`` returns exactly astropy's ``str(card)``).
//
// libwcs parses a header as one flat buffer of fixed 80-column cards terminated
// by END - it does not take a list. The conversion is three rules (pad, truncate,
// terminate), all of which fail silently when wrong: a short card shifts every
// keyword after it, a missing END makes the parser read past the buffer. Pure
// string work, kept out of AstroUtils so it can be tested without libwcs.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace visivo {

/// The fixed FITS card width.
inline constexpr std::size_t kFitsCardLength = 80;

/// One buffer of 80-column cards ending with a padded END card. Each entry is
/// space-padded to 80 columns; an entry LONGER than 80 is split into 80-column
/// chunks rather than truncated, because astropy's ``str(card)`` returns the
/// whole physical sequence for a long string value - the card plus its CONTINUE
/// images - in one entry. Truncating dropped the continuations and left a value
/// ending in '&' pointing at nothing.
inline std::string buildFitsHeaderString(const std::vector<std::string> &cards)
{
    std::string header;
    header.reserve((cards.size() + 1) * kFitsCardLength);
    for (const std::string &card : cards) {
        for (std::size_t offset = 0; offset == 0 || offset < card.size();
             offset += kFitsCardLength) {
            std::string chunk = card.substr(offset, kFitsCardLength);
            chunk.resize(kFitsCardLength, ' ');
            header += chunk;
        }
    }
    std::string end = "END";
    end.resize(kFitsCardLength, ' ');
    header += end;
    return header;
}

/// The cards of a flat header buffer, up to (not including) END: 80 columns each.
inline std::vector<std::string> splitFitsHeaderString(const std::string &header)
{
    std::vector<std::string> cards;
    for (std::size_t offset = 0; offset + kFitsCardLength <= header.size();
         offset += kFitsCardLength) {
        std::string card = header.substr(offset, kFitsCardLength);
        if (card.compare(0, 4, "END ") == 0 || card == "END")
            break;
        cards.push_back(std::move(card));
    }
    return cards;
}

namespace detail {

inline std::string trimmed(const std::string &s)
{
    const auto b = s.find_first_not_of(' ');
    if (b == std::string::npos)
        return {};
    return s.substr(b, s.find_last_not_of(' ') - b + 1);
}

/// The keyword of a card (columns 1-8) and its value: the text between the
/// quotes of a string, else what stands between "= " and a comment's '/'.
inline bool cardKeyValue(const std::string &card, std::string &key, std::string &value)
{
    if (card.size() < 10 || card.compare(8, 2, "= ") != 0)
        return false;
    key = trimmed(card.substr(0, 8));
    const std::string rest = card.substr(10);
    const auto q = rest.find('\'');
    if (q != std::string::npos && trimmed(rest.substr(0, q)).empty()) {
        const auto e = rest.find('\'', q + 1);
        value = trimmed(rest.substr(q + 1, e == std::string::npos ? std::string::npos : e - q - 1));
    } else {
        value = trimmed(rest.substr(0, rest.find('/')));
    }
    return true;
}

/// A FITS real: 'D' as well as 'E' may mark the exponent. False when the
/// whole value is not a number.
inline bool fitsReal(std::string text, double &v)
{
    for (char &c : text)
        if (c == 'D' || c == 'd')
            c = 'E';
    if (text.empty())
        return false;
    char *end = nullptr;
    v = std::strtod(text.c_str(), &end);
    return end && *end == '\0' && std::isfinite(v);
}

inline bool allDigits(const std::string &s, std::size_t from)
{
    if (from >= s.size())
        return false;
    for (std::size_t i = from; i < s.size(); ++i)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return true;
}

inline std::string numberCard(const std::string &key, double v)
{
    char text[32];
    std::snprintf(text, sizeof text, "%.17G", v);
    std::string card = key;
    card.resize(8, ' ');
    std::string field = text;
    if (field.size() < 20)
        field.insert(0, 20 - field.size(), ' ');
    card += "= " + field;
    card.resize(kFitsCardLength, ' ');
    return card;
}

}   // namespace detail

/// The cards with an AIPS global sinusoid (GLS) written as the SFL libwcs
/// reads the AIPS way. wcslib, so astropy and the backend's pixel_to_sky, takes
/// a GLS whose reference latitude is not 0 as AIPS defined it: latitude linear
/// in y, the poles not tilted. libwcs takes it as an SFL about the reference,
/// a tilted one, 0.2 pixels away at the corners of a 241-pixel cube at +45
/// degrees. An SFL whose reference is moved along its latitude axis to the
/// equator is the AIPS grid. A rotated grid (CD, CROTA or a PC off the
/// diagonal) has no such equivalent and is passed through as it is, like
/// every header without GLS.
///
/// The same grid written as SFL the way GILDAS and astropy write a GLS (PVi_0
/// non-zero, PVi_1 = 0, PVi_2 = the reference latitude, on the longitude axis:
/// the fiducial point at native (0, CRVAL); LONPOLE 0 or 180 and LATPOLE 90 or
/// absent) is rewritten the same way. wcslib
/// honours those PV cards, libwcs ignores them (0.13 pixels at the corners of a
/// 241-pixel CO cube at +35 degrees). The PV and pole cards are dropped from the
/// rewritten copy: with the reference on the equator they would mean another
/// grid. Any other SFL is passed through.
inline std::vector<std::string> aipsGlsAsSfl(const std::vector<std::string> &cards)
{
    std::map<std::string, std::string> values;
    for (const std::string &card : cards) {
        std::string key, value;
        if (detail::cardKeyValue(card, key, value))
            values.emplace(key, value);
    }
    const auto ctypeAxis = [&](bool longitude, const char *code) {
        for (int i = 1; i <= 9; ++i) {
            const auto it = values.find("CTYPE" + std::to_string(i));
            if (it == values.end() || it->second.size() < 8 || it->second.compare(5, 3, code) != 0)
                continue;
            const std::string t = it->second.substr(0, 4);
            const bool lat = t == "DEC-" || t.compare(1, 3, "LAT") == 0;
            if (lat != longitude)
                return i;
        }
        return 0;
    };
    int lng = ctypeAxis(true, "GLS");
    int lat = ctypeAxis(false, "GLS");
    const bool sflWithPv = lng == 0 && lat == 0;
    if (sflWithPv) {
        lng = ctypeAxis(true, "SFL");
        lat = ctypeAxis(false, "SFL");
    }
    if (lng == 0 || lat == 0)
        return cards;
    const std::string pvPrefix = "PV" + std::to_string(lng) + "_";
    if (sflWithPv) {
        // All three PV cards must be there: wcslib places the grid elsewhere
        // when PVi_0 or PVi_1 is missing. A pole other than 0 or 180 turns it.
        const auto real = [&](const std::string &key, double &v) {
            const auto it = values.find(key);
            return it != values.end() && detail::fitsReal(it->second, v);
        };
        double offset = 0.0, phi0 = 0.0, theta0 = 0.0, refLat = 0.0, lonpole = 0.0;
        if (!real(pvPrefix + "0", offset) || offset == 0.0 || !real(pvPrefix + "1", phi0)
            || phi0 != 0.0 || !real(pvPrefix + "2", theta0)
            || !real("CRVAL" + std::to_string(lat), refLat)
            || std::abs(theta0 - refLat) > 1e-9 * std::max(1.0, std::abs(refLat)))
            return cards;
        if (values.count("LONPOLE")
            && (!real("LONPOLE", lonpole) || (lonpole != 0.0 && lonpole != 180.0)))
            return cards;
        // A LATPOLE below the reference latitude picks the other pole solution
        // (wcslib): only the northern one, as written by GILDAS, is this grid.
        double latpole = 90.0;
        if (values.count("LATPOLE") && (!real("LATPOLE", latpole) || latpole != 90.0))
            return cards;
    }
    // A value that is there but is not a number leaves the header as it is.
    bool readable = true;
    const auto number = [&](const std::string &key, double fallback) {
        const auto it = values.find(key);
        double v = fallback;
        if (it != values.end() && !detail::fitsReal(it->second, v))
            readable = false;
        return v;
    };
    for (const auto &[key, value] : values) {
        // Any CD matrix, and the PC of the 1990s drafts (PC001002), as written:
        // libwcs reads both, and neither is checked for a rotation here.
        const bool cd = key.compare(0, 2, "CD") == 0
                && (key.find('_') != std::string::npos || detail::allDigits(key, 2));
        const bool legacyPc = key.size() == 8 && key.compare(0, 2, "PC") == 0 && detail::allDigits(key, 2);
        const bool crota = key.compare(0, 5, "CROTA") == 0 && number(key, 0.0) != 0.0;
        const bool pcOff = key.size() == 5 && key.compare(0, 2, "PC") == 0 && key[3] == '_'
                && key[2] != key[4] && number(key, 0.0) != 0.0;
        if (cd || legacyPc || crota || pcOff || !readable)
            return cards;
    }
    const std::string latN = std::to_string(lat);
    // The shift needs the latitude's own scale and reference pixel as written:
    // libwcs fills a missing CDELT from the other axis and a missing CRPIX its
    // own way, so a default assumed here would move the grid. Without them the
    // header is passed through.
    if (values.find("CDELT" + latN) == values.end() || values.find("CRPIX" + latN) == values.end())
        return cards;
    const double crval = number("CRVAL" + latN, 0.0);
    const double step = number("CDELT" + latN, 1.0) * number("PC" + latN + "_" + latN, 1.0);
    const double crpixLat = number("CRPIX" + latN, 0.0);
    if (!readable || step == 0.0)
        return cards;
    const double crpix = crpixLat - crval / step;
    std::vector<std::string> out;
    out.reserve(cards.size());
    for (std::string card : cards) {
        std::string key, value;
        if (detail::cardKeyValue(card, key, value)) {
            if (sflWithPv
                && (key == pvPrefix + "0" || key == pvPrefix + "1" || key == pvPrefix + "2"
                    || key == "LONPOLE" || key == "LATPOLE"))
                continue;
            if (key == "CTYPE" + std::to_string(lng) || key == "CTYPE" + latN) {
                // 'RA---GLS' -> 'RA---SFL', in place: the quotes stay where they were.
                const auto at = card.find("GLS");
                if (at != std::string::npos)
                    card.replace(at, 3, "SFL");
            } else if (key == "CRVAL" + latN) {
                card = detail::numberCard(key, 0.0);
            } else if (key == "CRPIX" + latN) {
                card = detail::numberCard(key, crpix);
            }
        }
        out.push_back(card);
    }
    return out;
}

/// A celestial CTYPE: the longitude/latitude pairs WCSLIB and the backend
/// (``ScientificFitsDataset._is_celestial_ctype``) both recognise.
inline bool isCelestialCtype(const std::string &ctype)
{
    static const char *const prefixes[] = { "RA--", "DEC-", "GLON", "GLAT", "ELON", "ELAT",
                                            "HLON", "HLAT", "SLON", "SLAT", "TLON", "TLAT" };
    std::string token = detail::trimmed(ctype);
    for (char &c : token)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    for (const char *prefix : prefixes)
        if (token.compare(0, 4, prefix) == 0)
            return true;
    return false;
}

/// Degrees in one ``unit`` of an angular CUNIT, 0 when the unit is not one this
/// knows (an empty one included). Case-insensitive, like the backend's table.
inline double degreesPerAngularUnit(const std::string &unit)
{
    std::string key = detail::trimmed(unit);
    for (char &c : key)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    if (key == "deg" || key == "degree" || key == "degrees")
        return 1.0;
    if (key == "arcmin" || key == "arcminute" || key == "arcminutes")
        return 1.0 / 60.0;
    if (key == "arcsec" || key == "arcsecond" || key == "arcseconds")
        return 1.0 / 3600.0;
    if (key == "mas")
        return 1.0 / 3.6e6;
    if (key == "rad" || key == "radian" || key == "radians")
        return 180.0 / 3.14159265358979323846;
    return 0.0;
}

/// Read the celestial axes of ``cards`` as degrees (issue #710). libwcs, like
/// the viewers that take CRVAL/CDELT from it, reads those numbers as degrees
/// whatever CUNIT says, so an axis written in ARCSEC, ARCMIN or RAD came out
/// 3600, 60 or 57.3 times too large. The backend converts the same keywords in
/// the header it serves its own geometry from; doing it here, on the cards of a
/// local file and of a remote one alike, keeps both sides on one sky.
///
/// For each celestial axis with an angular CUNIT other than degrees: CRVAL,
/// CDELT and the CD row of that axis are multiplied by the unit's degrees and
/// CUNIT is written 'deg'. PC is a rotation and stays. Returns true when a card
/// changed.
/// A CD element of world axis @p axis (1-9): CDi_j, or the CD00i00j of the
/// 1990s drafts that libwcs and WCSLIB read as well.
inline bool isCdRowOfAxis(const std::string &key, int axis)
{
    const char digit = static_cast<char>('0' + axis);
    if (key.size() == 5 && key.compare(0, 2, "CD") == 0 && key[2] == digit && key[3] == '_')
        return key[4] >= '1' && key[4] <= '9';
    return key.size() == 8 && key.compare(0, 2, "CD") == 0 && detail::allDigits(key, 2)
            && key.compare(2, 3, std::string("00") + digit) == 0;
}

inline bool celestialAxesToDegrees(std::vector<std::string> &cards)
{
    bool changed = false;
    for (int axis = 1; axis <= 9; ++axis) {
        const std::string axisText = std::to_string(axis);
        std::string ctype, unit;
        std::size_t unitCard = cards.size();
        bool hasCdelt = false, hasCd = false;
        for (std::size_t i = 0; i < cards.size(); ++i) {
            std::string key, value;
            if (!detail::cardKeyValue(cards[i], key, value))
                continue;
            hasCdelt = hasCdelt || key == "CDELT" + axisText;
            hasCd = hasCd || isCdRowOfAxis(key, axis);
            if (key == "CTYPE" + axisText)
                ctype = value;
            else if (key == "CUNIT" + axisText) {
                unit = value;
                unitCard = i;
            }
        }
        if (unitCard == cards.size() || !isCelestialCtype(ctype))
            continue;
        const double factor = degreesPerAngularUnit(unit);
        if (factor <= 0.0 || factor == 1.0)
            continue;
        for (std::string &card : cards) {
            std::string key, value;
            if (!detail::cardKeyValue(card, key, value))
                continue;
            // The world axis is the first index of a CD element: CDi_j.
            const bool cd = isCdRowOfAxis(key, axis);
            double number = 0.0;
            if ((key == "CRVAL" + axisText || key == "CDELT" + axisText || cd)
                && detail::fitsReal(value, number))
                card = detail::numberCard(key, number * factor);
        }
        std::string unitText = "CUNIT" + axisText;
        unitText.resize(8, ' ');
        unitText += "= 'deg'";
        unitText.resize(kFitsCardLength, ' ');
        cards[unitCard] = unitText;
        // A missing CDELT is 1 of the axis' unit: 1 arcsec, not 1 deg.
        if (!hasCdelt && !hasCd)
            cards.push_back(detail::numberCard("CDELT" + axisText, factor));
        changed = true;
    }
    return changed;
}

/// Rename the legacy CD00i00j cards of the 1990s drafts to CDi_j (issue #710).
/// WCSLIB reads both spellings; libwcs reads only the modern one and took a
/// legacy-CD header for a 1 degree pixel. A card is not renamed when the
/// modern one is there already. Returns true when a card changed.
inline bool renameLegacyCd(std::vector<std::string> &cards)
{
    bool changed = false;
    for (std::string &card : cards) {
        std::string key, value;
        if (!detail::cardKeyValue(card, key, value) || key.size() != 8
            || key.compare(0, 2, "CD") != 0 || !detail::allDigits(key, 2)
            || key.compare(2, 2, "00") != 0 || key.compare(5, 2, "00") != 0
            || key[4] == '0' || key[7] == '0')
            continue;
        const std::string modern = std::string("CD") + key[4] + '_' + key[7];
        bool present = false;
        for (const std::string &other : cards)
            present = present || other.compare(0, 8, modern + std::string(8 - modern.size(), ' ')) == 0;
        if (present)
            continue;
        card.replace(0, 8, modern + std::string(8 - modern.size(), ' '));
        changed = true;
    }
    return changed;
}

}   // namespace visivo

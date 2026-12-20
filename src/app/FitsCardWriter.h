#ifndef FitsCardWriter_h
#define FitsCardWriter_h

// FitsCardWriter.h
// The 80-character header cards and the 2880-byte blocks of a FITS file written by the
// client (the mass functions' table, a spectrum's table): printable ASCII only, a string
// cut at the card's width without halving a doubled quote. Header-only, Qt Core only.

#include <QByteArray>
#include <QString>

namespace visivo::fitscard {

/// One 80-character header card.
inline QByteArray card(const QString &text)
{
    // FITS headers are printable ASCII only: accents lose their mark ('é' -> 'e'), anything
    // else that is not printable becomes '?'.
    QByteArray bytes;
    for (const QChar c : text.normalized(QString::NormalizationForm_D)) {
        const char16_t u = c.unicode();
        if (u >= 0x20 && u < 0x7f)
            bytes += static_cast<char>(u);
        else if (c.category() != QChar::Mark_NonSpacing)
            bytes += '?';
    }
    bytes = bytes.left(80);
    return bytes.leftJustified(80, ' ');
}

inline QByteArray keyCard(const QString &key, const QString &value, const QString &comment = {})
{
    QString body = QStringLiteral("%1= %2").arg(key.leftJustified(8), value.rightJustified(20));
    if (!comment.isEmpty())
        body += QStringLiteral(" / ") + comment;
    return card(body);
}

inline QByteArray stringCard(const QString &key, const QString &value)
{
    // Cut at the card's width without halving a doubled quote.
    QString quoted;
    for (const QChar c : value) {
        const int need = c == QLatin1Char('\'') ? 2 : 1;
        if (quoted.size() + need > 68)
            break;
        quoted += c == QLatin1Char('\'') ? QStringLiteral("''") : QString(c);
    }
    return card(QStringLiteral("%1= '%2'").arg(key.leftJustified(8), quoted));
}

inline QByteArray padded(QByteArray block, char fill)
{
    const int rest = block.size() % 2880;
    if (rest)
        block.append(QByteArray(2880 - rest, fill));
    return block;
}

}   // namespace visivo::fitscard

#endif   // FitsCardWriter_h

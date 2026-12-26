#ifndef ReadoutLabel_h
#define ReadoutLabel_h

// ReadoutLabel.h
// The cursor readout of the image and cube windows. It is a line of fields (position, value
// with its unit, channel); in a narrow window whole fields are left out, the least needed
// first, so a unit or a number is never cut in the middle. The tooltip has the whole line.

#include <QLabel>
#include <QList>
#include <QResizeEvent>
#include <QString>
#include <QStringList>

#include <algorithm>

class ReadoutLabel : public QLabel
{
public:
    struct Field
    {
        QString text;
        int rank{ 0 };   ///< 0 is kept longest; the highest rank is left out first
    };

    /// Fields up to this rank are the ones a strip makes room for: the value with its unit
    /// (rank 0) and where it is (rank 1).
    static constexpr int kKeptRank = 1;

    explicit ReadoutLabel(QWidget *parent = nullptr) : QLabel(parent) { }

    /// A line like the ones to come, so a strip leaves room before the first one.
    void reserveFor(const QString &sample) { m_sample = sample; }

    /// What a strip should leave the label: room for the kept fields of the widest line so
    /// far, or of the sample. It only grows, so a strip is not laid out again at every move
    /// of the cursor.
    int keptWidth() const
    {
        ensurePolished();   // the style sheet's font
        return chrome() + std::max(m_widest, fontMetrics().horizontalAdvance(m_sample));
    }

    /// What the fields that fit in @p room take: a strip squeezing the label gives it that,
    /// with no blank left beside them.
    int widthWithin(int room) const
    {
        ensurePolished();
        return chrome() + fontMetrics().horizontalAdvance(joined(fitting(room - chrome())));
    }

    /// Room for the value and its unit alone.
    int leastWidth() const
    {
        ensurePolished();
        return chrome() + fontMetrics().horizontalAdvance(joined(upTo(0)));
    }

    /// Show @p fields in this order, two spaces or @p separator between them.
    void setFields(const QList<Field> &fields, const QString &separator = QStringLiteral("  "))
    {
        m_fields = fields;
        m_separator = separator;
        setToolTip(joined(m_fields));
        ensurePolished();
        m_widest = std::max(m_widest, fontMetrics().horizontalAdvance(joined(upTo(kKeptRank))));
        updateGeometry();
        refit();
    }

    void clearFields()
    {
        m_fields.clear();
        setToolTip(QString());
        updateGeometry();
        clear();
    }

    /// The whole readout, whatever the label has room for.
    QString fullText() const { return joined(m_fields); }

    /// Room for the whole line, and no minimum: the row may squeeze it and fields give way.
    QSize sizeHint() const override
    {
        QSize s = QLabel::sizeHint();
        if (!m_fields.isEmpty())
            s.setWidth(chrome() + fontMetrics().horizontalAdvance(fullText()));
        return s;
    }
    QSize minimumSizeHint() const override { return { 0, QLabel::minimumSizeHint().height() }; }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        refit();
    }

private:
    QString joined(const QList<Field> &fields) const
    {
        QStringList parts;
        for (const Field &f : fields)
            parts.append(f.text);
        return parts.join(m_separator);
    }

    QList<Field> upTo(int rank) const
    {
        QList<Field> out;
        for (const Field &f : m_fields)
            if (f.rank <= rank)
                out.append(f);
        return out;
    }

    /// The fields that fit in @p room px of text, the highest rank left out first; the most
    /// needed one stays whatever the room.
    QList<Field> fitting(int room) const
    {
        QList<Field> kept = m_fields;
        while (kept.size() > 1 && fontMetrics().horizontalAdvance(joined(kept)) > room) {
            auto drop = std::max_element(kept.begin(), kept.end(), [](const Field &a, const Field &b) {
                return a.rank < b.rank;
            });
            kept.erase(drop);
        }
        return kept;
    }

    /// What the label's padding and margins take beside its text. Measured while there is
    /// text to measure on, and kept for when there is none.
    int chrome() const
    {
        ensurePolished();   // the style sheet's padding and font
        const QString shown = text();
        if (!shown.isEmpty())
            m_chrome = std::max(0, QLabel::sizeHint().width()
                                        - fontMetrics().horizontalAdvance(shown));
        return m_chrome;
    }

    void refit()
    {
        if (m_fields.isEmpty()) {
            clear();
            return;
        }
        if (text().isEmpty())
            setText(fullText());   // something to measure the padding on
        const int room = width() - chrome();
        QString shown = joined(fitting(room));
        // Not even the most needed one: an ellipsis rather than half a number.
        if (fontMetrics().horizontalAdvance(shown) > room)
            shown = QString(QChar(0x2026));
        if (shown != text())
            setText(shown);
    }

    QList<Field> m_fields;
    QString m_separator;
    QString m_sample;
    int m_widest{ 0 };
    mutable int m_chrome{ 12 };   ///< until first measured: the usual 8 px padding and a bit
};

#endif // ReadoutLabel_h

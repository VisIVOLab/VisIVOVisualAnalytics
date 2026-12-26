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

    explicit ReadoutLabel(QWidget *parent = nullptr) : QLabel(parent) { }

    /// Show @p fields in this order, two spaces or @p separator between them.
    void setFields(const QList<Field> &fields, const QString &separator = QStringLiteral("  "))
    {
        m_fields = fields;
        m_separator = separator;
        setToolTip(joined(m_fields));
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

    /// What the label's padding and margins take beside its text.
    int chrome() const
    {
        ensurePolished();   // the style sheet's padding and font
        const QString shown = text();
        return shown.isEmpty()
                ? 0
                : std::max(0, QLabel::sizeHint().width() - fontMetrics().horizontalAdvance(shown));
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
        QList<Field> kept = m_fields;
        while (kept.size() > 1 && fontMetrics().horizontalAdvance(joined(kept)) > room) {
            auto drop = std::max_element(kept.begin(), kept.end(), [](const Field &a, const Field &b) {
                return a.rank < b.rank;
            });
            kept.erase(drop);
        }
        QString shown = joined(kept);
        // Not even the most needed one: an ellipsis rather than half a number.
        if (fontMetrics().horizontalAdvance(shown) > room)
            shown = QString(QChar(0x2026));
        if (shown != text())
            setText(shown);
    }

    QList<Field> m_fields;
    QString m_separator;
};

#endif // ReadoutLabel_h

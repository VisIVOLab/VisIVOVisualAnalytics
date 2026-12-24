#ifndef ValueLineEdit_h
#define ValueLineEdit_h

// ValueLineEdit.h
// The editable field of a data value (the cube's Threshold and Clip, the colour
// map editor's Min and Max): it shows a few significant digits (ValueText.h)
// and keeps the full number, so reading it back never applies a rounded one.
// Its unit is a small label the host's row places beside it.

#include "ValueText.h"
#include "theme/VisivoTheme.h"

#include <QDoubleValidator>
#include <QFocusEvent>
#include <QHelpEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPointer>
#include <QToolTip>

class ValueLineEdit : public QLineEdit
{
public:
    explicit ValueLineEdit(QWidget *parent = nullptr) : QLineEdit(parent)
    {
        // Numbers are written and read with a point, "1.5e-3" included.
        auto *validator = new QDoubleValidator(this);
        QLocale c = QLocale::c();
        c.setNumberOptions(QLocale::RejectGroupSeparator);
        validator->setLocale(c);
        this->setValidator(validator);
        // Connected first: whoever listens to textEdited already reads the typed text.
        QObject::connect(this, &QLineEdit::textEdited, this, [this]() { m_held.typed(); });
    }

    /// Show ``v`` (programmatic: no editing signal).
    void setValue(double v, int digits = visivo::valuetext::kDigits)
    {
        this->setText(m_held.hold(v, digits));
    }
    /// The number the field stands for: the one set, until the user types.
    double value(bool *ok = nullptr) const { return m_held.read(this->text(), ok); }
    /// The user typed here since the last setValue().
    bool edited() const { return m_held.isTyped(); }

    /// The label naming the unit, for the host's row to place beside the field.
    QLabel *unitLabel(QWidget *parent)
    {
        if (!m_unitLabel) {
            m_unitLabel = new QLabel(parent);
            m_unitLabel->setObjectName(QStringLiteral("valueUnit"));
            m_unitLabel->setTextFormat(Qt::PlainText);
            m_unitLabel->setStyleSheet(
                    QStringLiteral("QLabel { color:%1; font-size:10px; }")
                            .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
            m_unitLabel->setText(m_unit);
            m_unitLabel->setHidden(m_unit.isEmpty());
        }
        return m_unitLabel;
    }
    /// Empty: no unit, and no room taken by one.
    void setUnit(const QString &unit)
    {
        m_unit = unit;
        if (m_unitLabel) {
            m_unitLabel->setText(unit);
            m_unitLabel->setHidden(unit.isEmpty());
        }
    }

protected:
    void focusOutEvent(QFocusEvent *e) override
    {
        // Left empty or half typed: no editingFinished will come, and the draft must not
        // stand in the way of the other end of a range. The value in force comes back.
        if (e->reason() != Qt::PopupFocusReason && this->edited() && !this->hasAcceptableInput())
            this->setText(m_held.revert());
        QLineEdit::focusOutEvent(e);
    }

    bool event(QEvent *e) override
    {
        // The field's tooltip, then the number in full (the text is rounded).
        bool ok = false;
        const double v = e->type() == QEvent::ToolTip ? this->value(&ok) : 0.0;
        if (!ok)
            return QLineEdit::event(e);
        QString tip = QStringLiteral("Value: %1").arg(
                QString::number(v, 'g', QLocale::FloatingPointShortest));
        if (!m_unit.isEmpty())
            tip += QLatin1Char(' ') + m_unit;
        if (!this->toolTip().isEmpty())
            tip = this->toolTip() + QStringLiteral("\n") + tip;
        QToolTip::showText(static_cast<QHelpEvent *>(e)->globalPos(), tip, this);
        return true;
    }

private:
    visivo::valuetext::Held m_held;
    QString m_unit;
    QPointer<QLabel> m_unitLabel;
};

namespace visivo::valuetext {

/// The two ends of a range, with enough digits to tell them apart.
inline void setRange(ValueLineEdit *lo, ValueLineEdit *hi, double low, double high)
{
    const int digits = rangeDigits(low, high);
    lo->setValue(low, digits);
    hi->setValue(high, digits);
}

} // namespace visivo::valuetext

#endif // ValueLineEdit_h

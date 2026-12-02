#ifndef PhysicalUnitsControl_h
#define PhysicalUnitsControl_h

// PhysicalUnitsControl.h
// The Inspector's "Units" value for a simulation volume (issue #524): what the
// values and coordinates are shown in (physical units from the run's
// definitions.h, or what the user typed, or the file's code units), a switch
// between physical and code units, and "Units…" to type UNIT_DENSITY,
// UNIT_LENGTH, UNIT_VELOCITY or a factor and unit per variable
// (POST /v1/datasets/units). The rules live in app/PhysicalUnits.h; this is
// the widget around them.

#include "app/PhysicalUnits.h"

#include <QPointer>
#include <QString>
#include <QWidget>

class QCheckBox;
class QLabel;
class QToolButton;

class PhysicalUnitsControl : public QWidget
{
    Q_OBJECT

public:
    explicit PhysicalUnitsControl(QWidget *parent = nullptr);

    void setDataset(const QString &backendUrl, const QString &token, const QString &sessionId,
                    const QString &datasetId);
    void setUnits(const visivo::units::PhysicalUnits &units, bool physical);

    const visivo::units::PhysicalUnits &units() const { return m_units; }
    bool physical() const { return m_physical; }
    /// Physical units are known (from the run's definitions file or typed).
    bool known() const;
    /// Turn physical display on or off, as the checkbox does (a no-op while no
    /// units are known). View > Units reaches the control through this.
    void setPhysical(bool on);
    /// The "Units…" dialog: type the run's units or a factor and unit.
    void askForUnits();
    /// Read the units from the backend again, typing nothing: after the run's
    /// definitions file was chosen or changed (issue #585). The answer comes
    /// as unitsChanged, as typed units do.
    void refreshFromBackend() { send(visivo::units::UnitsRequest{}); }

signals:
    /// The user turned physical units on or off.
    void displayChanged(bool physical);
    /// The backend accepted typed units (or forgot them).
    void unitsChanged(const visivo::units::PhysicalUnits &units);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    /// A wrapped label inside a row is not given the height of its wrapped text
    /// by the layouts above it (the row stayed one line tall and the second line
    /// was drawn over the next row), so the label's height is set from its width.
    void fitSummaryHeight();
    void refresh();
    void send(const visivo::units::UnitsRequest &request);

    QString m_backendUrl;
    QString m_token;
    QString m_sessionId;
    QString m_datasetId;
    visivo::units::PhysicalUnits m_units;
    bool m_physical{ true };
    bool m_busy{ false };

    QPointer<QLabel> m_label;
    QPointer<QCheckBox> m_physicalBox;
    QPointer<QToolButton> m_editButton;
};

#endif   // PhysicalUnitsControl_h

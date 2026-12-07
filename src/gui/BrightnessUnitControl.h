#ifndef BrightnessUnitControl_h
#define BrightnessUnitControl_h

// BrightnessUnitControl.h
// The brightness unit a radio cube or image is shown in (issue #582): Jy, mJy or
// uJy for a Jy-family BUNIT (per beam kept), K or mK for kelvin. One control for
// the cube window and the image window: the choice, the left dock's UNITS row, the
// View > Units submenu, the factor over the data on disk (which is never touched:
// it rides on BackendClient::setDisplayValueScale, the one a simulation's physical
// units use) and the memory of the choice per file (app/BrightnessUnitPrefs.h).
// What a window does with a new unit (rescale its ranges, read the data again)
// is its own: it connects to unitChanged().

#include "app/PhysicalUnits.h"

#include <QObject>
#include <QPointer>
#include <QString>

class QComboBox;
class QMenu;
class QVBoxLayout;
class QWidget;
namespace visivo::dock {
class CollapsibleSection;
}

class BrightnessUnitControl : public QObject
{
    Q_OBJECT

public:
    explicit BrightnessUnitControl(QWidget *window);

    /// The UNITS section of the left dock, one "Show as" row, appended to @p rootLay
    /// and hidden until the backend says the file's unit can be shown in another.
    void addSection(QVBoxLayout *rootLay);
    /// The View > Units submenu to fill with the same choice; the control owns its items.
    void setMenu(QMenu *menu);

    /// The dataset the choice applies to; @p memoryKey (its path) names the file
    /// the choice is remembered for.
    void setDataset(const QString &backendUrl, const QString &token, const QString &sessionId,
                    const QString &datasetId, const QString &memoryKey);
    /// The unit of the file's values (its BUNIT, or the one typed for it): asks
    /// the backend what it can be shown in when it is new.
    void setFileUnit(const QString &bunit);

    /// The unit shown, as offered; empty for the file's own.
    QString choice() const { return m_choice; }
    /// File value x this = value shown.
    double scale() const { return m_scale; }
    /// The BUNIT spelling of the unit shown (ASCII, the micro sign written u), empty
    /// for the file's own: what a product or an export is asked to come out in.
    QString fitsUnit() const;
    /// What a readout names: the unit shown, else @p fileUnit.
    QString shownUnit(const QString &fileUnit) const
    {
        return m_choice.isEmpty() ? fileUnit : m_choice;
    }
    bool offered() const { return m_offers.offered(); }

    /// Show the brightness in @p unit (one the backend offered). The user's choice
    /// is remembered for the file; unitChanged() follows with the factor from the unit
    /// shown before.
    void choose(const QString &unit);
    /// Back to the file's own unit, silently: the unit the choice was made for is gone
    /// (a unit typed for the file). Returns the scale that was in force, so the window
    /// can scale what it holds back.
    double reset();

signals:
    /// The unit shown changed: values on screen were multiplied by @p factor.
    void unitChanged(double factor, const QString &unit);

private:
    void requestOffers();
    void rebuild();
    void apply(const visivo::units::BrightnessOption &option, bool remember);

    QPointer<QWidget> m_window;
    QString m_url, m_token, m_session, m_datasetId, m_memoryKey;
    QString m_fileUnit;
    visivo::units::BrightnessOffers m_offers;
    QString m_choice;
    double m_scale{ 1.0 };
    bool m_restored{ false };   ///< the remembered choice was looked at for this file unit
    QPointer<QComboBox> m_combo;
    QPointer<visivo::dock::CollapsibleSection> m_section;
    QPointer<QMenu> m_menu;
};

#endif   // BrightnessUnitControl_h

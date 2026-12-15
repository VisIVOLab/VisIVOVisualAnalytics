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
//
// The row follows the layer selected in an image window (issue #882): the base
// image is the control's own (the dataset's display scale, above); another layer
// is shown with what its own file unit offers and reports its choice through
// layerUnitChosen(), because its values live in the window, not in the backend.

#include "app/PhysicalUnits.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>

#include <functional>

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

    /// The row shows the base image again (what it did before a layer was looked at).
    void showBase();
    /// The row shows a layer that is not the base: @p fileUnit is the unit of its file,
    /// @p unit the one it is shown in ("" for its own). Nothing is offered for a file with
    /// no unit.
    void showLayer(const QString &fileUnit, const QString &unit);

    /// The unit to open in, instead of the one remembered for the file: a layer made the base
    /// by Remove Layer keeps the unit it was shown in (#882). Applied when the offers arrive
    /// (at once when they are here) and remembered for the file like a choice.
    void wantUnit(const QString &unit);
    /// Open in the file's own unit, whatever was remembered for the file: a layer shown in
    /// its file's unit made the base by Remove Layer keeps showing it so (#920).
    void keepFileUnit();

    /// The unit shown for the base image, as offered; empty for the file's own.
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
    /// A unit was chosen for the layer the row shows (not the base): @p unit as shown and
    /// @p fits as a BUNIT spells it, both empty for the file's own, with its @p scale.
    void layerUnitChosen(const QString &unit, const QString &fits, double scale);

private:
    void requestOffers();
    /// Ask the backend what a file unit can be shown in; @p done runs on this thread. False when
    /// there is nothing to ask (no dataset yet, no unit).
    bool fetchOffers(const QString &bunit,
                     const std::function<void(const visivo::units::BrightnessOffers &)> &done);
    const visivo::units::BrightnessOffers &activeOffers() const
    {
        return m_onLayer ? m_layerOffers : m_offers;
    }
    const QString &activeChoice() const { return m_onLayer ? m_layerChoice : m_choice; }
    /// Keep an answer for the next layer in the same unit (not a failed one).
    void remember(const QString &bunit, const visivo::units::BrightnessOffers &offers);
    void rebuild();
    void apply(const visivo::units::BrightnessOption &option, bool remember);

    QPointer<QWidget> m_window;
    QString m_url, m_token, m_session, m_datasetId, m_memoryKey;
    QString m_fileUnit;
    visivo::units::BrightnessOffers m_offers;
    QString m_choice;
    double m_scale{ 1.0 };
    QString m_wanted;           ///< the unit to open in, over the remembered one
    bool m_keepFileUnit{ false };   ///< open in the file's own unit: the remembered one is not used
    bool m_restored{ false };   ///< the remembered choice was looked at for this file unit
    // The layer the row shows when it is not the base image (#882).
    bool m_onLayer{ false };
    QString m_layerFileUnit, m_layerChoice;
    visivo::units::BrightnessOffers m_layerOffers;
    QHash<QString, visivo::units::BrightnessOffers> m_offerCache;   ///< by file unit
    QSet<QString> m_offersPending;   ///< file units being asked
    QPointer<QComboBox> m_combo;
    QPointer<visivo::dock::CollapsibleSection> m_section;
    QPointer<QMenu> m_menu;
};

#endif   // BrightnessUnitControl_h

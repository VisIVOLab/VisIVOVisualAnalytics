#ifndef LutEditorPrefs_h
#define LutEditorPrefs_h

// Where the colour map editor opens, and whether its panel is showing: the part
// of "panel or floating window" that needs no widget, so it can be tested and
// the image and the cube window answer it the same way.
//
// The editor is one widget (LUTCustomizerWidget) hosted either in a floating
// dialog or in a panel under the view. Two things are remembered across
// sessions, in the layout_v2 group beside the other window layout settings:
//   preferPanel  the Edit / Advanced buttons open the panel, not the window
//   panelShown   the panel was open when the window closed

#include <QSettings>
#include <QString>

namespace visivo {

struct LutEditorPrefs
{
    bool preferPanel = false;   // the floating window stays the default
    bool panelShown = false;

    bool operator==(const LutEditorPrefs &o) const
    {
        return preferPanel == o.preferPanel && panelShown == o.panelShown;
    }
};

namespace lutEditorPrefs {

inline QString group() { return QStringLiteral("layout_v2/colourMapEditor"); }

inline LutEditorPrefs load(QSettings &settings)
{
    settings.beginGroup(group());
    LutEditorPrefs prefs;
    prefs.preferPanel = settings.value(QStringLiteral("preferPanel"), false).toBool();
    prefs.panelShown = settings.value(QStringLiteral("panelShown"), false).toBool();
    settings.endGroup();
    // Shown without being preferred would reopen a panel the user never chose.
    prefs.panelShown = prefs.panelShown && prefs.preferPanel;
    return prefs;
}

inline void save(QSettings &settings, const LutEditorPrefs &prefs)
{
    settings.beginGroup(group());
    settings.setValue(QStringLiteral("preferPanel"), prefs.preferPanel);
    settings.setValue(QStringLiteral("panelShown"), prefs.panelShown && prefs.preferPanel);
    settings.endGroup();
}

// The user turned the panel on or off (View menu, toolbar button, the panel's
// own close). Turning it on is also choosing it over the window; turning it off
// leaves that choice, so the next Edit click still opens the panel.
inline LutEditorPrefs afterPanelToggled(LutEditorPrefs prefs, bool shown)
{
    if (shown)
        prefs.preferPanel = true;
    prefs.panelShown = shown;
    return prefs;
}

// "Open in a window" from the panel: back to the floating editor for good.
inline LutEditorPrefs afterPopOut(LutEditorPrefs prefs)
{
    prefs.preferPanel = false;
    prefs.panelShown = false;
    return prefs;
}

// A window being built reopens the panel only if the user left it open.
inline bool reopenPanelOnStart(const LutEditorPrefs &prefs)
{
    return prefs.preferPanel && prefs.panelShown;
}

} // namespace lutEditorPrefs
} // namespace visivo

#endif

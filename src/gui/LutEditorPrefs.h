#ifndef LutEditorPrefs_h
#define LutEditorPrefs_h

// Where the colour map editor opens: the part of "panel or floating window"
// that needs no widget, so it can be tested and the image and the cube window
// answer it the same way.
//
// The editor is one widget (LUTCustomizerWidget) hosted either in a floating
// dialog or in a panel under the view. One thing is remembered across
// sessions, in the layout_v2 group beside the other window layout settings:
//   preferPanel  the Edit / Advanced buttons open the panel, not the window
// Whether the panel was showing is not remembered: a window never opens with it
// up, so a new file starts with the view alone.

#include <QSettings>
#include <QString>

namespace visivo {

struct LutEditorPrefs
{
    bool preferPanel = false;   // the floating window stays the default

    bool operator==(const LutEditorPrefs &o) const { return preferPanel == o.preferPanel; }
};

namespace lutEditorPrefs {

inline QString group() { return QStringLiteral("layout_v2/colourMapEditor"); }

inline LutEditorPrefs load(QSettings &settings)
{
    settings.beginGroup(group());
    LutEditorPrefs prefs;
    prefs.preferPanel = settings.value(QStringLiteral("preferPanel"), false).toBool();
    settings.endGroup();
    return prefs;
}

inline void save(QSettings &settings, const LutEditorPrefs &prefs)
{
    settings.beginGroup(group());
    settings.setValue(QStringLiteral("preferPanel"), prefs.preferPanel);
    settings.remove(QStringLiteral("panelShown"));   // older builds kept it; it is no longer read
    settings.endGroup();
}

// The user turned the panel on or off (View menu, toolbar button, the panel's
// own close). Turning it on is also choosing it over the window; turning it off
// leaves that choice, so the next Edit click still opens the panel.
inline LutEditorPrefs afterPanelToggled(LutEditorPrefs prefs, bool shown)
{
    if (shown)
        prefs.preferPanel = true;
    return prefs;
}

// "Open in a window" from the panel: back to the floating editor for good.
inline LutEditorPrefs afterPopOut(LutEditorPrefs prefs)
{
    prefs.preferPanel = false;
    return prefs;
}

} // namespace lutEditorPrefs
} // namespace visivo

#endif

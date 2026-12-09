#ifndef CUBE_RENDER_HINT_H
#define CUBE_RENDER_HINT_H
// CubeRenderHint.h
// What the cube window's 3-D pane header says, in a small chip, when the view
// shows a preview and the full grid is held back (cube above the
// LocalFullThresholdMb setting, or a backend that tagged it preview-only).
// This used to be a banner over the 3-D view; the decisions and the sentences
// live here, pure, so they are unit-tested (tests/test_cube_render_hint.cpp).

#include <QString>
#include <QStringList>

namespace CubeRenderHint {

struct Input
{
    double cubeMb{ 0.0 };           ///< the cube at full resolution, float32
    int thresholdMb{ 256 };         ///< LocalFullThresholdMb
    bool backendTagged{ false };    ///< the backend said "preview_only"
    bool dismissed{ false };        ///< the user hid the hint for this cube
    bool haveBackendUrl{ true };    ///< a backend this cube came from
    /// A high-resolution image is held here (the whole grid or a crop) or on its
    /// way: the view is not a preview, so there is nothing held back to offer.
    bool fullGridRequested{ false };
    bool localBackend{ true };      ///< that backend runs on this machine
    bool canRenderRemotely{ true }; ///< it can render server-side (EGL)
    QString previewPhrase;          ///< "every 2nd voxel"; empty when unknown
};

/// Whether the chip is offered: the preview is a stand-in for something the
/// user has not asked to load, and has not been told to stop hearing about.
inline bool wanted(const Input &in)
{
    const bool sizeWantsRemote = in.cubeMb > static_cast<double>(in.thresholdMb);
    return (sizeWantsRemote || in.backendTagged) && !in.dismissed && in.haveBackendUrl
            && !in.fullGridRequested;
}

struct Hint
{
    QString text;                  ///< short, for the chip itself
    QString tooltip;               ///< the reasons, for the hover
    bool offerLoadFull{ false };   ///< "Load full resolution" in the menu
    bool offerRemote{ false };     ///< "Switch to Remote" in the menu
};

/// The chip's words and which actions its menu offers. Loading here is offered
/// on a local backend and is the only way to the full grid when the backend
/// cannot render server-side; switching to Remote needs a backend that can.
inline Hint hint(const Input &in)
{
    using namespace Qt::StringLiterals;
    const double sizeGb = in.cubeMb / 1024.0;
    const bool local = in.localBackend;
    const bool canRemote = in.canRenderRemotely;

    Hint h;
    h.offerLoadFull = local || !canRemote;
    h.offerRemote = canRemote;
    if (h.offerLoadFull)
        h.text = in.previewPhrase.isEmpty() ? u"Preview"_s : u"Preview · "_s + in.previewPhrase;
    else
        h.text = u"Remote recommended"_s;

    const QString reason = in.backendTagged
            ? u"The backend tagged this cube as too large for a local full-resolution load."_s
            : u"The cube is %1 GB at full resolution (threshold %2 MB)."_s
                      .arg(sizeGb, 0, 'f', 2)
                      .arg(in.thresholdMb);
    const QString lead = h.offerLoadFull ? u"Full resolution is held back. "_s
                                         : u"Remote rendering is recommended. "_s;
    QString tip = lead + reason;
    if (local && canRemote) {
        tip += u" The backend is on this machine, so nothing is transferred.\n\n"
               u"Load full resolution: fetch the whole cube and render it here. It needs "
               u"about %1 GB, in RAM and as a 3-D GPU texture.\n"
               u"Switch to Remote: render it in the backend process instead. Same machine "
               u"and GPU, so this only moves where the cube lives and adds a per-frame "
               u"encode."_s.arg(sizeGb, 0, 'f', 1);
    } else if (local) {
        tip += u" This backend cannot render server-side (no offscreen GPU context), so "
               u"loading it here is the only way to the full grid. It needs about %1 GB, "
               u"in RAM and as a 3-D GPU texture."_s.arg(sizeGb, 0, 'f', 1);
    } else if (canRemote) {
        tip += u" Loading it here would pull %1 GB across the link and keep it resident. "
               u"Rendering on the backend streams frames instead; the cube stays where it "
               u"is."_s.arg(sizeGb, 0, 'f', 2);
    } else {
        tip += u" This backend cannot render server-side (no offscreen GPU context), so "
               u"there is no streaming alternative: the full grid means pulling %1 GB "
               u"across the link and keeping it resident here. For a region only, use "
               u"View > Crop Full Resolution."_s.arg(sizeGb, 0, 'f', 2);
    }
    tip += u"\n\nRaise Cube/local_full_threshold_mb in Settings.ini to stop being asked."_s;
    h.tooltip = tip;
    return h;
}

/// A tooltip that wraps at @p widthPx instead of running to the screen's width:
/// Qt wraps nothing in a plain-text tooltip, and an unconstrained rich-text one
/// is as wide as the longest line. Paragraphs are separated by a blank line.
inline QString tooltipHtml(const QString &plain, int widthPx = 360)
{
    using namespace Qt::StringLiterals;
    QString body;
    const QStringList paragraphs = plain.split(u"\n\n"_s, Qt::SkipEmptyParts);
    for (const QString &p : paragraphs) {
        QString html = p.toHtmlEscaped();
        html.replace(u'\n', u"<br>"_s);
        body += u"<p style='margin:0 0 6px 0'>"_s + html + u"</p>"_s;
    }
    return u"<table width='%1'><tr><td>"_s.arg(widthPx) + body + u"</td></tr></table>"_s;
}

} // namespace CubeRenderHint

#endif // CUBE_RENDER_HINT_H

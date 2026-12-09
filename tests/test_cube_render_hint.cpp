// test_cube_render_hint.cpp
// Unit tests for CubeRenderHint, the decisions and words behind the chip in
// the cube window's 3-D pane header (it replaced two banners over the view).
// What they guard: the chip appearing for a cube that fits, coming back after
// the user hid it, offering "Switch to Remote" to a backend that refuses it,
// or taking away the only way to the full grid.

#include "TestCubeRenderHint.h"
#include "CubeRenderHint.h"

#include <QTest>
#include <QTextDocument>

using namespace Qt::StringLiterals;
using namespace CubeRenderHint;

namespace {
Input bigCube()
{
    Input in;
    in.cubeMb = 300.0;   // 0.29 GB, above the default 256 MB
    in.thresholdMb = 256;
    return in;
}
} // namespace

void TestCubeRenderHint::wanted_onlyAboveTheThresholdOrWhenTheBackendTagsIt()
{
    Input in = bigCube();
    QVERIFY(wanted(in));
    in.cubeMb = 256.0;   // exactly at the threshold fits
    QVERIFY(!wanted(in));
    in.cubeMb = 40.0;
    QVERIFY(!wanted(in));
    in.backendTagged = true;   // the backend knows better than the size
    QVERIFY(wanted(in));
}

void TestCubeRenderHint::wanted_neverAfterADismissalOrWithoutABackend()
{
    Input in = bigCube();
    in.dismissed = true;
    QVERIFY(!wanted(in));
    in = bigCube();
    in.haveBackendUrl = false;
    QVERIFY(!wanted(in));
}

void TestCubeRenderHint::wanted_neverOnceHighResolutionIsHeldOrLoading()
{
    // The chip and the status bar ("Local · Full resolution") go by one fact: a
    // window that holds the full grid, or is loading it, has no preview to offer
    // more of, however large the cube is.
    Input in = bigCube();
    QVERIFY(wanted(in));
    in.fullGridRequested = true;
    QVERIFY(!wanted(in));
}

void TestCubeRenderHint::localBackend_offersBothWays()
{
    Input in = bigCube();
    in.localBackend = true;
    in.canRenderRemotely = true;
    const Hint h = hint(in);
    QVERIFY(h.offerLoadFull);
    QVERIFY(h.offerRemote);
}

void TestCubeRenderHint::localBackend_withoutServerRendering_offersOnlyTheLoad()
{
    Input in = bigCube();
    in.localBackend = true;
    in.canRenderRemotely = false;
    const Hint h = hint(in);
    QVERIFY(h.offerLoadFull);
    QVERIFY(!h.offerRemote);
    QVERIFY(h.tooltip.contains(u"cannot render server-side"_s));
}

void TestCubeRenderHint::remoteBackend_recommendsRemote()
{
    Input in = bigCube();
    in.localBackend = false;
    in.canRenderRemotely = true;
    const Hint h = hint(in);
    // Loading here would pull the cube across the link: Remote is the offer.
    QVERIFY(!h.offerLoadFull);
    QVERIFY(h.offerRemote);
    QCOMPARE(h.text, u"Remote recommended"_s);
}

void TestCubeRenderHint::remoteBackend_withoutServerRendering_offersOnlyTheLoad()
{
    Input in = bigCube();
    in.localBackend = false;
    in.canRenderRemotely = false;
    const Hint h = hint(in);
    QVERIFY(h.offerLoadFull);
    QVERIFY(!h.offerRemote);
    QVERIFY(h.tooltip.contains(u"Crop Full Resolution"_s));
}

void TestCubeRenderHint::chipText_isShortAndNamesThePreview()
{
    Input in = bigCube();
    in.previewPhrase = u"every 2nd voxel"_s;
    QCOMPARE(hint(in).text, u"Preview · every 2nd voxel"_s);
    in.previewPhrase.clear();
    QCOMPARE(hint(in).text, u"Preview"_s);
    // One line in a header, not a sentence.
    in.previewPhrase = u"block means, pyramid level 3"_s;
    QVERIFY(hint(in).text.size() < 48);
}

void TestCubeRenderHint::tooltip_carriesTheSentenceTheBannerHad()
{
    Input in = bigCube();
    in.localBackend = true;
    in.canRenderRemotely = true;
    const QString tip = hint(in).tooltip;
    QVERIFY(tip.contains(u"Full resolution is held back"_s));
    QVERIFY(tip.contains(u"0.29 GB"_s));
    QVERIFY(tip.contains(u"threshold 256 MB"_s));
    QVERIFY(tip.contains(u"nothing is transferred"_s));
    in.backendTagged = true;
    QVERIFY(hint(in).tooltip.contains(u"tagged this cube as too large"_s));
}

void TestCubeRenderHint::tooltipHtml_wrapsAtAFixedWidth()
{
    const QString html = tooltipHtml(u"One long sentence that would otherwise run across the screen."_s);
    QVERIFY(html.contains(u"<table width='360'>"_s));
    QVERIFY(tooltipHtml(u"x"_s, 280).contains(u"<table width='280'>"_s));
    // Qt treats it as rich text, so it wraps.
    QVERIFY(Qt::mightBeRichText(html));
}

void TestCubeRenderHint::tooltipHtml_escapesAndKeepsParagraphs()
{
    const QString html = tooltipHtml(u"a < b\nsecond line\n\nNew paragraph & more"_s);
    QVERIFY(html.contains(u"a &lt; b<br>second line"_s));
    QVERIFY(html.contains(u"&amp; more"_s));
    QCOMPARE(html.count(u"<p "_s), 2);
}

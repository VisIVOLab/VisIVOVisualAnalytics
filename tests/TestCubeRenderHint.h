#pragma once
// TestCubeRenderHint.h
// QTest class for CubeRenderHint: when the 3-D pane header's chip says that
// full resolution is held back, and what it says. Pure logic; no GUI/VTK link.

#include <QObject>

class TestCubeRenderHint : public QObject
{
    Q_OBJECT

private slots:
    void wanted_onlyAboveTheThresholdOrWhenTheBackendTagsIt();
    void wanted_neverAfterADismissalOrWithoutABackend();
    void wanted_neverOnceHighResolutionIsHeldOrLoading();
    void localBackend_offersBothWays();
    void localBackend_withoutServerRendering_offersOnlyTheLoad();
    void remoteBackend_recommendsRemote();
    void remoteBackend_withoutServerRendering_offersOnlyTheLoad();
    void chipText_isShortAndNamesThePreview();
    void tooltip_carriesTheSentenceTheBannerHad();
    void tooltipHtml_wrapsAtAFixedWidth();
    void tooltipHtml_escapesAndKeepsParagraphs();
};

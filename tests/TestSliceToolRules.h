#ifndef TestSliceToolRules_h
#define TestSliceToolRules_h

#include <QObject>

class TestSliceToolRules : public QObject
{
    Q_OBJECT

private slots:
    void withABackdropTheMapAndTheMirrorAreBothTargets();
    void theSliceViewTakesEveryTool();
    void regionToolsKeepDrawingOnSkyMaps();
    void aPressOnTheOtherPaneMovesTheTool();
    void noToolArmedNoTarget();
    void pathShowsWhereDrawnWhileItsDiagramIsOpen();
    void otherMapsWearAThinLineOnlyOnRequest();
    // #1028
    void aPathIsOnViewWhileDrawnOrWhileItsPvIsSelectedOrActive();
    void aPvThatIsNeitherLeavesTheMapsCleanUnlessAskedOtherwise();
};

#endif

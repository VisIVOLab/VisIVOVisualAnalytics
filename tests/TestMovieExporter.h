#ifndef TestMovieExporter_h
#define TestMovieExporter_h

#include <QObject>

// Movie export (issue #54): the driver that asks for frames one by one, writes
// them in the background and encodes them, with its callbacks (the interface a
// camera path or a snapshot sequence drives, issue #395), progress and cancel.
class TestMovieExporter : public QObject
{
    Q_OBJECT

private slots:
    void aSequenceIsWrittenFrameByFrameAndTheCallbacksRunOnce();
    void aFrameAnsweredLaterAndASkippedFrameLeaveNoGap();
    void theEventLoopKeepsRunningBetweenFrames();
    void aFrameOfAnotherSizeIsScaledToTheMovies();
    void cancellingStopsTheFramesAndEndsOnce();
    void aLateAnswerAfterACancelIsIgnored();
    void aRefusedBeginStartsNothing();
    void aMovieOfNoFrameIsRefused();
    void aMovieWithoutAnyFrameFails();
    void aFileMovieEncodesAndLeavesNoFramesBehind();
    void cancellingWhileEncodingLeavesNoMovieNorFrames();
    void theMovieIsWrittenToAPartFileFirst();
    void oneMovieAtATime();
    void theSaveDialogsOpenInTheMoviesFolderElseDocuments();
};

#endif // TestMovieExporter_h

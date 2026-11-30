#ifndef TestMoviePlan_h
#define TestMoviePlan_h

#include <QObject>

// Movie export (issue #54): the size and framing rules, the frame schedule and
// cancellation state, and the encoder (a folder of frames, and ffmpeg when it
// is installed).
class TestMoviePlan : public QObject
{
    Q_OBJECT

private slots:
    void thePresetsAreTheUsualSizes();
    void evenSidesRoundUp();
    void aFrameOfTheViewsShapeIsReadBackWhole();
    void aWiderFrameKeepsTheHeightAndCropsTheTiles();
    void aTallerFrameKeepsTheWidth();
    void aSmallFrameFromABigWindowNeedsOneTile();
    void aViewWithoutASizeHasNoFit();
    void aWidenedFieldFramesMoreOfTheScene();
    void frameCountFollowsLengthAndRate();
    void frameNamesFollowTheEncodersPattern();
    void theEncoderArgumentsPadOddSidesAndEndWithTheOutput();
    void aMovieRendersThenEncodesThenEnds();
    void anEndIsFinal();
    void cancellingStopsAnActiveMovieOnly();
    void aMovieWithNoFrameCannotBeEncoded();
    void skippedFramesAreNotCounted();
    void theFractionNeverGoesBack();
    void theEncoderCopiesFramesWhenTheOutputIsAFolder();
    void theEncoderMakesAnMp4WhenFfmpegIsThere();
};

#endif // TestMoviePlan_h

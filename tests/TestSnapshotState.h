#ifndef TestSnapshotState_h
#define TestSnapshotState_h

// TestSnapshotState.h
// The snapshots of a simulation that is still running (issue #601): the state
// of each output of a series, the refusal of one being written, and the crop
// of a region (app/SnapshotState.h, app/SnapshotCrop.h). The client against a
// mock backend is in TestParticleProfiles, which has the mock.

#include <QObject>

class TestSnapshotState : public QObject
{
    Q_OBJECT

private slots:
    void aStateIsParsedWithItsFilesAndAge();
    void anUnknownOrMissingStateIsNotExamined();
    void statesThatDoNotLineUpWithThePathsAreDropped();
    void aMemberBeingWrittenOrBrokenCannotBeSteppedTo();
    void theNewestCompleteIsOfferedOnlyWhenNewerAndOpenable();
    void anOutputIsNamedByItsSnapshotNotItsFileIndex();
    void aStateReadsWithItsReasonAndHowFarItGot();
    void theRefusalOfASnapshotBeingWrittenIsOneSentence();
    void anotherErrorIsNotTakenForTheRefusal();

    void aCropBodyCarriesTheRegionTheObjectAndTheChoices();
    void everyTypeAndBlockIsTheBackendsDefault();
    void aPlanIsParsedInTypeOrderAndWorded();
    void aCropRefusedForSizeSaysWhatToDo();
    void aWrittenCropNamesItsFile();
    void theCopyIsOfferedForTheParticlesOfAGadgetSnapshot();
    void theRegionAndTheObjectSayWhyTheyAreNotThere();
    void aCopyNeverReplacesALocalFile();
    void aWorkspaceFileIsRemovedWhenCancelledEvenAfterItWasWritten();
};

#endif

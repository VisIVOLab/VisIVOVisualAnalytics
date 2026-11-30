#ifndef TestBackendRouting_h
#define TestBackendRouting_h

#include <QObject>

/// Unit tests for the distributed-backend desktop layer: the Settings
/// multi-backend registry and the SKAVA → backend routing decision
/// (pickBackendForSkavaDataset). Pure logic, no GUI / VTK / live network.
class TestBackendRouting : public QObject
{
    Q_OBJECT
private slots:
    // Settings registry
    void registryAlwaysHasLocal();
    void sessionBackendIsUsedButNeverSaved();
    void aRunOnTheLocalBackendIsNotSavedOverTheRemoteAddress();
    void sessionBackendNotWrittenIntoTheRegistry();
    void launchOptions_localUnlessABackendIsGiven();
    void launchOptions_optionsWithoutValueAreErrors();
    void launchOptions_tokenFromFileOrEnvironment();
    void cluster_launcherOutputIsParsed();
    void cluster_remoteCommandLineQuotesEveryArgument();
    void cluster_localPortAvoidsTheLocalBackend();
    void cluster_tokenNeverShown();
    void cluster_cancelByIdOrByName();
    void cluster_profileCannotInjectSshOptions();
    void cluster_profilesRoundTrip();
    void cluster_extraOptionsRoundTripThroughTheDialogLine();
    void cluster_shippedLauncherIsRunFromStandardInput();
    void cluster_cloneProfileRunsTheClonesLauncher();
    void cluster_imageIsTheClientsVersion();
    void cluster_buildThatIsNotAReleaseNeverPicksAnImage();
    void cluster_profileSavedBeforeTheShippedLauncherKeepsItsClone();
    void cluster_sitePresets();
    void cluster_sshFailureMessages();
    void cluster_changingSiteClearsTheOldClustersFields();
    void cluster_changedHostKeyIsNotAnUnknownOne();
    void cluster_progressLinesBecomeStatus();
    void cluster_stdinPayloadRunsFromAFileWithItsOwnInput();
    void launchOptions_connectCluster();
    void launchOptions_datasetPathsFollowTheBackend();
    void launchOptions_oneInstanceSeatPerBackend();
    void launchOptions_localBackendIsAskedForNotInherited();
    void launchOptions_aFileOfThisComputerNeedsACertainlyLocalBackend();
    void recents_recordTheBackendTheyWereOpenedOn();
    void recents_twoWindowsKeepEachOthersEntries();
    void recents_samePathOnTwoBackendsAndOldEntries();
    void upsertInsertsAndUpdates();
    void removeDropsNode();
    void localCannotBeRemoved();
    void defaultBackendIdFallsBackToLocal();

    // Routing decision
    void routeByExactUrl();
    void routeByUrlIgnoresTrailingSlash();
    void routeByNodeCode();
    void routeNoMatchReturnsEmpty();
    void routeEmptyDatalinkReturnsEmpty();
    void routeNullSettingsReturnsEmpty();
    void routeUsesTheChosenNodesReplica();
    void routePrefersRankingOrder();
    void routeSkipsUnsupportedKind();
    void routeSkipsAuthWithoutToken();
    void routeSkipsNodeWithoutReplica();
    void kindMapping();
    void routeTreatsLoopbackNamesAsOneHost();
    void findRegisteredBackendMatchesLikeRouting();
};

#endif  // TestBackendRouting_h

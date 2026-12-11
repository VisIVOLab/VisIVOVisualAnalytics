#ifndef TestOidcLoginFailure_h
#define TestOidcLoginFailure_h

#include <QObject>

/// What a failed sign-in window publishes and tells the user: the URL is
/// reduced to its host (no code, state or client credential ever leaves it) and
/// only an abnormal render-process exit counts as a failure.
class TestOidcLoginFailure : public QObject
{
    Q_OBJECT
private slots:
    void hostOnlyDropsQueryAndCredentials();
    void hostOnlyOfUrlWithoutHost();
    void onlyAbnormalTerminationIsFailure();
    void linesCarryHostAndStatusNotQuery();
    void userMessageNamesServiceAndDiagnostics();
    void windowLostAndNotConfiguredLines();
    void windowGeometryCentresOnTheDialog();
    void windowGeometryStaysOnTheScreen();
    void windowGeometryWithoutAnchorCentresOnScreen();
};

#endif

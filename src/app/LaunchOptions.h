#ifndef LaunchOptions_h
#define LaunchOptions_h

#include "Settings.h"
#include "app/BackendUrl.h"

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <optional>

/**
 * The backend a launch asks for.
 *
 * With nothing given the client runs on its local backend, as it always has. A
 * remote one is chosen explicitly, for that run only:
 *
 *     --backend URL [--backend-token-file FILE] [--backend-name NAME]
 *
 * or VISIVO_BACKEND_URL with VISIVO_BACKEND_TOKEN_FILE or VISIVO_BACKEND_TOKEN,
 * and VISIVO_BACKEND_NAME; the command line wins over the environment. The token
 * is read from a file so that it does not appear in the process list.
 */
namespace LaunchOptions {

/// Options that take a value: their value (a URL, a file, a name) is not a file to open.
const QStringList &backendValueOptions();

/**
 * The remote backend @p args and @p env ask for: @p out is left empty for the
 * local backend.
 *
 * @return false with @p error set when the options cannot be used (an option
 *         without its value, a malformed URL, an unreadable or empty token
 *         file): a mistake to report, never a silent fall-back to local.
 */
bool remoteBackend(const QStringList &args, const QProcessEnvironment &env,
                   std::optional<Settings::SessionBackend> *out, QString *error);

/**
 * The cluster profile `--connect-cluster NAME` asks this run to connect to
 * (empty when not given): the window submits the backend job, opens the
 * tunnel and runs on that backend (ClusterConnection).
 *
 * @return false with @p error set when the option has no value or is combined
 *         with --backend / VISIVO_BACKEND_URL.
 */
bool clusterToConnect(const QStringList &args, const QProcessEnvironment &env, QString *name,
                      QString *error);

/**
 * The datasets @p args ask to open: every argument that is neither an option
 * nor an option's value. On a remote backend (@p remote) a path is the
 * backend's, taken as it is: it may not exist here, and the backend says
 * whether it does. On the local backend only what exists here, made absolute;
 * the rest goes to @p missing (absolute too), to be reported rather than dropped.
 */
QStringList datasetPaths(const QStringList &args, bool remote, QStringList *missing = nullptr);

/**
 * Which running instance a launch may hand its files to: one seat per backend.
 * Empty for the local backend; "backend:URL" for --backend (or
 * VISIVO_BACKEND_URL); "cluster:NAME" for --connect-cluster. A path means
 * something only to its own backend, so a launch on one backend never merges
 * into an instance on another: it finds that seat free and starts its own.
 * A run on a local backend at @p localOverride (localBackendOverride()) has a
 * seat of its own too: the instance that opened it is not on that backend.
 */
QString instanceSeat(const std::optional<Settings::SessionBackend> &remote, const QString &cluster,
                     const QString &localOverride = QString());

/**
 * The lock and socket name of @p seat for the account whose home is
 * @p homePath. A SHA-256 digest, not qHash (whose algorithm changes across Qt
 * versions) nor $USER (unset in a Finder-started app), truncated to stay
 * inside the ~104-byte Unix-socket path limit. The local seat's key is the
 * one earlier releases used.
 */
QString instanceKey(const QString &homePath, const QString &seat);

/// True for `--local-backend`: this run is on this computer's own backend,
/// whatever the saved Backend URL says. A window that works on a remote backend
/// (or on a saved URL that names a remote host) starts one to read a file of
/// this computer; given with --backend or --connect-cluster it is a mistake.
bool wantsLocalBackend(const QStringList &args);

/**
 * The address this run uses for its local backend instead of the saved one:
 * empty when the saved URL already is this computer's own (@p saved, from
 * BackendUrl::localityOf), else the default loopback address. A name this
 * machine may or may not answer to (Locality::Unknown) is not trusted here.
 */
QString localBackendOverride(BackendUrl::Locality saved);

/// What a window may do with a file of this computer: only a run with no remote
/// backend of its own (@p remoteSession) whose backend address is certainly
/// this machine can hand the file to its backend by path.
bool backendReadsThisComputersFiles(bool remoteSession, BackendUrl::Locality backend);

/// The command line that opens @p path on this computer's own backend.
QStringList localBackendArguments(const QString &path);

/// @p env for that run: the variables that would choose another backend (or
/// switch the local start-up off) are dropped, so nothing is inherited.
QProcessEnvironment localBackendEnvironment(const QProcessEnvironment &env);

/// The recent dataset `--reopen-recent ID` asks the window to reopen once it
/// is up (a window opened on a cluster from another window's history); empty
/// when not given.
QString recentToReopen(const QStringList &args);

}  // namespace LaunchOptions

#endif

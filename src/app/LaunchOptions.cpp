#include "LaunchOptions.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

#include <utility>

using namespace Qt::StringLiterals;

namespace {

/// The value of @p option in @p args (`--option value` or `--option=value`):
/// nullopt when the option is absent, an empty string when it is given without
/// a value (or followed by another option).
std::optional<QString> optionValue(const QStringList &args, const QString &option)
{
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (a == option) {
            if (i + 1 < args.size() && !args.at(i + 1).startsWith(u"--"_s))
                return args.at(i + 1).trimmed();
            return QString(u""_s);
        }
        if (a.startsWith(option + u'='))
            return a.mid(option.size() + 1).trimmed();
    }
    return std::nullopt;
}

}  // namespace

const QStringList &LaunchOptions::backendValueOptions()
{
    static const QStringList options = { u"--backend"_s, u"--backend-token-file"_s,
                                         u"--backend-name"_s, u"--connect-cluster"_s,
                                         u"--reopen-recent"_s };
    return options;
}

bool LaunchOptions::remoteBackend(const QStringList &args, const QProcessEnvironment &env,
                                  std::optional<Settings::SessionBackend> *out, QString *error)
{
    const auto fromEnv = [&env](const char *name) {
        return env.value(QString::fromLatin1(name)).trimmed();
    };
    // An option given without its value is a mistake to report, not a request
    // for the local backend.
    const auto urlOpt = optionValue(args, u"--backend"_s);
    const auto tokenFileOpt = optionValue(args, u"--backend-token-file"_s);
    const auto nameOpt = optionValue(args, u"--backend-name"_s);
    for (const auto &[opt, what] :
         { std::pair{ &urlOpt, u"--backend needs a URL (http://host:port)."_s },
           std::pair{ &tokenFileOpt, u"--backend-token-file needs a file."_s },
           std::pair{ &nameOpt, u"--backend-name needs a name."_s } }) {
        if (*opt && (*opt)->isEmpty()) {
            *error = what;
            return false;
        }
    }
    QString url = urlOpt ? *urlOpt : fromEnv("VISIVO_BACKEND_URL");
    if (url.isEmpty()) {
        if (tokenFileOpt || nameOpt) {
            *error = u"--backend-token-file and --backend-name go with --backend URL."_s;
            return false;
        }
        return true;   // the local backend
    }

    while (url.endsWith(u'/'))
        url.chop(1);
    const QUrl parsed(url, QUrl::StrictMode);
    if (!parsed.isValid() || parsed.host().isEmpty()
        || (parsed.scheme() != u"http"_s && parsed.scheme() != u"https"_s)) {
        *error = u"\"%1\" is not a backend address: it needs the form http://host:port."_s.arg(url);
        return false;
    }

    Settings::SessionBackend backend;
    backend.url = url;
    QString tokenFile = tokenFileOpt ? *tokenFileOpt : fromEnv("VISIVO_BACKEND_TOKEN_FILE");
    if (!tokenFile.isEmpty()) {
        if (tokenFile.startsWith(u"~/"_s))
            tokenFile = QDir::home().absoluteFilePath(tokenFile.mid(2));
        QFile f(tokenFile);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            *error = u"Cannot read the backend token from %1: %2"_s.arg(tokenFile, f.errorString());
            return false;
        }
        backend.token = QString::fromUtf8(f.readAll()).trimmed();
        if (backend.token.isEmpty()) {
            *error = u"The backend token file %1 is empty."_s.arg(tokenFile);
            return false;
        }
    } else {
        backend.token = fromEnv("VISIVO_BACKEND_TOKEN");
    }

    backend.name = nameOpt ? *nameOpt : fromEnv("VISIVO_BACKEND_NAME");
    if (backend.name.isEmpty())
        backend.name = parsed.port() > 0 ? u"%1:%2"_s.arg(parsed.host()).arg(parsed.port())
                                         : parsed.host();
    *out = backend;
    return true;
}

bool LaunchOptions::clusterToConnect(const QStringList &args, const QProcessEnvironment &env,
                                     QString *name, QString *error)
{
    const auto opt = optionValue(args, u"--connect-cluster"_s);
    if (!opt) {
        name->clear();
        return true;
    }
    if (opt->isEmpty()) {
        *error = u"--connect-cluster needs the name of a cluster profile."_s;
        return false;
    }
    if (optionValue(args, u"--backend"_s) || !env.value(u"VISIVO_BACKEND_URL"_s).trimmed().isEmpty()) {
        *error = u"--connect-cluster and --backend (or VISIVO_BACKEND_URL) choose the backend "
                 u"twice: give one of them."_s;
        return false;
    }
    *name = *opt;
    return true;
}

QStringList LaunchOptions::datasetPaths(const QStringList &args, bool remote,
                                        QStringList *missing)
{
    QStringList paths;
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (backendValueOptions().contains(a)) {
            ++i;   // its value (a URL, a token file, a name) is not a file to open
            continue;
        }
        if (a.startsWith(u'-') || a.trimmed().isEmpty())
            continue;
        if (remote)
            paths << a;
        else if (QFileInfo::exists(a))
            paths << QFileInfo(a).absoluteFilePath();
        else if (missing)
            // Absolute, as the files that exist: the list may be handed to a
            // running instance, whose working directory is not this one.
            *missing << QFileInfo(a).absoluteFilePath();
    }
    return paths;
}

bool LaunchOptions::wantsLocalBackend(const QStringList &args)
{
    return args.mid(1).contains(u"--local-backend"_s);
}

QString LaunchOptions::localBackendOverride(BackendUrl::Locality saved)
{
    if (saved == BackendUrl::Locality::ThisMachine)
        return QString();
    // The address a fresh install uses (Settings' Backend/url default).
    return u"http://127.0.0.1:8000"_s;
}

bool LaunchOptions::backendReadsThisComputersFiles(bool remoteSession,
                                                   BackendUrl::Locality backend)
{
    return !remoteSession && backend == BackendUrl::Locality::ThisMachine;
}

QStringList LaunchOptions::localBackendArguments(const QString &path)
{
    return { u"--local-backend"_s, path };
}

QProcessEnvironment LaunchOptions::localBackendEnvironment(const QProcessEnvironment &env)
{
    QProcessEnvironment out = env;
    for (const QString &var : { u"VISIVO_BACKEND_URL"_s, u"VISIVO_BACKEND_TOKEN"_s,
                                u"VISIVO_BACKEND_TOKEN_FILE"_s, u"VISIVO_BACKEND_NAME"_s,
                                u"VISIVO_NO_BACKEND_AUTOSTART"_s })
        out.remove(var);
    return out;
}

QString LaunchOptions::recentToReopen(const QStringList &args)
{
    return optionValue(args, u"--reopen-recent"_s).value_or(QString());
}

QString LaunchOptions::instanceSeat(const std::optional<Settings::SessionBackend> &remote,
                                    const QString &cluster, const QString &localOverride)
{
    if (!cluster.isEmpty())
        return u"cluster:"_s + cluster;
    if (!remote)
        return localOverride.isEmpty() ? QString() : u"local:"_s + localOverride.toLower();
    // Scheme and host are case-insensitive; remoteBackend() already dropped
    // trailing slashes.
    QUrl url(remote->url);
    url.setScheme(url.scheme().toLower());
    url.setHost(url.host().toLower());
    return u"backend:"_s + url.toString(QUrl::StripTrailingSlash);
}

QString LaunchOptions::instanceKey(const QString &homePath, const QString &seat)
{
    // The local backend's key is the one every earlier release used, so an
    // older instance still running is found.
    const QByteArray seed = seat.isEmpty() ? homePath.toUtf8()
                                           : (homePath + u'\n' + seat).toUtf8();
    const QByteArray digest = QCryptographicHash::hash(seed, QCryptographicHash::Sha256);
    return QStringLiteral("visivo-va-") + QString::fromLatin1(digest.toHex().left(16));
}

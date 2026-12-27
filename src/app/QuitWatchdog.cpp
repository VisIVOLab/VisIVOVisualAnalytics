#include "QuitWatchdog.h"

#include <cstdio>
#include <ctime>

#include <QDir>
#include <QFile>
#include <QSettings>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;

namespace visivo {

namespace {

QString workFile(const QString &name)
{
    return QDir::home().absoluteFilePath(u"VisIVO Visual Analytics/"_s + name);
}

}   // namespace

std::string quitStallLogPath()
{
    return QFile::encodeName(workFile(u"quit-stall.log"_s)).toStdString();
}

void syncSettingsForQuit()
{
    QSettings(workFile(u"Settings.ini"_s), QSettings::IniFormat).sync();
    QSettings().sync();
}

void QuitWatchdog::endProcess(const std::string &stage, const std::string &logPath)
{
    char when[32] = "";
    const std::time_t now = std::time(nullptr);
    if (const std::tm *local = std::localtime(&now))
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", local);
    const std::string line = std::string(when)
            + " [quit] the application did not end in time (stalled in: " + stage
            + "); ending the process\n";
    // The file first: a stderr pipe nobody reads could block the write.
    if (!logPath.empty()) {
        if (std::FILE *log = std::fopen(logPath.c_str(), "a")) {
            std::fputs(line.c_str(), log);
            std::fclose(log);
        }
    }
    std::fputs(line.c_str(), stderr);
    std::fflush(stderr);
#if defined(Q_OS_WIN)
    // ExitProcess would still run every DLL's detach under the loader lock.
    ::TerminateProcess(::GetCurrentProcess(), 0);
#else
    ::_exit(0);
#endif
}

}   // namespace visivo

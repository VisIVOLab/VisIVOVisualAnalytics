#include "ContourExport.h"

#include "FileSheet.h"
#include "ToolRunStrip.h"
#include "app/BackendClient.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QInputDialog>
#include <QJsonArray>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QStatusBar>
#include <QtConcurrentRun>

#include <algorithm>
#include <atomic>
#include <memory>

using namespace Qt::StringLiterals;

namespace visivo::contours {

namespace {

struct Written
{
    bool valid{ false };
    QString error;
    QString text;
    int lines{ 0 };
    QString note;
};

QString frameLabel(const QString &frame)
{
    if (frame == u"galactic")
        return u"Galactic"_s;
    if (frame == u"ecliptic")
        return u"Ecliptic"_s;
    return u"FK5 (RA, Dec)"_s;
}

}   // namespace

void exportContours(QMainWindow *window, std::vector<LineSource> sources,
                    const visivo::regions::ExportContext &ctx, const QString &defaultFrame)
{
    if (!window)
        return;
    const bool nothing = std::all_of(sources.begin(), sources.end(),
                                     [](const LineSource &s) { return s.segments.empty(); });
    if (nothing) {
        QMessageBox::information(window, u"Export Contour Lines"_s,
                                 u"There are no contour lines to export: show the contours first, "
                                 u"with levels that cross the image."_s);
        return;
    }
    // The dialogs run their own event loops, and the window may close meanwhile.
    const QPointer<QMainWindow> guard(window);
    bool ok = false;
    // The lines are written, not the image: say so, since the loader next to this entry
    // reads an image.
    const QString kind = QInputDialog::getItem(
            window, u"Export Contour Lines"_s,
            u"Writes the contour lines drawn on the image, not the image itself.\n\nFormat:"_s,
            { u"DS9 region file (.reg): polygons, opens in DS9/CARTA"_s,
              u"Table of vertices (.csv)"_s },
            0, false, &ok);
    if (!ok || !guard)
        return;
    const bool isCsv = kind.startsWith(u"Table");

    QStringList frames;      // what the user sees
    QStringList frameKeys;   // what the backend is told; empty = pixels
    if (!ctx.datasetId.isEmpty()) {
        QStringList order{ defaultFrame, u"galactic"_s, u"fk5"_s, u"ecliptic"_s };
        order.removeDuplicates();
        for (const QString &f : std::as_const(order)) {
            frames << u"Sky, %1"_s.arg(frameLabel(f));
            frameKeys << f;
        }
    }
    frames << u"Image pixels (1-based)"_s;
    frameKeys << QString();
    const QString frameChoice = frames.size() == 1
            ? frames.first()
            : QInputDialog::getItem(window, u"Export Contour Lines"_s, u"Coordinates:"_s, frames, 0,
                                    false, &ok);
    if (frames.size() > 1 && (!ok || !guard))
        return;
    const QString toFrame = frameKeys.value(frames.indexOf(frameChoice));

    const QString suffix = isCsv ? u".csv"_s : u".reg"_s;
    QString path = visivo::runFileSheet(window, visivo::FileSheetKind::SaveFile,
            u"Export Contour Lines"_s,
            QFileInfo(ctx.filePath).baseName() + u"_contours"_s + suffix,
            isCsv ? u"CSV table (*.csv)"_s : u"DS9 region (*.reg)"_s);
    if (path.isEmpty() || !guard)
        return;
    if (!path.endsWith(suffix))
        path += suffix;

    // The segments are joined into lines, written as regions and sent off the
    // GUI thread: a contour of a large image has hundreds of thousands of them.
    // The progress dialog can stop the joining; the request itself is not
    // interrupted, its answer is dropped.
    const auto data = std::make_shared<std::vector<LineSource>>(std::move(sources));
    const auto cancel = std::make_shared<std::atomic<bool>>(false);
    const QString url = ctx.backendUrl, token = ctx.token, session = ctx.sessionId,
                  dataset = ctx.datasetId;
    // Progress and Cancel in the window's status bar; Cancel stops the joining and the
    // answer is dropped.
    ToolRun *run = ToolRunStrip::statusBarRun(window, u"contourExportRun"_s);
    if (run->running()) {
        window->statusBar()->showMessage(
                u"The contour lines are still being written; wait for them or cancel."_s, 6000);
        return;
    }
    ToolRunOptions options;
    options.onCancel = [cancel]() { cancel->store(true); };
    const quint64 runId = run->begin(u"Writing the contour lines"_s, options);
    auto *watcher = new QFutureWatcher<Written>(window);
    const QPointer<QMainWindow> self(window);
    const QPointer<ToolRun> runGuard(run);
    QObject::connect(watcher, &QFutureWatcher<Written>::finished, window,
                     [self, watcher, path, runGuard, runId]() {
                         const Written r = watcher->result();
                         watcher->deleteLater();
                         if (!self || !runGuard || !runGuard->owns(runId))
                             return;   // cancelled: the answer is dropped
                         runGuard->finish(runId, r.valid ? ToolRun::End::Done : ToolRun::End::Failed,
                                          u"The export failed."_s);
                         if (!r.valid) {
                             QMessageBox::warning(self, u"Export Contour Lines"_s,
                                                  u"Export failed:\n%1"_s.arg(r.error));
                             return;
                         }
                         QFile out(path);
                         if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
                             QMessageBox::warning(self, u"Export Contour Lines"_s,
                                                  u"Cannot write file:\n%1"_s.arg(path));
                             return;
                         }
                         out.write(r.text.toUtf8());
                         out.close();
                         QMessageBox::information(self, u"Export Contour Lines"_s,
                                                  u"Saved %1 contour line(s) to:\n%2%3"_s
                                                          .arg(r.lines).arg(path)
                                                          .arg(r.note.isEmpty() ? QString()
                                                                                : u"\n\nThe contours were "_s + r.note + u"."_s));
                     });
    watcher->setFuture(QtConcurrent::run([=]() -> Written {
        Written w;
        // One set after the other, each joined with its own style; the regions
        // of all of them go into one file.
        QJsonArray regions;
        for (const LineSource &src : *data) {
            const std::vector<Line> lines = joinLines(src, cancel.get());
            for (const QJsonValue &r : canonicalRegions(lines, src.lineWidth, src.sigma, src.unit))
                regions.append(r);
            if (!src.note.isEmpty() && !w.note.contains(src.note))
                w.note += (w.note.isEmpty() ? QString() : u"; "_s) + src.note;
            if (cancel->load())
                break;
        }
        w.lines = regions.size();
        if (cancel->load())
            return w;
        if (regions.isEmpty()) {
            w.error = u"The contour lines are too short to be written."_s;
            return w;
        }
        BackendClient c(url, token);
        c.setSessionId(session);
        if (isCsv) {
            if (toFrame.isEmpty()) {
                w.text = verticesCsv(regions, u"x_pix"_s, u"y_pix"_s);
            } else {
                const BackendRegionConvertResult conv =
                        c.convertRegions(regions, toFrame, dataset, /*origin=*/1);
                if (!conv.valid) {
                    w.error = conv.error;
                    return w;
                }
                const bool galactic = toFrame == u"galactic", ecliptic = toFrame == u"ecliptic";
                w.text = verticesCsv(conv.regions,
                                     galactic ? u"glon_deg"_s : ecliptic ? u"elon_deg"_s : u"ra_deg"_s,
                                     galactic ? u"glat_deg"_s : ecliptic ? u"elat_deg"_s : u"dec_deg"_s);
            }
            w.valid = true;
            return w;
        }
        const BackendRegionExportResult r =
                c.exportRegions(regions, u"ds9"_s, toFrame.isEmpty() ? QString() : dataset, toFrame);
        w.valid = r.valid;
        w.error = r.error;
        w.text = r.text;
        return w;
    }));
}

}   // namespace visivo::contours

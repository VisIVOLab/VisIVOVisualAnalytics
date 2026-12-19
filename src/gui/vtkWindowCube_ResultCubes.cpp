// A cube a tool wrote into the backend's Workspace Exports (issue #998) — partial
// class of vtkWindowCube.
//
// Baseline subtraction, Mask 3-D Region, Export Sub-Cube and the lasso's masked
// cube all end the same way: a FITS cube in Workspace Exports, registered as a
// dataset of this session. They share ONE record of it in Session Data (what the
// row keeps is spectral::resultCubeParams) and ONE way to open it: Open in the
// tool's block or message, the row's right-click menu, and Enter on the row all
// end in openResultCube().

#include "vtkWindowCube.h"

#include "SpectralToolParams.h"
#include "app/ProductRegistry.h"

#include <QPointer>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>

using namespace Qt::StringLiterals;

QString vtkWindowCube::recordResultCube(const QString &kind, const QString &label,
                                        const QString &outputPath, const QString &datasetId,
                                        const QVariantMap &recipe, const QString &stableId,
                                        const QList<ReplayStep> &replay,
                                        const QString &replayCaveat)
{
    // The row is a node of the analysis chain like a moment map. Its file is a Workspace
    // Export, so removing the row never deletes it; its dataset goes from the backend with
    // the row (#683), and a row made again (a repeated run) lets go of the dataset before.
    const QString id = this->registerAnalysisProduct(
            kind, label, visivo::spectral::resultCubeParams(outputPath, datasetId, recipe),
            /*window=*/nullptr, stableId, /*renderer=*/QString(), /*origin=*/{},
            /*selectInSession=*/true, replay, replayCaveat);
    this->holdProductDataset(id, datasetId);
    return id;
}

void vtkWindowCube::openResultCube(const QString &productId)
{
    const AnalysisProduct p = ProductRegistry::instance().product(productId);
    const QString path = p.params.value(u"Output path"_s).toString();
    if (path.isEmpty()) {
        this->statusBar()->showMessage(
                p.label.isEmpty() ? u"This result has no cube file to open."_s
                                  : u"“%1” has no cube file to open."_s.arg(p.label),
                5000);
        return;
    }
    // The host opens it as a dataset of its own: a cube cannot layer another cube.
    emit this->openBackendFitsRequested(path, p.label);
}

void vtkWindowCube::announceResultCube(const QString &text, const QString &productId)
{
    constexpr int kShownMs = 20000;
    this->statusBar()->showMessage(text, kShownMs);
    // One Open at a time: the newest result's.
    if (m_resultOpenButton)
        m_resultOpenButton->deleteLater();
    auto *open = new QPushButton(u"Open"_s);
    open->setFlat(true);
    open->setCursor(Qt::PointingHandCursor);
    open->setToolTip(u"Open the cube in a new cube window (also in Session Data: right-click "
                     u"▸ Open, or Enter)."_s);
    this->statusBar()->addPermanentWidget(open);
    m_resultOpenButton = open;
    QPointer<vtkWindowCube> self(this);
    QObject::connect(open, &QPushButton::clicked, open, [self, productId, open]() {
        if (self)
            self->openResultCube(productId);
        open->deleteLater();
    });
    QTimer::singleShot(kShownMs, open, [open]() { open->deleteLater(); });
}

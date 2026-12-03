// The interactive splats' width (issue #603): one for all, or per particle as
// the ray-traced view sizes its Gaussians. The widths are the backend's
// (/v1/particle_render/lengths, the same code that sizes the ray-traced view),
// per table row; this window picks its loaded rows' by their source row.
#include "ParticleLightReport.h"
#include "ParticleSplatDefaults.h"
#include "ParticleSplatVtk.h"
#include "RaytraceSettingsPanel.h"
#include "app/BackendHeaders.h"
#include "app/ParticleSmooth.h"
#include "vtkWindowCatalogue3D.h"
#include "theme/DockWidgets.h"

#include "ui_vtkWindowCatalogue3D.h"

#include <vtkActor.h>
#include <vtkFloatArray.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkLookupTable.h>
#include <vtkProperty.h>
#include <vtkPiecewiseFunction.h>
#include <vtkPointData.h>
#include <vtkPointGaussianMapper.h>
#include <vtkPolyData.h>
#include <vtkRenderWindow.h>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStatusBar>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

using namespace Qt::Literals::StringLiterals;
namespace PSD = ParticleSplatDefaults;

QString vtkWindowCatalogue3D::splatKernel() const
{
    return this->m_rtPanel ? this->m_rtPanel->kernel()
                           : QString::fromLatin1(visivo::smooth::kAutoSphKernel);
}

QJsonObject vtkWindowCatalogue3D::splatLengthsRequest() const
{
    // Open on the backend, in the same terms the ray-traced view asks in
    // (positions, sky placement, filters), so a row has the same width there.
    if (this->remoteDatasetId.isEmpty() || this->m_splatWidth == PSD::SplatWidth::Uniform)
        return {};
    QJsonObject request = this->raytraceViewState();
    request.remove(u"colour"_s);
    request.insert(u"dataset_id"_s, this->remoteDatasetId);
    request.insert(u"size_mode"_s, QString::fromLatin1(PSD::splatWidthKey(this->m_splatWidth)));
    // The kernel of the panel's smoothing lengths, so the splats and the ray-traced view draw
    // the same widths (the neighbours' are Gaussians already: the backend ignores it there).
    request.insert(u"kernel"_s, this->splatKernel());
    request.insert(u"neighbours"_s, this->m_splatNeighbours ? this->m_splatNeighbours->value()
                                                           : PSD::kDefaultNeighbours);
    visivo::insertPeriod(request, visivo::periodicBoxKnown(this->m_snapshotMetadata),
                         !this->m_splatPeriodic || this->m_splatPeriodic->isChecked());
    return request;
}

QString vtkWindowCatalogue3D::splatLengthsKeyNow() const
{
    const QJsonObject request = this->splatLengthsRequest();
    return request.isEmpty() ? QString()
                             : QString::fromUtf8(QJsonDocument(request).toJson(
                                     QJsonDocument::Compact));
}

bool vtkWindowCatalogue3D::hasSmoothingLengthColumn() const
{
    for (const QString &name : this->numericColumns())
        if (PSD::isSmoothingLengthColumn(name.toStdString()))
            return true;
    return false;
}

void vtkWindowCatalogue3D::updateSplatWidthControls()
{
    if (!this->m_splatWidthCombo)
        return;
    const bool splats = this->geometryMode == GeometryMode::Gaussian;
    const bool onBackend = !this->remoteDatasetId.isEmpty();
    const bool hsml = this->hasSmoothingLengthColumn();
    // A choice the table cannot give is disabled, with the reason in its tip.
    const auto allow = [this](int index, bool ok, const QString &why) {
        auto *model = qobject_cast<QStandardItemModel *>(this->m_splatWidthCombo->model());
        if (!model)
            return;
        if (QStandardItem *item = model->item(index)) {
            item->setEnabled(ok);
            item->setToolTip(ok ? QString() : why);
        }
    };
    allow(1, onBackend && hsml,
          onBackend ? u"This table has no smoothing-length column (HSML)."_s
                    : u"The widths are worked out by the backend, and this table is not open "
                      u"there."_s);
    allow(2, onBackend, u"The widths are worked out by the backend, and this table is not open "
                        u"there."_s);
    // A choice this table cannot give goes back to one width for all.
    if (this->m_splatWidth != PSD::SplatWidth::Uniform
        && !(this->m_splatWidthCombo->model()->index(
                     this->m_splatWidthCombo->findData(
                             QString::fromLatin1(PSD::splatWidthKey(this->m_splatWidth))),
                     0).flags() & Qt::ItemIsEnabled)) {
        this->setSplatWidth(PSD::SplatWidth::Uniform);
        return;
    }
    {
        visivo::dock::setRowVisible(this->m_splatWidthRow, splats);
        const bool neighbours = splats && this->m_splatWidth == PSD::SplatWidth::Neighbours;
        visivo::dock::setRowVisible(this->m_splatNeighbours, neighbours);
        // The box's period is only known for a snapshot that carries it.
        visivo::dock::setRowVisible(
                this->m_splatPeriodic,
                neighbours && visivo::periodicBoxKnown(this->m_snapshotMetadata));
    }
}

void vtkWindowCatalogue3D::setSplatWidth(PSD::SplatWidth width)
{
    this->m_splatWidth = width;
    this->m_splatLengthsAsked.clear();   // a request refused before may be asked again
    if (this->m_splatWidthCombo) {
        const QSignalBlocker block(this->m_splatWidthCombo);
        const int i = this->m_splatWidthCombo->findData(
                QString::fromLatin1(PSD::splatWidthKey(width)));
        if (i >= 0)
            this->m_splatWidthCombo->setCurrentIndex(i);
    }
    this->updateSplatWidthControls();
    if (this->geometryMode == GeometryMode::Gaussian && !this->entries.empty()) {
        this->updateGaussianSplats();
        this->refreshColorbar();
        if (this->renderWindow)
            this->renderWindow->Render();
    }
    // The backend's own splat view takes the choice too.
    this->pushRemoteState();
}

QString vtkWindowCatalogue3D::smoothingNote() const
{
    if (this->geometryMode != GeometryMode::Gaussian)
        return {};
    return QString::fromUtf8(PSD::splatWidthCaption(this->m_splatWidth));
}

void vtkWindowCatalogue3D::ensureSplatLengths()
{
    const QJsonObject request = this->splatLengthsRequest();
    if (request.isEmpty())
        return;
    const QString key = this->splatLengthsKeyNow();
    // Answered, asked and on its way, or asked and refused: not again for the
    // same request (a change of filters, N or axes is another).
    if (key == this->m_splatLengthsKey || key == this->m_splatLengthsAsked)
        return;
    if (this->m_splatLengthsReply)
        this->m_splatLengthsReply->abort();
    this->m_splatLengthsAsked = key;

    QUrl url(this->backendUrl);
    url.setPath(u"/v1/particle_render/lengths"_s);
    QNetworkRequest req(url);
    BackendClient::applySessionHeaders(req, this->backendUrl,
                                       BackendClient(this->backendUrl, this->backendToken).token(),
                                       this->remoteSessionId);
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    auto *nam = this->findChild<QNetworkAccessManager *>(u"splatLengthsNam"_s);
    if (!nam) {
        nam = new QNetworkAccessManager(this);
        nam->setObjectName(u"splatLengthsNam"_s);
    }
    QNetworkReply *reply = nam->post(req, QJsonDocument(request).toJson(QJsonDocument::Compact));
    this->m_splatLengthsReply = reply;
    this->statusBar()->showMessage(u"Splat widths: working out the smoothing lengths…"_s, 4000);
    QPointer<vtkWindowCatalogue3D> self(this);
    connect(reply, &QNetworkReply::finished, this, [self, reply, key]() {
        reply->deleteLater();
        if (!self)
            return;
        if (self->m_splatLengthsReply == reply)
            self->m_splatLengthsReply.clear();
        if (reply->error() == QNetworkReply::OperationCanceledError)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            const QString detail = QJsonDocument::fromJson(reply->readAll())
                                           .object().value(u"detail"_s).toString(reply->errorString());
            self->statusBar()->showMessage(
                    u"Splat widths unavailable, drawn at one width: %1"_s.arg(detail), 8000);
            // The choice stays; the splats are uniform until another request.
            return;
        }
        const QByteArray body = reply->readAll();
        if (body.size() % int(sizeof(float)) != 0) {
            self->statusBar()->showMessage(u"Splat widths: the backend sent invalid data."_s, 8000);
            return;
        }
        // A request made stale while this one ran (another choice, filters) is
        // asked again from its own call.
        if (self->splatLengthsKeyNow() != key)
            return;
        self->m_splatLengths.resize(std::size_t(body.size()) / sizeof(float));
        std::memcpy(self->m_splatLengths.data(), body.constData(), std::size_t(body.size()));
        self->m_splatLengthsKey = key;
        self->m_splatPopulation = reply->rawHeader(VisivoHeaders::PARTICLE_COUNT).toLongLong();
        if (self->geometryMode == GeometryMode::Gaussian && !self->entries.empty()) {
            self->updateGaussianSplats();
            if (self->renderWindow)
                self->renderWindow->Render();
        }
    });
}

void vtkWindowCatalogue3D::keepSplatWeights()
{
    if (!this->m_splatAdaptive || this->gaussianMapper->GetScalarVisibility() != 0)
        return;
    double rgb[3];
    this->gaussianActor->GetProperty()->GetColor(rgb);
    this->m_splatSolidLut->SetNumberOfTableValues(2);
    this->m_splatSolidLut->SetTableRange(0.0, 1.0);
    for (int i = 0; i < 2; ++i)
        this->m_splatSolidLut->SetTableValue(i, rgb[0], rgb[1], rgb[2], 1.0);
    this->gaussianMapper->SetLookupTable(this->m_splatSolidLut);
    this->gaussianMapper->SetScalarVisibility(1);
    this->m_splatSolidOverride = true;
}

void vtkWindowCatalogue3D::clearAdaptiveSplats()
{
    this->m_splatAdaptive = false;
    // Back to the colours off it was given, unless the colour mapping has
    // since set a table of its own.
    if (this->m_splatSolidOverride
        && this->gaussianMapper->GetLookupTable() == this->m_splatSolidLut.Get())
        this->gaussianMapper->SetScalarVisibility(0);
    this->m_splatSolidOverride = false;
    if (!this->m_splatSizeArray)
        return;
    // The uniform splats: one radius (the scale factor), the opacity read from
    // the colour scalars as before. The arrays go, so that a render budget's
    // decimator never copies ones that no longer have a value per point.
    this->gaussianMapper->SetScaleArray(static_cast<const char *>(nullptr));
    this->gaussianMapper->SetOpacityArray(this->morphScalars->GetName());
    this->gaussianMapper->SetScalarOpacityFunction(this->gaussianOpacity);
    vtkPointData *data = this->sourcesPolyData->GetPointData();
    data->RemoveArray("SplatSize");
    data->RemoveArray("SplatWeight");
    this->m_splatSizeArray = nullptr;
    this->m_splatWeightArray = nullptr;
}

void vtkWindowCatalogue3D::applyAdaptiveSplats(const PSD::SplatStyle &style)
{
    const vtkIdType n = static_cast<vtkIdType>(this->entries.size());
    std::vector<float> lengths(static_cast<std::size_t>(n),
                               std::numeric_limits<float>::quiet_NaN());
    for (vtkIdType i = 0; i < n; ++i) {
        const qint64 row = this->entries[static_cast<std::size_t>(i)].sourceRow;
        if (row >= 0 && row < static_cast<qint64>(this->m_splatLengths.size()))
            lengths[static_cast<std::size_t>(i)] = this->m_splatLengths[std::size_t(row)];
    }
    // Rows drawn: the render budget's stride thins them, and the cube root of
    // the population over them widens each splat, as a sample's uniform ones
    // are wider.
    const double drawn = static_cast<double>(n) / static_cast<double>(std::max<long long>(1, this->m_renderStride));
    const PSD::AdaptiveSplats a = PSD::adaptiveSplats(
            lengths, style.radius, PSD::splatSizeForSlider(ui->sliderScale->value()),
            static_cast<double>(std::max<qint64>(this->m_splatPopulation, 1)), drawn);

    if (!this->m_splatSizeArray) {
        this->m_splatSizeArray = vtkSmartPointer<vtkFloatArray>::New();
        this->m_splatSizeArray->SetName("SplatSize");
        this->m_splatWeightArray = vtkSmartPointer<vtkFloatArray>::New();
        this->m_splatWeightArray->SetName("SplatWeight");
        // The alpha is the splat's weight as it is (PSD::adaptiveSplats).
        this->m_splatWeightOpacity->RemoveAllPoints();
        this->m_splatWeightOpacity->AddPoint(0.0, 0.0);
        this->m_splatWeightOpacity->AddPoint(1.0, 1.0);
        vtkPointData *data = this->sourcesPolyData->GetPointData();
        data->AddArray(this->m_splatSizeArray);
        data->AddArray(this->m_splatWeightArray);
    }
    this->m_splatSizeArray->SetNumberOfTuples(n);
    this->m_splatWeightArray->SetNumberOfTuples(n);
    std::copy(a.radius.begin(), a.radius.end(), this->m_splatSizeArray->WritePointer(0, n));
    std::copy(a.alpha.begin(), a.alpha.end(), this->m_splatWeightArray->WritePointer(0, n));
    this->m_splatSizeArray->Modified();
    this->m_splatWeightArray->Modified();
    this->sourcesPolyData->Modified();
    this->gaussianMapper->SetScaleArray("SplatSize");
    this->gaussianMapper->SetScaleFactor(1.0);
    this->gaussianMapper->SetOpacityArray("SplatWeight");
    this->gaussianMapper->SetScalarOpacityFunction(this->m_splatWeightOpacity);
    ParticleSplatVtk::setSplatGain(this->gaussianMapper, style.gain * a.scale, PSD::kWeightPower);
    this->m_splatAdaptive = true;
    this->keepSplatWeights();
}

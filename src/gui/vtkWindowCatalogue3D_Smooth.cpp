// vtkWindowCatalogue3D_Smooth.cpp
// Tools, Smoothed Slice / Cube (issue #599): the SPH-smoothed image or grid of
// a gas quantity; Tools, Velocity Field (issue #34): the particles' velocity
// on a grid, in the same dialog. What the window knows (its rows' dataset, columns, the
// filters, the box drawn, the camera, the selected particle) is handed to
// ParticleSmoothDialog; what the backend writes comes back through
// the main window, which opens it like any product.

#include "vtkWindowCatalogue3D.h"

#include "ParticleSmoothBlock.h"
#include "app/ParticleSmooth.h"

#include <QApplication>
#include <QComboBox>
#include <QMessageBox>
#include <QMetaObject>
#include <QPointer>

#include <vtkCubeAxesActor.h>

#include <cmath>

using namespace Qt::Literals::StringLiterals;

QString vtkWindowCatalogue3D::smoothUnavailableReason() const
{
    visivo::smooth::Availability a;
    a.particleTable = this->m_pointTable;
    a.cartesian = this->m_cartesian;
    a.onBackend = !this->remoteDatasetId.isEmpty();
    a.component = this->m_componentMetadata;
    for (const Catalogue3DFieldInfo &field : this->schema.fields)
        a.columns << field.name;
    return visivo::smooth::unavailableReason(a);
}

QString vtkWindowCatalogue3D::velocityUnavailableReason() const
{
    visivo::smooth::Availability a;
    a.particleTable = this->m_pointTable;
    a.cartesian = this->m_cartesian;
    a.onBackend = !this->remoteDatasetId.isEmpty();
    a.component = this->m_componentMetadata;
    for (const Catalogue3DFieldInfo &field : this->schema.fields)
        a.columns << field.name;
    return visivo::smooth::velocityUnavailableReason(a);
}

ParticleSmoothBlock *vtkWindowCatalogue3D::createSmoothBlock(bool velocity)
{
    const QString why = velocity ? this->velocityUnavailableReason()
                                 : this->smoothUnavailableReason();
    if (!why.isEmpty()) {
        QMessageBox::information(this, velocity ? u"Velocity Field"_s : u"Smoothed Slice / Cube"_s,
                                 why);
        return nullptr;
    }
    ParticleSmoothBlock::Source source;
    source.backendUrl = this->backendUrl;
    source.backendToken = this->backendToken;
    // The columns, unit and dataset as they are now, and asked again before each grid check:
    // the block stays on while the scene's axes are remapped or a quantity is added.
    const auto columnsOf = [](vtkWindowCatalogue3D *w) {
        ParticleSmoothBlock::Source::Columns c;
        c.datasetId = w->remoteDatasetId;
        c.sessionId = w->remoteSessionId;
        c.fields = w->numericColumns();
        // The columns the scene draws: what the ray-traced view is asked to use.
        const QJsonObject view = w->raytraceViewState();
        for (const QString &axis : { u"x"_s, u"y"_s, u"z"_s })
            c.positionFields << view.value(axis).toString();
        if (c.positionFields.contains(QString()))
            c.positionFields.clear();   // the backend's x, y, z
        // The unit the table states for its first position column, "" for none.
        c.lengthUnit = w->m_componentMetadata.value(u"units"_s)
                               .toObject()
                               .value(w->schema.xFieldName)
                               .toString();
        return c;
    };
    {
        const ParticleSmoothBlock::Source::Columns now = columnsOf(this);
        source.sessionId = now.sessionId;
        source.datasetId = now.datasetId;
        source.fields = now.fields;
        source.positionFields = now.positionFields;
        source.lengthUnit = now.lengthUnit;
    }
    source.dialogParent = this;
    // What the particles are coloured by, when it is a column: the usual
    // thing to want smoothed.
    if (this->comboMapColor) {
        const QString key = this->comboMapColor->currentData().toString();
        if (key.startsWith(u"raw:"_s))
            source.preferredField = this->rawHeaders.value(key.mid(4).toInt());
    }
    source.filters = this->m_appliedFilters.filters();
    source.startWithVelocity = velocity;

    const QPointer<vtkWindowCatalogue3D> self(this);
    source.columns = [self, columnsOf]() -> std::optional<ParticleSmoothBlock::Source::Columns> {
        if (!self)
            return std::nullopt;
        return columnsOf(self);
    };
    source.sceneBounds = [self]() -> std::optional<visivo::smooth::Bounds> {
        if (!self || !self->cubeAxesActor)
            return std::nullopt;
        const double *b = self->cubeAxesActor->GetBounds();
        if (!b)
            return std::nullopt;
        const visivo::smooth::Bounds out{ b[0], b[2], b[4], b[1], b[3], b[5] };
        return visivo::smooth::usableBounds(out) ? std::optional(out) : std::nullopt;
    };
    source.pickedPoint = [self]() -> std::optional<visivo::smooth::Vec3> {
        return self ? self->selectedPosition() : std::nullopt;
    };
    source.subfindTarget = [self]() -> std::optional<visivo::smooth::Vec3> {
        const auto target = self ? self->subfindTargetInSession() : std::nullopt;
        if (!target || !target->hasTargetPosition())
            return std::nullopt;
        return target->targetPosition;
    };
    source.camera = [self](std::function<void(const QJsonObject &, const QString &)> done) {
        if (!self) {
            done({}, u"The window was closed."_s);
            return;
        }
        self->viewCamera(std::move(done));
    };

    // Parentless: the Inspector (or the window, with no Inspector) takes it in, and the
    // window deletes it with the tool or with itself.
    auto *block = new ParticleSmoothBlock(std::move(source));
    // The block follows the filters as they are applied, as Selection Diagnostics does.
    QObject::connect(this, &vtkWindowCatalogue3D::appliedFiltersChanged, block,
                     &ParticleSmoothBlock::setFilters);
    // Opened by the main window, as any product is: an image window for a
    // slice, a cube window for a cube, on the backend that holds the file (the
    // one this window works with, not the one Settings names by the time the run ends).
    QObject::connect(block, &ParticleSmoothBlock::productReady, this,
                     [](const QString &backendUrl, const QString &backendToken,
                        const QString &backendPath) {
                         for (QWidget *w : QApplication::topLevelWidgets()) {
                             if (w->inherits("MainWindow")) {
                                 QMetaObject::invokeMethod(w, "openBackendProduct",
                                                           Qt::QueuedConnection,
                                                           Q_ARG(QString, backendUrl),
                                                           Q_ARG(QString, backendToken),
                                                           Q_ARG(QString, backendPath));
                                 return;
                             }
                         }
                     });
    // The velocity field opens in the vector-field viewer, in the box its grid spans,
    // on the backend that wrote it.
    QObject::connect(block, &ParticleSmoothBlock::velocityFieldReady, this,
                     [](const QString &backendUrl, const QString &backendToken,
                        const QString &backendPath, double boxMpc) {
                         for (QWidget *w : QApplication::topLevelWidgets()) {
                             if (w->inherits("MainWindow")) {
                                 QMetaObject::invokeMethod(w, "openBackendVelocityProduct",
                                                           Qt::QueuedConnection,
                                                           Q_ARG(QString, backendUrl),
                                                           Q_ARG(QString, backendToken),
                                                           Q_ARG(QString, backendPath),
                                                           Q_ARG(double, boxMpc));
                                 return;
                             }
                         }
                     });
    return block;
}

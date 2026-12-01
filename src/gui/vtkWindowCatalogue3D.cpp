#include "CatalogueFormat.h"
#include "CameraPresetActions.h"
#include "ParticleSplatDefaults.h"
#include "WindowCloseShortcut.h"
#include "BusyStatus.h"
#include "VbtByteOrderPrompt.h"
#include "app/DatasetName.h"
#include "app/SnapshotState.h"
#include "app/DatasetUsers.h"
#include "app/ProductRegistry.h"
#include <QDateTime>
#include "CosmologyCalculatorDialog.h"
#include "vtkWindowCatalogue3D.h"
#include <QMenu>
#include <QMenuBar>
#include <QTimer>
#include "ui_vtkWindowCatalogue3D.h"

#include "app/DiagnosticsManager.h"
#include "DiagnosticsWindow.h"
#include "Catalogue3DTableModel.h"
#include "Catalogue3DParser.h"
#include "CatalogueSelectionKey.h"
#include "AssistantPanel.h"
#include "CopilotActionRouter.h"
#include "SnapshotTimelineSteps.h"
#include "app/ParticleTableRule.h"
#include "ObjectPropertiesDialog.h"
#include "SimulationDiagnosticsDialog.h"
#include "theme/VisivoTheme.h"

// ── VTK ──────────────────────────────────────────────────────────────────────
#include <QVTKOpenGLNativeWidget.h>
#include <vtkPiecewiseFunction.h>
#include <vtkPointGaussianMapper.h>
#include <vtkActor.h>
#include <vtkAppendPolyData.h>
#include <vtkArrowSource.h>
#include <vtkAxesActor.h>
#include <vtkBillboardTextActor3D.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCubeSource.h>
#include <vtkCubeAxesActor.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkGlyph3DMapper.h>
#include <vtkIntArray.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkLookupTable.h>
#include <vtkMaskPoints.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkSphereSource.h>
#include <vtkTextProperty.h>

// ── Qt ───────────────────────────────────────────────────────────────────────
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QKeySequence>
#include <QMetaObject>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDockWidget>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <tuple>
#include <QPushButton>
#include <QScopeGuard>
#include <QUuid>
#include <QMetaMethod>
#include <QSignalBlocker>
#include <QSlider>
#include <QTableView>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <optional>

/// Returns true when @p errorText looks like a backend session-expiry error.
// ── std ───────────────────────────────────────────────────────────────────────
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "CatalogueWcsUtil.h"

using namespace Qt::StringLiterals;

/// Used to offer the user an explicit "Re-open Dataset" recovery path instead
/// of a generic warning.
static bool isSessionExpiryError(const QString &errorText)
{
    const QString lower = errorText.toLower();
    return lower.contains(u"session"_s)
        || lower.contains(u"expired"_s)
        || lower.contains(u"not found"_s);
}

// ── Anonymous helpers ─────────────────────────────────────────────────────────
namespace {

QString catalogueFormatForPath(const QString &path)
{
    return visivo::catalogueFormatForPath(path);
}

} // namespace

// ── "Add Filter" dialog ───────────────────────────────────────────────────────

// existing != nullptr → pre-populate for edit; title changes to "Edit Filter".
static std::optional<BackendTabularFilter> showAddFilterDialog(
        QWidget *parent, const QStringList &fields,
        const BackendTabularFilter *existing = nullptr)
{
    auto *dlg = new QDialog(parent);
    dlg->setWindowTitle(existing ? u"Edit Filter"_s : u"Add Filter"_s);
    dlg->setModal(true);
    dlg->setMinimumWidth(320);
    auto *layout = new QFormLayout(dlg);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto *comboField = new QComboBox(dlg);
    comboField->addItems(fields);
    if (existing) {
        comboField->setCurrentText(existing->field);
    }

    auto *comboOp = new QComboBox(dlg);
    comboOp->addItems({ u"="_s, u"!="_s, u">"_s, u">="_s, u"<"_s, u"<="_s,
                        u"contains"_s, u"in"_s });
    if (existing) {
        comboOp->setCurrentText(existing->op);
    }

    auto *lineValue = new QLineEdit(dlg);
    lineValue->setPlaceholderText(u"value (comma-separated for 'in')"_s);
    if (existing) {
        lineValue->setText(existing->value);
    }

    layout->addRow(u"Field"_s, comboField);
    layout->addRow(u"Operator"_s, comboOp);
    layout->addRow(u"Value"_s, lineValue);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    layout->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);

    if (dlg->exec() != QDialog::Accepted) {
        dlg->deleteLater();
        return std::nullopt;
    }
    const QString field = comboField->currentText().trimmed();
    const QString op = comboOp->currentText();
    const QString value = lineValue->text().trimmed();
    dlg->deleteLater();
    if (field.isEmpty() || value.isEmpty()) {
        return std::nullopt;
    }
    return BackendTabularFilter{ field, op, value };
}

static QString filterDisplayText(const BackendTabularFilter &filter)
{
    if (filter.shape == u"box"_s) {
        const QString name = filter.name.trimmed().isEmpty() ? u"Box selection"_s : filter.name;
        return u"%1 · %2 box (%3, %4, %5)"_s.arg(
                name, filter.op, filter.fields.value(0), filter.fields.value(1),
                filter.fields.value(2));
    }
    if (filter.shape == u"sphere"_s) {
        const QString name = filter.name.trimmed().isEmpty() ? u"Sphere selection"_s : filter.name;
        return u"%1 · %2 sphere, r=%3 (%4, %5, %6)"_s.arg(
                name, filter.op, QString::number(filter.radius, 'g', 6),
                filter.fields.value(0), filter.fields.value(1), filter.fields.value(2));
    }
    return u"%1 %2 %3"_s.arg(filter.field, filter.op, filter.value);
}

// takenNames: the other regions' names. A new region is offered the first
// free "Region N", and a name already in use is refused: the list, the
// diagnostics and the backend tell regions apart by it.
static std::optional<BackendTabularFilter> showSpatialFilterDialog(
        QWidget *parent, const QStringList &fields, const std::array<double, 6> &bounds,
        const QStringList &takenNames, const BackendTabularFilter *existing = nullptr)
{
    auto *dlg = new QDialog(parent);
    dlg->setWindowTitle(existing ? u"Edit 3-D Region"_s : u"Select 3-D Region"_s);
    dlg->setModal(true);
    dlg->setMinimumWidth(420);
    auto *layout = new QFormLayout(dlg);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto *name = new QLineEdit(dlg);
    name->setPlaceholderText(u"e.g. Northern outflow"_s);
    name->setText(existing ? existing->name : visivo::selection::nextRegionName(takenNames));
    auto *shape = new QComboBox(dlg);
    shape->addItem(u"Box"_s, u"box"_s);
    shape->addItem(u"Sphere"_s, u"sphere"_s);
    if (existing)
        shape->setCurrentIndex(existing->shape == u"sphere"_s ? 1 : 0);
    auto *operation = new QComboBox(dlg);
    operation->addItem(u"Inside"_s, u"inside"_s);
    operation->addItem(u"Outside"_s, u"outside"_s);
    if (existing)
        operation->setCurrentIndex(existing->op == u"outside"_s ? 1 : 0);

    std::array<QComboBox *, 3> axes{};
    auto *axesWidget = new QWidget(dlg);
    auto *axesLayout = new QHBoxLayout(axesWidget);
    axesLayout->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < 3; ++i) {
        axes[i] = new QComboBox(axesWidget);
        axes[i]->addItems(fields);
        const QString wanted = existing ? existing->fields.value(i) : fields.value(i);
        axes[i]->setCurrentText(wanted);
        axesLayout->addWidget(axes[i]);
    }

    std::array<QDoubleSpinBox *, 6> values{};
    const auto makeValue = [dlg](double initial) {
        auto *spin = new QDoubleSpinBox(dlg);
        spin->setDecimals(8);
        spin->setRange(-std::numeric_limits<double>::max(),
                       std::numeric_limits<double>::max());
        spin->setValue(initial);
        return spin;
    };
    auto *boxWidget = new QWidget(dlg);
    auto *boxLayout = new QFormLayout(boxWidget);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < 3; ++i) {
        const double lo = existing && existing->shape == u"box"_s
                ? existing->minimum[i] : bounds[i * 2];
        const double hi = existing && existing->shape == u"box"_s
                ? existing->maximum[i] : bounds[i * 2 + 1];
        values[i * 2] = makeValue(lo);
        values[i * 2 + 1] = makeValue(hi);
        auto *range = new QWidget(boxWidget);
        auto *rangeLayout = new QHBoxLayout(range);
        rangeLayout->setContentsMargins(0, 0, 0, 0);
        rangeLayout->addWidget(values[i * 2]);
        rangeLayout->addWidget(values[i * 2 + 1]);
        boxLayout->addRow(QString(QChar(u'X' + i)) + u" min / max"_s, range);
    }

    std::array<QDoubleSpinBox *, 4> sphereValues{};
    auto *sphereWidget = new QWidget(dlg);
    auto *sphereLayout = new QFormLayout(sphereWidget);
    sphereLayout->setContentsMargins(0, 0, 0, 0);
    double diagonal2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double centre = existing && existing->shape == u"sphere"_s
                ? existing->centre[i] : (bounds[i * 2] + bounds[i * 2 + 1]) * 0.5;
        sphereValues[i] = makeValue(centre);
        sphereLayout->addRow(QString(QChar(u'X' + i)) + u" centre"_s, sphereValues[i]);
        const double extent = bounds[i * 2 + 1] - bounds[i * 2];
        diagonal2 += extent * extent;
    }
    sphereValues[3] = makeValue(existing && existing->shape == u"sphere"_s
                                        ? existing->radius : std::sqrt(diagonal2) * 0.25);
    sphereValues[3]->setMinimum(std::numeric_limits<double>::min());
    sphereLayout->addRow(u"Radius"_s, sphereValues[3]);

    layout->addRow(u"Name"_s, name);
    layout->addRow(u"Shape"_s, shape);
    layout->addRow(u"Keep"_s, operation);
    layout->addRow(u"Coordinates X / Y / Z"_s, axesWidget);
    layout->addRow(u"Box"_s, boxWidget);
    layout->addRow(u"Sphere"_s, sphereWidget);
    const auto updateShape = [shape, boxWidget, sphereWidget]() {
        const bool box = shape->currentData().toString() == u"box"_s;
        boxWidget->setVisible(box);
        sphereWidget->setVisible(!box);
    };
    QObject::connect(shape, QOverload<int>::of(&QComboBox::currentIndexChanged), dlg,
                     updateShape);
    updateShape();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    layout->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dlg, [dlg, name, takenNames]() {
        // Kept open on a clash, so the name can be changed in place.
        if (visivo::selection::isTakenName(name->text(), takenNames)) {
            QMessageBox::warning(dlg, u"Name in use"_s,
                                 u"Another 3-D region is already called \u201c%1\u201d. "
                                 u"Choose another name."_s.arg(name->text().trimmed()));
            name->setFocus();
            name->selectAll();
            return;
        }
        dlg->accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    if (dlg->exec() != QDialog::Accepted) {
        dlg->deleteLater();
        return std::nullopt;
    }

    BackendTabularFilter result;
    result.shape = shape->currentData().toString();
    result.name = name->text().trimmed();
    result.op = operation->currentData().toString();
    for (auto *axis : axes)
        result.fields.append(axis->currentText());
    if (result.shape == u"box"_s) {
        for (int i = 0; i < 3; ++i) {
            result.minimum[i] = values[i * 2]->value();
            result.maximum[i] = values[i * 2 + 1]->value();
            if (result.minimum[i] >= result.maximum[i]) {
                QMessageBox::warning(parent, u"Invalid Region"_s,
                                     u"Every box minimum must be below its maximum."_s);
                dlg->deleteLater();
                return std::nullopt;
            }
        }
    } else {
        for (int i = 0; i < 3; ++i)
            result.centre[i] = sphereValues[i]->value();
        result.radius = sphereValues[3]->value();
    }
    dlg->deleteLater();
    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
// Construction / destruction
// ─────────────────────────────────────────────────────────────────────────────

bool vtkWindowCatalogue3D::s_openingStep = false;
int vtkWindowCatalogue3D::s_snapshotPollSeconds = 60;

vtkWindowCatalogue3D::vtkWindowCatalogue3D(const QString &filepath, const QString &backendUrl,
                                           const QString &backendToken, const QStringList &paths,
                                           const Catalogue3DLabel &label, QWidget *parent,
                                           vtkWindowCatalogue3D *comparisonSource)
    : QMainWindow(parent)
    , ui(new Ui::vtkWindowCatalogue3D)
    , filepath(filepath)
    , backendUrl(backendUrl)
    , backendToken(backendToken)
    , m_cataloguePaths(paths)
    , m_openedByStep(s_openingStep)
    , m_copilotRouteKey(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    // Cmd+W closes it, as the title bar's button does (WindowCloseShortcut.h).
    visivo::installCloseWindowShortcut(this);
    // Before anything shows a name: the title and the chrome are built from it.
    this->m_label = label;
    this->m_label.displayName = this->m_label.displayName.trimmed();
    this->m_madeAsPeer = comparisonSource != nullptr;
    // Session Data lists what this window owns; a pane takes the scope of its host (#604).
    this->m_ownerScope = ProductRegistry::instance().newOwnerScope();
    ui->setupUi(this);
    this->buildControlPages();

    // ── Connect background filter watcher ─────────────────────────────────────
    QObject::connect(&this->filterWatcher, &QFutureWatcher<Catalogue3DFilterTaskResult>::finished,
                     this, [this]() {
                         this->filterBusy = false;
                         // A filter the user applied here: its answer goes to the linked panes.
                         const bool shareFilter = std::exchange(this->m_shareFilterResult, false);
                         // The background query for the first rows' other
                         // columns, if this was it: read by buildScene() (the
                         // camera stays), cleared on every way out.
                         const bool hydration = this->m_hydratingAttributes;
                         const auto hydrationDone = qScopeGuard(
                                 [this]() { this->m_hydratingAttributes = false; });
                         // Re-enable filter controls
                         if (this->btnFilterApply) {
                             this->btnFilterApply->setEnabled(true);
                         }
                         if (this->btnFilterAdd) {
                             this->btnFilterAdd->setEnabled(true);
                         }
                         if (this->btnFilterAddSpatial) {
                             this->btnFilterAddSpatial->setEnabled(this->m_cartesian);
                         }
                         if (this->filterStatusLabel) {
                             this->filterStatusLabel->setText({});
                         }

                         const auto result = this->filterWatcher.result();
                         if (!result.valid) {
                             if (this->m_loadIndicator)
                                 this->m_loadIndicator->hide();
                             // The rows on screen are still the previous
                             // filters': so is the Remote view again.
                             if (this->m_appliedFilters.fail()) {
                                 this->pushRemoteState();
                                 emit appliedFiltersChanged(this->m_appliedFilters.filters());
                             }
                             if (std::exchange(this->m_awaitingHydration, false)) {
                                 // The views waiting on these columns stop
                                 // waiting: they keep the rows they have.
                                 this->shareHydratedRows(HydrationShare::StopWaiting);
                             }
                             DiagnosticsManager::instance()->publish(
                                     DiagnosticsLevel::Warning, DiagnosticsCategory::Remote,
                                     u"Catalogue3D"_s,
                                     u"Filter failed: "_s + result.error,
                                     this->remoteDatasetId, this->remoteSessionId, u"filter"_s);
                             if (hydration) {
                                 // A background load: said, not put up as a
                                 // box (a step's window during Play, too).
                                 this->statusBar()->showMessage(
                                         u"The particles' other quantities were not loaded: %1"_s
                                                 .arg(result.error),
                                         10000);
                                 return;
                             }
                             if (isSessionExpiryError(result.error)) {
                                 QMessageBox msg(this);
                                 msg.setWindowTitle(u"Session Expired"_s);
                                 msg.setText(
                                         u"The backend session for this dataset has expired.\n"
                                         u"The dataset needs to be reopened before continuing."_s);
                                 auto *btnReopen = msg.addButton(
                                         u"Re-open Dataset"_s, QMessageBox::AcceptRole);
                                 msg.addButton(QMessageBox::Cancel);
                                 msg.exec();
                                 if (msg.clickedButton() == btnReopen) {
                                     const QString path = this->filepath;
                                     emit reopenRequested(path, this->m_cataloguePaths);
                                     this->close();
                                 }
                             } else {
                                 QMessageBox::warning(this, u"Filter error"_s, result.error);
                             }
                             return;
                         }

                         // The selected source by a key that outlives its
                         // index: the filter replaces every row (issue #298).
                         const CatalogueSelection::Key selected = CatalogueSelection::keyOf(
                                 this->entries, this->schema, this->selectedIndex);
                         this->entries = result.entries;
                         this->unplacedEntries = result.unplaced;
                         if (this->m_appliedFilters.succeed())
                             emit appliedFiltersChanged(this->m_appliedFilters.filters());
                         // Update pagination state
                         // By rows consumed: rows skipped for bad coordinates
                         // must not be fetched again by the next page.
                         this->m_currentOffset = result.returnedRows;
                         this->m_sampleStep = result.step;
                         this->m_samplePhase = 1;
                         this->m_sampleLimit = result.limit;
                         this->m_totalCount = result.totalRows;
                         // Auto follows the rows: on the backend while it has
                         // more than are loaded here.
                         QTimer::singleShot(0, this,
                                            [this]() { this->applyRenderMode(this->m_renderMode); });
                         const bool hasMore = this->hasMoreRows();
                         if (this->btnLoadAll)
                             this->btnLoadAll->setVisible(hasMore);
                         if (this->btnLoadMore) {
                             this->btnLoadMore->setVisible(hasMore);
                             this->btnLoadMore->setEnabled(true);
                             this->btnLoadMore->setText(
                                     QStringLiteral("Load more (%1 remaining)")
                                             .arg(this->m_totalCount - this->m_currentOffset));
                         }

                         // Re-apply the active coordinate frame: the parser always
                         // produces FK5/J2000 scene positions; convert to Galactic if needed.
                         this->applyFrameToEntries();
                         this->reapplyCosmologyAfterReload();
                         ui->labelStatus->setText(result.statusMsg);
                         if (this->filterStatusLabel) {
                             this->filterStatusLabel->setText(result.statusMsg);
                         }

                         DiagnosticsManager::instance()->publish(
                                 DiagnosticsLevel::Info, DiagnosticsCategory::Remote,
                                 u"Catalogue3D"_s,
                                 QStringLiteral("Filter applied: %1 of %2 sources loaded.")
                                         .arg(result.entries.size())
                                         .arg(result.totalRows),
                                 this->remoteDatasetId, this->remoteSessionId, u"filter"_s);

                         if (this->m_loadMessage)
                             this->m_loadMessage->setText(
                                     u"Preparing the scene for %L1 sources…"_s
                                             .arg(this->entries.size()));

                         // Rebuild the VTK scene with the filtered data
                         this->renderer->RemoveAllViewProps();
                         this->morphologyNames.clear();
                         this->morphologyIndexOf.clear();
                         this->labelActors.clear();
                         this->shellActors.clear();
                         this->mappedPositions.reset();
                         this->hoveredIndex = -1;
                         // Still selected when the filter kept it, else none.
                         this->selectedIndex = CatalogueSelection::indexOf(
                                 this->entries, this->schema, selected);
                         if (!this->entries.empty()) {
                             // The background load brings the same rows.
                             this->buildScene(hydration
                                                      ? SnapshotTimelineSteps::Rebuild::SameRows
                                                      : SnapshotTimelineSteps::Rebuild::NewRows);
                             this->buildLabels();
                         }
                         this->refreshCatalogueTable();
                         // The other columns have arrived: the colour that was
                         // constant on the first paint's one column may now be
                         // replaced by one that varies (#563).
                         if (hydration && this->m_defaultColourPending)
                             this->chooseDefaultColour();
                         // The command bar counts what is on screen, so it has to
                         // follow a filter: it used to keep claiming the number
                         // the window opened with.
                         this->refreshViewerChrome();
                         this->refreshSelectionAfterReplacement();
                         this->renderWindow->Render();
                         if (this->m_loadIndicator)
                             this->m_loadIndicator->hide();
                         // Any query answered here brings every column; the
                         // views waiting on this one take its rows when they
                         // are the same rows, else ask for their own.
                         if (std::exchange(this->m_awaitingHydration, false))
                             this->shareHydratedRows(hydration ? HydrationShare::Rows
                                                               : HydrationShare::LoadOwn);
                         if (shareFilter && !hydration) {
                             this->m_rowsRevision = this->m_ownFilterRevision;
                             // Shared only while it is the newest filter this pane
                             // knows: a newer one from another pane, waiting to be
                             // adopted here, must not be replaced by it.
                             if (this->m_ownFilterRevision == this->m_filterRevision) {
                                 this->m_filterShareSource = nullptr;
                                 this->shareFilteredRows();
                             }
                         }
                     });

    // ── Connect "load more" watcher ───────────────────────────────────────────
    QObject::connect(
            &this->m_loadMoreWatcher, &QFutureWatcher<Catalogue3DFilterTaskResult>::finished,
            this, [this]() {
                this->m_loadingMore = false;

                const auto result = this->m_loadMoreWatcher.result();
                if (!result.valid) {
                    if (isSessionExpiryError(result.error)) {
                        // Auto-recover: reopen the dataset and retry without
                        // interrupting the user.
                        this->autoReopenThenLoadMore();
                    } else {
                        if (this->filterStatusLabel) {
                            this->filterStatusLabel->setText(
                                    u"Load more failed: "_s + result.error);
                        }
                        if (this->btnLoadMore) {
                            this->btnLoadMore->setEnabled(true);
                            this->btnLoadMore->setText(
                                    QStringLiteral("Load more (%1 remaining)")
                                            .arg(this->m_totalCount - this->m_currentOffset));
                        }
                    }
                    return;
                }

                // Appending keeps the indices, but the key says so for sure.
                const CatalogueSelection::Key selected = CatalogueSelection::keyOf(
                        this->entries, this->schema, this->selectedIndex);
                // Append new entries
                // (A change: the rows of the panes that shared them stay as they were.)
                auto &rows = this->entries.mut();
                rows.insert(rows.end(), result.entries.begin(), result.entries.end());
                auto &unplaced = this->unplacedEntries.mut();
                unplaced.insert(unplaced.end(), result.unplaced.begin(), result.unplaced.end());
                this->m_currentOffset += result.returnedRows;   // rows consumed, skipped ones too
                if (this->m_sampleStep > 1)
                    ++this->m_samplePhase;   // the next disjoint sample
                this->m_totalCount = result.totalRows;
                QTimer::singleShot(0, this,
                                   [this]() { this->applyRenderMode(this->m_renderMode); });

                // Re-apply coordinate frame for the newly appended entries
                this->applyFrameToEntries();
                this->reapplyCosmologyAfterReload();

                const bool hasMore = this->hasMoreRows();
                if (this->btnLoadAll)
                    this->btnLoadAll->setVisible(hasMore);
                if (this->btnLoadMore) {
                    this->btnLoadMore->setVisible(hasMore);
                    this->btnLoadMore->setEnabled(true);
                    this->btnLoadMore->setText(
                            QStringLiteral("Load more (%1 remaining)")
                                    .arg(this->m_totalCount - this->m_currentOffset));
                }
                const QString statusMsg =
                        QStringLiteral("Loaded %1 of %2 sources.")
                                .arg(this->entries.size() + this->unplacedEntries.size())
                                .arg(this->m_totalCount);
                ui->labelStatus->setText(statusMsg);
                if (this->filterStatusLabel) {
                    this->filterStatusLabel->setText(statusMsg);
                }

                // Rebuild the scene with all entries (including appended)
                this->renderer->RemoveAllViewProps();
                this->morphologyNames.clear();
                this->morphologyIndexOf.clear();
                this->labelActors.clear();
                this->shellActors.clear();
                this->mappedPositions.reset();
                this->hoveredIndex  = -1;
                this->selectedIndex = CatalogueSelection::indexOf(
                        this->entries, this->schema, selected);
                if (!this->entries.empty()) {
                    this->buildScene();
                    this->buildLabels();
                }
                this->refreshCatalogueTable();
                this->refreshViewerChrome();   // another page of sources changes the count
                this->refreshSelectionAfterReplacement();
                this->renderWindow->Render();
            });

    ui->labelStatus->setToolTip(
            u"3D positions use RA/Dec + redshift or distance. Source geometry is parametric."_s);

    // ── Connect auto-reopen watcher ───────────────────────────────────────────
    QObject::connect(&this->m_reopenWatcher, &QFutureWatcher<BackendCatalogueInfo>::finished,
                     this, [this]() {
                         const auto result = this->m_reopenWatcher.result();
                         if (!result.valid) {
                             if (this->filterStatusLabel)
                                 this->filterStatusLabel->setText(
                                         u"Reconnect failed: "_s + result.error);
                             if (this->btnLoadMore) {
                                 this->btnLoadMore->setEnabled(true);
                                 this->btnLoadMore->setText(
                                         QStringLiteral("Load more (%1 remaining)")
                                                 .arg(this->m_totalCount - this->m_currentOffset));
                             }
                             return;
                         }
                         // The old dataset went with its expired session:
                         // nothing to close, only no longer held here.
                         visivo::DatasetUsers::instance().release(
                                 this->backendUrl, this->remoteSessionId, this->remoteDatasetId);
                         this->remoteDatasetId = result.datasetId;
                         this->remoteSessionId = result.sessionId;
                         visivo::DatasetUsers::instance().acquire(
                                 this->backendUrl, this->remoteSessionId, this->remoteDatasetId);
                         if (this->m_copilot) {
                             this->m_copilot->setDatasetId(this->remoteDatasetId);
                             this->m_copilot->setActionTarget(this->m_copilotRouteKey);
                             CopilotActionRouter::instance()->registerTarget(
                                     this->remoteDatasetId, this,
                                     [this](const QList<QJsonObject> &acts) {
                                         this->applyCopilotActions(acts);
                                     },
                                     [this]() { this->undoCopilotActions(); },
                                     this->m_copilotRouteKey);
                         }
                         // The window is on a NEW session now: the status rail
                         // and the Inspector both named the expired one until
                         // this was added.
                         this->refreshViewerChrome();
                         // So did an open headset dialog: its link, code
                         // and hub requests carried the expired session.
                         this->pushSessionToVrDialog();
                         if (this->filterStatusLabel)
                             this->filterStatusLabel->setText({});
                         this->loadMoreEntries();
                     });

    BackendClient client(backendUrl, backendToken);
    bool hydrateParticleAttributes = false;
    const QString catFormat = catalogueFormatForPath(filepath);
    // A window the user opens: a VBT is read as the backend was last told,
    // and warned again when its header looks wrong (issue #165).
    client.setUseRememberedVbtByteOrder(false);
    BackendCatalogueInfo opened;
    if (comparisonSource) {
        // A comparison is another rendering of the exact same loaded rows.
        // Reopening a 45-million-particle snapshot here would repeat the
        // expensive scan and create a second backend dataset for no benefit.
        this->remoteDatasetId = comparisonSource->remoteDatasetId;
        this->remoteSessionId = comparisonSource->remoteSessionId;
        visivo::DatasetUsers::instance().acquire(this->backendUrl, this->remoteSessionId,
                                                 this->remoteDatasetId);
        this->m_cartesian = comparisonSource->m_cartesian;
        this->m_skyCoordinates = comparisonSource->m_skyCoordinates;
        this->m_pointTable = comparisonSource->m_pointTable;
        this->m_particlesByRule = comparisonSource->m_particlesByRule;
        this->m_tableFormat = comparisonSource->m_tableFormat;
        this->m_snapshotMetadata = comparisonSource->m_snapshotMetadata;
        this->m_componentMetadata = comparisonSource->m_componentMetadata;
        this->m_snapshotComponents = comparisonSource->m_snapshotComponents;
        this->m_componentRows = comparisonSource->m_componentRows;
        this->m_serverSideRendering = comparisonSource->m_serverSideRendering;
        this->m_tableRows = comparisonSource->m_tableRows;
        this->schema = comparisonSource->schema;
        this->rawHeaders = comparisonSource->rawHeaders;
        // The same rows, not a copy of them: the panes of a comparison hold the particles once.
        this->entries = comparisonSource->entries;
        this->unplacedEntries = comparisonSource->unplacedEntries;
        this->m_geometryDonor = comparisonSource;
        this->m_currentOffset = comparisonSource->m_currentOffset;
        this->m_sampleStep = comparisonSource->m_sampleStep;
        this->m_samplePhase = comparisonSource->m_samplePhase;
        this->m_sampleLimit = comparisonSource->m_sampleLimit;
        this->m_pageSize = comparisonSource->m_pageSize;
        this->m_totalCount = comparisonSource->m_totalCount;
        this->activeFilters = comparisonSource->activeFilters;
        this->m_appliedFilters.adopt(comparisonSource->m_appliedFilters.settled());
        // Its splats are those of the table with no filter, as the source's.
        std::copy(std::begin(comparisonSource->m_splatBounds),
                  std::end(comparisonSource->m_splatBounds), std::begin(this->m_splatBounds));
        this->m_splatCount = comparisonSource->m_splatCount;
        this->m_splatBasisKey = comparisonSource->m_splatBasisKey;
        // The source's rows may still lack the columns its background query
        // is bringing: this view takes them from it when they arrive.
        this->m_awaitingHydration = comparisonSource->m_awaitingHydration;
        this->detectVelocityColumns();
    } else {
        opened = this->m_cataloguePaths.size() > 1
                ? client.openCatalogue(this->m_cataloguePaths, catFormat)
                : client.openCatalogue(filepath, catFormat);
    }
    // A VBT whose values look like the other byte order than its header says
    // (issue #165): ask, and open it again in the order chosen. A button's
    // answer is remembered, and the automatic reopen after a session expiry
    // (autoReopenThenLoadMore, a client left at its default) sends it; after
    // Escape nothing is sent, and the backend reads the file as it does now.
    if (!comparisonSource && opened.valid
        && visivo::askVbtByteOrder(this, backendUrl, filepath, opened.byteOrderWarning,
                                   opened.byteOrder, &this->m_byteOrderPromptMs)) {
        // The first answer's dataset is closed by the backend as the order
        // changes: no orphan is left behind.
        client.setUseRememberedVbtByteOrder(true);
        opened = this->m_cataloguePaths.size() > 1
                ? client.openCatalogue(this->m_cataloguePaths, catFormat)
                : client.openCatalogue(filepath, catFormat);
    }
    if (comparisonSource) {
        const int loadedRows = static_cast<int>(entries.size() + unplacedEntries.size());
        ui->labelStatus->setText(
                u"Comparison view · %1 of %2 rows · shared backend dataset."_s
                        .arg(loadedRows).arg(this->m_totalCount));
    } else if (!opened.valid) {
        // Before the box: its reading time is not the open's ("Last 5 jobs").
        this->m_openFailedAtMs = QDateTime::currentMSecsSinceEpoch();
        this->m_openError = opened.error;
        if (!this->m_openedByStep) {
            // The opener's busy indicator is not up behind the box (#159).
            const visivo::BusyPause box;
            // A run still writing the snapshot (#601) is no error to report.
            if (visivo::snapshot::isBeingWrittenMessage(opened.error))
                QMessageBox::information(this, u"Snapshot still being written"_s, opened.error);
            else
                QMessageBox::critical(this, u"Catalogue Error"_s, opened.error);
        }
        ui->labelStatus->setText(u"Load error: "_s + opened.error);
    } else {
        this->remoteDatasetId = opened.datasetId;
        this->remoteSessionId = opened.sessionId;
        // Held until the window closes (closeEvent releases it).
        visivo::DatasetUsers::instance().acquire(this->backendUrl, this->remoteSessionId,
                                                 this->remoteDatasetId);
        // A VBT point table can be drawn on the backend (issue #83).
        this->m_cartesian = opened.coordSystem == u"cartesian"_s;
        this->m_skyCoordinates = opened.coordSystem == u"sky"_s && !opened.raField.isEmpty()
                                 && !opened.decField.isEmpty();
        // A simulation's particles (a VBT of points, a snapshot's particle
        // type, issue #31), as the backend read them; an older backend says
        // nothing and the name decides.
        this->m_pointTable = opened.particles || catalogueFormatForPath(filepath) == u"vbt"_s;
        // A plain table of positions holding particles (an IPAC or CSV export
        // of a snapshot, issue #414): by its columns and size, or as the user
        // marked the file.
        this->m_particleChoiceOffered = !this->m_pointTable && this->m_cartesian;
        if (this->m_particleChoiceOffered) {
            QStringList columns;
            for (const auto &field : opened.fields)
                columns << field.name;
            QSettings settings;
            this->m_pointTable = visivo::particles::treatAsParticles(
                    visivo::particles::rememberedChoice(settings, filepath), columns,
                    opened.numRows);
            this->m_particlesByRule = this->m_pointTable;
        }
        this->m_tableFormat = opened.format.isEmpty() ? catFormat : opened.format;
        // A snapshot opened by a file of it is known by its particle type's
        // reference: Session Data, Recent and the headset reopen that.
        if (opened.particles && visivo::isFieldReference(opened.path)
            && opened.path != filepath && this->m_cataloguePaths.size() <= 1)
            this->filepath = opened.path;
        visivo::rememberFieldNames(opened.components);
        this->m_snapshotMetadata = opened.snapshot;
        this->m_componentMetadata = opened.component;
        this->m_snapshotComponents = opened.components;
        this->m_componentRows = opened.componentRows;
        // Any catalogue the backend can draw (sky or cartesian), issue #83.
        this->m_serverSideRendering = opened.serverSideRenderingAvailable;
        this->m_tableRows = opened.numRows;
        // On the FIRST open the copilot does not exist yet — it is the
        // Inspector's tab, and the Inspector is installed once this load has
        // finished (setupWorkspaceDocks does the same wiring there). This branch
        // still matters for a re-open into a live window.
        if (this->m_copilot) {
            this->m_copilot->setDatasetId(this->remoteDatasetId);
            this->m_copilot->setActionTarget(this->m_copilotRouteKey);
            CopilotActionRouter::instance()->registerTarget(
                    this->remoteDatasetId, this,
                    [this](const QList<QJsonObject> &acts) { this->applyCopilotActions(acts); },
                    [this]() { this->undoCopilotActions(); }, this->m_copilotRouteKey);
        }
        this->schema.headers.clear();
        this->schema.fields.clear();
        this->schema.fields.reserve(opened.fields.size());
        this->schema.raFieldName = opened.raField;
        this->schema.decFieldName = opened.decField;
        this->schema.xFieldName = opened.xField;
        this->schema.yFieldName = opened.yField;
        this->schema.zFieldName = opened.zField;
        for (const auto &field : opened.fields) {
            this->schema.fields.push_back({ field.name, field.type });
            this->schema.headers.append(field.name);
        }
        this->rawHeaders = this->schema.headers;
        // Detect vx/vy/vz now (before buildScene/updateColorMapping) so a
        // "Speed |v|" colour mapping never uses stale column indices.
        this->detectVelocityColumns();

        BackendTabularQueryRequest qreq;
        qreq.datasetId = this->remoteDatasetId;
        qreq.randomSample = true;
        if (opened.particles) {
            // Bound first-paint cost by values, not only rows. Random sampling
            // still spans the entire snapshot; later phases refine it.
            constexpr int initialCellBudget = 850000;
            const int fields = std::max(1, static_cast<int>(opened.fields.size()));
            qreq.limit = std::clamp(initialCellBudget / fields, 10000, 100000);
            qreq.limit = std::max(10000, qreq.limit / 5000 * 5000);
            this->m_pageSize = qreq.limit;

            // First paint needs positions and one meaningful scalar, not every
            // run-specific field.  The deterministic random sample is queried
            // again in the background below to hydrate its complete rows.
            const auto appendField = [&qreq](const QString &name) {
                if (!name.isEmpty() && !qreq.fields.contains(name))
                    qreq.fields.append(name);
            };
            appendField(opened.xField);
            appendField(opened.yField);
            appendField(opened.zField);
            const QStringList preferred{ u"rho"_s, u"density"_s, u"temperature"_s,
                                         u"mass"_s, u"u"_s, u"sfr"_s, u"age"_s };
            for (const QString &wanted : preferred) {
                const auto it = std::find_if(
                        opened.fields.cbegin(), opened.fields.cend(),
                        [&wanted](const auto &field) {
                            return field.name.compare(wanted, Qt::CaseInsensitive) == 0;
                        });
                if (it != opened.fields.cend()) {
                    appendField(it->name);
                    break;
                }
            }
            hydrateParticleAttributes = qreq.fields.size() < opened.fields.size();
            this->m_awaitingHydration = hydrateParticleAttributes;
        }
        const auto subset = client.queryTabularCatalogue(qreq);
        this->m_sampleStep = subset.step;
        this->m_samplePhase = 1;
        this->m_sampleLimit = qreq.limit;
        const auto parsed = Catalogue3DParser::parseBackendSubset(this->schema, subset.rows, subset.rowIndex);
        if (!subset.valid || !parsed.valid) {
            const QString error = !subset.valid ? subset.error : parsed.errorMessage;
            this->m_openFailedAtMs = QDateTime::currentMSecsSinceEpoch();
            this->m_openError = error;
            if (!this->m_openedByStep) {
                const visivo::BusyPause box;
                QMessageBox::critical(this, u"Catalogue Error"_s, error);
            }
            ui->labelStatus->setText(u"Load error: "_s + error);
        } else {
            this->entries = parsed.entries;
            // Rows with no distance are listed, not drawn (issue #265); a table
            // of them only still opens, to show which they are and why.
            this->unplacedEntries = parsed.unplaced;
            // The first page is a page like any other: what the backend holds
            // beyond it is what Load more brings, and what a row message for
            // a row not loaded yet is told about. Without the total the window
            // believed it held the whole table.
            this->m_currentOffset = subset.returnedRows > 0
                    ? subset.returnedRows
                    : static_cast<int>(subset.rows.size());
            this->m_totalCount = subset.totalRows;
            // Apply the active coordinate frame (FK5_J2000 is the parser default;
            // this is a no-op on startup since comboFrame defaults to FK5_J2000).
            this->applyFrameToEntries();
            // The rows loaded count the unplaced ones too, or a table loaded
            // whole would read "43507 of 43533" as if a page were missing.
            const int loadedRows = static_cast<int>(entries.size() + unplacedEntries.size());
            QString loaded = this->m_totalCount > loadedRows
                    ? QStringLiteral("Loaded %1 of %2 sources").arg(loadedRows).arg(this->m_totalCount)
                    : QStringLiteral("Loaded %1 sources").arg(loadedRows);
            if (!unplacedEntries.empty())
                loaded += QStringLiteral(", %1 unplaced (no distance)").arg(unplacedEntries.size());
            // A positional catalogue with no redshift at all: say why the scene is empty.
            if (entries.empty() && !parsed.errorMessage.isEmpty())
                loaded = QStringLiteral("%1 (%2)").arg(parsed.errorMessage.chopped(1), loaded);
            if (parsed.skippedEntries > 0) {
                ui->labelStatus->setText(QStringLiteral("%1 (%2 rows skipped).")
                                                 .arg(loaded)
                                                 .arg(parsed.skippedEntries));
            } else {
                ui->labelStatus->setText(loaded + u'.');
            }
        }
    }

    this->updateWindowTitle();
    this->updateLoadMoreButtons();

    // The same command bar and status rail as the image and cube viewers. Built
    // here rather than in setupUi() because the kind tag names the number of
    // sources, which is only known once the catalogue has been read.
    this->setupViewerChrome();

    // ── VTK scene ────────────────────────────────────────────────────────────
    setupRenderer();
    this->setupRemoteRendering();
    // A snapshot of several particle types offers them in one picture (#394).
    if (this->m_componentsCheck)
        this->m_componentsCheck->setVisible(this->componentsAvailable());
    if (!entries.empty()) {
        buildScene();
        buildLabels();
    }
    // Auto: drawn on the backend when it has more rows than this window loaded.
    QTimer::singleShot(0, this, [this]() { this->applyRenderMode(this->m_renderMode); });
    this->ensureCatalogueDock();
    this->populateMappingControls();
    this->refreshCatalogueTable();
    this->applyPointTableLayout();
    this->choosePointTableDefaults();
    if (hydrateParticleAttributes) {
        // Let Qt present the lightweight scene first.  Attribute hydration is
        // then ordinary asynchronous filtering with no filters: the fixed RNG
        // returns the same row indices and the watcher atomically replaces the
        // partial rows once all columns have arrived.
        QTimer::singleShot(0, this, [this]() { this->startAttributeHydration(); });
    }

    // ── Filter signal/slot connections ───────────────────────────────────────
    // Widgets (filterList, btnFilter*, filterStatusLabel, btnLoadMore) were
    // created in setupSidebar().  Here we only wire interactions that require
    // filterableFields, which comes from the schema populated above.
    {
        // Build the list of filterable field names (non-string fields preferred).
        QStringList filterableFields;
        for (const auto &field : this->schema.fields) {
            if (field.type != QStringLiteral("string")) {
                filterableFields.append(field.name);
            }
        }
        if (filterableFields.isEmpty()) {
            filterableFields = this->schema.headers; // fallback: all fields
        }

        const auto coordinateFields = [this]() {
            const auto fieldFor = [this](const QString &key, const QString &fallback) {
                if (key.startsWith(u"raw:"_s))
                    return this->rawHeaders.value(key.mid(4).toInt(), fallback);
                return fallback;
            };
            return QStringList{
                    fieldFor(this->mapXKey, this->schema.xFieldName),
                    fieldFor(this->mapYKey, this->schema.yFieldName),
                    fieldFor(this->mapZKey, this->schema.zFieldName),
            };
        };
        if (this->btnFilterAddSpatial) {
            this->btnFilterAddSpatial->setEnabled(this->m_cartesian);
            if (!this->m_cartesian) {
                this->btnFilterAddSpatial->setToolTip(
                        u"3-D region selection currently requires Cartesian coordinates."_s);
            }
        }
        for (const BackendTabularFilter &filter : this->activeFilters)
            this->filterList->addItem(filterDisplayText(filter));

        // Filter: Add
        QObject::connect(this->btnFilterAdd, &QPushButton::clicked, this,
                         [this, filterableFields]() {
                             const auto filter = showAddFilterDialog(this, filterableFields);
                             if (!filter) {
                                 return;
                             }
                             this->activeFilters.push_back(*filter);
                             this->filterList->addItem(filterDisplayText(*filter));
                             DiagnosticsManager::instance()->publish(
                                     DiagnosticsLevel::Info, DiagnosticsCategory::Remote,
                                     QStringLiteral("Catalogue3D"),
                                     QStringLiteral("Filter added: %1 %2 %3")
                                             .arg(filter->field, filter->op, filter->value),
                                     this->remoteDatasetId, this->remoteSessionId,
                                     QStringLiteral("filter"));
                         });
        // Named spatial selection over the complete Cartesian dataset.
        QObject::connect(this->btnFilterAddSpatial, &QPushButton::clicked, this,
                         [this, filterableFields, coordinateFields]() {
                             std::array<double, 6> bounds{ -1.0, 1.0, -1.0, 1.0, -1.0, 1.0 };
                             if (this->sourcePoints && this->sourcePoints->GetNumberOfPoints() > 0) {
                                 double current[6];
                                 this->sourcePoints->GetBounds(current);
                                 bool valid = true;
                                 for (int i = 0; i < 3; ++i)
                                     valid = valid && std::isfinite(current[i * 2])
                                             && std::isfinite(current[i * 2 + 1])
                                             && current[i * 2] < current[i * 2 + 1];
                                 if (valid)
                                     std::copy(std::begin(current), std::end(current), bounds.begin());
                             }
                             QStringList fields = filterableFields;
                             const QStringList coordinates = coordinateFields();
                             for (auto it = coordinates.crbegin(); it != coordinates.crend(); ++it) {
                                 fields.removeAll(*it);
                                 fields.prepend(*it);
                             }
                             const auto filter = showSpatialFilterDialog(
                                     this, fields, bounds,
                                     visivo::selection::regionNames(this->activeFilters));
                             if (!filter)
                                 return;
                             this->activeFilters.push_back(*filter);
                             this->filterList->addItem(filterDisplayText(*filter));
                             DiagnosticsManager::instance()->publish(
                                     DiagnosticsLevel::Info, DiagnosticsCategory::Remote,
                                     u"Catalogue3D"_s,
                                     u"Spatial selection added: "_s + filterDisplayText(*filter),
                                     this->remoteDatasetId, this->remoteSessionId, u"filter"_s);
                         });
        // Filter: Edit on double-click
        QObject::connect(
                this->filterList, &QListWidget::itemDoubleClicked, this,
                [this, filterableFields](QListWidgetItem *item) {
                    if (!item || !this->filterList) {
                        return;
                    }
                    const int row = this->filterList->row(item);
                    if (row < 0 || row >= static_cast<int>(this->activeFilters.size())) {
                        return;
                    }
                    const BackendTabularFilter &current = this->activeFilters[row];
                    std::optional<BackendTabularFilter> updated;
                    if (current.isSpatial()) {
                        std::array<double, 6> bounds{ -1.0, 1.0, -1.0, 1.0, -1.0, 1.0 };
                        if (this->sourcePoints && this->sourcePoints->GetNumberOfPoints() > 0) {
                            double currentBounds[6];
                            this->sourcePoints->GetBounds(currentBounds);
                            std::copy(std::begin(currentBounds), std::end(currentBounds),
                                      bounds.begin());
                        }
                        updated = showSpatialFilterDialog(
                                this, filterableFields, bounds,
                                visivo::selection::regionNames(this->activeFilters, row),
                                &current);
                    } else {
                        updated = showAddFilterDialog(this, filterableFields, &current);
                    }
                    if (!updated) {
                        return;
                    }
                    this->activeFilters[row] = *updated;
                    item->setText(filterDisplayText(*updated));
                    DiagnosticsManager::instance()->publish(
                            DiagnosticsLevel::Info, DiagnosticsCategory::Remote,
                            QStringLiteral("Catalogue3D"),
                            QStringLiteral("Filter [%1] edited: %2")
                                    .arg(row).arg(filterDisplayText(*updated)),
                            this->remoteDatasetId, this->remoteSessionId,
                            QStringLiteral("filter"));
                });
        // Filter: Remove selected
        QObject::connect(this->btnFilterRemove, &QPushButton::clicked, this, [this]() {
            if (!this->filterList) {
                return;
            }
            const int row = this->filterList->currentRow();
            if (row < 0 || row >= static_cast<int>(this->activeFilters.size())) {
                return;
            }
            const BackendTabularFilter removed = this->activeFilters[row];
            this->activeFilters.erase(this->activeFilters.begin() + row);
            delete this->filterList->takeItem(row);
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Info, DiagnosticsCategory::Remote,
                    QStringLiteral("Catalogue3D"),
                    QStringLiteral("Filter removed: %1 %2 %3").arg(removed.field, removed.op,
                                                                    removed.value),
                    this->remoteDatasetId, this->remoteSessionId, QStringLiteral("filter"));
        });
        // Filter: Clear all
        QObject::connect(this->btnFilterClearAll, &QPushButton::clicked, this, [this]() {
            const int count = static_cast<int>(this->activeFilters.size());
            this->activeFilters.clear();
            if (this->filterList) {
                this->filterList->clear();
            }
            if (count > 0) {
                DiagnosticsManager::instance()->publish(
                        DiagnosticsLevel::Info, DiagnosticsCategory::Remote,
                        QStringLiteral("Catalogue3D"),
                        QStringLiteral("%1 filter(s) cleared.").arg(count),
                        this->remoteDatasetId, this->remoteSessionId, QStringLiteral("filter"));
            }
        });
        // Filter: Apply
        QObject::connect(this->btnFilterApply, &QPushButton::clicked, this,
                         &vtkWindowCatalogue3D::applyFilter);

        // ── View menu: catalogue dock toggle ─────────────────────────────────
        if (this->catalogueDock) {
            this->catalogueDock->toggleViewAction()->setText(u"Catalogue Data"_s);
            ui->menuView->addAction(this->catalogueDock->toggleViewAction());
        }

        // ── Tools menu: the cosmology calculator (issue #29) ─────────────────
        // Opened on the model the sources are placed with; it is also where
        // the Custom entry of the Model selector is defined.
        {
            auto *toolsMenu = new QMenu(u"Tools"_s, this);
            toolsMenu->setToolTipsVisible(true);
            this->menuBar()->insertMenu(ui->menuView->menuAction(), toolsMenu);
            auto *actionCalculator = toolsMenu->addAction(u"Cosmology Calculator…"_s);
            actionCalculator->setToolTip(
                    u"Distances, lookback time, age and kpc per arcsecond for any "
                    u"redshift under this window's cosmology, or a custom one."_s);
            QObject::connect(actionCalculator, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::openCosmologyCalculator);
            // The same table in a Quest headset, in this backend session (issue #190).
            auto *actionVr = toolsMenu->addAction(u"Open in VR Headset…"_s);
            actionVr->setToolTip(u"Draw these points in a Meta Quest connected by USB "
                                 u"(WebXR page), refined by the backend when still."_s);
            QObject::connect(actionVr, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::openInVrHeadset);
            auto *actionCompare = toolsMenu->addAction(u"Compare Quantity…"_s);
            actionCompare->setToolTip(
                    u"Open another physical quantity of these simulation rows with a linked "
                    u"camera and selection, without reopening the backend dataset."_s);
            actionCompare->setEnabled(this->m_pointTable && !this->remoteDatasetId.isEmpty());
            QObject::connect(actionCompare, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::openQuantityComparison);
            // The three quantities of the outflow studies in one step (#598); grey, with the
            // reason in its tooltip, when the table lacks one of them.
            this->m_compareQuantitiesAction =
                    toolsMenu->addAction(u"Compare Density, Temperature, Sound Speed"_s);
            QObject::connect(this->m_compareQuantitiesAction, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::openCompareQuantitiesPreset);
            // The maps of one object: surface density and the mass-weighted temperature and
            // entropy, on one framing and depth (#393).
            this->m_objectMapsAction =
                    toolsMenu->addAction(u"Object Maps: Density, Temperature, Entropy"_s);
            QObject::connect(this->m_objectMapsAction, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::openObjectMapsPreset);
            this->refreshComparePresetAction();
            auto *actionRestore = toolsMenu->addAction(u"Restore Last Comparison"_s);
            actionRestore->setToolTip(
                    u"Bring back the panes, quantities and layout this table was last compared "
                    u"in."_s);
            // Asked each time the menu opens: a comparison is saved while the window is used.
            QObject::connect(toolsMenu, &QMenu::aboutToShow, actionRestore, [this, actionRestore]() {
                this->refreshComparePresetAction();
                actionRestore->setEnabled(this->m_pointTable && !this->remoteDatasetId.isEmpty()
                                          && !this->m_paneHost && this->livePaneCount() < 2
                                          && this->savedPaneSession().panes.size() >= 2);
            });
            QObject::connect(actionRestore, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::scheduleRestorePanes);
            auto *actionSelectionDiagnostics = toolsMenu->addAction(
                    u"Selection Diagnostics…"_s);
            actionSelectionDiagnostics->setToolTip(
                    u"Exact histogram and statistics for the complete population matching "
                    u"the active scalar and spatial selections."_s);
            actionSelectionDiagnostics->setEnabled(
                    this->m_cartesian && !this->remoteDatasetId.isEmpty());
            QObject::connect(actionSelectionDiagnostics, &QAction::triggered, this, [this]() {
                auto *dialog = this->createDiagnosticsDialog();
                dialog->show();
                dialog->raise();
                dialog->activateWindow();
            });
            // From a SubFind object to its profiles and star formation (#597): the dialog of the
            // snapshot's gas with the selected object as the centre. Listed in SubFind windows
            // only; clickable when it cannot run, with the reason in a message.
            auto *actionObjectProfiles = toolsMenu->addAction(u"Profiles of This Object…"_s);
            actionObjectProfiles->setToolTip(
                    u"Gas density, temperature, entropy and radial velocity profiles of the "
                    u"selected group or subhalo, in physical kpc or units of its R_200, from "
                    u"the gas of its snapshot."_s);
            QObject::connect(actionObjectProfiles, &QAction::triggered, this,
                             [this]() { this->openObjectDialog(false); });
            auto *actionObjectSfh = toolsMenu->addAction(u"Star Formation of This Object…"_s);
            actionObjectSfh->setToolTip(
                    u"The instantaneous star formation rate of the gas and the star formation "
                    u"history of the stars within an aperture of the selected group or "
                    u"subhalo."_s);
            QObject::connect(actionObjectSfh, &QAction::triggered, this,
                             [this]() { this->openObjectDialog(true); });
            // The stellar mass - black-hole mass relation and the properties of every object
            // (#596): from the catalogue and the snapshot's stars, gas and black holes.
            auto *actionObjectProperties = toolsMenu->addAction(u"Object Properties…"_s);
            actionObjectProperties->setToolTip(
                    u"Stellar, gas and black-hole mass, star formation rate and particle counts "
                    u"of every group or subhalo, as a table and a scatter plot (the stellar mass "
                    u"- black-hole mass relation, with the observed relations over it). "
                    u"Selecting an object frames it here."_s);
            QObject::connect(actionObjectProperties, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::openObjectProperties);
            const auto refreshObjectActions = [this, actionObjectProfiles, actionObjectSfh,
                                               actionObjectProperties]() {
                const bool subfind = this->m_componentMetadata.value(u"catalogue_kind"_s).toString()
                        == u"subfind"_s;
                actionObjectProfiles->setVisible(subfind);
                actionObjectSfh->setVisible(subfind);
                actionObjectProperties->setVisible(subfind);
            };
            refreshObjectActions();
            QObject::connect(toolsMenu, &QMenu::aboutToShow, actionObjectProfiles,
                             refreshObjectActions);
            // Density against temperature of every gas particle of the snapshot (#594): read
            // from the files on the backend, whatever rows this window holds.
            auto *actionGasPhase = toolsMenu->addAction(u"Phase Diagram (all gas)…"_s);
            // Not greyed when it cannot run: a native macOS menu shows no
            // tooltip, so a click says why instead (as Smoothed Slice / Cube).
            // Asked each time the menu opens and again on the click: the rows
            // and their dataset arrive after the menu is built.
            const auto gasPhaseState = [this]() {
                const visivo::profiles::GasPhasePreset preset =
                        visivo::profiles::gasPhasePreset(this->m_tableFormat,
                                                         this->m_componentMetadata);
                const bool ready = preset.available && !this->remoteDatasetId.isEmpty();
                const QString tip =
                        ready ? u"Density (n_H, or the overdensity) against temperature of all "
                                u"the gas of this snapshot, weighted by mass, with mass-fraction "
                                u"contours; exports PNG, PDF, FITS and CSV."_s
                              : preset.available ? u"Needs the table opened on the backend."_s
                                                 : preset.unavailableReason;
                return std::make_tuple(preset, ready, tip);
            };
            const auto refreshGasPhase = [actionGasPhase, gasPhaseState]() {
                const auto [preset, ready, tip] = gasPhaseState();
                Q_UNUSED(preset);
                Q_UNUSED(ready);
                actionGasPhase->setToolTip(tip);
                actionGasPhase->setStatusTip(tip);
            };
            refreshGasPhase();
            QObject::connect(toolsMenu, &QMenu::aboutToShow, actionGasPhase, refreshGasPhase);
            QObject::connect(actionGasPhase, &QAction::triggered, this, [this, gasPhaseState]() {
                const auto [gasPreset, gasPhaseReady, gasPhaseTip] = gasPhaseState();
                if (!gasPhaseReady) {
                    QMessageBox::information(this, u"Phase Diagram (all gas)"_s, gasPhaseTip);
                    return;
                }
                // No filters and no follower of this window's: all the gas.
                auto *dialog = new SimulationDiagnosticsDialog(
                        this->backendUrl, this->backendToken, this->remoteSessionId,
                        this->remoteDatasetId, this->numericColumns(), {}, this);
                dialog->setGasPhasePreset(gasPreset, this->shownName());
                dialog->show();
                dialog->raise();
                dialog->activateWindow();
            });
            // The SPH-smoothed image or grid of a gas quantity (issue #599),
            // made by the backend and opened like any product. Asked each time
            // the menu opens: the rows and their dataset arrive after it is built.
            auto *actionSmooth = toolsMenu->addAction(u"Smoothed Slice / Cube…"_s);
            // Never greyed: macOS's native menus show no tooltip, so a greyed entry
            // would give no reason. It stays clickable and says why in a message
            // (the tip and status tip carry the same sentence where they show).
            const auto refreshSmooth = [this, actionSmooth]() {
                const QString why = this->smoothUnavailableReason();
                actionSmooth->setToolTip(
                        why.isEmpty()
                                ? u"Interpolate a gas quantity with the SPH kernel on a plane "
                                  u"(axis-aligned or the camera's) or a grid over a box: a FITS "
                                  u"image or cube in physical kpc that opens in the image or "
                                  u"cube window, for a figure."_s
                                : u"Not available here: "_s + why);
                actionSmooth->setStatusTip(why);
            };
            refreshSmooth();
            QObject::connect(toolsMenu, &QMenu::aboutToShow, actionSmooth, refreshSmooth);
            QObject::connect(actionSmooth, &QAction::triggered, this,
                             [this]() { this->openSmoothDialog(false); });
            // The particles' velocity on a grid, opened in the velocity viewer for
            // streamlines and arrows (issue #34): the same dialog, on its velocity
            // product. Clickable when unavailable, with the reason.
            auto *actionVelocity = toolsMenu->addAction(u"Velocity Field…"_s);
            const auto refreshVelocity = [this, actionVelocity]() {
                const QString why = this->velocityUnavailableReason();
                actionVelocity->setToolTip(
                        why.isEmpty()
                                ? u"Grid the particles' velocity (vx, vy, vz) over a box with the "
                                  u"SPH kernel and open it as streamlines and arrows in the "
                                  u"velocity viewer."_s
                                : u"Not available here: "_s + why);
                actionVelocity->setStatusTip(why);
            };
            refreshVelocity();
            QObject::connect(toolsMenu, &QMenu::aboutToShow, actionVelocity, refreshVelocity);
            QObject::connect(actionVelocity, &QAction::triggered, this,
                             [this]() { this->openSmoothDialog(true); });
            // The particles of a region or of the SubFind object in focus, cut out of a
            // snapshot on the backend next to the simulation and brought to this computer
            // (issue #601). Clickable when unavailable, as the entry above, with the reason.
            auto *actionCrop = toolsMenu->addAction(u"Copy Region to This Computer…"_s);
            const auto refreshCrop = [this, actionCrop]() {
                const QString why = this->cropUnavailableReason();
                actionCrop->setToolTip(
                        why.isEmpty()
                                ? u"Copy the particles inside the box or sphere regions applied "
                                  u"here, or of the SubFind object selected, from the backend's "
                                  u"machine to this computer as a Gadget HDF5 file with the same "
                                  u"units, and open it here."_s
                                : u"Not available here: "_s + why);
                actionCrop->setStatusTip(why);
            };
            refreshCrop();
            QObject::connect(toolsMenu, &QMenu::aboutToShow, actionCrop, refreshCrop);
            QObject::connect(actionCrop, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::openCropDialog);
            auto *actionParticles = toolsMenu->addAction(u"Treat Rows as Simulation Particles"_s);
            actionParticles->setCheckable(true);
            actionParticles->setChecked(this->m_pointTable);
            // Only where something opens the table again (File ▸ Open's
            // windows), not a timeline step's or a SKAVA result's.
            actionParticles->setEnabled(
                    this->m_particleChoiceOffered
                    && this->isSignalConnected(
                            QMetaMethod::fromSignal(&vtkWindowCatalogue3D::reopenRequested)));
            actionParticles->setToolTip(
                    u"Particles get the particle defaults (splats or points, no object "
                    u"glyphs); off, the rows are a catalogue of objects. Remembered for this "
                    u"file; the table opens again."_s);
            QObject::connect(actionParticles, &QAction::toggled, this,
                             &vtkWindowCatalogue3D::setParticleChoice);
            // The sources with no distance, left out of the scene (issue #265).
            this->m_actionUnplaced = toolsMenu->addAction(u"Unplaced Sources…"_s);
            this->m_actionUnplaced->setToolTip(
                    u"The sources left out of the scene for want of a distance: no usable "
                    u"distance value, and a redshift that is ≤ 0, zero or missing."_s);
            this->m_actionUnplaced->setEnabled(!this->unplacedEntries.empty());
            QObject::connect(this->m_actionUnplaced, &QAction::triggered, this,
                             &vtkWindowCatalogue3D::showUnplacedSources);
        }

        // ── SAMP menu: this catalogue, a selection of it, a position ─────────
        this->setupSampMenu();

        // ── Diagnostics + Command Palette (replicated across windows) ────────
        ui->menuView->addSeparator();
        auto *actionSaveView = ui->menuView->addAction(u"Save View As…"_s);
        actionSaveView->setToolTip(
                u"Save the 3-D view as a PNG (any size, optionally with a transparent "
                u"background), or as a PDF or SVG with the axes, colour bar and title as "
                u"vectors over the render."_s);
        QObject::connect(actionSaveView, &QAction::triggered, this,
                         &vtkWindowCatalogue3D::saveViewAs3d);
        ui->menuView->addSeparator();
        auto *actionDiagnostics = new QAction(u"Diagnostics"_s, this);
        actionDiagnostics->setToolTip(u"Open the application-wide diagnostics log window."_s);
        ui->menuView->addAction(actionDiagnostics);
        QObject::connect(actionDiagnostics, &QAction::triggered, this,
                         []() { DiagnosticsWindow::showSingleton(); });

        auto *actionCommandPalette = new QAction(u"Command Palette…"_s, this);
        actionCommandPalette->setShortcut(QKeySequence(QStringLiteral("Ctrl+K")));
        actionCommandPalette->setShortcutContext(Qt::ApplicationShortcut);
        ui->menuView->addAction(actionCommandPalette);
        QObject::connect(actionCommandPalette, &QAction::triggered, this, [this]() {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (w->inherits("MainWindow")) {
                    QMetaObject::invokeMethod(w, "openCommandPalette",
                                              Qt::QueuedConnection);
                    return;
                }
            }
        });
    }

    // ── Connect UI controls ───────────────────────────────────────────────────
    QObject::connect(ui->chkLabels, &QCheckBox::toggled, this,
                     &vtkWindowCatalogue3D::toggleLabels);
    QObject::connect(ui->chkMorphColors, &QCheckBox::toggled, this,
                     &vtkWindowCatalogue3D::toggleMorphColors);
    QObject::connect(ui->sliderScale, &QSlider::valueChanged, this,
                     &vtkWindowCatalogue3D::scaleChanged);

    QObject::connect(ui->actionShowLabels, &QAction::toggled, ui->chkLabels,
                     &QCheckBox::setChecked);
    QObject::connect(ui->chkLabels, &QCheckBox::toggled, ui->actionShowLabels,
                     &QAction::setChecked);
    QObject::connect(ui->actionColorByMorphology, &QAction::toggled, ui->chkMorphColors,
                     &QCheckBox::setChecked);
    QObject::connect(ui->chkMorphColors, &QCheckBox::toggled, ui->actionColorByMorphology,
                     &QAction::setChecked);
    QObject::connect(ui->actionResetCamera, &QAction::triggered, this,
                     &vtkWindowCatalogue3D::resetCamera);
    visivo::installCameraPresetMenu(this, [this](double azimuth, double elevation) {
        this->applyCameraPreset(azimuth, elevation);
    });
    // Deselecting: this, Esc, or a click on empty space (onMouseEvent). Also
    // on the window itself, not only in the menu: the macOS menu bar does not
    // take Esc as a key equivalent.
    {
        auto *clear = new QAction(u"Clear Selection"_s, this);
        clear->setShortcut(QKeySequence(Qt::Key_Escape));
        clear->setShortcutContext(Qt::WindowShortcut);
        clear->setToolTip(u"Deselect the selected source (Esc, or click on empty space)"_s);
        clear->setEnabled(false);
        ui->menuView->insertAction(ui->menuView->actions().value(1), clear);
        this->addAction(clear);
        QObject::connect(clear, &QAction::triggered, this,
                         [this]() { this->setSelectedSource(-1); });
        QObject::connect(this, &vtkWindowCatalogue3D::sourceSelectionChanged, clear,
                         [clear](int idx) { clear->setEnabled(idx >= 0); });
    }
    QObject::connect(this->comboGeometry, &QComboBox::currentIndexChanged, this, [this](int) {
        // The Gaussian default size (a quarter of the slider's) is the
        // splats'; points drawn at it were one pixel wide. While the user has
        // not moved the slider, it follows the shape.
        if (this->m_sliderAutomatic) {
            const int value = ParticleSplatDefaults::automaticSliderValue(
                    this->comboGeometry->currentText() == u"Gaussian splats"_s,
                    ui->sliderScale->value());
            if (value != ui->sliderScale->value()) {
                // Quietly: updateGeometryMode below restyles once with it
                // (scaleChanged would restyle the old shape first), and the
                // shape's broadcast to linked views carries the slider too.
                const QSignalBlocker quiet(ui->sliderScale);
                ui->sliderScale->setValue(value);
            }
        }
        this->updateGeometryMode();
    });
    // The two backend-drawn views take each other's place: one check at a time.
    QObject::connect(this->m_rtLightCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (on && this->m_componentsCheck && this->m_componentsCheck->isChecked()) {
            const QSignalBlocker block(this->m_componentsCheck);
            this->m_componentsCheck->setChecked(false);
        }
        this->updateGeometryMode();
    });
    QObject::connect(this->m_componentsCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (on && this->m_rtLightCheck && this->m_rtLightCheck->isChecked()) {
            const QSignalBlocker block(this->m_rtLightCheck);
            this->m_rtLightCheck->setChecked(false);
        }
        this->updateGeometryMode();
    });
    QObject::connect(this->comboSizeMode, &QComboBox::currentIndexChanged, this,
                     [this](int) { this->updateSizeMode(); });
    QObject::connect(this->comboFrame, &QComboBox::currentIndexChanged, this, [this](int idx) {
        this->activeFrame = (idx == 1) ? CoordFrame::Galactic
                          : (idx == 2) ? CoordFrame::Supergalactic
                                       : CoordFrame::FK5_J2000;
        this->applyFrameToEntries();
        this->renderer->RemoveAllViewProps();
        this->morphologyNames.clear();
        this->morphologyIndexOf.clear();
        this->labelActors.clear();
        this->shellActors.clear();
        this->mappedPositions.reset();
        this->hoveredIndex  = -1;
        // Same rows, only turned: the selected source stays selected (#298).
        if (!this->entries.empty()) {
            this->buildScene(SnapshotTimelineSteps::Rebuild::Placement);
            this->buildLabels();
        }
        this->refreshSelectionAfterReplacement();
        this->pushSkyToVrDialog();
        this->renderWindow->Render();
    });
    QObject::connect(this->comboCosmology, &QComboBox::currentIndexChanged, this,
                     [this](int) {
                         const QString chosen = this->comboCosmology->currentText();
                         // The headset window open on a sky catalogue counts as
                         // a server view too: its points come from the backend.
                         const bool headset = this->m_vrHeadsetDialog && !this->m_pointTable
                                 && !this->schema.isCartesian();
                         if (chosen == visivo::cosmology::customName()
                             && (this->serverDrawsPositions() || headset)) {
                             // The backend places these sources itself and has
                             // no custom model: refuse rather than draw one
                             // universe here and another there.
                             const QSignalBlocker block(this->comboCosmology);
                             this->comboCosmology->setCurrentText(this->m_appliedCosmologyModel);
                             this->statusBar()->showMessage(
                                     u"The custom cosmology is not available while the backend "
                                     u"draws the points (ray-traced, server-side or headset view): it "
                                     u"knows Planck18, Planck15, Planck13 and WMAP9 only."_s,
                                     8000);
                             return;
                         }
                         this->m_cosmologyModel = chosen;
                         this->triggerCosmologyUpdate();
                     });
    // A custom model handed over from the calculator: a window placed with the
    // custom model re-places its sources under the new one.
    QObject::connect(&CosmologyChoiceHub::instance(), &CosmologyChoiceHub::customModelChanged,
                     this, [this]() {
                         if (this->m_cosmologyModel == visivo::cosmology::customName())
                             this->triggerCosmologyUpdate();
                     });
    QObject::connect(this->comboDistanceMode, &QComboBox::currentIndexChanged, this,
                     [this](int idx) {
                         // Cartesian catalogues have explicit XYZ positions — no
                         // redshift to reinterpret, so the mode is a no-op there.
                         if (this->schema.isCartesian() || this->entries.empty())
                             return;
                         this->schema.distanceMode = (idx == 1)
                                 ? CatalogueDistanceMode::RedshiftSpace
                                 : CatalogueDistanceMode::Comoving;
                         this->recomputeScenePositionsAndRebuild();
                         const QString label = (idx == 1)
                                 ? QStringLiteral("Redshift-space (cz/H₀) – %1 sources.")
                                 : QStringLiteral("Real-space (comoving) – %1 sources.");
                         if (this->filterStatusLabel)
                             this->filterStatusLabel->setText(label.arg(entries.size()));
                         ui->labelStatus->setText(label.arg(entries.size()));
                     });
    QObject::connect(&this->m_cosmologyWatcher, &QFutureWatcher<Catalogue3DCosmologyTaskResult>::finished,
                     this, &vtkWindowCatalogue3D::onCosmologyFinished);
    QObject::connect(this->chkShowAxes, &QCheckBox::toggled, this,
                     &vtkWindowCatalogue3D::toggleSceneAxes);
    QObject::connect(this->chkShowBoundingBox, &QCheckBox::toggled, this,
                     &vtkWindowCatalogue3D::toggleBoundingBox);
    QObject::connect(this->chkShowShells, &QCheckBox::toggled, this,
                     &vtkWindowCatalogue3D::toggleShells);
    this->setupComparisonLink(comparisonSource);
    this->setupSnapshotTimeline(comparisonSource);
    // The pane grid and its toolbar (1 / 2 / 4, Linked) are there from the start, on one
    // pane: this window. A comparison pane has no grid of its own: it sits in its host's.
    if (!this->m_madeAsPeer && this->m_pointTable && !this->remoteDatasetId.isEmpty())
        this->ensurePaneGrid();
    // A table opens on one quantity: the comparison of the last session comes back only
    // when asked for (Tools > Restore Last Comparison).
}

void vtkWindowCatalogue3D::addAndApplyFilter(const QString &field, const QString &value)
{
    if (this->filterBusy || this->m_sceneBuilding) {
        this->statusBar()->showMessage(
                u"Wait for the current load to finish, then try again."_s, 6000);
        return;
    }
    if (this->remoteDatasetId.isEmpty())
        return;
    // The condition joins the filters the view was drawn with, not edits to
    // the list the user has not applied: those stay in the list, with the
    // condition, for their own Apply.
    this->activeFilters =
            visivo::selection::withOnlyCondition(this->activeFilters, field, u"="_s, value);
    if (this->filterList) {
        this->filterList->clear();
        for (const BackendTabularFilter &f : this->activeFilters)
            this->filterList->addItem(filterDisplayText(f));
    }
    this->m_appliedFilters.begin(visivo::selection::withOnlyCondition(
            this->m_appliedFilters.filters(), field, u"="_s, value));
    this->queryAppliedFilters();
    this->m_shareFilterResult = this->filterBusy;   // the linked panes follow (shareFilteredRows)
    this->m_filterShareSource = nullptr;
    this->m_ownFilterRevision = this->m_filterRevision = nextFilterRevision();
}

void vtkWindowCatalogue3D::syncFilterList()
{
    if (!this->filterList)
        return;
    this->filterList->clear();
    for (const BackendTabularFilter &f : this->activeFilters)
        this->filterList->addItem(filterDisplayText(f));
}

void vtkWindowCatalogue3D::setParticleChoice(bool particles)
{
    if (!this->m_particleChoiceOffered || particles == this->m_pointTable)
        return;
    // The layout, the shapes on offer and the first load all follow the
    // kind of table: it opens again as the other kind, once this window has
    // let its dataset go. A window that cannot close yet (a scene still being
    // built) keeps its kind and the choice is not stored.
    const QString path = this->filepath;
    const QStringList paths = this->m_cataloguePaths;
    if (!this->close()) {
        if (auto *action = qobject_cast<QAction *>(this->sender())) {
            const QSignalBlocker block(action);
            action->setChecked(this->m_pointTable);
        }
        return;
    }
    QSettings settings;
    visivo::particles::rememberChoice(settings, path,
                                      particles ? visivo::particles::Choice::Particles
                                                : visivo::particles::Choice::Objects);
    emit reopenRequested(path, paths);
}

vtkWindowCatalogue3D::~vtkWindowCatalogue3D()
{
    this->teardownComparisonLink();
    if (this->m_markerObserverTag)
        this->renderer->RemoveObserver(this->m_markerObserverTag);
    delete ui;
}

// ─────────────────────────────────────────────────────────────────────────────
// Sidebar
// ─────────────────────────────────────────────────────────────────────────────


// ─────────────────────────────────────────────────────────────────────────────
// Coordinate frame conversion
// ─────────────────────────────────────────────────────────────────────────────


// ─────────────────────────────────────────────────────────────────────────────
// Cosmology
// ─────────────────────────────────────────────────────────────────────────────



// ─────────────────────────────────────────────────────────────────────────────
// Filter
// ─────────────────────────────────────────────────────────────────────────────




// ─────────────────────────────────────────────────────────────────────────────
// Setup
// ─────────────────────────────────────────────────────────────────────────────


// ─────────────────────────────────────────────────────────────────────────────
// Scene construction
// ─────────────────────────────────────────────────────────────────────────────

/*static*/















// ─────────────────────────────────────────────────────────────────────────────
// Interaction
// ─────────────────────────────────────────────────────────────────────────────






// ─────────────────────────────────────────────────────────────────────────────
// Info panel
// ─────────────────────────────────────────────────────────────────────────────


// ─────────────────────────────────────────────────────────────────────────────
// Slots
// ─────────────────────────────────────────────────────────────────────────────
















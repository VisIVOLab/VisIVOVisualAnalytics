// AlmaArchiveWindow.cpp — see AlmaArchiveWindow.h.

#include "AlmaArchiveWindow.h"

#include "ToolRunStrip.h"
#include "WindowCloseShortcut.h"
#include "app/BackendTaskFollow.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <cmath>

using namespace Qt::Literals::StringLiterals;
namespace alma = visivo::alma;

namespace {

enum ProductColumn { PcField, PcKind, PcFrequency, PcSize, PcCutout, PcFile, PcCount };
enum ObservationColumn { OcTarget, OcProject, OcBand, OcFrequency, OcBeam, OcWindows, OcKinds,
                         OcAriL, OcReleased, OcCount };

QTableWidgetItem *cell(const QString &text, const QString &tip = QString())
{
    auto *item = new QTableWidgetItem(text);
    if (!tip.isEmpty())
        item->setToolTip(tip);
    return item;
}

QDoubleSpinBox *spin(QWidget *parent, double lo, double hi, double value, int decimals,
                     const QString &suffix)
{
    auto *box = new QDoubleSpinBox(parent);
    box->setRange(lo, hi);
    box->setDecimals(decimals);
    box->setValue(value);
    box->setSuffix(suffix);
    box->setKeyboardTracking(false);
    return box;
}

}   // namespace

AlmaArchiveWindow::AlmaArchiveWindow(const QString &backendUrl, const QString &backendToken,
                                     QWidget *parent)
    : QWidget(parent, Qt::Window), m_backendUrl(backendUrl), m_backendToken(backendToken)
{
    // Cmd+W closes it, as the title bar's button does (WindowCloseShortcut.h).
    visivo::installCloseWindowShortcut(this);
    setWindowTitle(u"ALMA Science Archive"_s);
    setAttribute(Qt::WA_DeleteOnClose);
    resize(1180, 720);
    buildUi();

    connect(&m_searchWatcher, &QFutureWatcher<alma::SearchResult>::finished, this,
            &AlmaArchiveWindow::onSearchFinished);
    connect(&m_fetchWatcher, &QFutureWatcher<FetchOutcome>::finished, this,
            &AlmaArchiveWindow::onFetchFinished);
}

AlmaArchiveWindow::~AlmaArchiveWindow()
{
    m_searchWatcher.disconnect(this);
    m_fetchWatcher.disconnect(this);
    // A fetch still under way is stopped on the backend, not left to finish a
    // file nobody will open.
    if (m_control)
        m_control->requestAbort();
}

void AlmaArchiveWindow::buildUi()
{
    auto *layout = new QVBoxLayout(this);

    // ── the search ───────────────────────────────────────────────────────────
    auto *form = new QHBoxLayout;
    form->addWidget(new QLabel(u"Target"_s, this));
    m_target = new QLineEdit(this);
    m_target->setPlaceholderText(u"a name (NGC 3351), or RA Dec in degrees or hh:mm:ss ±dd:mm:ss"_s);
    m_target->setToolTip(u"A source name is resolved to a position and searched as a cone on "
                         u"the footprint of each observation. A name SIMBAD does not know is "
                         u"matched against ALMA's own target names."_s);
    connect(m_target, &QLineEdit::returnPressed, this, &AlmaArchiveWindow::search);
    form->addWidget(m_target, 3);
    form->addWidget(new QLabel(u"Radius"_s, this));
    m_radius = spin(this, 0.1, 7200.0, 30.0, 1, u" ″"_s);
    form->addWidget(m_radius);
    form->addWidget(new QLabel(u"Band"_s, this));
    m_band = new QComboBox(this);
    m_band->addItem(u"any"_s, QString());
    for (int band = 1; band <= 10; ++band)
        m_band->addItem(QString::number(band), QString::number(band));
    form->addWidget(m_band);
    form->addWidget(new QLabel(u"Frequency"_s, this));
    m_freqMin = spin(this, 0.0, 1000.0, 0.0, 2, u" GHz"_s);
    m_freqMin->setSpecialValueText(u"from any"_s);
    m_freqMax = spin(this, 0.0, 1000.0, 0.0, 2, u" GHz"_s);
    m_freqMax->setSpecialValueText(u"to any"_s);
    m_freqMin->setToolTip(u"Keep the observations whose spectral coverage overlaps this range."_s);
    m_freqMax->setToolTip(m_freqMin->toolTip());
    form->addWidget(m_freqMin);
    form->addWidget(m_freqMax);
    layout->addLayout(form);

    auto *options = new QHBoxLayout;
    m_images = new QCheckBox(u"Images"_s, this);
    m_images->setChecked(true);
    m_cubes = new QCheckBox(u"Cubes"_s, this);
    m_cubes->setChecked(true);
    m_ariL = new QCheckBox(u"ARI-L only"_s, this);
    m_ariL->setToolTip(u"Only the archive's reprocessed image library products."_s);
    m_publicOnly = new QCheckBox(u"Public data only"_s, this);
    options->addWidget(m_images);
    options->addWidget(m_cubes);
    options->addWidget(m_ariL);
    options->addWidget(m_publicOnly);
    options->addStretch(1);
    m_searchButton = new QPushButton(u"Search"_s, this);
    m_searchButton->setDefault(true);
    connect(m_searchButton, &QPushButton::clicked, this, &AlmaArchiveWindow::search);
    options->addWidget(m_searchButton);
    // Progress and Cancel take the button's place while the archive answers.
    m_searchRun = new ToolRun(this);
    auto *searchStrip = new ToolRunStrip(this);
    searchStrip->attach(m_searchRun);
    searchStrip->replaceWhileShown(m_searchButton);
    options->addWidget(searchStrip);
    layout->addLayout(options);

    // ── the results: observations, then the products of the one selected ─────
    auto *split = new QSplitter(Qt::Horizontal, this);

    auto *left = new QWidget(split);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    m_observations = new QTableWidget(0, OcCount, left);
    m_observations->setHorizontalHeaderLabels({ u"Target"_s, u"Project"_s, u"Band"_s,
                                                u"Frequency"_s, u"Beam"_s, u"Windows"_s,
                                                u"Holds"_s, u"ARI-L"_s, u"Released"_s });
    m_observations->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_observations->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_observations->setSelectionMode(QAbstractItemView::SingleSelection);
    m_observations->setAlternatingRowColors(true);
    m_observations->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_observations->horizontalHeader()->setStretchLastSection(true);
    connect(m_observations, &QTableWidget::itemSelectionChanged, this,
            &AlmaArchiveWindow::onObservationChanged);
    leftLayout->addWidget(m_observations, 2);

    m_productTable = new QTableWidget(0, PcCount, left);
    m_productTable->setHorizontalHeaderLabels({ u"Field"_s, u"Product"_s, u"Frequency"_s,
                                                u"Size"_s, u"Cutout"_s, u"File"_s });
    m_productTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_productTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_productTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_productTable->setAlternatingRowColors(true);
    m_productTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_productTable->horizontalHeader()->setStretchLastSection(true);
    connect(m_productTable, &QTableWidget::itemSelectionChanged, this,
            &AlmaArchiveWindow::onProductChanged);
    connect(m_productTable, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { openSelected(); });
    leftLayout->addWidget(m_productTable, 3);

    auto *right = new QWidget(split);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);

    m_preview = new QLabel(right);
    m_preview->setMinimumSize(280, 280);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setWordWrap(true);
    m_preview->setFrameShape(QFrame::StyledPanel);
    rightLayout->addWidget(m_preview, 0);
    setPreviewText(u"Select an observation, then a product."_s);

    m_productNote = new QLabel(right);
    m_productNote->setWordWrap(true);
    m_productNote->setTextFormat(Qt::PlainText);
    rightLayout->addWidget(m_productNote);

    m_cutoutBox = new QGroupBox(u"Ask the archive for a cutout"_s, right);
    m_cutoutBox->setCheckable(true);
    m_cutoutBox->setChecked(false);
    auto *cut = new QFormLayout(m_cutoutBox);
    m_cutRa = spin(m_cutoutBox, 0.0, 360.0, 0.0, 6, u"°"_s);
    m_cutDec = spin(m_cutoutBox, -90.0, 90.0, 0.0, 6, u"°"_s);
    m_cutRadius = spin(m_cutoutBox, 0.1, 7200.0, 20.0, 1, u" ″"_s);
    m_cutFreqMin = spin(m_cutoutBox, 0.0, 1000.0, 0.0, 4, u" GHz"_s);
    m_cutFreqMin->setSpecialValueText(u"whole band"_s);
    m_cutFreqMax = spin(m_cutoutBox, 0.0, 1000.0, 0.0, 4, u" GHz"_s);
    m_cutFreqMax->setSpecialValueText(u"whole band"_s);
    cut->addRow(u"RA"_s, m_cutRa);
    cut->addRow(u"Dec"_s, m_cutDec);
    cut->addRow(u"Radius"_s, m_cutRadius);
    cut->addRow(u"Frequency from"_s, m_cutFreqMin);
    cut->addRow(u"Frequency to"_s, m_cutFreqMax);
    m_cutoutBox->setToolTip(u"The archive cuts the product (IVOA SODA) and only the cutout is "
                            u"fetched. A frequency range keeps just those channels of a cube."_s);
    rightLayout->addWidget(m_cutoutBox);
    connect(m_cutoutBox, &QGroupBox::toggled, this, [this]() { updateOpenState(); });

    m_openButton = new QPushButton(u"Fetch and open"_s, right);
    m_openButton->setEnabled(false);
    connect(m_openButton, &QPushButton::clicked, this, &AlmaArchiveWindow::openSelected);
    rightLayout->addWidget(m_openButton);
    m_fetchRun = new ToolRun(this);
    auto *fetchStrip = new ToolRunStrip(right);
    fetchStrip->attach(m_fetchRun);
    fetchStrip->replaceWhileShown(m_openButton);
    rightLayout->addWidget(fetchStrip);
    rightLayout->addStretch(1);

    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    layout->addWidget(split, 1);

    m_status = new QLabel(QString(), this);
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    layout->addWidget(m_status);
    updateOpenState();
}

// ── search ───────────────────────────────────────────────────────────────────

alma::SearchRequest AlmaArchiveWindow::searchRequest(bool *ok) const
{
    alma::SearchRequest request;
    const alma::TargetText target = alma::parseTarget(m_target->text());
    if (target.isPosition()) {
        request.ra = target.ra;
        request.dec = target.dec;
    } else {
        request.target = target.name;
    }
    request.radiusDeg = m_radius->value() / 3600.0;
    request.band = m_band->currentData().toString();
    if (m_freqMin->value() > 0.0)
        request.freqMinGhz = m_freqMin->value();
    if (m_freqMax->value() > 0.0)
        request.freqMaxGhz = m_freqMax->value();
    request.images = m_images->isChecked();
    request.cubes = m_cubes->isChecked();
    request.ariL = m_ariL->isChecked();
    request.publicOnly = m_publicOnly->isChecked();
    *ok = (request.images || request.cubes)
          && (!request.target.isEmpty() || std::isfinite(request.ra) || !request.band.isEmpty()
              || std::isfinite(request.freqMinGhz) || std::isfinite(request.freqMaxGhz)
              || request.ariL);
    return request;
}

void AlmaArchiveWindow::setBusyForSearch(bool busy)
{
    m_searchButton->setEnabled(!busy);
}

void AlmaArchiveWindow::search()
{
    if (m_searchWatcher.isRunning())
        return;
    bool ok = false;
    const alma::SearchRequest request = searchRequest(&ok);
    if (!ok) {
        m_status->setText(u"Give a target name or a position, a band, a frequency range or ARI-L, "
                          u"and ask for images, cubes or both."_s);
        return;
    }
    setBusyForSearch(true);
    ++m_previewSerial;
    m_status->setText(u"Searching the ALMA archive…"_s);
    // The query is a plain blocking request in a thread, so Cancel stops waiting
    // and drops the answer.
    ToolRunOptions searchOptions;
    searchOptions.onCancel = [this]() {
        // Let go of the thread's future: its late answer is never delivered, so a new
        // search can start at once and supersede it.
        m_searchWatcher.setFuture(QFuture<alma::SearchResult>());
        setBusyForSearch(false);
        m_status->setText(u"Search stopped."_s);
    };
    m_searchRunId = m_searchRun->begin(u"Searching the ALMA archive"_s, searchOptions);
    const QString url = m_backendUrl;
    const QString token = m_backendToken;
    m_searchWatcher.setFuture(QtConcurrent::run([url, token, request]() {
        return BackendClient(url, token).almaSearch(request);
    }));
}

void AlmaArchiveWindow::onSearchFinished()
{
    const auto answer = m_searchWatcher.result();
    if (!m_searchRun->owns(m_searchRunId))
        return;   // stopped by the user: the answer is dropped
    m_search = answer;
    m_searchRun->finish(m_searchRunId, m_search.valid ? ToolRun::End::Done : ToolRun::End::Failed,
                        u"The search failed."_s);
    setBusyForSearch(false);
    m_observations->setRowCount(0);
    m_productTable->setRowCount(0);
    m_products = {};
    updateOpenState();
    if (!m_search.valid) {
        m_status->setText(m_search.error.isEmpty() ? u"The search failed."_s : m_search.error);
        return;
    }
    fillObservations();

    QStringList notes;
    if (!m_search.resolvedName.isEmpty())
        notes << u"“%1” resolved to %2° %3°"_s.arg(m_search.resolvedName)
                         .arg(m_search.resolvedRa, 0, 'f', 4)
                         .arg(m_search.resolvedDec, 0, 'f', 4);
    notes << u"%1 observation(s) from %2 row(s)"_s.arg(m_search.observations.size())
                     .arg(m_search.totalRows);
    if (m_search.hitRowLimit)
        notes << u"the row limit was reached: narrow the search"_s;
    m_status->setText(notes.join(u" · "_s));
    m_status->setToolTip(m_search.query);
    setPreviewText(m_search.observations.isEmpty()
                           ? u"Nothing found. Widen the radius or the frequency range."_s
                           : u"Select an observation, then a product."_s);
}

void AlmaArchiveWindow::fillObservations()
{
    QSignalBlocker block(m_observations);
    m_observations->setRowCount(m_search.observations.size());
    for (int row = 0; row < m_search.observations.size(); ++row) {
        const alma::Observation &o = m_search.observations.at(row);
        m_observations->setItem(row, OcTarget, cell(o.target, o.member));
        m_observations->setItem(row, OcProject, cell(o.project));
        m_observations->setItem(row, OcBand, cell(o.bands.join(u", "_s)));
        m_observations->setItem(row, OcFrequency,
                                cell(alma::frequencyText(o.freqMinGhz, o.freqMaxGhz)));
        m_observations->setItem(row, OcBeam,
                                cell(std::isfinite(o.resolutionArcsec)
                                             ? u"%1″"_s.arg(o.resolutionArcsec, 0, 'f', 2)
                                             : QString()));
        m_observations->setItem(row, OcWindows, cell(QString::number(o.windows)));
        m_observations->setItem(row, OcKinds, cell(o.kinds.join(u", "_s)));
        m_observations->setItem(row, OcAriL, cell(o.ariL ? u"yes"_s : QString()));
        m_observations->setItem(row, OcReleased,
                                cell(o.released + (o.isPublic ? QString() : u" (proprietary)"_s)));
    }
}

const alma::Observation *AlmaArchiveWindow::currentObservation() const
{
    const int row = m_observations->currentRow();
    if (row < 0 || row >= m_search.observations.size() || m_observations->selectedItems().isEmpty())
        return nullptr;
    return &m_search.observations.at(row);
}

void AlmaArchiveWindow::onObservationChanged()
{
    m_productTable->setRowCount(0);
    m_products = {};
    ++m_previewSerial;
    updateOpenState();
    const alma::Observation *observation = currentObservation();
    if (!observation)
        return;
    if (observation->datalinkUrl.isEmpty()) {
        m_status->setText(u"This observation has no product list."_s);
        return;
    }
    // The cutout box starts on the observation's own position.
    if (std::isfinite(observation->ra) && std::isfinite(observation->dec)) {
        m_cutRa->setValue(observation->ra);
        m_cutDec->setValue(observation->dec);
    }
    m_status->setText(u"Reading the product list…"_s);
    setPreviewText(QString());
    const QString url = m_backendUrl;
    const QString token = m_backendToken;
    const QString datalink = observation->datalinkUrl;
    // A new watcher per request: the previous one may still be running, and its
    // answer must not fill this observation's table.
    auto *watcher = new QFutureWatcher<alma::ProductList>(this);
    const QString wanted = observation->datalinkUrl;
    connect(watcher, &QFutureWatcher<alma::ProductList>::finished, this, [this, watcher, wanted]() {
        watcher->deleteLater();
        const alma::Observation *now = currentObservation();
        if (!now || now->datalinkUrl != wanted)
            return;   // the selection moved on
        m_products = watcher->result();
        onProductsFinished();
    });
    watcher->setFuture(QtConcurrent::run([url, token, datalink]() {
        return BackendClient(url, token).almaProducts(datalink);
    }));
}

void AlmaArchiveWindow::onProductsFinished()
{
    if (!m_products.valid) {
        m_status->setText(m_products.error.isEmpty() ? u"The product list could not be read."_s
                                                      : m_products.error);
        return;
    }
    fillProducts();
    QStringList notes;
    notes << u"%1 image/cube file(s)"_s.arg(m_products.products.size());
    if (m_products.other > 0)
        notes << u"%1 other file(s) not listed (documentation, archives)"_s.arg(m_products.other);
    if (m_products.freeBytes > 0)
        notes << u"%1 free on the backend's disk"_s.arg(visivo::formatBytes(m_products.freeBytes));
    m_status->setText(notes.join(u" · "_s));
    setPreviewText(u"Select a product."_s);
}

void AlmaArchiveWindow::fillProducts()
{
    QSignalBlocker block(m_productTable);
    m_productTable->setRowCount(m_products.products.size());
    for (int row = 0; row < m_products.products.size(); ++row) {
        const alma::Product &p = m_products.products.at(row);
        m_productTable->setItem(row, PcField, cell(p.field, p.url));
        m_productTable->setItem(row, PcKind, cell(alma::productKindText(p)));
        m_productTable->setItem(row, PcFrequency, cell(alma::frequencyText(p.frequencyGhz, p.frequencyGhz)));
        m_productTable->setItem(row, PcSize, cell(alma::sizeText(p.sizeBytes)));
        m_productTable->setItem(row, PcCutout, cell(p.canCutout() ? u"yes"_s : u"whole file"_s));
        m_productTable->setItem(row, PcFile, cell(p.name, p.url));
    }
}

// ── one product ──────────────────────────────────────────────────────────────

const alma::Product *AlmaArchiveWindow::currentProduct() const
{
    const int row = m_productTable->currentRow();
    if (row < 0 || row >= m_products.products.size() || m_productTable->selectedItems().isEmpty())
        return nullptr;
    return &m_products.products.at(row);
}

void AlmaArchiveWindow::setPreviewText(const QString &text)
{
    m_preview->setPixmap(QPixmap());
    m_preview->setText(text);
}

void AlmaArchiveWindow::onProductChanged()
{
    ++m_previewSerial;
    updateOpenState();
    const alma::Product *product = currentProduct();
    if (!product) {
        m_productNote->clear();
        return;
    }
    QString note = u"%1\n%2"_s.arg(product->name, alma::sizeText(product->sizeBytes));
    if (product->container == u"fits.tgz"_s)
        note += u" (a compressed archive: unpacked while it is fetched)"_s;
    m_productNote->setText(note);
    showPreview(*product);
}

void AlmaArchiveWindow::showPreview(const alma::Product &product)
{
    // The archive offers no thumbnail: the backend draws one from the product
    // itself, which it fetches into its cache (where opening it later finds it).
    // Only small images are fetched for that.
    const qint64 limit = m_products.previewMaxBytes;
    if (product.isCube()) {
        setPreviewText(u"No preview for a cube (%1)."_s.arg(alma::sizeText(product.sizeBytes)));
        return;
    }
    if (limit > 0 && product.sizeBytes > limit) {
        setPreviewText(u"Too large for a preview (%1)."_s.arg(alma::sizeText(product.sizeBytes)));
        return;
    }
    setPreviewText(u"Fetching a preview…"_s);
    const int serial = m_previewSerial;
    const QString url = m_backendUrl;
    const QString token = m_backendToken;
    auto *watcher = new QFutureWatcher<PreviewOutcome>(this);
    connect(watcher, &QFutureWatcher<PreviewOutcome>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        const PreviewOutcome outcome = watcher->result();
        if (outcome.serial != m_previewSerial)
            return;   // another product was picked meanwhile
        QImage image;
        if (!outcome.png.isEmpty() && image.loadFromData(outcome.png)) {
            m_preview->setText(QString());
            m_preview->setPixmap(QPixmap::fromImage(image).scaled(
                    m_preview->size() - QSize(8, 8), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            setPreviewText(outcome.error.isEmpty() ? u"No preview."_s : outcome.error);
        }
    });
    watcher->setFuture(QtConcurrent::run([url, token, product, serial]() {
        PreviewOutcome outcome;
        outcome.serial = serial;
        outcome.png = BackendClient(url, token).almaPreview(product, outcome.error);
        return outcome;
    }));
}

void AlmaArchiveWindow::updateOpenState()
{
    const alma::Product *product = currentProduct();
    const bool can = product && product->canCutout();
    m_cutoutBox->setEnabled(can && !m_fetching);
    if (!can) {
        // Not a state to carry to the next product: the box means "ask the archive".
        QSignalBlocker block(m_cutoutBox);
        m_cutoutBox->setChecked(false);
    }
    m_cutoutBox->setToolTip(
            can || !product
                    ? u"The archive cuts the product (IVOA SODA) and only the cutout is fetched. "
                      u"A frequency range keeps just those channels of a cube."_s
                    : u"The archive offers no cutout service for this file (its reprocessed "
                      u"image library products are whole files): it is fetched whole."_s);
    const bool cutting = can && m_cutoutBox->isChecked();
    m_openButton->setText(cutting ? u"Fetch cutout and open"_s : u"Fetch and open"_s);
    m_openButton->setEnabled(product && !m_fetching);
}

// ── fetch and open ───────────────────────────────────────────────────────────

void AlmaArchiveWindow::openSelected()
{
    const alma::Product *selected = currentProduct();
    if (!selected || m_fetching)
        return;
    const alma::Product product = *selected;
    const bool cutting = product.canCutout() && m_cutoutBox->isChecked();

    // The size is shown before anything is fetched, and a large one is asked about.
    switch (alma::sizeGuard(product.sizeBytes, m_products.freeBytes, cutting)) {
    case alma::SizeGuard::Refuse:
        showFailure(alma::sizeRefusal(product, m_products.freeBytes));
        return;
    case alma::SizeGuard::Confirm: {
        QMessageBox box(QMessageBox::Question, windowTitle(),
                        alma::sizeQuestion(product, m_products.freeBytes),
                        QMessageBox::Cancel, this);
        box.setTextFormat(Qt::PlainText);
        QPushButton *go = box.addButton(u"Fetch %1"_s.arg(alma::sizeText(product.sizeBytes)),
                                        QMessageBox::AcceptRole);
        box.exec();
        if (box.clickedButton() != go)
            return;
        break;
    }
    case alma::SizeGuard::Fine:
        break;
    }

    std::optional<alma::Cutout> cutout;
    if (cutting) {
        alma::Cutout c;
        c.ra = m_cutRa->value();
        c.dec = m_cutDec->value();
        c.radiusDeg = m_cutRadius->value() / 3600.0;
        if (m_cutFreqMin->value() > 0.0 && m_cutFreqMax->value() > 0.0) {
            c.freqMinGhz = m_cutFreqMin->value();
            c.freqMaxGhz = m_cutFreqMax->value();
        }
        cutout = c;
    }

    m_fetching = true;
    updateOpenState();
    m_control = std::make_shared<visivo::BackendTaskControl>();
    ToolRunOptions fetchOptions;
    fetchOptions.control = m_control;
    m_fetchRunId = m_fetchRun->begin(cutting ? u"Asking the archive for a cutout of %1"_s.arg(product.name)
                                             : u"Fetching %1 to the backend"_s.arg(product.name),
                                     fetchOptions);
    m_status->setText(cutting ? u"The archive is cutting %1…"_s.arg(product.name)
                              : u"Fetching %1…"_s.arg(product.name));
    const QString url = m_backendUrl;
    const QString token = m_backendToken;
    m_fetchWatcher.setFuture(QtConcurrent::run([url, token, product, cutout, control = m_control]() {
        FetchOutcome outcome;
        outcome.result = BackendClient(url, token).almaFetchFollowingTask(product, cutout, control.get());
        outcome.cancelled = outcome.result.cancelled || control->aborted();
        return outcome;
    }));
}

void AlmaArchiveWindow::onFetchFinished()
{
    const FetchOutcome outcome = m_fetchWatcher.result();
    // Read again here: Cancel may have been pressed after the worker returned and
    // before this ran, and the user's request wins.
    const bool abortedHere = m_control && m_control->aborted();
    m_control.reset();
    const bool cancelledRun = outcome.cancelled || abortedHere;
    m_fetchRun->finish(m_fetchRunId,
                       cancelledRun ? ToolRun::End::Cancelled
                       : (outcome.result.valid && !outcome.result.path.isEmpty()) ? ToolRun::End::Done
                                                                                    : ToolRun::End::Failed,
                       cancelledRun ? u"Cancelled: nothing was kept."_s
                       : (outcome.result.valid && !outcome.result.path.isEmpty())
                               ? QString()
                               // The archive's own words, on the strip beside the button (#1023).
                               : (outcome.result.error.isEmpty()
                                          ? u"The product could not be fetched."_s
                                          : outcome.result.error.simplified()));
    m_fetching = false;
    updateOpenState();
    if (outcome.cancelled || abortedHere) {
        m_status->setText(u"Cancelled: nothing was kept."_s);
        return;
    }
    const alma::FetchResult &r = outcome.result;
    if (!r.valid || r.path.isEmpty()) {
        m_status->setText(r.error.isEmpty() ? u"The product could not be fetched."_s : r.error);
        return;
    }
    m_status->setText(r.cached
                              ? u"%1 was on the backend already (%2)."_s.arg(r.name, visivo::formatBytes(r.bytes))
                              : u"%1: %2 from the archive in %3 s%4."_s
                                        .arg(r.name, visivo::formatBytes(r.bytes))
                                        .arg(r.seconds, 0, 'f', 1)
                                        .arg(r.cutout ? u" (a cutout)"_s : QString()));
    emit productReady(r.path, r.name);
}

void AlmaArchiveWindow::showFailure(const QString &text)
{
    // A fetch in flight owns the strip; its own end will say what happened to it.
    if (m_fetchRun->running())
        return;
    m_fetchRun->finish(m_fetchRun->begin(u"Fetching"_s), ToolRun::End::Failed, text.simplified());
    m_status->setText(text.simplified());
}

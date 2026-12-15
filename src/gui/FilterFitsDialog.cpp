// FilterFitsDialog.cpp — see FilterFitsDialog.h.

#include "FilterFitsDialog.h"

#include "app/DatasetBeam.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

using namespace Qt::Literals::StringLiterals;

FilterFitsDialog::FilterFitsDialog(const QString &path, double pixelArcsec, int width, int height,
                                   const QString &backendUrl, const QString &backendToken,
                                   QWidget *parent)
    : FilterFitsDialog(QList<visivo::layersource::FilterInput>{
                               { QFileInfo(path).fileName(), path, pixelArcsec, width, height } },
                       0, backendUrl, backendToken, parent)
{
    // A cube has no layers to add to: the result opens as a window of its own.
    m_keepNote->setText(u"The original is kept. The result is a new file, opened in its own "
                        u"window."_s);
}

FilterFitsDialog::FilterFitsDialog(const QList<visivo::layersource::FilterInput> &inputs,
                                   int current, const QString &backendUrl,
                                   const QString &backendToken, QWidget *parent)
    : QDialog(parent),
      m_inputs(inputs),
      m_backendUrl(backendUrl),
      m_backendToken(backendToken)
{
    setWindowTitle(u"Smooth / Regrid"_s);
    buildUi();
    selectInput(current);
    connect(&m_watcher, &QFutureWatcher<BackendFilterFitsResult>::finished, this,
            &FilterFitsDialog::onFinished);
}

FilterFitsDialog::~FilterFitsDialog()
{
    // The work runs on the backend and finishes there whether or not this
    // dialog is listening; nothing is waited for, only disconnected.
    m_watcher.disconnect(this);
}

void FilterFitsDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);

    // Which image this works on, said first: with several layers open it used to be
    // the base image whatever was selected, and nothing in the dialog said so (#892).
    layout->addWidget(new QLabel(u"Image to filter"_s, this));
    if (m_inputs.size() > 1) {
        m_inputBox = new QComboBox(this);
        for (const auto &input : std::as_const(m_inputs))
            m_inputBox->addItem(input.label);
        layout->addWidget(m_inputBox);
        connect(m_inputBox, &QComboBox::activated, this, &FilterFitsDialog::selectInput);
    }
    m_source = new QLabel(QString(), this);
    m_source->setWordWrap(true);
    layout->addWidget(m_source);

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignLeft);

    m_smoothBox = new QCheckBox(u"Gaussian smoothing"_s, this);
    m_smoothBox->setChecked(true);
    form->addRow(m_smoothBox);

    m_fwhm = new QDoubleSpinBox(this);
    m_fwhm->setRange(0.1, 500.0);
    m_fwhm->setDecimals(2);
    m_fwhm->setValue(3.0);
    m_fwhm->setSuffix(u" px"_s);
    m_fwhm->setToolTip(u"Kernel FWHM in pixels. The beam in the output header is "
                       u"widened by this in quadrature."_s);
    form->addRow(u"FWHM"_s, m_fwhm);

    m_regridBox = new QCheckBox(u"Regrid (shrink)"_s, this);
    form->addRow(m_regridBox);

    m_factor = new QSpinBox(this);
    m_factor->setRange(2, 64);
    m_factor->setValue(2);
    m_factor->setPrefix(u"÷ "_s);
    form->addRow(u"Factor"_s, m_factor);

    m_combine = new QComboBox(this);
    // The default reads BUNIT on the backend, which is the only place that
    // knows it. Averaging a Jy/pixel map loses flux by the square of the
    // factor, and the legacy always averaged.
    m_combine->addItem(u"Automatic (from BUNIT)"_s, u"auto"_s);
    m_combine->addItem(u"Mean — surface brightness (Jy/beam, MJy/sr)"_s, u"mean"_s);
    m_combine->addItem(u"Sum — per pixel (Jy/pixel)"_s, u"sum"_s);
    form->addRow(u"Combine"_s, m_combine);

    m_outputName = new QLineEdit(this);
    m_outputName->setPlaceholderText(u"derived from the input name"_s);
    form->addRow(u"Save as"_s, m_outputName);

    layout->addLayout(form);

    m_summary = new QLabel(QString(), this);
    m_summary->setWordWrap(true);
    layout->addWidget(m_summary);

    m_status = new QLabel(QString(), this);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(u"Apply"_s);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &FilterFitsDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttons);

    connect(m_smoothBox, &QCheckBox::toggled, this, &FilterFitsDialog::updateSummary);
    connect(m_regridBox, &QCheckBox::toggled, this, &FilterFitsDialog::updateSummary);
    connect(m_fwhm, &QDoubleSpinBox::valueChanged, this, &FilterFitsDialog::updateSummary);
    connect(m_factor, &QSpinBox::valueChanged, this, &FilterFitsDialog::updateSummary);

    // What happens to the original, before anything is run: it is never touched.
    m_keepNote = new QLabel(u"The original is kept. The result is added as a new layer of "
                            u"this window, named after what was done to it; remove that "
                            u"layer to go back."_s,
                            this);
    m_keepNote->setWordWrap(true);
    m_keepNote->setEnabled(false);
    layout->insertWidget(layout->indexOf(m_summary) + 1, m_keepNote);
}

void FilterFitsDialog::setInputGeometry(int index, int width, int height, double pixelArcsec)
{
    if (index < 0 || index >= m_inputs.size())
        return;
    auto &input = m_inputs[index];
    if (width > 0 && height > 0) {
        input.width = width;
        input.height = height;
    }
    if (pixelArcsec > 0)
        input.pixelArcsec = pixelArcsec;
    if (index == m_current)
        selectInput(index);
}

void FilterFitsDialog::selectInput(int index)
{
    if (index < 0 || index >= m_inputs.size())
        return;
    m_current = index;
    const auto &input = m_inputs.at(index);
    m_path = input.path;
    m_inputLabel = input.label;
    m_pixelArcsec = input.pixelArcsec;
    m_width = input.width;
    m_height = input.height;
    if (m_inputBox)
        m_inputBox->setCurrentIndex(index);
    if (m_source) {
        QString size;
        if (m_width > 0 && m_height > 0)
            size = u"%1 × %2 pixels"_s.arg(m_width).arg(m_height);
        if (m_pixelArcsec > 0) {
            const QString scale = u"%1/pixel"_s.arg(
                    visivo::beam::formatAngularSize(m_pixelArcsec / 3600.0));
            size = size.isEmpty() ? scale : u"%1, %2"_s.arg(size, scale);
        }
        m_source->setText(size.isEmpty() ? QFileInfo(m_path).fileName()
                                         : u"%1\n%2"_s.arg(QFileInfo(m_path).fileName(), size));
    }
    updateSummary();
}

void FilterFitsDialog::updateSummary()
{
    const bool smooth = m_smoothBox && m_smoothBox->isChecked();
    const bool regrid = m_regridBox && m_regridBox->isChecked();
    if (m_fwhm)
        m_fwhm->setEnabled(smooth);
    if (m_factor)
        m_factor->setEnabled(regrid);
    if (m_combine)
        m_combine->setEnabled(regrid);
    if (m_buttons && m_buttons->button(QDialogButtonBox::Ok))
        m_buttons->button(QDialogButtonBox::Ok)->setEnabled(smooth || regrid);

    QStringList parts;
    if (smooth && m_pixelArcsec > 0) {
        parts << u"kernel %1 FWHM"_s.arg(visivo::beam::formatAngularSize(
                m_fwhm->value() * m_pixelArcsec / 3600.0));
    }
    if (regrid) {
        const int factor = m_factor->value();
        if (m_width > 0 && m_height > 0)
            parts << u"%1 × %2 pixels"_s.arg(m_width / factor).arg(m_height / factor);
        if (m_pixelArcsec > 0)
            parts << u"%1/pixel"_s.arg(
                    visivo::beam::formatAngularSize(m_pixelArcsec * factor / 3600.0));
    }
    if (!smooth && !regrid)
        parts << u"Nothing selected."_s;

    if (m_summary)
        m_summary->setText(u"Result: %1"_s.arg(parts.join(u", "_s)));
}

void FilterFitsDialog::accept()
{
    if (m_watcher.isRunning())
        return;
    const bool smooth = m_smoothBox && m_smoothBox->isChecked();
    const bool regrid = m_regridBox && m_regridBox->isChecked();
    if (!smooth && !regrid) {
        QMessageBox::warning(this, windowTitle(), u"Select at least one action."_s);
        return;
    }

    m_buttons->setEnabled(false);
    m_status->setText(u"Working on the backend…"_s);

    const QString url = m_backendUrl;
    const QString token = m_backendToken;
    const QString path = m_path;
    m_runPath = m_path;
    m_runLabel = m_inputLabel;
    const double fwhm = smooth ? m_fwhm->value() : 0.0;
    const int factor = regrid ? m_factor->value() : 1;
    const QString combine = m_combine->currentData().toString();
    const QString name = m_outputName->text().trimmed();
    m_watcher.setFuture(QtConcurrent::run([url, token, path, fwhm, factor, combine, name]() {
        BackendClient client(url, token);
        return client.filterFits(path, fwhm, factor, combine, name);
    }));
}

void FilterFitsDialog::onFinished()
{
    const BackendFilterFitsResult result = m_watcher.result();
    if (!result.valid) {
        m_buttons->setEnabled(true);
        m_status->setText(QString());
        QMessageBox box(QMessageBox::Critical, windowTitle(),
                        result.error.isEmpty() ? u"The filter failed."_s : result.error,
                        QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        box.exec();
        return;
    }

    // Say what was actually done, not what was asked: "combine" in particular
    // may have been decided from BUNIT rather than by the user.
    QStringList done;
    if (result.smoothFwhmPixels > 0) {
        done << (result.smoothFwhmArcsec > 0
                         ? u"smoothed with a %1 FWHM kernel"_s.arg(
                                   visivo::beam::formatAngularSize(result.smoothFwhmArcsec / 3600.0))
                         : u"smoothed with a %1 px FWHM kernel"_s.arg(result.smoothFwhmPixels, 0,
                                                                      'f', 2));
    }
    if (result.regridFactor > 1) {
        done << u"regridded ÷%1 (%2 of each block)"_s.arg(result.regridFactor).arg(result.combine);
    }
    m_status->setText(u"%1 — %2"_s.arg(result.workspaceFilename, done.join(u", "_s)));

    if (result.beamMissing) {
        // Not a failure, but not something to discover later either: the map is
        // in Jy/beam, the beam just grew, and nothing in the header says by how
        // much — so its fluxes no longer compare with the input's.
        QMessageBox box(QMessageBox::Warning, windowTitle(),
                        u"%1 was smoothed, but its header carries no beam "
                        u"(BMAJ/BMIN) while its unit is per beam.\n\nThe values "
                        u"could not be rescaled for the wider beam, so fluxes "
                        u"measured on the result are not comparable with the "
                        u"original."_s.arg(result.workspaceFilename),
                        QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        box.exec();
    }

    // The new layer's name and its provenance row carry the same words as this status.
    const QString smoothText = result.smoothFwhmPixels <= 0
            ? QString()
            : result.smoothFwhmArcsec > 0
                    ? visivo::beam::formatAngularSize(result.smoothFwhmArcsec / 3600.0)
                    : u"%1 px"_s.arg(result.smoothFwhmPixels, 0, 'f', 2);
    QVariantMap parameters;
    parameters.insert(u"Input"_s, m_runLabel);
    parameters.insert(u"Input file"_s, m_runPath);
    if (!smoothText.isEmpty())
        parameters.insert(u"Smoothing FWHM"_s, smoothText);
    if (result.regridFactor > 1) {
        parameters.insert(u"Regrid factor"_s, u"÷%1"_s.arg(result.regridFactor));
        parameters.insert(u"Combine"_s, result.combine);
    }
    parameters.insert(u"Output file"_s, result.workspaceFilename);
    parameters.insert(u"Original"_s, u"kept; the result is a separate layer"_s);
    emit filtered(result.outputPath, m_runLabel,
                  visivo::layersource::filterDescription(smoothText, result.regridFactor),
                  parameters);
    QDialog::accept();
}

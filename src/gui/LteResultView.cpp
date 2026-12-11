#include "LteResultView.h"
#include "FileSheet.h"

#include "WindowCloseShortcut.h"
#include "theme/ToolDialogStyle.h"

#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
namespace lte = visivo::lte;

LteResultView::LteResultView(QWidget *parent)
    : QWidget(parent)
{
    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(4, 4, 4, 4);
    m_note = new QLabel(u"Run the analysis to see its results here."_s, this);
    m_note->setWordWrap(true);
    m_note->setStyleSheet(ToolDialogStyle::helperCss());
    col->addWidget(m_note);
    m_table = new QTableWidget(this);
    m_table->setColumnCount(lte::tableColumns().size());
    m_table->setHorizontalHeaderLabels(lte::tableColumns());
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->verticalHeader()->setVisible(false);
    col->addWidget(m_table, 2);
    auto *mapsHdr = new QLabel(u"Maps"_s, this);
    mapsHdr->setStyleSheet(ToolDialogStyle::sectionCss());
    col->addWidget(mapsHdr);
    m_maps = new QListWidget(this);
    m_maps->setMaximumHeight(140);
    m_maps->setToolTip(u"Double-click a map to open it in a viewer."_s);
    col->addWidget(m_maps, 1);
    auto *assHdr = new QLabel(u"Assumptions"_s, this);
    assHdr->setStyleSheet(ToolDialogStyle::sectionCss());
    col->addWidget(assHdr);
    m_assumptions = new QPlainTextEdit(this);
    m_assumptions->setReadOnly(true);
    m_assumptions->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    col->addWidget(m_assumptions, 2);

    auto *buttons = new QHBoxLayout;
    m_openMapBtn = new QPushButton(u"Open Map"_s, this);
    m_openMapBtn->setEnabled(false);
    m_csvBtn = new QPushButton(u"Save CSV…"_s, this);
    m_csvBtn->setEnabled(false);
    buttons->addWidget(m_openMapBtn);
    buttons->addWidget(m_csvBtn);
    buttons->addStretch(1);
    col->addLayout(buttons);

    connect(m_csvBtn, &QPushButton::clicked, this, &LteResultView::saveCsv);
    connect(m_openMapBtn, &QPushButton::clicked, this, &LteResultView::openSelectedMap);
    connect(m_maps, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *) { this->openSelectedMap(); });
    connect(m_maps, &QListWidget::currentRowChanged, this,
            [this](int row) { m_openMapBtn->setEnabled(row >= 0); });
}

LteResultView *LteResultView::createWindow(QWidget *host)
{
    auto *dlg = new QDialog(host);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("CO Isotopologues (LTE): results"));
    dlg->setStyleSheet(ToolDialogStyle::inputCss());
    dlg->resize(760, 620);
    visivo::installCloseWindowShortcut(dlg);
    auto *col = new QVBoxLayout(dlg);
    col->setContentsMargins(16, 14, 16, 14);
    auto *view = new LteResultView(dlg);
    col->addWidget(view);
    return view;
}

void LteResultView::showRun(const LteRun &run)
{
    m_run = run;
    m_have = true;
    const lte::Response &response = run.response;

    m_table->setRowCount(response.regions.size());
    for (int row = 0; row < response.regions.size(); ++row) {
        const lte::RegionResult &r = response.regions.at(row);
        const QString name = row < run.regionNames.size() ? run.regionNames.at(row)
                                                          : u"Region %1"_s.arg(r.index + 1);
        const QStringList cells = lte::tableRow(r, name);
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new QTableWidgetItem(cells.at(c));
            if (c == cells.size() - 1 && !r.note.isEmpty())
                item->setToolTip(lte::prettySpecies(r.note));
            m_table->setItem(row, c, item);
        }
    }

    m_maps->clear();
    for (const lte::MapResult &m : response.maps) {
        const QString range = m.quantity == u"flag"_s
                ? QString()
                : u"  %1 … %2"_s.arg(lte::fmt(m.rangeMin), lte::fmt(m.rangeMax));
        auto *item = new QListWidgetItem(lte::mapLabel(m.quantity) + range, m_maps);
        item->setData(Qt::UserRole, m.outputPath);
        item->setData(Qt::UserRole + 1, lte::mapLabel(m.quantity));
        item->setToolTip(m.outputPath);
    }
    if (m_maps->count() > 0)
        m_maps->setCurrentRow(0);

    QStringList text = lte::assumptionLines(response.assumptions);
    if (!response.pixelFlags.isEmpty()) {
        QStringList counts;
        for (const auto &f : response.pixelFlags)
            counts << u"%1 %2"_s.arg(lte::pixelFlagLabel(f.first)).arg(f.second);
        text << u"Pixels: %1"_s.arg(counts.join(u", "_s));
    }
    for (const QString &w : response.warnings)
        text << u"Warning: %1"_s.arg(lte::prettySpecies(w));
    m_assumptions->setPlainText(text.join(u'\n'));

    QString summary = response.regions.isEmpty()
            ? u"%1 maps written (%2 × %3 pixels); no regions were measured."_s
                      .arg(response.maps.size()).arg(response.width).arg(response.height)
            : u"%1 region(s) measured, %2 maps written. Values are on the T_mb scale."_s
                      .arg(response.regions.size()).arg(response.maps.size());
    if (!run.inputs.distanceKpc && !response.regions.isEmpty())
        summary += u" Give a distance for the mass."_s;
    m_note->setText(summary);
    m_csvBtn->setEnabled(true);
}

QString LteResultView::recordedLabel(const LteRun &run)
{
    return u"CO isotopologues (LTE), %1"_s.arg(lte::transitionLabel(run.inputs.transition));
}

QVariantMap LteResultView::recordedParams(const LteRun &run)
{
    QVariantMap params;
    params.insert(u"Transition"_s, lte::transitionLabel(run.inputs.transition));
    params.insert(u"¹³CO"_s, run.label13);
    params.insert(u"C¹⁸O"_s, run.labelC18o);
    if (!run.inputs.dataset12co.isEmpty())
        params.insert(u"¹²CO"_s, run.label12);
    if (run.inputs.vMinKms && run.inputs.vMaxKms)
        params.insert(u"Velocity window"_s,
                      u"%1 to %2 km/s"_s.arg(*run.inputs.vMinKms, 0, 'g', 10)
                              .arg(*run.inputs.vMaxKms, 0, 'g', 10));
    params.insert(u"Assumptions"_s, lte::assumptionLines(run.response.assumptions).join(u"\n"_s));
    QStringList maps;
    for (const lte::MapResult &m : run.response.maps)
        maps << m.outputPath;
    params.insert(u"Maps"_s, maps.join(u"\n"_s));
    if (!run.regionNames.isEmpty())
        params.insert(u"Regions"_s, run.regionNames.join(u", "_s));
    return params;
}

void LteResultView::openSelectedMap()
{
    QListWidgetItem *item = m_maps->currentItem();
    if (!item)
        return;
    emit openMapRequested(item->data(Qt::UserRole).toString(),
                          u"LTE %1"_s.arg(item->data(Qt::UserRole + 1).toString()));
}

void LteResultView::saveCsv()
{
    if (!m_have || !m_run.response.valid)
        return;
    const QString path = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile,
            u"Save the LTE Table"_s, m_run.csvBase + u"_lte.csv"_s, u"CSV (*.csv)"_s);
    if (path.isEmpty())
        return;
    const QString title = u"CO Isotopologues (LTE)"_s;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, title, u"Could not write %1: %2"_s.arg(path, file.errorString()));
        return;
    }
    file.write(lte::toCsv(m_run.response, m_run.regionNames, m_run.provenance).toUtf8());
    if (!file.commit())
        QMessageBox::warning(this, title, u"Could not write %1: %2"_s.arg(path, file.errorString()));
}

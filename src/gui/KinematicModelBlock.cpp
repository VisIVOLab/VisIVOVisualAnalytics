#include "KinematicModelBlock.h"

#include "FileSheet.h"

#include <QCheckBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {
QDoubleSpinBox *makeSpin(double lo, double hi, double val, int decimals, const QString &suffix = {})
{
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(decimals);
    s->setSingleStep(1.0);
    s->setValue(val);
    if (!suffix.isEmpty())
        s->setSuffix(suffix);
    return s;
}
}   // namespace

KinematicModelBlock::KinematicModelBlock(int nx, int ny, const QString &dataset,
                                         const visivo::kinematic::StartVelocities &start,
                                         QWidget *parent)
    : ToolParamBlock(parent)
    , m_dataset(dataset)
{
    addNote(u"Build a regularly-rotating-disk model on the cube. Velocity fields (Vsys / Vrot / "
            u"σ) are in the cube's spectral unit, km/s once the axis converts. Appearance "
            u"(level, colour, opacity, wireframe) is tuned live afterwards, in the "
            u"overlay's settings."_s);

    // The parameters can be FITTED from the lasso selection instead of typed: the selection is
    // measured on the raw cube, its geometry read from moment 0, and a flat and a per-ring disc
    // fitted to its velocity field.
    addSection(u"Fit"_s);
    m_fitButton = new QPushButton(u"Fit from the lasso selection"_s);
    m_fitButton->setAutoDefault(false);
    addWidget(m_fitButton);
    m_fitInfo = addNote({});
    m_fitInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QObject::connect(m_fitButton, &QPushButton::clicked, this, &KinematicModelBlock::fitRequested);

    addSection(u"Disc"_s);
    m_x0 = makeSpin(0.0, nx, nx / 2.0, 1, u" px"_s);
    m_y0 = makeSpin(0.0, ny, ny / 2.0, 1, u" px"_s);
    m_pa = makeSpin(0.0, 360.0, 0.0, 1, u" °"_s);
    m_incl = makeSpin(0.0, 90.0, 45.0, 1, u" °"_s);
    m_rmax = makeSpin(1.0, std::max(nx, ny), std::min(nx, ny) / 4.0, 1, u" px"_s);
    // Three decimals, more on an axis with channels much finer than 1 (GHz), where three
    // would round the start values away.
    const int decimals = std::clamp(2 - int(std::floor(std::log10(start.sigma))), 3, 12);
    m_vsys = makeSpin(-1.0e12, 1.0e12, start.vsys, decimals);
    m_vrot = makeSpin(-1.0e9, 1.0e9, start.vrot, decimals);
    m_sigma = makeSpin(std::pow(10.0, -decimals), 1.0e9, start.sigma, decimals);
    addRow(u"Centre X (x0)"_s, m_x0);
    addRow(u"Centre Y (y0)"_s, m_y0);
    addRow(u"Position angle (PA)"_s, m_pa);
    addRow(u"Inclination"_s, m_incl);
    addRow(u"Disk radius (rmax)"_s, m_rmax);
    addRow(u"Systemic velocity (Vsys)"_s, m_vsys);
    addRow(u"Rotation velocity (Vrot)"_s, m_vrot);
    addRow(u"Velocity dispersion (σ)"_s, m_sigma);

    // When enabled, PA / inclination / Vrot vary with radius (the 3DBarolo / TiRiFiC picture)
    // via the ring table; the scalar PA / Incl / Vrot / rmax above are then ignored (x0, y0,
    // Vsys and σ stay shared).
    addSection(u"Per-ring profile"_s);
    m_perRing = new QCheckBox(u"Per-ring profile (warp / rotation curve)"_s);
    addRow({}, m_perRing);
    m_ringTable = new QTableWidget(0, 4);
    // Short captions: four columns share the Inspector's width, and a header cut short reads
    // as a different quantity.
    m_ringTable->setHorizontalHeaderLabels({ u"r (px)"_s, u"PA (°)"_s, u"i (°)"_s, u"Vrot"_s });
    const QStringList columnTips{ u"Ring radius, in pixels"_s, u"Position angle, degrees"_s,
                                  u"Inclination, degrees"_s, u"Rotation velocity"_s };
    for (int c = 0; c < 4; ++c)
        m_ringTable->horizontalHeaderItem(c)->setToolTip(columnTips[c]);
    m_ringTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_ringTable->verticalHeader()->setVisible(false);
    m_ringTable->setMinimumHeight(140);
    m_ringTable->setVisible(false);
    addWidget(m_ringTable);

    m_ringButtons = new QWidget;
    auto *ringButtons = new QHBoxLayout(m_ringButtons);
    ringButtons->setContentsMargins(0, 0, 0, 0);
    auto *addRing = new QPushButton(u"Add ring"_s);
    auto *removeRing = new QPushButton(u"Remove selected"_s);
    ringButtons->addWidget(addRing);
    ringButtons->addWidget(removeRing);
    ringButtons->addStretch(1);
    m_ringButtons->setVisible(false);
    addWidget(m_ringButtons);

    QObject::connect(m_perRing, &QCheckBox::toggled, this, [this](bool on) {
        m_ringTable->setVisible(on);
        m_ringButtons->setVisible(on);
        for (QDoubleSpinBox *s : { m_pa.data(), m_incl.data(), m_vrot.data(), m_rmax.data() })
            s->setEnabled(!on);
        // Seed two rings from the scalar values on first enable so the user has a sensible
        // starting curve.
        if (on && m_ringTable->rowCount() == 0)
            for (const auto &ring : visivo::kinematic::seedRings(m_rmax->value(), m_pa->value(),
                                                                m_incl->value(), m_vrot->value()))
                addRingRow(ring);
    });
    QObject::connect(addRing, &QPushButton::clicked, this, [this]() {
        double outermost = 0.0;
        for (int row = 0; row < m_ringTable->rowCount(); ++row)
            if (auto *it = m_ringTable->item(row, 0))
                outermost = std::max(outermost, it->text().toDouble());
        addRingRow({ visivo::kinematic::nextRingRadius(m_ringTable->rowCount(), outermost,
                                                       m_rmax->value()),
                     m_pa->value(), m_incl->value(), m_vrot->value() });
    });
    QObject::connect(removeRing, &QPushButton::clicked, this, [this]() {
        const int row = m_ringTable->currentRow() >= 0 ? m_ringTable->currentRow()
                                                       : m_ringTable->rowCount() - 1;
        if (row >= 0)
            m_ringTable->removeRow(row);
    });

    // Overlay runs the build; the rings as JSON travel with the rest of the analysis (what a
    // fit found, or was edited into) instead of being retyped.
    m_overlayButton = addButton(u"Overlay"_s, /*primary=*/true);
    QObject::connect(m_overlayButton, &QPushButton::clicked, this,
                     &KinematicModelBlock::overlayRequested);
    QPushButton *save = addButton(u"Save rings…"_s);
    save->setToolTip(u"Save the ring table as JSON."_s);
    QObject::connect(save, &QPushButton::clicked, this, &KinematicModelBlock::saveRings);
}

QPushButton *KinematicModelBlock::fitButton() const
{
    return m_fitButton;
}

QLabel *KinematicModelBlock::fitInfo() const
{
    return m_fitInfo;
}

void KinematicModelBlock::addRingRow(const visivo::kinematic::Ring &ring)
{
    const int row = m_ringTable->rowCount();
    m_ringTable->insertRow(row);
    for (int c = 0; c < 4; ++c)
        m_ringTable->setItem(row, c, new QTableWidgetItem(QString::number(ring[c], 'g', 6)));
}

bool KinematicModelBlock::model(Model *out, QString *problem) const
{
    Model m;
    m.x0 = m_x0->value();
    m.y0 = m_y0->value();
    m.pa = m_pa->value();
    m.incl = m_incl->value();
    m.rmax = m_rmax->value();
    m.vsys = m_vsys->value();
    m.vrot = m_vrot->value();
    m.sigma = m_sigma->value();
    if (m_perRing->isChecked()) {
        QString error;
        m.rings = tableRings(&error);
        if (error.isEmpty() && m.rings.isEmpty())
            error = u"Per-ring profile is enabled but the ring table is empty. Add at least one "
                    u"ring, or disable per-ring mode."_s;
        if (!error.isEmpty()) {
            if (problem)
                *problem = error;
            return false;
        }
    }
    *out = m;
    return true;
}

QVariantMap KinematicModelBlock::savedParameters() const
{
    // The ring table is saved as typed, with its switch and the fit's summary, so closing the
    // tool after a build loses none of it.
    QVector<QStringList> rows;
    for (int row = 0; row < m_ringTable->rowCount(); ++row) {
        QStringList cells;
        for (int c = 0; c < 4; ++c)
            cells << (m_ringTable->item(row, c) ? m_ringTable->item(row, c)->text() : QString());
        rows.append(cells);
    }
    return { { u"x0"_s, m_x0->value() },     { u"y0"_s, m_y0->value() },
             { u"pa"_s, m_pa->value() },     { u"incl"_s, m_incl->value() },
             { u"rmax"_s, m_rmax->value() }, { u"vsys"_s, m_vsys->value() },
             { u"vrot"_s, m_vrot->value() }, { u"sigma"_s, m_sigma->value() },
             { u"perRing"_s, m_perRing->isChecked() },
             { u"rings"_s, visivo::kinematic::tableToText(rows) },
             { u"fitSummary"_s, m_fitText }, { u"overlaySummary"_s, m_overlayText } };
}

void KinematicModelBlock::restore(const QVariantMap &saved)
{
    if (saved.isEmpty())
        return;
    // setValue clamps to each spin's range.
    const std::pair<const char *, QDoubleSpinBox *> fields[] = {
        { "x0", m_x0 },     { "y0", m_y0 },     { "pa", m_pa },     { "incl", m_incl },
        { "rmax", m_rmax }, { "vsys", m_vsys }, { "vrot", m_vrot }, { "sigma", m_sigma } };
    for (const auto &[key, spin] : fields)
        if (saved.contains(QString::fromLatin1(key)))
            spin->setValue(saved.value(QString::fromLatin1(key)).toDouble());
    // The rings first, then the switch: switching on seeds a table only when there is none.
    m_ringTable->setRowCount(0);
    for (const QStringList &cells :
         visivo::kinematic::tableFromText(saved.value(u"rings"_s).toString())) {
        const int row = m_ringTable->rowCount();
        m_ringTable->insertRow(row);
        for (int c = 0; c < 4; ++c)
            m_ringTable->setItem(row, c, new QTableWidgetItem(cells[c]));
    }
    m_perRing->setChecked(saved.value(u"perRing"_s).toBool());
    m_fitText = saved.value(u"fitSummary"_s).toString();
    m_overlayText = saved.value(u"overlaySummary"_s).toString();
    refreshSummary();
    setStatus(u"↺ Restored from your last session for this cube."_s);
}

void KinematicModelBlock::setFitSummary(const QString &text)
{
    m_fitText = text;
    m_overlayText.clear();   // it described the model before this fit
    refreshSummary();
}

void KinematicModelBlock::setOverlaySummary(const QString &text)
{
    m_overlayText = text;
    refreshSummary();
}

void KinematicModelBlock::refreshSummary()
{
    QStringList lines;
    if (!m_fitText.isEmpty())
        lines << m_fitText;
    if (!m_overlayText.isEmpty())
        lines << u"Overlaid model: "_s + m_overlayText;
    // "fitShown" tells the window to keep this text instead of its instructions.
    m_fitInfo->setProperty("fitShown", !lines.isEmpty());
    if (lines.isEmpty())
        m_fitInfo->clear();
    else
        m_fitInfo->setText(lines.join(u'\n'));
}

void KinematicModelBlock::setModel(const Model &fit)
{
    m_x0->setValue(fit.x0);
    m_y0->setValue(fit.y0);
    m_pa->setValue(fit.pa);
    m_incl->setValue(fit.incl);
    m_rmax->setValue(fit.rmax);
    m_vsys->setValue(fit.vsys);
    m_vrot->setValue(fit.vrot);
    m_sigma->setValue(fit.sigma);
    m_ringTable->setRowCount(0);
    for (const auto &ring : fit.rings)
        addRingRow(ring);
    // The warped model is the fit's when it has rings enough to vary.
    m_perRing->setChecked(fit.rings.size() >= 3);
}

void KinematicModelBlock::setBusy(bool busy)
{
    if (m_overlayButton)
        m_overlayButton->setEnabled(!busy);
}

QVector<visivo::kinematic::Ring> KinematicModelBlock::tableRings(QString *error) const
{
    QVector<QStringList> rows;
    for (int row = 0; row < m_ringTable->rowCount(); ++row) {
        QStringList cells;
        for (int c = 0; c < 4; ++c)
            cells << (m_ringTable->item(row, c) ? m_ringTable->item(row, c)->text() : QString());
        rows.append(cells);
    }
    return visivo::kinematic::parseRings(rows, error);
}

void KinematicModelBlock::saveRings()
{
    // The table is saved whether or not per-ring mode is on, as long as it reads.
    QString error;
    const auto rings = tableRings(&error);
    if (!error.isEmpty() || rings.isEmpty()) {
        QMessageBox::warning(this, u"Kinematic Model"_s,
                             error.isEmpty() ? u"The ring table is empty."_s : error);
        return;
    }
    QJsonArray arr;
    for (const auto &ring : rings)
        arr.append(QJsonObject{ { u"r_pix"_s, ring[0] }, { u"pa_deg"_s, ring[1] },
                                { u"incl_deg"_s, ring[2] }, { u"vrot"_s, ring[3] } });
    const QJsonObject doc{ { u"dataset"_s, m_dataset },
                           { u"x0"_s, m_x0->value() }, { u"y0"_s, m_y0->value() },
                           { u"vsys"_s, m_vsys->value() }, { u"sigma"_s, m_sigma->value() },
                           { u"velocity_unit"_s, u"km/s"_s }, { u"rings"_s, arr } };
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString path = visivo::runFileSheet(
            this, visivo::FileSheetKind::SaveFile, u"Save rings as JSON"_s,
            QDir(dir).filePath(QFileInfo(m_dataset).completeBaseName() + u"_rings.json"_s),
            u"JSON (*.json)"_s);
    if (path.isEmpty())
        return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || f.write(QJsonDocument(doc).toJson(QJsonDocument::Indented)) < 0)
        QMessageBox::warning(this, u"Kinematic Model"_s,
                             u"Could not write %1:\n%2"_s.arg(path, f.errorString()));
}

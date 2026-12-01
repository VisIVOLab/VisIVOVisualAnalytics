// The PV diagram's colour map and contours in the Inspector — partial class of
// vtkWindowCube (issue #581).
//
// The diagram is a QCustomPlot, not a Pane2DView, so it has its own page of
// DISPLAY controls (the stretch is the first row of it, in vtkWindowCube.cpp).
// Here come the other two: a colour map from the app's registry, and the same
// contour panel as the slice's and the image viewer's (ContourSettingsPanel),
// which PvDiagramWidget applies to the diagram's own pixels through the shared
// ContourLayer.

#include "vtkWindowCube.h"

#include "ColorMaps.h"
#include "ContourSettingsPanel.h"
#include "CubeUiAssembler.h"
#include "PvDiagramWidget.h"
#include "theme/VisivoTheme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
namespace vc = visivo::contours;

void vtkWindowCube::buildPvDisplayControls(QWidget *page, QVBoxLayout *layout)
{
    const QString labelCss = QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;")
                                     .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()));
    m_pvDisplayBox = new QWidget(page);
    auto *box = new QVBoxLayout(m_pvDisplayBox);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(6);

    // The registry's maps, as the other panes' "More maps" picker lists them:
    // every one but MinMax, which is a range mode and not a colour map.
    auto *row = new QWidget(m_pvDisplayBox);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    auto *label = new QLabel(u"Color map"_s, row);
    label->setStyleSheet(labelCss);
    h->addWidget(label, 0);
    m_pvColourCombo = new QComboBox(row);
    for (const std::string &name : ColorMaps::GetColorMapNames()) {
        const QString qn = QString::fromStdString(name);
        if (qn == u"MinMax"_s)
            continue;
        m_pvColourCombo->addItem(QIcon(CubeUiAssembler::buildLutPreview(qn, 48, 12)), qn);
    }
    m_pvColourCombo->setMinimumWidth(0);
    m_pvColourCombo->setMinimumContentsLength(3);
    m_pvColourCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_pvColourCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_pvColourCombo->setFixedHeight(26);
    m_pvColourCombo->setToolTip(u"The colour map of the diagram and its colour bar."_s);
    h->addWidget(m_pvColourCombo, 1);
    row->setFixedHeight(28);
    box->addWidget(row);

    m_pvContoursCheck = new QCheckBox(u"Contours"_s, m_pvDisplayBox);
    m_pvContoursCheck->setStyleSheet(QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;")
                                             .arg(QLatin1StringView(VisivoTheme::kOnSurface())));
    m_pvContoursCheck->setToolTip(u"Draw contours over the diagram: levels in sigma of its own "
                                  u"noise, logarithmic or typed, an optional smoothing, colours, "
                                  u"line width and dashed negative levels. They are in the PNG "
                                  u"and PDF the diagram saves."_s);
    box->addWidget(m_pvContoursCheck);
    m_pvContourPanel = new ContourSettingsPanel(m_pvDisplayBox);
    m_pvContourPanel->hide();
    box->addWidget(m_pvContourPanel);
    m_pvDisplayBox->hide();
    layout->addWidget(m_pvDisplayBox);

    QObject::connect(m_pvColourCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (m_applyingPaneDisplay || !this->pvDiagramWidget)
            return;
        this->pvDiagramWidget->setColourMap(m_pvColourCombo->currentText());
    });
    QObject::connect(m_pvContoursCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_applyingPaneDisplay || !this->pvDiagramWidget)
            return;
        this->pvDiagramWidget->setContoursVisible(on);
        syncPvDisplayControls();
    });
    QObject::connect(m_pvContourPanel, &ContourSettingsPanel::changed, this,
                     &vtkWindowCube::onPvContourPanelChanged);
    QObject::connect(m_pvContourPanel, &ContourSettingsPanel::estimateRequested, this, [this]() {
        if (!this->pvDiagramWidget || !m_pvContourPanel)
            return;
        const double sigma = this->pvDiagramWidget->contourNoise();
        if (!(sigma > 0.0)) {
            this->statusBar()->showMessage(
                    u"The noise of this diagram could not be measured: type it."_s, 6000);
            return;
        }
        vc::Settings s = m_pvContourPanel->settings();   // edits not applied yet are kept
        s.sigma = sigma;
        m_pvContourPanel->setSettings(s);
        m_pvContourPanel->setProblem(this->pvDiagramWidget->setContourSettings(s));
        this->statusBar()->showMessage(
                u"Noise σ = %1 (1.4826 × MAD of the pixels of this diagram)"_s.arg(sigma, 0, 'g', 6),
                8000);
    });
}

void vtkWindowCube::onPvContourPanelChanged()
{
    if (!this->pvDiagramWidget || !m_pvContourPanel)
        return;
    vc::Settings s = m_pvContourPanel->settings();
    // Levels in sigma need a noise: start from the diagram's own.
    if (s.levelMode == vc::LevelMode::Sigma && !(s.sigma > 0.0)) {
        s.sigma = this->pvDiagramWidget->contourNoise();
        m_pvContourPanel->setSettings(s);
    }
    m_pvContourPanel->setProblem(this->pvDiagramWidget->setContourSettings(s));
}

void vtkWindowCube::syncPvDisplayControls()
{
    if (!m_pvDisplayBox)
        return;
    const bool active = m_activePane >= 0 && m_activePane < 4
            && m_slots[m_activePane].view.kind == ViewId::Product && !m_pvProductId.isEmpty()
            && m_slots[m_activePane].view.productId == m_pvProductId && this->pvDiagramWidget;
    m_pvDisplayBox->setVisible(active);
    if (!active)
        return;
    PvDiagramWidget *pv = this->pvDiagramWidget.data();
    const QSignalBlocker blockCombo(m_pvColourCombo);
    const QSignalBlocker blockCheck(m_pvContoursCheck);
    const int at = m_pvColourCombo->findText(pv->colourMap());
    if (at >= 0)
        m_pvColourCombo->setCurrentIndex(at);
    m_pvContoursCheck->setChecked(pv->contoursVisible());
    m_pvContoursCheck->setEnabled(pv->hasData());
    // The panel shows what the diagram draws with (its levels came from the
    // first cut's data); setSettings() does not emit changed().
    m_pvContourPanel->setSettings(pv->contourSettings());
    m_pvContourPanel->setProblem(pv->contourProblem());
    m_pvContourPanel->setVisible(pv->contoursVisible());
}

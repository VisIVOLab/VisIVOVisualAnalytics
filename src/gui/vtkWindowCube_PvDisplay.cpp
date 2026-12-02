// The PV diagram's colour map in the left dock — partial class of vtkWindowCube
// (issue #581).
//
// The diagram is a QCustomPlot, not a Pane2DView, so it has its own page of
// DISPLAY controls (the stretch is the first row of it, in vtkWindowCube.cpp).
// Here comes the other one: a colour map from the app's registry. The diagram's
// contours are not a display setting but the Contours tool's: they are a source
// of its shared Parameters block (vtkWindowCube_Contours.cpp, issue #681).

#include "vtkWindowCube.h"

#include "ColorMaps.h"
#include "CubeUiAssembler.h"
#include "PvDiagramWidget.h"
#include "theme/VisivoTheme.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QSignalBlocker>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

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

    m_pvDisplayBox->hide();
    layout->addWidget(m_pvDisplayBox);

    QObject::connect(m_pvColourCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (m_applyingPaneDisplay || !this->pvDiagramWidget)
            return;
        this->pvDiagramWidget->setColourMap(m_pvColourCombo->currentText());
    });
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
    const int at = m_pvColourCombo->findText(pv->colourMap());
    if (at >= 0)
        m_pvColourCombo->setCurrentIndex(at);
}

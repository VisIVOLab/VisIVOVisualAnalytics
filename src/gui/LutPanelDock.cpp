#include "LutPanelDock.h"

#include "LUTCustomizerWidget.h"
#include "LutEditorPrefs.h"

#include <QAction>
#include <QMainWindow>
#include <QSettings>
#include <QSignalBlocker>
#include <QToolButton>

using namespace Qt::StringLiterals;

LutPanelDock::LutPanelDock(QMainWindow *window)
    : QDockWidget(u"Colour map"_s, window)
{
    this->setObjectName(u"ColourMapPanelDock"_s);
    // Closable and movable, not floatable: the floating editor is the dialog.
    this->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
    this->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea);

    m_editor = new LUTCustomizerWidget(this);
    m_editor->setPanelMode();
    this->setWidget(m_editor);
    // A panel taller than the plot and the three fields would only steal the view.
    this->setMaximumHeight(300);

    m_toggle = new QAction(u"Colour Map Panel"_s, this);
    m_toggle->setCheckable(true);
    m_toggle->setToolTip(u"Show the colour map editor as a panel under the view. It edits the "
                         u"selected layer as you change it; the floating editor stays on "
                         u"the layer's Edit button."_s);
    QObject::connect(m_toggle, &QAction::toggled, this, [this](bool on) { this->setPanelShown(on); });

    QObject::connect(m_editor, &LUTCustomizerWidget::closeRequested, this,
                     [this]() { this->setPanelShown(false); });
    QObject::connect(m_editor, &LUTCustomizerWidget::popOutRequested, this, [this]() {
        m_poppingOut = true;
        this->hide();
        m_poppingOut = false;
        QSettings settings;
        visivo::lutEditorPrefs::save(
                settings, visivo::lutEditorPrefs::afterPopOut(visivo::lutEditorPrefs::load(settings)));
        this->onVisibilityChanged();
        emit this->popOutRequested();
    });
    QObject::connect(this, &QDockWidget::visibilityChanged, this,
                     [this](bool) { this->onVisibilityChanged(); });
    this->hide();   // the window decides, from the remembered choice
}

void LutPanelDock::attachToolButton(QToolButton *button)
{
    if (!button || !m_toggle)
        return;
    button->setCheckable(true);
    button->setChecked(m_toggle->isChecked());
    QObject::connect(button, &QToolButton::toggled, m_toggle, &QAction::setChecked);
    QObject::connect(m_toggle, &QAction::toggled, button, [button](bool on) {
        const QSignalBlocker blocker(button);
        button->setChecked(on);
    });
}

void LutPanelDock::setPanelShown(bool shown)
{
    if (shown == panelShown())
        return;
    this->setHidden(!shown);
    this->onVisibilityChanged();
}

void LutPanelDock::onVisibilityChanged()
{
    if (m_poppingOut)
        return;
    // isHidden(), not isVisible(): a window that closes hides its docks without
    // the user having closed the panel, and a tab that goes behind another
    // bottom dock is not a closed panel either.
    const bool shown = panelShown();
    // The toggle (and the toolbar button that follows it) shows what the panel
    // is, whoever changed it; setPanelShown() ignores the echo.
    if (m_toggle && m_toggle->isChecked() != shown)
        m_toggle->setChecked(shown);
    if (shown == m_known)
        return;
    m_known = shown;
    QSettings settings;
    visivo::lutEditorPrefs::save(settings,
                                 visivo::lutEditorPrefs::afterPanelToggled(
                                         visivo::lutEditorPrefs::load(settings), shown));
    emit this->shownChanged(shown);
}

bool LutPanelDock::preferred()
{
    QSettings settings;
    return visivo::lutEditorPrefs::load(settings).preferPanel;
}

bool LutPanelDock::reopenOnStart()
{
    QSettings settings;
    return visivo::lutEditorPrefs::reopenPanelOnStart(visivo::lutEditorPrefs::load(settings));
}

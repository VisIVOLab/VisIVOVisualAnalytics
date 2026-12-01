#ifndef SettingsDialog_h
#define SettingsDialog_h

#include <QDialog>
#include <QPointer>

class AuthWrapper;
class BackendsSettingsWidget;
class Settings;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QSpinBox;
class RegionStyleEditor;

enum class AuthService;

QT_BEGIN_NAMESPACE
namespace Ui {
class SettingsDialog;
}
QT_END_NAMESPACE

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(Settings *settings, AuthWrapper *auth, QWidget *parent = nullptr);
    ~SettingsDialog() override;

public slots:
    void accept() override;

private slots:
    void selectPythonLocation();
    void selectPanoramicView();
    void updateAuthStatus(AuthService service);
    void VLKBAuthTriggered();
    void restoreDefaults();

private:
    Ui::SettingsDialog *ui;
    QPointer<Settings> settings;
    QPointer<AuthWrapper> auth;
    BackendsSettingsWidget *backendsWidget{ nullptr };

    // Scientific-copilot LLM provider (persisted; applied to the backend on OK).
    QComboBox *m_copilotProvider{ nullptr };
    QLineEdit *m_copilotKey{ nullptr };
    QLineEdit *m_copilotUrl{ nullptr };
    QLineEdit *m_copilotModel{ nullptr };
    QWidget *buildCopilotSection();   ///< build the group, pre-filled from Settings
    /// Reparent every section into a QTabWidget and size the dialog to it.
    // Headset pairing (issues #214, #344), for a backend started here.
    QCheckBox *m_vrPairEnabled{ nullptr };
    QLineEdit *m_vrPairUrl{ nullptr };
    QLineEdit *m_vrPageUrl{ nullptr };
    QWidget *buildVrPairingSection();   ///< build the group, pre-filled from Settings
    // Level of detail of the 3-D view of a large cube (issue #321).
    QCheckBox *m_lodEnabled{ nullptr };
    QSpinBox *m_lodBudget{ nullptr };
    QCheckBox *m_lodAuto{ nullptr };
    QWidget *buildLargeCubesSection();   ///< build the group, pre-filled from Settings
    // Default style of a new region (issue #583).
    RegionStyleEditor *m_regionStyle{ nullptr };
    QWidget *buildRegionsSection();   ///< build the group, pre-filled from Settings
    void buildTabs(QWidget *copilotSection, QWidget *vrPairingSection, QWidget *largeCubesSection,
                   QWidget *regionsSection);

    void setVLKBAuthStatus();
};

#endif

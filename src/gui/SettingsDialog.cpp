#include "SettingsDialog.h"
#include "ui_SettingsDialog.h"

#include "AuthWrapper.h"
#include "BackendsSettingsWidget.h"
#include "CopilotStatus.h"
#include "RegionModel.h"
#include "RegionStyleEditor.h"
#include "Settings.h"
#include "app/VrPairService.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>

#include <algorithm>
#include <limits>

using namespace Qt::StringLiterals;

SettingsDialog::SettingsDialog(Settings *settings, AuthWrapper *auth, QWidget *parent)
    : QDialog(parent), ui(new Ui::SettingsDialog), settings(settings), auth(auth)
{
    ui->setupUi(this);

    // Reload just in case the file has been modified by another program
    this->settings->reload();

    // UI
    ui->comboTheme->setCurrentIndex(static_cast<int>(this->settings->getColorScheme()));
    ui->comboPlotTheme->setCurrentIndex(this->settings->getPlotTheme());

    // Python
    ui->linePythonPath->setText(this->settings->getPythonLocation());
    ui->btnPython->setIcon(QIcon(u":/icons/FILE_OPEN.png"_s));
    QObject::connect(ui->btnPython, &QToolButton::clicked, this,
                     &SettingsDialog::selectPythonLocation);

    // Panoramic View
    ui->linePanoramicView->setText(this->settings->getPanoramicView());
    ui->btnPanoramicView->setIcon(QIcon(u":/icons/FILE_OPEN.png"_s));
    QObject::connect(ui->btnPanoramicView, &QToolButton::clicked, this,
                     &SettingsDialog::selectPanoramicView);

    // Visualization group
    ui->lineMaxGlyphs->setText(QString::number(this->settings->getMaxGlyphs()));
    ui->lineMaxGlyphs->setValidator(
            new QIntValidator(0, std::numeric_limits<int>::max(), ui->lineMaxGlyphs));

    // Backend group
    ui->lineBackendUrl->setText(this->settings->getBackendUrl());
    ui->lineBackendToken->setText(this->settings->getBackendToken());
    QObject::connect(ui->btnBackendTokenShow, &QToolButton::toggled, this,
                     [this](bool checked) {
                         ui->lineBackendToken->setEchoMode(
                                 checked ? QLineEdit::EchoMode::Normal
                                         : QLineEdit::EchoMode::Password);
                     });
    if (const Settings::SessionBackend *session = Settings::sessionBackend()) {
        // Shown, not editable: this run's remote backend is not saved, and the
        // saved local backend comes back with the next plain launch.
        const QString why = u"This run uses the remote backend \"%1\" given at launch "
                            u"(--backend). The saved local backend is unchanged and is "
                            u"used again when VisIVO is started without --backend."_s
                                    .arg(session->name);
        for (QLineEdit *field : { ui->lineBackendUrl, ui->lineBackendToken }) {
            field->setReadOnly(true);
            field->setToolTip(why);
        }
    }
    if (!Settings::sessionBackend() && !Settings::localBackendForRun().isEmpty()) {
        const QString why = u"This window was opened on this computer's own backend "
                            u"(--local-backend) because the saved backend address is not "
                            u"this computer. The saved address is unchanged and is used "
                            u"again when VisIVO is started without --local-backend."_s;
        for (QLineEdit *field : { ui->lineBackendUrl, ui->lineBackendToken }) {
            field->setReadOnly(true);
            field->setToolTip(why);
        }
    }
    QObject::connect(ui->btnBackendTokenCopy, &QToolButton::clicked, this, [this]() {
        const QString token = ui->lineBackendToken->text().trimmed();
        if (!token.isEmpty()) {
            QGuiApplication::clipboard()->setText(token);
        }
    });

    // VLKB group
    ui->lineVLKBUrl->setText(this->settings->getVLKBUrl());
    this->setVLKBAuthStatus();
    ui->checkVLKBSearch->setChecked(this->settings->getSearchOnImportFlag());
    ui->checkUpdates->setChecked(this->settings->getCheckForUpdates());
    QObject::connect(ui->btnVLKBAuth, &QPushButton::clicked, this,
                     &SettingsDialog::VLKBAuthTriggered);

    // Remote backends (distributed-backend pattern — one node per SRC).
    // Inject the widget into the dialog's vertical layout just above the
    // buttonBox so it appears at the bottom alongside the other groups.
    this->backendsWidget = new BackendsSettingsWidget(this->settings, this);

    // Scientific-copilot LLM provider section (persisted here; the Copilot panel
    // re-applies it to the backend on Settings::updated). Both this and the
    // remote-backends widget are placed by buildTabs() below.
    QWidget *copilotSection = this->buildCopilotSection();
    QWidget *vrPairingSection = this->buildVrPairingSection();
    QWidget *largeCubesSection = this->buildLargeCubesSection();
    QWidget *regionsSection = this->buildRegionsSection();

    // Restore defaults
    QObject::connect(ui->buttonBox, &QDialogButtonBox::clicked, this,
                     [this](QAbstractButton *button) {
                         if (ui->buttonBox->buttonRole(button) == QDialogButtonBox::ResetRole) {
                             this->restoreDefaults();
                         }
                     });

    // Update labels when user's authentication status changes
    QObject::connect(this->auth, &AuthWrapper::granted, this, &SettingsDialog::updateAuthStatus);
    QObject::connect(this->auth, &AuthWrapper::loggedOut, this, &SettingsDialog::updateAuthStatus);

    // Signal-to-signal connection to notify other classes they need to reload
    // their settings
    QObject::connect(this, &SettingsDialog::accepted, this->settings, &Settings::updated);

    // Group the sections into tabs rather than stacking all eight of them in one
    // column. Stacked, the dialog is taller than most screens and the only way
    // to reach the copilot or the remote backends is a long scroll past settings
    // nobody was looking for; the button box also drifts off-screen. Each tab
    // keeps its own scroll area, so a tab that still overflows (a long list of
    // remote backends) stays reachable, and the button box is pinned outside
    // them all.
    this->buildTabs(copilotSection, vrPairingSection, largeCubesSection, regionsSection);
}

// Move the sections built by the .ui file (plus the two built in code) into a
// QTabWidget. The widgets are reparented, never recreated, so every pointer the
// rest of this class holds — ui->lineVLKBUrl, m_copilotKey, … — stays valid.
void SettingsDialog::buildTabs(QWidget *copilotSection, QWidget *vrPairingSection,
                               QWidget *largeCubesSection, QWidget *regionsSection)
{
    auto *outer = qobject_cast<QVBoxLayout *>(this->layout());
    if (!outer)
        return;

    // Take the sections out of the dialog's layout before anything is added
    // back, so nothing is left behind if the .ui gains a section later: whatever
    // is not claimed by a tab below goes to the first one.
    outer->removeWidget(ui->buttonBox);
    QList<QWidget *> loose;
    while (outer->count() > 0) {
        QLayoutItem *item = outer->takeAt(0);
        if (QWidget *w = item->widget())
            loose.append(w);
        delete item;   // the wrapper, not the widget
    }

    auto *tabs = new QTabWidget(this);

    // One tab = a scroll area over a column of group boxes.
    auto addTab = [&](const QString &title, const QList<QWidget *> &sections) {
        auto *page = new QWidget;
        auto *col = new QVBoxLayout(page);
        col->setContentsMargins(4, 8, 4, 4);
        col->setSpacing(8);
        for (QWidget *w : sections) {
            if (!w)
                continue;
            loose.removeOne(w);
            col->addWidget(w);
        }
        col->addStretch(1);   // sections keep their height, they don't spread
        auto *scroll = new QScrollArea(tabs);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(page);
        tabs->addTab(scroll, title);
        return page;
    };

    QWidget *first = addTab(tr("General"), { ui->groupUI, ui->groupPython,
                                             ui->groupVisualization, largeCubesSection,
                                             regionsSection });
    addTab(tr("Data Access"), { ui->groupVLKB, ui->groupPanoramicView });
    addTab(tr("Backends"), { ui->groupBackend, this->backendsWidget, vrPairingSection });
    addTab(tr("Copilot"), { copilotSection });

    // Anything the .ui grew that no tab claimed (and the spacer it ends with).
    if (auto *col = qobject_cast<QVBoxLayout *>(first->layout())) {
        for (QWidget *w : std::as_const(loose))
            col->insertWidget(col->count() - 1, w);
    }

    outer->addWidget(tabs);
    outer->addWidget(ui->buttonBox);

    // Open large enough to show a whole tab. sizeHint() cannot be used here: a
    // QScrollArea reports a small hint of its own regardless of its contents, so
    // asking the dialog collapsed it to a few hundred pixels and every tab
    // opened already scrolled. Measure the widest page instead, and cap against
    // the screen.
    int w = 0, h = 0;
    for (int i = 0; i < tabs->count(); ++i) {
        if (auto *sa = qobject_cast<QScrollArea *>(tabs->widget(i))) {
            if (QWidget *page = sa->widget()) {
                w = qMax(w, page->sizeHint().width());
                h = qMax(h, page->sizeHint().height());
            }
        }
    }
    // Room for the tab bar, the button box, the frame and a scrollbar.
    w += 60;
    h += tabs->tabBar()->sizeHint().height() + ui->buttonBox->sizeHint().height() + 60;
    // Floor first, then the screen cap — the other way round a small display
    // would be overruled by the floor and the button box would sit off-screen.
    w = qMax(w, 620);
    h = qMax(h, 480);
    if (QScreen *scr = this->screen()) {
        const QRect avail = scr->availableGeometry();
        w = qMin(w, static_cast<int>(avail.width() * 0.9));
        h = qMin(h, static_cast<int>(avail.height() * 0.9));
    }
    this->resize(w, h);
}

SettingsDialog::~SettingsDialog()
{
    delete ui;
}

void SettingsDialog::accept()
{
    this->settings->setColorScheme(static_cast<Qt::ColorScheme>(ui->comboTheme->currentIndex()));
    this->settings->setPlotTheme(ui->comboPlotTheme->currentIndex());
    this->settings->setPanoramicView(ui->linePanoramicView->text());
    this->settings->setMaxGlyphs(ui->lineMaxGlyphs->text().toInt());
    this->settings->setVLKBUrl(ui->lineVLKBUrl->text());
    this->settings->setSearchOnImportFlag(ui->checkVLKBSearch->isChecked());
    this->settings->setCheckForUpdates(ui->checkUpdates->isChecked());
    this->settings->setBackendUrl(ui->lineBackendUrl->text().trimmed());
    this->settings->setBackendToken(ui->lineBackendToken->text().trimmed());
    if (this->backendsWidget) {
        this->backendsWidget->saveTo(this->settings);
    }
    if (this->m_copilotProvider) {
        this->settings->setCopilotChoice(CopilotChoice::fromKey(
                this->m_copilotProvider->currentData().toString()));
        this->settings->setCopilotKey(this->m_copilotKey->text());
        this->settings->setCopilotUrl(this->m_copilotUrl->text().trimmed());
        this->settings->setCopilotModel(this->m_copilotModel->text().trimmed());
    }
    if (this->m_vrPairUrl) {
        this->settings->setVrPairEnabled(this->m_vrPairEnabled->isChecked());
        this->settings->setVrPairUrl(this->m_vrPairUrl->text());
        this->settings->setVrPageUrl(this->m_vrPageUrl->text());
    }
    if (this->m_lodEnabled) {
        this->settings->setLodEnabled(this->m_lodEnabled->isChecked());
        this->settings->setLodBudgetMb(this->m_lodBudget->value());
        this->settings->setLodAutoRefine(this->m_lodAuto->isChecked());
    }
    if (this->m_regionStyle)
        this->settings->setRegionDefaultStyle(
                visivo::regions::styleToText(this->m_regionStyle->style()));
    QDialog::accept();   // emits accepted → Settings::updated (the Copilot panel re-applies)
}

QWidget *SettingsDialog::buildCopilotSection()
{
    auto *group = new QGroupBox(tr("Scientific Copilot"), this);
    auto *form = new QFormLayout(group);

    m_copilotProvider = new QComboBox(group);
    // Each item carries its stored key, so the order is free to change.
    using CopilotChoice::Choice;
    m_copilotProvider->addItem(tr("Use the server's configuration"),
                               CopilotChoice::toKey(Choice::Server));
    m_copilotProvider->addItem(tr("Claude (Anthropic)"), CopilotChoice::toKey(Choice::Anthropic));
    m_copilotProvider->addItem(tr("ChatGPT (OpenAI)"), CopilotChoice::toKey(Choice::OpenAI));
    m_copilotProvider->addItem(tr("Your server (OpenAI-compatible)"),
                               CopilotChoice::toKey(Choice::SelfHosted));
    m_copilotProvider->addItem(tr("Off"), CopilotChoice::toKey(Choice::Off));
    m_copilotProvider->setToolTip(
            tr("\"Use the server's configuration\" keeps what the backend's operator set up. "
               "Any other choice replaces it for your session."));

    m_copilotKey = new QLineEdit(group);
    m_copilotKey->setEchoMode(QLineEdit::Password);
    m_copilotKey->setPlaceholderText(tr("API key"));
    m_copilotUrl = new QLineEdit(group);
    m_copilotUrl->setPlaceholderText(u"http://your-server:8000/v1"_s);
    m_copilotModel = new QLineEdit(group);
    m_copilotModel->setPlaceholderText(tr("model name (optional)"));

    form->addRow(tr("Provider"), m_copilotProvider);
    form->addRow(tr("API key"), m_copilotKey);
    form->addRow(tr("Server URL"), m_copilotUrl);
    form->addRow(tr("Model"), m_copilotModel);

    // Why the copilot cannot answer, as the backend told the copilot panels:
    // this is where the user comes to fix it, so it is said here as well.
    auto *problem = new QLabel(group);
    problem->setWordWrap(true);
    problem->setTextFormat(Qt::RichText);
    problem->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(problem);
    auto showProblem = [problem]() {
        const QMap<QString, QString> problems = CopilotStatus::instance()->problems();
        if (problems.isEmpty()) {
            problem->clear();
            problem->setVisible(false);
            return;
        }
        // The copilot banner's error text colours, so dark mode reads too.
        const bool dark = problem->palette().color(QPalette::Window).lightness() < 128;
        problem->setStyleSheet(dark ? u"QLabel { color: #f3b9b9; }"_s
                                    : u"QLabel { color: #8a1f1f; }"_s);
        // Worded as the panel's banner: which configuration, then why.
        auto which = [](const QString &url) {
            const QString active = CopilotStatus::instance()->active(url);
            return active.isEmpty() ? QString() : u" <i>(%1)</i>"_s.arg(active.toHtmlEscaped());
        };
        QString html;
        if (problems.size() == 1) {
            const auto it = problems.cbegin();
            html = tr("<b>The copilot cannot answer</b>%1. %2")
                           .arg(which(it.key()), it.value().toHtmlEscaped());
        } else {
            // With several backends, say which is which.
            html = tr("<b>The copilot cannot answer.</b>");
            for (auto it = problems.cbegin(); it != problems.cend(); ++it)
                html += u"<br>%1%2: %3"_s.arg(it.key().toHtmlEscaped(), which(it.key()),
                                              it.value().toHtmlEscaped());
        }
        problem->setText(html);
        problem->setVisible(true);
    };
    QObject::connect(CopilotStatus::instance(), &CopilotStatus::changed, problem, showProblem);
    showProblem();

    // Show only the relevant field(s) per provider (cloud → key; own server → URL
    // + key; the server's configuration or off → nothing).
    auto refresh = [this, form]() {
        const Choice c = CopilotChoice::fromKey(m_copilotProvider->currentData().toString());
        const bool explicitProvider = c != Choice::Server && c != Choice::Off;
        m_copilotKey->setVisible(explicitProvider);
        m_copilotUrl->setVisible(c == Choice::SelfHosted);
        m_copilotModel->setVisible(explicitProvider);
        // isHidden(), not isVisible(): before the tab is first shown nothing is
        // visible yet, which used to hide every label until the combo changed.
        if (auto *l = form->labelForField(m_copilotKey)) l->setVisible(!m_copilotKey->isHidden());
        if (auto *l = form->labelForField(m_copilotUrl)) l->setVisible(!m_copilotUrl->isHidden());
        if (auto *l = form->labelForField(m_copilotModel)) l->setVisible(!m_copilotModel->isHidden());
    };
    QObject::connect(m_copilotProvider, &QComboBox::currentIndexChanged, this,
                     [refresh](int) { refresh(); });

    // Pre-fill from the persisted config.
    m_copilotProvider->setCurrentIndex(std::max(0, m_copilotProvider->findData(
            CopilotChoice::toKey(this->settings->getCopilotChoice()))));
    m_copilotKey->setText(this->settings->getCopilotKey());
    m_copilotUrl->setText(this->settings->getCopilotUrl());
    m_copilotModel->setText(this->settings->getCopilotModel());
    refresh();
    return group;
}

QWidget *SettingsDialog::buildVrPairingSection()
{
    auto *group = new QGroupBox(tr("Headset Pairing"), this);
    auto *form = new QFormLayout(group);
    // The fields hold only what the user typed. An empty one stands for this
    // build's default (issue #344), shown as its placeholder, so a later build
    // with another server reaches users who never typed anything.
    const VrPairService::Defaults defaults = VrPairService::buildDefaults();
    m_vrPairEnabled = new QCheckBox(tr("Pair headsets by code"), group);
    m_vrPairUrl = new QLineEdit(group);
    m_vrPairUrl->setPlaceholderText(defaults.serviceUrl.isEmpty() ? u"wss://pairing-server/"_s
                                                                  : defaults.serviceUrl);
    m_vrPageUrl = new QLineEdit(group);
    auto *restore = new QPushButton(tr("Restore Pairing Defaults"), group);
    restore->setToolTip(tr("Pairing on, and both fields empty: this build's defaults."));
    form->addRow(m_vrPairEnabled);
    form->addRow(tr("Pairing service"), m_vrPairUrl);
    form->addRow(tr("Headset page"), m_vrPageUrl);
    form->addRow(QString(), restore);
    auto *note = new QLabel(
            tr("Used by Open in VR Headset to pair a headset by code. Passed to the backend "
               "this desktop starts, at its next start; an empty field uses the default "
               "shown in it, and VISIVO_VR_PAIR_URL and VISIVO_VR_PAGE_URL in the "
               "environment take precedence. Off: the headset connects through a USB "
               "cable. A remote backend uses its own configuration."),
            group);
    note->setWordWrap(true);
    form->addRow(note);

    // The default loader goes with the default service only (its config.json
    // names that one): with another service typed, an empty page stays empty.
    const auto refresh = [this, defaults]() {
        const QString typed = m_vrPairUrl->text().trimmed();
        const bool defaultPage = VrPairService::defaultPageApplies(
                typed.isEmpty() ? defaults.serviceUrl : typed, defaults);
        m_vrPageUrl->setPlaceholderText(defaultPage ? defaults.pageUrl
                                                    : u"https://pairing-server/vr/"_s);
        const bool on = m_vrPairEnabled->isChecked();
        m_vrPairUrl->setEnabled(on);
        m_vrPageUrl->setEnabled(on);
    };
    QObject::connect(m_vrPairUrl, &QLineEdit::textChanged, group, refresh);
    QObject::connect(m_vrPairEnabled, &QCheckBox::toggled, group, refresh);
    QObject::connect(restore, &QPushButton::clicked, group, [this]() {
        const VrPairService::Fields restored = VrPairService::restoredDefaults();
        m_vrPairEnabled->setChecked(restored.enabled);
        m_vrPairUrl->setText(restored.serviceUrl);
        m_vrPageUrl->setText(restored.pageUrl);
    });

    m_vrPairEnabled->setChecked(this->settings->getVrPairEnabled());
    m_vrPairUrl->setText(this->settings->getVrPairUrl());
    m_vrPageUrl->setText(this->settings->getVrPageUrl());
    refresh();
    return group;
}

QWidget *SettingsDialog::buildLargeCubesSection()
{
    auto *group = new QGroupBox(tr("Large Cubes"), this);
    auto *form = new QFormLayout(group);
    m_lodEnabled = new QCheckBox(tr("Level of detail"), group);
    m_lodEnabled->setToolTip(
            tr("In the 3-D view of a cube shown as a preview, draw finer levels of the cube over "
               "the preview: where the camera looks, and in a box chosen with Tools > Views > "
               "Refine Selected Box."));
    m_lodBudget = new QSpinBox(group);
    // 0 shows as "Automatic": min(512 MB, the machine's memory / 16).
    m_lodBudget->setRange(0, 16384);
    m_lodBudget->setSingleStep(64);
    m_lodBudget->setSuffix(u" MB"_s);
    m_lodBudget->setSpecialValueText(tr("Automatic"));
    m_lodBudget->setToolTip(tr("Memory the finer blocks of a refined box may take, on the GPU "
                               "and in this application."));
    m_lodAuto = new QCheckBox(tr("Refine automatically when the view settles"), group);
    m_lodAuto->setToolTip(
            tr("After each rotation or zoom, the part of the cube in view is read at the level "
               "the zoom can show, within the detail budget, and drawn over the preview. A box "
               "chosen with Refine Selected Box stays until it is cleared."));
    form->addRow(m_lodEnabled);
    form->addRow(m_lodAuto);
    form->addRow(tr("Detail budget"), m_lodBudget);
    m_lodEnabled->setChecked(this->settings->getLodEnabled());
    m_lodBudget->setValue(this->settings->getLodBudgetMb());
    m_lodAuto->setChecked(this->settings->getLodAutoRefine());
    QObject::connect(m_lodEnabled, &QCheckBox::toggled, m_lodBudget, &QWidget::setEnabled);
    QObject::connect(m_lodEnabled, &QCheckBox::toggled, m_lodAuto, &QWidget::setEnabled);
    m_lodBudget->setEnabled(m_lodEnabled->isChecked());
    m_lodAuto->setEnabled(m_lodEnabled->isChecked());
    return group;
}

QWidget *SettingsDialog::buildRegionsSection()
{
    auto *group = new QGroupBox(tr("Regions"), this);
    auto *col = new QVBoxLayout(group);
    auto *note = new QLabel(tr("Style of a region you draw from now on. A region already drawn, "
                               "or read from a file, keeps its own."),
                            group);
    note->setWordWrap(true);
    m_regionStyle = new RegionStyleEditor(false, group);
    m_regionStyle->setStyle(visivo::regions::styleFromText(this->settings->getRegionDefaultStyle()));
    col->addWidget(note);
    col->addWidget(m_regionStyle);
    return group;
}

void SettingsDialog::restoreDefaults()
{
    this->settings->resetDefaults();
    QDialog::accept();
}

void SettingsDialog::selectPythonLocation()
{
    const QString filepath =
            QFileDialog::getOpenFileName(this, u"Select Python interpreter"_s, QDir::homePath(),
                                         u"python3 executable (python3 python)"_s);
    if (!filepath.isEmpty()) {
        ui->linePythonPath->setText(filepath);
    }
}

void SettingsDialog::selectPanoramicView()
{
    const QString filepath = QFileDialog::getOpenFileName(
            this, u"Select Panoramic View"_s, QDir::homePath(), u"Panoramic View index (*.html)"_s);
    if (!filepath.isEmpty()) {
        ui->linePanoramicView->setText(QUrl::fromUserInput(filepath).toString());
    }
}

void SettingsDialog::updateAuthStatus(AuthService service)
{
    if (service == AuthService::VLKB) {
        this->setVLKBAuthStatus();
    }
}

void SettingsDialog::VLKBAuthTriggered()
{
    if (this->auth->hasTokens(AuthService::VLKB)) {
        this->auth->logout(AuthService::VLKB);
    } else {
        this->auth->grant(AuthService::VLKB);
    }
}

void SettingsDialog::setVLKBAuthStatus()
{
    // A build made without the VLKB client configuration cannot sign in: say so
    // rather than offer a button that silently does nothing.
    if (!this->auth->isConfigured(AuthService::VLKB)) {
        ui->labelVLKBAuth->setText(u"Not available in this build"_s);
        ui->btnVLKBAuth->setText(u"Sign in"_s);
        ui->btnVLKBAuth->setEnabled(false);
        const QString why = u"This build was made without the VLKB sign-in configuration "
                            u"(VISIVO_VLKB_* at build time). Public VLKB services still work; "
                            u"authenticated ones need a build that includes it."_s;
        ui->btnVLKBAuth->setToolTip(why);
        ui->labelVLKBAuth->setToolTip(why);
        return;
    }
    ui->btnVLKBAuth->setEnabled(true);
    ui->btnVLKBAuth->setToolTip(QString());
    ui->labelVLKBAuth->setToolTip(QString());
    if (this->auth->hasTokens(AuthService::VLKB)) {
        ui->labelVLKBAuth->setText(u"Authenticated"_s);
        ui->btnVLKBAuth->setText(u"Sign out"_s);
    } else {
        ui->labelVLKBAuth->setText(u"Not authenticated"_s);
        ui->btnVLKBAuth->setText(u"Sign in"_s);
    }
}

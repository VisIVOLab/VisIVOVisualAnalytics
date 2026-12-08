#include "VrHeadsetDialog.h"

#include "WindowCloseShortcut.h"
#include "app/VrBackendCheck.h"
#include "app/VrPairQr.h"
#include "theme/ToolDialogStyle.h"
#include "theme/VisivoTheme.h"

#include <QAbstractItemView>
#include <QClipboard>
#include <QCloseEvent>
#include <QHideEvent>
#include <QShowEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QMessageBox>
#include <QDebug>
#include <QDir>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QSignalBlocker>
#include <QToolButton>
#include <QtConcurrentRun>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QStyle>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

// The first `adb devices` of a session starts adb's server, which takes a few
// seconds; a Quest waking up to answer `am start` can take as long.
constexpr int kDevicesTimeoutMs = 15000;
constexpr int kCommandTimeoutMs = 15000;
// Often enough that accepting the USB-debugging prompt in the headset shows up
// here without pressing Refresh, rarely enough to cost nothing.
constexpr int kPollIntervalMs = 3000;
// The pairing state: often enough that "Headset connected" follows the
// headset within a moment, and one small GET is all it costs.
constexpr qint64 kPairPollIntervalMs = 2000;
// The backend check: a tunnel to a cluster answers in well under a second.
constexpr int kBackendCheckTimeoutMs = 8000;
// The hub, asked again while the dialog is open: a page that connects after
// the dialog opened (paired by code, or opened over USB) shows up within this.
constexpr int kHubPollIntervalMs = 3000;

const QString kGuideBase = u"https://visivo.readthedocs.io/en/latest/user/reference/vr.html"_s;
const QString kGuideUrl = kGuideBase + u"#open-a-cube-from-the-desktop"_s;
// The headset used last time, selected first when it is there again.
const QString kLastSerialKey = u"vrHeadset/lastSerial"_s;
// A USB probe answer stays good this long (the dialog checks every 3 s).
constexpr qint64 kUsbProbeMaxAgeMs = 6000;

QString guideLink(const QString &text, const QString &anchor = u"open-a-cube-from-the-desktop"_s)
{
    return u"<a href=\"%1#%2\">%3</a>"_s.arg(kGuideBase, anchor, text);
}

}   // namespace

void VrHeadsetDialog::setSky(const VrLink::Sky &sky)
{
    VrLink::Inputs next = m_inputs;
    next.sky = sky;
    setCodeParams(next);
}

void VrHeadsetDialog::setCodeParams(const VrLink::Inputs &next)
{
    const VrLink::Inputs before = m_inputs;
    m_inputs.sky = next.sky;
    m_inputs.layers = next.layers;
    // The address only: whether there is a link depends on neither.
    m_link = VrLink::build(m_inputs);
    // A code shown but not used yet, or one being issued, carries the old
    // placement or components: revoked and replaced (newCode() drops the
    // answers still out and revokes a code issued meanwhile).
    if (VrPair::renewCodeForNewParams(m_pair, QDateTime::currentMSecsSinceEpoch(), before, m_inputs,
                                      m_pairingStarted))
        newCode();
}

void VrHeadsetDialog::setInputs(const VrLink::Inputs &inputs)
{
    if (VrLink::sameTarget(m_inputs, inputs)) {
        // The components shown (issue #662) and the placement ride the next
        // link, show or launch; a pairing code is renewed for them.
        setCodeParams(inputs);
        return;
    }
    // A code nobody has used yet would put a headset in the old session:
    // revoked with the identity it was issued under, before that one goes.
    if (m_pair.codeOutstanding(QDateTime::currentMSecsSinceEpoch()))
        revoke({ m_pair.code().code });
    // Every answer still out is about the old session: dropped (the hub
    // check and a show from the USB section clear their own flags when
    // their answers come back as obsolete).
    ++m_pairSerial;
    m_pollGate.reset();
    if (m_showing) {
        m_showing = false;
        m_hubResult->setText(u"The backend session of this window was renewed: press Show on "
                             u"Headset again."_s);
    }
    // A launch under way carries a ticket for the old session.
    if (m_launcher && m_launcher->busy()) {
        m_launcher->cancel();
        setResult(u"The backend session of this window was renewed: press Open on Headset "
                  u"again."_s,
                  false);
    }

    m_inputs = inputs;
    m_link = VrLink::build(m_inputs);
    // The old token and session stay in the list: output about them may
    // still arrive.
    for (const QString &secret : { inputs.token, inputs.sessionId })
        if (!secret.isEmpty() && !m_secrets.contains(secret))
            m_secrets.append(secret);
    m_token = inputs.token;
    m_pairClient = BackendClient(inputs.baseUrl, inputs.token);
    m_pairClient.setSessionId(inputs.sessionId);
    // The headsets paired before were on the old dataset: forgotten with it.
    m_pair = VrPair::Tracker(inputs.datasetId);
    m_pairTimer->stop();
    m_headsets.clear();
    m_showButton->setVisible(false);
    m_pairAnotherToggle->setVisible(false);
    showPairing();
    setBusy(m_process && !m_backgroundRun);

    // Hidden: showEvent() looks at the new session's hub, then pairs.
    const bool pairingOnShow = !m_pairSection->isHidden();
    m_pairingStarted = false;
    if (m_closed)
        return;
    if (pairingOnShow) {
        // The code on screen was for the old session: a new one, now.
        m_hubPanel->setVisible(false);
        m_pairingStarted = true;
        newCode();
    } else {
        m_hubLabel->setText(u"Looking for a headset already connected to this session…"_s);
        m_hubPanel->setVisible(true);
    }
    // A check of the old session still out is dropped by the serial and does
    // not hold this one up. The hub timer runs again (an old 404 may have
    // stopped it): a page that connects to the new session shows up.
    m_hubTimer->start();
    checkHeadsets(/*quiet=*/pairingOnShow);
    fitHeight();
}

VrHeadsetDialog::VrHeadsetDialog(const VrLink::Inputs &inputs, QWidget *parent)
    : QDialog(parent), m_link(VrLink::build(inputs)), m_secrets{ inputs.token, inputs.sessionId },
      m_token(inputs.token), m_inputs(inputs), m_pairClient(inputs.baseUrl, inputs.token),
      m_pair(inputs.datasetId)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(u"Open in VR Headset"_s);
    visivo::installCloseWindowShortcut(this);
    // The desktop's own session, so the headset lands where its datasets are.
    m_pairClient.setSessionId(inputs.sessionId);

    auto *root = new QVBoxLayout(this);
    root->addWidget(ToolDialogStyle::makeBreadcrumb(this, u"Open in VR Headset"_s));

    // The sections scroll; Close stays at the bottom. With pairing and the
    // USB section open the dialog is taller than a laptop screen, and grown
    // past the screen's bottom its buttons could not be reached (issue #249).
    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_content = new QWidget(m_scroll);
    auto *content = new QVBoxLayout(m_content);
    content->setContentsMargins(0, 0, 0, 0);
    m_scroll->setWidget(m_content);
    root->addWidget(m_scroll, 1);
    // A label's new text relayouts the content, not the dialog.
    m_content->installEventFilter(this);

    // ── A headset page already open in this session (issue #238) ──────────
    m_hubPanel = new QWidget(m_content);
    auto *hub = new QVBoxLayout(m_hubPanel);
    hub->setContentsMargins(0, 0, 0, 0);
    m_hubLabel = new QLabel(m_hubPanel);
    m_hubLabel->setTextFormat(Qt::PlainText);
    m_hubLabel->setWordWrap(true);
    m_hubLabel->setText(u"Looking for a headset already connected to this session…"_s);
    hub->addWidget(m_hubLabel);
    auto *hubButtons = new QHBoxLayout;
    m_showButton = new QPushButton(u"Show on Headset"_s, m_hubPanel);
    m_showButton->setToolTip(u"Show this cube on the headset that is connected: no code, no "
                             u"cable, no new browser window. In VR it stays in VR."_s);
    m_showButton->setVisible(false);
    m_pairAnotherToggle = new QToolButton(m_hubPanel);
    m_pairAnotherToggle->setText(u"Pair Another Headset"_s);
    m_pairAnotherToggle->setToolTip(u"Pair a second headset by code, or open it with a USB "
                                    u"cable."_s);
    m_pairAnotherToggle->setAutoRaise(true);
    m_pairAnotherToggle->setVisible(false);
    hubButtons->addWidget(m_showButton);
    hubButtons->addStretch();
    hubButtons->addWidget(m_pairAnotherToggle);
    hub->addLayout(hubButtons);
    m_hubResult = new QLabel(m_hubPanel);
    m_hubResult->setTextFormat(Qt::PlainText);
    m_hubResult->setWordWrap(true);
    m_hubResult->setVisible(false);
    hub->addWidget(m_hubResult);
    content->addWidget(m_hubPanel);

    // Pairing and the USB way, hidden while the headset already connected is
    // the one used (Pair Another Headset brings them back).
    m_pairSection = new QWidget(m_content);
    auto *pairSection = new QVBoxLayout(m_pairSection);
    pairSection->setContentsMargins(0, 0, 0, 0);
    content->addWidget(m_pairSection);
    m_pairSection->setVisible(false);
    // Any height left over stays below the sections, not between their rows.
    content->addStretch(1);

    // ── Pairing by code: the default (issue #214) ──────────────────────────
    m_pairPanel = new QWidget(m_pairSection);
    auto *pair = new QVBoxLayout(m_pairPanel);
    pair->setContentsMargins(0, 0, 0, 0);
    auto *pairIntro = new QLabel(
            u"Pair a Meta Quest with this window by code: no cable, and nothing to type but "
            u"the code. %1"_s.arg(guideLink(u"How it works"_s, u"pair-by-code"_s)),
            m_pairPanel);
    pairIntro->setWordWrap(true);
    pairIntro->setOpenExternalLinks(true);
    pair->addWidget(pairIntro);

    auto *codeRow = new QHBoxLayout;
    auto *codeColumn = new QVBoxLayout;
    m_codeLabel = new QLabel(m_pairPanel);
    QFont codeFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    codeFont.setPointSizeF(codeFont.pointSizeF() * 2.6);
    codeFont.setBold(true);
    codeFont.setLetterSpacing(QFont::PercentageSpacing, 112);
    m_codeLabel->setFont(codeFont);
    m_codeLabel->setTextFormat(Qt::PlainText);
    m_codeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_codeLabel->setAccessibleName(u"Pairing code"_s);
    codeColumn->addWidget(m_codeLabel);
    m_pairHint = new QLabel(
            u"On the Quest, open the <i>VisIVO VR</i> app and look at this QR code: the cube "
            u"opens in VR. The app also takes the code typed, and the headset's browser opens "
            u"the pairing page with it."_s,
            m_pairPanel);
    m_pairHint->setWordWrap(true);
    codeColumn->addWidget(m_pairHint);
    m_pairStatus = new QLabel(m_pairPanel);
    m_pairStatus->setTextFormat(Qt::PlainText);
    m_pairStatus->setWordWrap(true);
    m_pairStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    codeColumn->addWidget(m_pairStatus);
    auto *pairButtons = new QHBoxLayout;
    m_newCodeButton = new QPushButton(u"New Code"_s, m_pairPanel);
    m_newCodeButton->setToolTip(u"Ask for another code (the current one stops working)."_s);
    m_disconnectButton = new QPushButton(u"Disconnect"_s, m_pairPanel);
    m_disconnectButton->setToolTip(u"Disconnect the headset from this backend."_s);
    pairButtons->addWidget(m_newCodeButton);
    pairButtons->addWidget(m_disconnectButton);
    pairButtons->addStretch();
    codeColumn->addLayout(pairButtons);
    codeColumn->addStretch();
    codeRow->addLayout(codeColumn, 1);
    m_qrLabel = new QLabel(m_pairPanel);
    m_qrLabel->setAccessibleName(u"QR code of the pairing page"_s);
    m_qrLabel->setAlignment(Qt::AlignTop | Qt::AlignRight);
    m_qrLabel->setVisible(false);
    codeRow->addWidget(m_qrLabel);
    pair->addLayout(codeRow);
    pairSection->addWidget(m_pairPanel);

    // ── Advanced (USB cable): the adb way of issue #172 ────────────────────
    m_advancedToggle = new QToolButton(m_pairSection);
    m_advancedToggle->setText(u"Advanced (USB cable)"_s);
    m_advancedToggle->setCheckable(true);
    m_advancedToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_advancedToggle->setArrowType(Qt::RightArrow);
    m_advancedToggle->setAutoRaise(true);
    pairSection->addWidget(m_advancedToggle);

    m_advancedPanel = new QWidget(m_pairSection);
    auto *adv = new QVBoxLayout(m_advancedPanel);
    adv->setContentsMargins(0, 0, 0, 0);
    pairSection->addWidget(m_advancedPanel);

    // The APK this build can install (bundled, $VISIVO_QUEST_APK, or a
    // development build in the source tree); none: the browser way only.
    m_app = VrHeadsetApp::findApp(AdbHeadset::currentPlatform(), QCoreApplication::applicationDirPath(),
                                  QProcessEnvironment::systemEnvironment());
    auto *intro = new QLabel(
            m_app.ok ? u"Opens this cube on a Meta Quest connected to this computer with adb (USB "
                       u"cable, or adb over Wi-Fi), in the same backend session: the VisIVO VR app "
                       u"starts straight in VR. %1"_s.arg(guideLink(u"How to set it up"_s))
                     : u"Opens this cube in the browser of a Meta Quest connected to this computer "
                       u"with adb (USB cable, or adb over Wi-Fi), in the same backend session. "
                       u"Then press <i>Enter VR</i> on the page. %1"_s.arg(guideLink(u"How to set it up"_s)),
            m_advancedPanel);
    intro->setWordWrap(true);
    intro->setOpenExternalLinks(true);
    adv->addWidget(intro);

    // Which backend the headset will use: the local one, or a remote one
    // through this computer's tunnel (issue #187).
    m_backendLabel = new QLabel(m_advancedPanel);
    m_backendLabel->setTextFormat(Qt::PlainText);
    m_backendLabel->setWordWrap(true);
    m_backendLabel->setVisible(m_link.ok);
    adv->addWidget(m_backendLabel);

    // The VisIVO VR app on the headset: installed and current, or not.
    auto *appRow = new QHBoxLayout;
    m_appLabel = new QLabel(m_advancedPanel);
    m_appLabel->setTextFormat(Qt::PlainText);
    m_appLabel->setWordWrap(true);
    appRow->addWidget(m_appLabel, 1);
    m_installButton = new QPushButton(u"Install"_s, m_advancedPanel);
    m_installButton->setToolTip(u"Install the VisIVO VR app on the headset (Open on Headset also "
                                u"does it when needed)."_s);
    m_installButton->setVisible(false);
    appRow->addWidget(m_installButton, 0, Qt::AlignTop);
    adv->addLayout(appRow);

    m_stateLabel = new QLabel(m_advancedPanel);
    m_stateLabel->setWordWrap(true);
    m_stateLabel->setOpenExternalLinks(true);
    m_stateLabel->setTextInteractionFlags(Qt::TextBrowserInteraction);
    adv->addWidget(m_stateLabel);

    auto *deviceRow = new QHBoxLayout;
    m_deviceCombo = new QComboBox(m_advancedPanel);
    m_deviceCombo->setToolTip(u"More than one device is connected: choose the headset."_s);
    m_deviceCombo->setVisible(false);
    deviceRow->addWidget(m_deviceCombo, 1);
    m_refreshButton = new QPushButton(u"Retry"_s, m_advancedPanel);
    m_refreshButton->setToolTip(u"Look for adb and the connected headsets again (this window also "
                                u"checks by itself every few seconds)."_s);
    deviceRow->addStretch();
    deviceRow->addWidget(m_refreshButton);
    adv->addLayout(deviceRow);

    m_resultLabel = new QLabel(m_advancedPanel);
    // Plain text: it shows adb's own output, which must not be read as markup.
    m_resultLabel->setTextFormat(Qt::PlainText);
    m_resultLabel->setWordWrap(true);
    m_resultLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    adv->addWidget(m_resultLabel);
    m_copyErrorButton = new QPushButton(u"Copy Error"_s, m_advancedPanel);
    m_copyErrorButton->setToolTip(u"Copy the error and the state, without the token, for a support "
                                  u"request."_s);
    m_copyErrorButton->setVisible(false);
    auto *errorRow = new QHBoxLayout;
    errorRow->addStretch();
    errorRow->addWidget(m_copyErrorButton);
    adv->addLayout(errorRow);

    auto *warning = new QLabel(
            u"The link carries this backend's access token: anyone who has it can use the "
            u"backend as you. Open or paste it only on your own headset."_s,
            m_advancedPanel);
    warning->setWordWrap(true);
    warning->setStyleSheet(ToolDialogStyle::helperCss());
    adv->addWidget(warning);

    auto *usbButtons = new QHBoxLayout;
    m_copyButton = new QPushButton(u"Copy Link"_s, m_advancedPanel);
    m_copyButton->setToolTip(u"Copy the link, token included, to open it by hand: forward the "
                             u"port with adb reverse first."_s);
    // With the app, the browser page stays one click away (a headset where
    // the app cannot be installed, or to compare).
    m_browserButton = new QPushButton(u"Open in Browser"_s, m_advancedPanel);
    m_browserButton->setToolTip(u"Open the page in the Quest Browser instead of the VisIVO VR app; "
                                u"then press Enter VR on the page."_s);
    m_browserButton->setVisible(m_app.ok);
    m_openButton = new QPushButton(u"Open on Headset"_s, m_advancedPanel);
    if (m_app.ok)
        m_openButton->setToolTip(u"Start the VisIVO VR app in VR on the headset (installed or "
                                 u"updated first when needed). A headset already showing a cube "
                                 u"gets this one instead."_s);
    usbButtons->addWidget(m_copyButton);
    usbButtons->addStretch();
    usbButtons->addWidget(m_browserButton);
    usbButtons->addWidget(m_openButton);
    adv->addLayout(usbButtons);
    m_advancedPanel->setVisible(false);

    auto *buttons = new QHBoxLayout;
    auto *close = new QPushButton(u"Close"_s, this);
    close->setAutoDefault(false);
    buttons->addStretch();
    buttons->addWidget(close);
    root->addLayout(buttons);

    connect(m_refreshButton, &QPushButton::clicked, this, [this]() { refreshDevices(); });
    connect(m_openButton, &QPushButton::clicked, this, &VrHeadsetDialog::openOnHeadset);
    connect(m_copyButton, &QPushButton::clicked, this, &VrHeadsetDialog::copyLink);
    connect(m_copyErrorButton, &QPushButton::clicked, this, &VrHeadsetDialog::copyError);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    connect(m_deviceCombo, &QComboBox::currentIndexChanged, this, [this]() {
        setBusy(false);
        checkApp();   // another headset: another install state
    });
    connect(m_browserButton, &QPushButton::clicked, this, [this]() {
        if (m_process || m_launcher->busy())
            return;
        const QString serial = selectedSerial();
        if (m_backendBlocked || serial.isEmpty() || !m_deviceReady || !m_readySerials.contains(serial)) {
            setResult(u"The chosen headset is not ready: see the state above."_s, true);
            return;
        }
        openInBrowser(serial);
    });
    connect(m_installButton, &QPushButton::clicked, this, &VrHeadsetDialog::installApp);

    m_launcher = new VrAppLauncher(this);
    connect(m_launcher, &VrAppLauncher::progress, this, [this](const QString &text) { setResult(text, false); });
    connect(m_launcher, &VrAppLauncher::checked, this,
            [this](VrHeadsetApp::Installed state, qint64 installed, const QString &error) {
                m_appState = state;
                m_appInstalledVersion = installed;
                if (state == VrHeadsetApp::Installed::Unknown)
                    m_appCheckedSerial.clear();   // asked again with the next device check
                if (!error.isEmpty())
                    qInfo().noquote() << "VR headset app: version check:" << redacted(error);
                showApp();
                setBusy(m_process && !m_backgroundRun);
            });
    connect(m_launcher, &VrAppLauncher::uninstallRequested, this, [this](const QString &package) {
        // Not exec(): the dialog may close while the question is open, and a
        // nested event loop would then return into a deleted dialog.
        auto *box = new QMessageBox(
                QMessageBox::Question, u"Another VisIVO VR Is Installed"_s,
                u"The headset has another build of VisIVO VR (%1), signed by another key: this one "
                u"cannot be installed over it.\n\nUninstall it from the headset and install this "
                u"one?"_s.arg(package),
                QMessageBox::Yes | QMessageBox::No, this);
        box->setDefaultButton(QMessageBox::No);
        box->setAttribute(Qt::WA_DeleteOnClose);
        connect(box, &QMessageBox::finished, m_launcher,
                [launcher = m_launcher](int result) { launcher->answerUninstall(result == QMessageBox::Yes); });
        box->open();
    });
    connect(m_launcher, &VrAppLauncher::finished, this, &VrHeadsetDialog::appFinished);
    connect(m_newCodeButton, &QPushButton::clicked, this, &VrHeadsetDialog::newCode);
    connect(m_disconnectButton, &QPushButton::clicked, this, &VrHeadsetDialog::disconnectHeadsets);
    connect(m_advancedToggle, &QToolButton::toggled, this,
            [this](bool open) { setAdvancedOpen(open); });
    connect(m_showButton, &QPushButton::clicked, this, &VrHeadsetDialog::showOnHeadset);
    connect(m_pairAnotherToggle, &QToolButton::clicked, this, [this]() {
        m_pairAnotherAsked = true;
        startPairing();
    });

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(kPollIntervalMs);
    connect(m_pollTimer, &QTimer::timeout, this, [this]() {
        // Also once a headset is ready: unplugged, it must stop saying Ready.
        // Never over a command still running (an open in progress included).
        // Nor over the app's install or launch: its adb steps come first.
        if (!m_process && !m_launcher->busy() && isVisible())
            refreshDevices(/*background=*/true);
    });

    // Once a second: the countdown; every few seconds, the backend's state.
    m_pairTimer = new QTimer(this);
    m_pairTimer->setInterval(1000);
    connect(m_pairTimer, &QTimer::timeout, this, [this]() {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        m_pair.tick(now);
        if (m_pair.polling(now) && now - m_lastPollMs >= kPairPollIntervalMs)
            pollPairing();
        showPairing();
    });

    // The USB section's state when the headset could not reach this backend
    // through adb at all: shown, with the reason, if the section is opened.
    if (!m_link.ok) {
        m_stateLabel->setText(m_link.error.toHtmlEscaped());
        m_refreshButton->setEnabled(false);
        m_openButton->setEnabled(false);
        m_copyButton->setEnabled(false);
        m_browserButton->setEnabled(false);
        m_appLabel->setVisible(false);
    } else {
        const QString under =
                m_link.prefix.isEmpty() ? QString() : u" under %1"_s.arg(m_link.prefix);
        showApp();
        m_backendLabel->setText(
                m_link.remote
                        ? u"Backend: remote, through this computer's tunnel at localhost:%1%2. "
                          u"The headset reaches it through the same port (adb reverse tcp:%1)."_s
                                  .arg(m_link.port)
                                  .arg(under)
                        : u"Backend: local, at localhost:%1%2."_s.arg(m_link.port).arg(under));
    }

    m_hubTimer = new QTimer(this);
    m_hubTimer->setInterval(kHubPollIntervalMs);
    connect(m_hubTimer, &QTimer::timeout, this, [this]() {
        if (isVisible())
            checkHeadsets(/*quiet=*/true);
    });

    // A headset already connected first; pairing only when there is none.
    checkHeadsets();
    m_hubTimer->start();
    resize(560, height());
    fitHeight();
}

// ── A headset already connected (issue #238) ────────────────────────────────

void VrHeadsetDialog::checkHeadsets(bool quiet)
{
    // One check at a time, but a check out under an older serial (a new code,
    // a renewed session) is already dropped and holds nothing up.
    if (m_closed || (m_hubCheckOut && m_hubCheckSerial == m_pairSerial))
        return;
    m_hubCheckOut = true;
    m_hubCheckSerial = m_pairSerial;
    const int serial = m_pairSerial;
    QPointer<VrHeadsetDialog> self(this);
    runPairRequest(
            [](const BackendClient &c) {
                // Carried in the pairing reply type, which runPairRequest
                // knows: only the status and the body are read.
                const BackendVrHubReply hub = c.vrHeadsets();
                BackendVrPairReply reply;
                reply.httpStatus = hub.httpStatus;
                reply.error = hub.error;
                reply.body = hub.body;
                return reply;
            },
            [this, quiet](const BackendVrPairReply &reply) {
                m_hubCheckOut = false;
                const VrHub::Presence p =
                        VrHub::parsePresence(reply.httpStatus, reply.body, reply.error);
                const bool hadHeadsets = !m_headsets.isEmpty();
                if (p.ok)
                    m_headsets = p.headsets;
                else if (p.unsupported)
                    m_headsets.clear();
                // An older backend (FastAPI's own 404): no page will ever
                // show up. A proxy's 404 may pass: asked again at the next tick.
                if (p.unsupportedForGood)
                    m_hubTimer->stop();
                if (!m_headsets.isEmpty()) {
                    // A page that connected while pairing was shown: the
                    // connected-headset view, as a dialog opened now shows.
                    if (!hadHeadsets && !m_pairAnotherAsked && !m_pairSection->isHidden())
                        leavePairing();
                    showHeadsets();
                    return;
                }
                // Pairing on show stays as it is; hidden behind a page that
                // has gone, it comes back (the page's view would be stale).
                if (quiet && m_pairingStarted && !m_pairSection->isHidden())
                    return;
                // No page here (or a backend without the hub): pairing, as
                // before the hub existed.
                m_hubPanel->setVisible(false);
                startPairing();
            },
            [self, serial](const BackendVrPairReply &, const BackendClient &) {
                // Dropped (closed, or a new code asked for meanwhile): the
                // next check may go, unless a newer one is out already.
                if (self && self->m_hubCheckSerial == serial)
                    self->m_hubCheckOut = false;
            });
}

void VrHeadsetDialog::showHeadsets()
{
    if (m_headsets.isEmpty())
        return;
    const VrHub::Headset &h = m_headsets.first();
    QString text = u"Connected to this session: %1."_s.arg(VrHub::headsetLine(h));
    if (m_headsets.size() > 1)
        text += u" %1 more headsets are connected; the newest is used."_s.arg(m_headsets.size() - 1);
    if (VrHub::showsCube(h, m_inputs.datasetId, m_inputs.path))
        text += u" It shows this cube."_s;
    m_hubLabel->setText(text);
    m_hubPanel->setVisible(true);
    m_showButton->setVisible(true);
    m_showButton->setEnabled(!m_showing && !m_inputs.datasetId.isEmpty());
    m_showButton->setDefault(true);
    m_pairAnotherToggle->setVisible(m_pairSection->isHidden());
    fitHeight();
}

void VrHeadsetDialog::showOnHeadset()
{
    if (m_headsets.isEmpty() || m_showing)
        return;
    m_showing = true;
    m_showButton->setEnabled(false);
    m_hubResult->setVisible(true);
    m_hubResult->setStyleSheet(QString());
    m_hubResult->setText(u"Sending the cube to the headset…"_s);
    const QJsonObject body = VrHub::showCommandBody(m_inputs, m_headsets.first().client);
    runPairRequest(
            [body](const BackendClient &c) {
                const BackendVrHubReply hub = c.sendVrHeadsetCommand(body);
                BackendVrPairReply reply;
                reply.httpStatus = hub.httpStatus;
                reply.error = hub.error;
                reply.body = hub.body;
                return reply;
            },
            [this](const BackendVrPairReply &reply) {
                m_showing = false;
                const VrHub::CommandResult r =
                        VrHub::interpretCommand(reply.httpStatus, reply.body, reply.error);
                using O = VrHub::CommandResult::Outcome;
                if (r.outcome == O::Sent) {
                    m_hubResult->setText(u"Sent: the headset loads this cube now."_s);
                    // What it shows, once it has had a moment to switch.
                    QTimer::singleShot(2500, this, [this]() { checkHeadsets(/*quiet=*/true); });
                } else {
                    m_hubResult->setStyleSheet(
                            u"color: %1;"_s.arg(QString::fromLatin1(VisivoTheme::kError())));
                    m_hubResult->setText(r.message);
                    if (r.outcome == O::NoHeadset || r.outcome == O::Unsupported) {
                        // Gone (or never reachable this way): the usual way.
                        m_headsets.clear();
                        m_showButton->setVisible(false);
                        startPairing();
                    }
                }
                if (!m_headsets.isEmpty())
                    m_showButton->setEnabled(true);
            });
}

void VrHeadsetDialog::startPairing()
{
    m_pairSection->setVisible(true);
    m_pairAnotherToggle->setVisible(false);
    if (!m_pairingStarted) {
        m_pairingStarted = true;
        newCode();
    }
    fitHeight();
}

void VrHeadsetDialog::leavePairing()
{
    m_pairSection->setVisible(false);
    using VrPair::State;
    const State state = m_pair.state();
    // A headset paired here stays paired (Pair Another Headset shows it);
    // anything else is dropped: an unused code stops working, an answer still
    // out is not waited for, and Pair Another Headset asks for a fresh code.
    if (m_pairingStarted && state != State::Connected && state != State::Connecting) {
        if (m_pair.codeOutstanding(QDateTime::currentMSecsSinceEpoch()))
            revoke({ m_pair.code().code });
        ++m_pairSerial;
        m_pollGate.reset();
        m_pair.requesting();
        m_pairTimer->stop();
        m_pairingStarted = false;
        showPairing();
    }
}

void VrHeadsetDialog::fitHeight()
{
    // Word-wrapped labels: never narrower than the dialog's first width, so
    // the height is fitted to the wrapped text instead of narrowing the
    // dialog to the unwrapped hint and clipping the lines.
    setMinimumWidth(std::max(minimumWidth(), 560));
    if (width() < minimumWidth())
        resize(minimumWidth(), height());
    fitToContent(/*mayShrink=*/true);
}

void VrHeadsetDialog::growToFit()
{
    // A top-level window's minimum size ignores height-for-width, so new text
    // that wraps onto more lines (the backend check, adb's state) does not
    // make the window taller by itself: the content would scroll instead.
    fitToContent(/*mayShrink=*/false);
}

void VrHeadsetDialog::fitToContent(bool mayShrink)
{
    QLayout *l = layout();
    QLayout *content = m_content ? m_content->layout() : nullptr;
    if (!l || !content)
        return;
    l->activate();
    // What the content needs at the width it has without a scroll bar, and
    // what is around it (breadcrumb, Close, margins) as laid out now.
    const int around = height() - m_scroll->height();
    int needed = around + content->totalHeightForWidth(m_scroll->width());
    if (const QScreen *s = screen()) {
        // The title bar too: the whole frame must fit. Before the first show
        // there is no frame yet, so the style's guess stands in for it.
        const int titleBar = isVisible() ? frameGeometry().height() - height()
                                         : style()->pixelMetric(QStyle::PM_TitleBarHeight);
        needed = std::min(needed, s->availableGeometry().height() - std::max(0, titleBar));
    }
    needed = std::max(needed, minimumHeight());
    const int h = mayShrink ? needed : std::max(needed, height());
    if (h != height())
        resize(width(), h);
    keepOnScreen(h);
}

void VrHeadsetDialog::keepOnScreen(int h)
{
    const QScreen *s = screen();
    if (!s || !isVisible())
        return;
    const QRect avail = s->availableGeometry();
    const QRect frame = frameGeometry();
    // The frame as it is about to be: the window's new height may not have
    // been applied yet, the title bar and borders around it are the same.
    const int frameHeight = frame.height() - height() + h;
    int top = frame.top();
    if (top + frameHeight > avail.y() + avail.height())
        top = avail.y() + avail.height() - frameHeight;
    top = std::max(top, avail.y());
    int left = frame.left();
    if (left + frame.width() > avail.x() + avail.width())
        left = avail.x() + avail.width() - frame.width();
    left = std::max(left, avail.x());
    // A top-level window's pos() is its frame's.
    if (top != frame.top() || left != frame.left())
        move(left, top);
}

void VrHeadsetDialog::queueGrowToFit()
{
    if (m_growQueued)
        return;
    m_growQueued = true;
    QTimer::singleShot(0, this, [this]() {
        m_growQueued = false;
        growToFit();
    });
}

bool VrHeadsetDialog::event(QEvent *event)
{
    const bool handled = QDialog::event(event);
    // Posted whenever a label's text or a widget's visibility changes, once
    // the layout has taken it in.
    if (event->type() == QEvent::LayoutRequest)
        growToFit();
    return handled;
}

bool VrHeadsetDialog::eventFilter(QObject *watched, QEvent *event)
{
    // Seen before the content's layout has handled it: fitted once it has.
    if (watched == m_content && event->type() == QEvent::LayoutRequest)
        queueGrowToFit();
    return QDialog::eventFilter(watched, event);
}

void VrHeadsetDialog::startUsb()
{
    if (m_usbStarted || !m_link.ok || m_closed)
        return;
    m_usbStarted = true;
    m_copyButton->setEnabled(true);
    checkBackend();
    refreshDevices();
    m_pollTimer->start();
}

void VrHeadsetDialog::setAdvancedOpen(bool open)
{
    {
        const QSignalBlocker block(m_advancedToggle);
        m_advancedToggle->setChecked(open);
    }
    m_advancedToggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    m_advancedPanel->setVisible(open);
    // Return presses the button of the way that is open.
    m_openButton->setDefault(open);
    if (open)
        startUsb();
    fitHeight();
}

// ── Pairing by code ─────────────────────────────────────────────────────────

namespace {

/// DELETE each of @p ids on a worker, whatever becomes of the dialog.
void revokeDetached(const BackendClient &client, const QStringList &ids)
{
    if (ids.isEmpty())
        return;
    (void)QtConcurrent::run([client, ids]() {
        for (const QString &id : ids) {
            QString error;
            // Neither the id (it may be the code) nor the error (Qt's words
            // can hold the URL, code included) is logged.
            if (!client.revokeVrPair(id, error))
                qWarning().noquote() << "VR headset: a pairing code or headset could not be "
                                        "revoked; it ends by itself when it expires.";
        }
    });
}

}   // namespace

void VrHeadsetDialog::runPairRequest(std::function<BackendVrPairReply(const BackendClient &)> work,
                                     std::function<void(const BackendVrPairReply &)> done,
                                     std::function<void(const BackendVrPairReply &,
                                                        const BackendClient &)> obsolete)
{
    // Its own copy of the client for each request: a poll and a revoke may
    // run at once, and a client adopting a refreshed token is not shared.
    const BackendClient client = m_pairClient;
    const QString startToken = client.token();
    const int serial = m_pairSerial;
    QPointer<VrHeadsetDialog> self(this);
    // Not parented to the dialog: an answer that arrives after the dialog is
    // gone must still reach @p obsolete (a code issued meanwhile is revoked).
    auto *watcher = new QFutureWatcher<BackendVrPairReply>;
    QObject::connect(watcher, &QFutureWatcher<BackendVrPairReply>::finished, watcher,
                     [self, watcher, serial, done, obsolete, client, startToken]() {
                         const BackendVrPairReply reply = watcher->result();
                         watcher->deleteLater();
                         // A token the request really refreshed (the local
                         // backend restarted with a new one) is kept, so the
                         // next requests skip the 401. Only over the token
                         // it started from: an older request finishing late
                         // must not put back a token already replaced.
                         const bool refreshed =
                                 !reply.token.isEmpty() && reply.token != startToken;
                         if (self) {
                             const QString keep = VrPair::tokenToKeep(
                                     self->m_pairClient.token(), startToken, reply.token);
                             if (!keep.isEmpty()) {
                                 self->m_pairClient.setToken(keep);
                                 self->m_secrets.append(keep);
                             }
                         }
                         if (!self || self->m_closed || serial != self->m_pairSerial) {
                             if (obsolete) {
                                 // Cleaned up with the token that worked.
                                 BackendClient cleanup = client;
                                 if (refreshed)
                                     cleanup.setToken(reply.token);
                                 obsolete(reply, cleanup);
                             }
                             return;
                         }
                         done(reply);
                     });
    watcher->setFuture(QtConcurrent::run([client, work]() {
        BackendVrPairReply reply = work(client);
        reply.token = client.token();   // as the request ended up using it
        return reply;
    }));
}

void VrHeadsetDialog::revoke(const QStringList &ids)
{
    // Not tied to the dialog: it is sent on close too, and must still go.
    revokeDetached(m_pairClient, ids);
}

void VrHeadsetDialog::newCode()
{
    // The serial bumped below drops every answer still out, a Show among
    // them: its button comes back, and the user is told the answer is lost.
    if (m_showing) {
        m_showing = false;
        if (!m_headsets.isEmpty())
            m_showButton->setEnabled(!m_inputs.datasetId.isEmpty());
        m_hubResult->setText(u"The headset's answer was not waited for: if it did not switch, "
                             u"press Show on Headset again."_s);
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_pair.codeOutstanding(now))
        revoke({ m_pair.code().code });
    ++m_pairSerial;
    m_pollGate.reset();
    m_pair.requesting();
    showPairing();
    if (m_inputs.datasetId.isEmpty()) {
        // The dataset id was taken when the dialog opened; asking again here
        // would not change it.
        VrPair::CreateResult r;
        r.message = u"The cube has no backend dataset yet: close this window and open it "
                    u"again once the cube has loaded."_s;
        m_pair.created(r, now);
        showPairing();
        return;
    }
    const QJsonObject body = VrPair::requestBody(m_inputs);
    runPairRequest([body](const BackendClient &c) {
                       // The headsets connected before the code exists, so
                       // that none of them is taken for the one using it.
                       const BackendVrPairReply before = c.vrPairStatus();
                       BackendVrPairReply reply = c.createVrPairCode(body);
                       if (before.httpStatus == 200)
                           reply.statusBefore = before.body;
                       return reply;
                   },
                   [this](const BackendVrPairReply &reply) {
                       const qint64 at = QDateTime::currentMSecsSinceEpoch();
                       m_pair.created(VrPair::interpretCreate(reply.httpStatus, reply.body,
                                                              reply.error, reply.date, at),
                                      at, VrPair::parseStatus(200, reply.statusBefore));
                       m_lastPollMs = at;
                       // Why is said once, by the pairing status above it.
                       if (m_pair.state() == VrPair::State::Unavailable)
                           setAdvancedOpen(true);
                       showPairing();
                       if (m_pair.polling(at))
                           m_pairTimer->start();
                   },
                   [](const BackendVrPairReply &reply, const BackendClient &client) {
                       // The dialog closed, or New Code was pressed, while the
                       // code was being issued: nobody will see it, so it goes.
                       if (reply.httpStatus < 200 || reply.httpStatus >= 300)
                           return;
                       const QString code = QJsonDocument::fromJson(reply.body)
                                                    .object()
                                                    .value(u"code"_s)
                                                    .toString()
                                                    .trimmed();
                       if (!code.isEmpty())
                           revokeDetached(client, { code });
                   });
}

void VrHeadsetDialog::pollPairing()
{
    if (m_closed)
        return;
    const int ticket = m_pollGate.start();
    if (ticket == 0)
        return;   // the previous poll is still out
    m_lastPollMs = QDateTime::currentMSecsSinceEpoch();
    runPairRequest([](const BackendClient &c) { return c.vrPairStatus(); },
                   [this, ticket](const BackendVrPairReply &reply) {
                       if (!m_pollGate.finish(ticket))
                           return;
                       const VrPair::State was = m_pair.state();
                       m_pair.polled(VrPair::parseStatus(reply.httpStatus, reply.body),
                                     QDateTime::currentMSecsSinceEpoch());
                       if (was != VrPair::State::Unavailable
                           && m_pair.state() == VrPair::State::Unavailable)
                           setAdvancedOpen(true);
                       showPairing();
                   });
}

void VrHeadsetDialog::disconnectHeadsets()
{
    QStringList ids;
    for (const VrPair::Connection &c : m_pair.connections())
        ids << c.id;
    m_pair.disconnecting();
    showPairing();
    revoke(ids);
}

void VrHeadsetDialog::showQr(const QString &payload)
{
    if (payload == m_qrPayload)
        return;
    m_qrPayload = payload;
    const VrPairQr::Matrix qr = VrPairQr::encode(payload);
    if (qr.size == 0) {
        m_qrLabel->clear();
        m_qrLabel->setVisible(false);
        return;
    }
    // Dark on white whatever the theme, with the four-module quiet zone a
    // reader needs; whole pixels per module, so it stays sharp. About 260
    // pixels across: the headset's camera reads it from 30 to 50 cm (#383).
    constexpr int kQuiet = 4;
    const int modules = qr.size + 2 * kQuiet;
    const int scale = std::max(4, 260 / modules);
    QImage image(modules * scale, modules * scale, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    for (int y = 0; y < qr.size; ++y)
        for (int x = 0; x < qr.size; ++x)
            if (qr.at(x, y))
                painter.fillRect((x + kQuiet) * scale, (y + kQuiet) * scale, scale, scale,
                                 Qt::black);
    painter.end();
    m_qrLabel->setPixmap(QPixmap::fromImage(image));
    m_qrLabel->setVisible(true);
}

void VrHeadsetDialog::showPairing()
{
    using VrPair::State;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const State state = m_pair.state();
    const bool codeShown = state == State::Waiting && m_pair.msLeft(now) > 0;
    m_codeLabel->setText(codeShown ? VrPair::displayCode(m_pair.code().code) : QString());
    m_codeLabel->setVisible(codeShown);
    m_pairHint->setVisible(codeShown);
    // The code and its QR gone (connected, expired): no blank where they were.
    const bool refit = codeShown != m_codeWasShown;
    m_codeWasShown = codeShown;
    showQr(codeShown ? VrPair::qrPayload(m_pair.code()) : QString());
    m_pairStatus->setText(VrPair::statusText(m_pair, now));
    const bool problem = state == State::Failed || state == State::Lost
            || state == State::Unavailable || m_pair.silent(now);
    m_pairStatus->setStyleSheet(
            problem ? u"color: %1;"_s.arg(QString::fromLatin1(VisivoTheme::kError())) : QString());
    // Also while waiting, for a headset paired before that is still there.
    m_disconnectButton->setVisible(!m_pair.connections().isEmpty()
                                   && (state == State::Connected || state == State::Waiting));
    // No Try Again without a dataset: the id was taken when the dialog opened.
    m_newCodeButton->setVisible(state != State::Requesting && state != State::Connected
                                && state != State::Connecting && !m_inputs.datasetId.isEmpty());
    m_newCodeButton->setText(state == State::Failed || state == State::Unavailable
                                     ? u"Try Again"_s
                                     : u"New Code"_s);
    // Nothing changes by itself any more: the countdown and the polls stop.
    if (!m_pair.polling(now))
        m_pairTimer->stop();
    if (refit && !m_pairSection->isHidden())
        fitHeight();
}

void VrHeadsetDialog::checkBackend()
{
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request{ QUrl(m_link.checkUrl) };
    request.setTransferTimeout(kBackendCheckTimeoutMs);
    // A portal's sign-in redirect is reported, not followed (the token would
    // go along to wherever it points).
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    if (!m_token.isEmpty())
        request.setRawHeader("X-Visivo-Token", m_token.toUtf8());
    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const VrBackendCheck::Result r = VrBackendCheck::interpret(status, reply->readAll(),
                                                                    m_link.remote);
        QString text = m_backendLabel->text();
        if (!r.build.isEmpty())
            text += u" Headset page build %1."_s.arg(r.build);
        if (!r.message.isEmpty())
            text += u"\n"_s + r.message;
        m_backendLabel->setText(text);
        m_backendLabel->setStyleSheet(r.severity == VrBackendCheck::Severity::Ok
                                              ? QString()
                                              : u"color: #e5534b;"_s);
        if (r.severity == VrBackendCheck::Severity::Error) {
            m_backendBlocked = true;
            m_openQueued = false;     // an Open clicked meanwhile is dropped
            m_copyButton->setEnabled(false);
        }
        setBusy(m_process && !m_backgroundRun);
    });
}

VrHeadsetDialog::~VrHeadsetDialog()
{
    // Deleted with its cube window, without a close: the unused code is
    // still revoked (the request outlives the dialog).
    if (!m_closed)
        stopAll();
    // A command still running dies with the dialog; its finished() must not
    // reach the half-destroyed dialog's callbacks.
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(1000);
    }
    if (m_usbProbe) {
        m_usbProbe->disconnect(this);
        m_usbProbe->kill();
        m_usbProbe->waitForFinished(1000);
    }
}

void VrHeadsetDialog::stopAll()
{
    // A code nobody used stops working with the window that shows it.
    if (!m_closed && m_pair.codeOutstanding(QDateTime::currentMSecsSinceEpoch())) {
        revoke({ m_pair.code().code });
        m_pair.requesting();   // no code any more: shown again, it asks for one
    }
    m_closed = true;
    m_openQueued = false;
    m_pollTimer->stop();
    m_pairTimer->stop();
    m_hubTimer->stop();
    // Answers still out belong to the window as it was: dropped (a code
    // issued meanwhile is revoked), and the next poll after a re-show is not
    // held up by one that will never be answered here.
    ++m_pairSerial;
    m_pollGate.reset();
    // A show still out is dropped with the rest: the button comes back.
    m_showing = false;
    m_usbShowing = false;
    // An install or launch under way: its command is killed, its answers
    // dropped. A launch already sent stays on the headset; the next Open
    // finds its page in the hub and shows the cube there.
    if (m_launcher)
        m_launcher->cancel();
    m_appCheckedSerial.clear();
}

void VrHeadsetDialog::closeEvent(QCloseEvent *event)
{
    stopAll();
    QDialog::closeEvent(event);
}

void VrHeadsetDialog::hideEvent(QHideEvent *event)
{
    // Esc and reject() hide the dialog without a close event; a spontaneous
    // hide is the window being minimised, which stops nothing.
    if (!event->spontaneous())
        stopAll();
    QDialog::hideEvent(event);
}

void VrHeadsetDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // Shown again after a hide that did not delete it (raised by the cube
    // window): start checking again instead of staying inert.
    if (m_closed && !event->spontaneous()) {
        m_closed = false;
        if (m_usbStarted && m_link.ok) {
            if (!m_process)
                refreshDevices();
            m_pollTimer->start();
        }
        // The code shown before was revoked on hide: a connected headset is
        // followed again, anything else gets a fresh code. Not paired yet
        // here: a page already connected is looked for first (issue #238).
        m_hubTimer->start();
        if (!m_pairingStarted) {
            checkHeadsets();
        } else if (m_pair.state() == VrPair::State::Connected) {
            m_lastPollMs = 0;
            m_pairTimer->start();
        } else {
            newCode();
        }
    }
}

QString VrHeadsetDialog::redacted(const QString &text) const
{
    // The launcher knows the tickets of its launches; any other `ticket=`
    // value goes too.
    const QString out = VrLink::redact(text, m_secrets);
    return m_launcher ? m_launcher->redact(out) : VrHeadsetApp::redactTicket(out);
}

QString VrHeadsetDialog::selectedSerial() const
{
    return m_deviceCombo->currentData().toString();
}

void VrHeadsetDialog::setBusy(bool busy)
{
    // The app's install or launch keeps everything that would start another
    // one disabled until it ends (one launch at a time, issue #255).
    busy = busy || (m_launcher && m_launcher->busy()) || m_usbShowing;
    m_refreshButton->setEnabled(!busy && m_link.ok);
    const bool canOpen = !busy && m_link.ok && m_deviceReady && !m_backendBlocked && !selectedSerial().isEmpty();
    m_openButton->setEnabled(canOpen);
    m_browserButton->setEnabled(canOpen);
    m_installButton->setEnabled(canOpen);
    m_deviceCombo->setEnabled(!busy);
}

void VrHeadsetDialog::setResult(const QString &text, bool error)
{
    m_resultLabel->setText(text);
    m_resultLabel->setStyleSheet(error ? u"color: #e5534b;"_s : QString());
    m_errorText = error ? text : QString();
    m_copyErrorButton->setVisible(error || m_stateProblem);
}

void VrHeadsetDialog::setGuidance(const AdbHeadset::Guidance &g, const QString &extraHtml)
{
    QString html = u"<b>%1</b>"_s.arg(g.headline.toHtmlEscaped());
    if (!extraHtml.isEmpty())
        html += u" "_s + extraHtml;
    if (!g.steps.isEmpty()) {
        html += u"<ol style=\"margin-left: -20px\">"_s;
        for (const QString &step : g.steps)
            html += u"<li>%1</li>"_s.arg(step.toHtmlEscaped());
        html += u"</ol>"_s;
    }
    if (g.problem)
        html += guideLink(u"Help: the guide's troubleshooting"_s, g.anchor);
    m_stateLabel->setText(html);
    m_stateText = g.headline + u"\n"_s + g.steps.join(u"\n"_s);
    // A problem state is itself something to copy for support.
    m_stateProblem = g.problem;
    m_copyErrorButton->setVisible(g.problem || !m_errorText.isEmpty());
}

void VrHeadsetDialog::probeUsb()
{
    if (AdbHeadset::currentPlatform() != AdbHeadset::Platform::MacOS || m_usbProbe || m_closed)
        return;
    if (m_usbProbedAt.isValid() && m_usbProbedAt.elapsed() < kUsbProbeMaxAgeMs)
        return;
    auto *probe = new QProcess(this);
    m_usbProbe = probe;
    auto *timer = new QTimer(probe);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, probe, [probe]() { probe->kill(); });
    connect(probe, &QProcess::finished, this, [this, probe](int exitCode, QProcess::ExitStatus st) {
        const QByteArray out = probe->readAllStandardOutput();
        probe->deleteLater();
        m_usbProbe.clear();
        m_usbProbedAt.start();
        const AdbHeadset::UsbQuest was = m_usbQuest;
        m_usbQuest = st == QProcess::NormalExit && exitCode == 0 ? AdbHeadset::usbQuestFromProfiler(out)
                                                                 : AdbHeadset::UsbQuest::Unknown;
        // Only while adb still lists nothing: otherwise adb's own state is the news.
        if (m_noDevice && was != m_usbQuest && !m_closed)
            setGuidance(AdbHeadset::guidanceFor(AdbHeadset::Status::NoDevice, m_usbQuest));
    });
    connect(probe, &QProcess::errorOccurred, this, [this, probe](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        probe->deleteLater();
        m_usbProbe.clear();
        m_usbProbedAt.start();
        m_usbQuest = AdbHeadset::UsbQuest::Unknown;
    });
    timer->start(5000);
    probe->start(AdbHeadset::usbProbeProgram(), AdbHeadset::usbProbeArgs());
}

void VrHeadsetDialog::copyError()
{
    QStringList lines;
    lines << u"Open in VR Headset: what the dialog says"_s;
    if (!m_errorText.isEmpty())
        lines << u"Error: "_s + m_errorText;
    lines << u"State: "_s + m_stateText;
    lines << u"adb: "_s + (m_adb.isEmpty() ? u"not found"_s : AdbHeadset::homeShortened(m_adb, QDir::homePath()));
    lines << u"Backend port: %1"_s.arg(m_link.port);
    if (AdbHeadset::currentPlatform() == AdbHeadset::Platform::MacOS)
        lines << u"Quest on USB: "_s
                        + (m_usbQuest == AdbHeadset::UsbQuest::Present ? u"yes"_s
                           : m_usbQuest == AdbHeadset::UsbQuest::Absent ? u"no"_s
                                                                        : u"unknown"_s);
    QGuiApplication::clipboard()->setText(redacted(lines.join(u'\n')));
    // Said once, however often the button is pressed.
    const QString note = u"\n(Copied, without the token.)"_s;
    if (!m_resultLabel->text().endsWith(note))
        m_resultLabel->setText(m_resultLabel->text() + note);
}

void VrHeadsetDialog::runAdb(const QStringList &args, int timeoutMs, Done done, bool background)
{
    // After Close nothing new starts: not the next step of an open, not a
    // queued open, not a check. The dialog is deleted only later.
    if (m_closed)
        return;
    // The arguments hold the link, token included: log them redacted.
    qInfo().noquote() << "VR headset: adb" << redacted(args.join(u' '));

    auto *process = new QProcess(this);
    process->setProcessChannelMode(QProcess::MergedChannels);
    m_process = process;
    m_backgroundRun = background;
    // The periodic check must not grey the buttons every few seconds: a click
    // landing then would be lost, and a disabled combo closes its open popup.
    if (!background)
        setBusy(true);

    auto *timer = new QTimer(process);
    timer->setSingleShot(true);
    // One answer per run, whichever comes first: the process ending, failing
    // to start, or the timeout.
    auto finish = [this, process, timer, done](Outcome outcome, int exitCode) {
        if (m_process != process)
            return;
        m_process.clear();
        const bool wasBackground = m_backgroundRun;
        m_backgroundRun = false;
        timer->stop();
        const QString output = QString::fromLocal8Bit(process->readAll());
        process->disconnect(this);
        // A process killed on timeout is still exiting: delete it once it has,
        // or QProcess's destructor blocks the GUI thread waiting for it.
        if (process->state() == QProcess::NotRunning)
            process->deleteLater();
        else
            connect(process, &QProcess::finished, process, &QObject::deleteLater);
        if (!wasBackground)
            setBusy(false);
        done(outcome, exitCode, output);
        // An Open clicked during the check runs now, on the devices it found.
        if (wasBackground && m_openQueued && !m_process && !m_closed) {
            m_openQueued = false;
            startOpen(m_queuedSerial);
        }
    };
    connect(timer, &QTimer::timeout, this, [process, finish]() {
        process->kill();
        finish(Outcome::TimedOut, -1);
    });
    connect(process, &QProcess::finished, this, [finish](int exitCode, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit ? Outcome::Finished : Outcome::Crashed, exitCode);
    });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        // A crash or kill is followed by finished(); only a failed start is not.
        if (error == QProcess::FailedToStart)
            finish(Outcome::FailedToStart, -1);
    });
    timer->start(timeoutMs);
    process->start(m_adb, args);
}

QString VrHeadsetDialog::adbFailure(Outcome outcome)
{
    switch (outcome) {
    case Outcome::FailedToStart:
        return u"adb could not be started: check that it is installed and runs from a terminal."_s;
    case Outcome::Crashed:
        return u"adb stopped unexpectedly: try again, or run adb kill-server in a terminal."_s;
    case Outcome::TimedOut:
        return u"adb did not answer: reconnect the headset; if it persists, run adb kill-server "
               u"in a terminal."_s;
    case Outcome::Finished:
        break;
    }
    return QString();
}

void VrHeadsetDialog::refreshDevices(bool background)
{
    if (m_process)
        return;
    m_adb = AdbHeadset::findAdb(AdbHeadset::currentPlatform(), QDir::homePath(),
                                QProcessEnvironment::systemEnvironment());
    if (m_adb.isEmpty()) {
        m_deviceReady = false;
        m_noDevice = false;
        m_deviceCombo->clear();
        m_deviceCombo->setVisible(false);
        setGuidance(AdbHeadset::adbMissingGuidance(AdbHeadset::currentPlatform()));
        setBusy(false);
        return;
    }
    runAdb({ u"devices"_s, u"-l"_s }, kDevicesTimeoutMs,
           [this](Outcome outcome, int exitCode, const QString &output) {
               if (outcome != Outcome::Finished || exitCode != 0) {
                   m_deviceReady = false;
                   m_noDevice = false;
                   m_deviceCombo->clear();
                   m_deviceCombo->setVisible(false);
                   const QString why = outcome == Outcome::Finished
                           ? u"adb failed: %1"_s.arg(redacted(output.trimmed()))
                           : adbFailure(outcome);
                   AdbHeadset::Guidance g;
                   g.headline = why;
                   g.steps << u"Run  adb kill-server  in a terminal, then press Retry."_s;
                   g.anchor = u"troubleshooting"_s;
                   setGuidance(g);
                   m_errorText = why;
                   setBusy(false);
                   return;
               }
               showDevices(AdbHeadset::parseDevices(output));
           },
           background);
}

void VrHeadsetDialog::showDevices(const QList<AdbHeadset::Device> &devices)
{
    using AdbHeadset::Status;
    const Status status = AdbHeadset::statusOf(devices);
    const QList<AdbHeadset::Device> ready = AdbHeadset::readyDevices(devices);

    // Refill the list only when the devices changed, and never under the
    // user's open popup (the next check catches up): refilling it every few
    // seconds would close the popup and reset the highlight.
    QList<QPair<QString, QString>> items;   // label, serial
    for (const AdbHeadset::Device &d : ready)
        items.append({ d.model.isEmpty() ? d.serial : u"%1 (%2)"_s.arg(d.model, d.serial),
                       d.serial });
    bool same = items.size() == m_deviceCombo->count();
    for (int i = 0; same && i < items.size(); ++i)
        same = m_deviceCombo->itemText(i) == items.at(i).first
                && m_deviceCombo->itemData(i).toString() == items.at(i).second;
    if (!same && !m_deviceCombo->view()->isVisible()) {
        // Keep the user's choice when that device is still there.
        const QString previous = selectedSerial();
        m_deviceCombo->blockSignals(true);
        m_deviceCombo->clear();
        QStringList serials;
        for (const auto &item : items) {
            m_deviceCombo->addItem(item.first, item.second);
            serials << item.second;
        }
        // The user's choice when still there, else the headset used last time.
        int keep = m_deviceCombo->findData(previous);
        if (keep < 0)
            keep = AdbHeadset::preferredIndex(serials, QSettings().value(kLastSerialKey).toString());
        if (keep >= 0)
            m_deviceCombo->setCurrentIndex(keep);
        m_deviceCombo->blockSignals(false);
        m_deviceCombo->setVisible(ready.size() > 1);
    }
    m_deviceReady = status == Status::Ready;
    m_readySerials.clear();
    for (const AdbHeadset::Device &d : ready)
        m_readySerials << d.serial;

    m_noDevice = status == Status::NoDevice;
    if (m_noDevice)
        probeUsb();      // the answer updates the label when it comes
    if (status == Status::Ready) {
        const AdbHeadset::Device &d = ready.first();
        AdbHeadset::Guidance g = AdbHeadset::guidanceFor(Status::Ready);
        g.headline = ready.size() > 1 ? u"%1 devices ready: choose the headset."_s.arg(ready.size())
                                      : u"Ready: %1"_s.arg(d.model.isEmpty() ? d.serial : d.model);
        if (m_app.ok)
            g.steps = QStringList{ u"Put the headset on and press Open on Headset: VisIVO VR starts "
                                   u"straight in VR (installed first when needed)."_s };
        setGuidance(g);
    } else {
        setGuidance(AdbHeadset::guidanceFor(
                status, m_noDevice ? m_usbQuest : AdbHeadset::UsbQuest::Unknown));
        if (m_appState != VrHeadsetApp::Installed::Unknown || !m_appCheckedSerial.isEmpty()) {
            m_appState = VrHeadsetApp::Installed::Unknown;
            m_appCheckedSerial.clear();
            showApp();
        }
    }
    setBusy(false);
    checkApp();
}

void VrHeadsetDialog::openOnHeadset()
{
    if (m_process) {
        // Only the periodic check can be running while Open is enabled: wait
        // for it rather than drop the click.
        if (m_backgroundRun) {
            m_openQueued = true;
            m_queuedSerial = selectedSerial();
        }
        return;
    }
    startOpen(selectedSerial());
}

void VrHeadsetDialog::startOpen(const QString &serial)
{
    // The device the user chose, or none: if it went away during the check,
    // the list may now select another device (a phone, say), and opening
    // there would be wrong.
    if (m_backendBlocked) {
        // The backend check refused this backend after Open was clicked (a
        // queued Open lands here too).
        setResult(u"This backend cannot serve the headset: see the backend line above."_s, true);
        return;
    }
    if (serial.isEmpty() || !m_deviceReady || !m_readySerials.contains(serial)) {
        setResult(u"The chosen headset is not ready any more: see the state above, then press "
                  u"Open on Headset again."_s,
                  true);
        return;
    }
    if (m_launcher->busy())
        return;   // an install or launch is under way: one at a time
    if (m_app.ok) {
        // The app (issue #255): the launcher shows the cube on a page already
        // connected, or installs, checks and starts the app with one launch.
        m_lastOpenSerial = serial;
        m_launcher->open(appTarget(serial));
        setBusy(true);
        return;
    }
    // No app: a page of the app or a USB page already connected still takes
    // the cube, so this headset does not end up with a second page.
    const VrHeadsetApp::OpenDecision d = VrHeadsetApp::decideOpen(false, false, m_headsets);
    if (d.action == VrHeadsetApp::OpenAction::Show) {
        showFromUsb(d.client);
        return;
    }
    openInBrowser(serial);
}

void VrHeadsetDialog::openInBrowser(const QString &serial)
{
    m_lastOpenSerial = serial;
    setResult(u"Forwarding port %1 to the headset…"_s.arg(m_link.port), false);
    runAdb(AdbHeadset::reverseArgs(serial, m_link.port), kCommandTimeoutMs,
           [this, serial](Outcome outcome, int exitCode, const QString &output) {
               if (outcome != Outcome::Finished || exitCode != 0) {
                   setResult((outcome == Outcome::Finished
                                      ? u"adb reverse failed: %1"_s.arg(redacted(output.trimmed()))
                                      : adbFailure(outcome))
                                     + u" Press Retry, then Open on Headset again."_s,
                             true);
                   return;
               }
               // Open in the Quest Browser when it is there (another browser
               // may offer no WebXR); on a headset without it, let Android
               // choose rather than fail.
               runAdb(AdbHeadset::packageQueryArgs(serial, AdbHeadset::questBrowserPackage()),
                      kCommandTimeoutMs,
                      [this, serial](Outcome outcome, int exitCode, const QString &output) {
                          const bool haveBrowser = outcome == Outcome::Finished && exitCode == 0
                                  && AdbHeadset::packageListed(
                                          output, AdbHeadset::questBrowserPackage());
                          openPage(serial,
                                   haveBrowser ? AdbHeadset::questBrowserPackage() : QString());
                      });
           });
}

void VrHeadsetDialog::openPage(const QString &serial, const QString &package)
{
    setResult(package.isEmpty() ? u"Opening the page on the headset…"_s
                                : u"Opening the page in the Quest Browser…"_s,
              false);
    runAdb(AdbHeadset::viewArgs(serial, m_link.url, package), kCommandTimeoutMs,
           [this](Outcome outcome, int exitCode, const QString &output) {
               if (outcome == Outcome::TimedOut) {
                   setResult(u"The headset did not answer: wake it up and try again."_s, true);
                   return;
               }
               if (outcome != Outcome::Finished) {
                   setResult(adbFailure(outcome), true);
                   return;
               }
               if (!AdbHeadset::viewStarted(exitCode, output)) {
                   setResult(u"The headset could not open the page: %1"_s.arg(
                                     redacted(output.trimmed())),
                             true);
                   return;
               }
               QSettings().setValue(kLastSerialKey, m_lastOpenSerial);
               setResult(u"Opened on the headset. Put it on: the cube loads on the page, then "
                         u"press Enter VR. Repeat after unplugging the cable or restarting the "
                         u"headset (the port forwarding ends then)."_s,
                         false);
           });
}

void VrHeadsetDialog::copyLink()
{
    if (!m_link.ok)
        return;
    QGuiApplication::clipboard()->setText(m_link.url);
    setResult(u"Link copied, token included. On the headset it works only after "
              u"adb reverse tcp:%1 tcp:%1; paste it only into your own headset's browser."_s
                      .arg(m_link.port),
              false);
}

// ── The VisIVO VR app (issue #255) ──────────────────────────────────────────

VrAppLauncher::Target VrHeadsetDialog::appTarget(const QString &serial) const
{
    VrAppLauncher::Target t;
    t.adb = m_adb;
    t.serial = serial;
    t.app = m_app;
    t.inputs = m_inputs;
    // The token the pairing client ended up with (a local backend restarted
    // with a new one): the launch's requests then skip the 401.
    if (!m_pairClient.token().isEmpty())
        t.inputs.token = m_pairClient.token();
    t.link = m_link;
    return t;
}

void VrHeadsetDialog::checkApp()
{
    // Not when an Open is queued behind the device check: the Open runs next
    // and checks the version itself; a check started now would keep the
    // launcher busy and the Open would be dropped.
    if (!m_app.ok || !m_link.ok || m_closed || !m_usbStarted || m_adb.isEmpty() || m_launcher->busy()
        || m_openQueued)
        return;
    const QString serial = selectedSerial();
    if (serial.isEmpty() || !m_deviceReady || !m_readySerials.contains(serial) || serial == m_appCheckedSerial)
        return;
    m_appCheckedSerial = serial;
    m_appState = VrHeadsetApp::Installed::Unknown;
    showApp();
    m_launcher->check(appTarget(serial));
    // A fraction of a second: Open waits for it rather than racing it.
    setBusy(true);
}

void VrHeadsetDialog::showApp()
{
    if (!m_link.ok)
        return;
    m_appLabel->setVisible(true);
    m_installButton->setVisible(false);
    if (!m_app.ok) {
        // An APK the user named but cannot be used is worth saying; a build
        // without one is the ordinary case.
        const bool named = !QProcessEnvironment::systemEnvironment().value(u"VISIVO_QUEST_APK"_s).isEmpty();
        m_appLabel->setText(named ? m_app.error + u" Open on Headset opens the page in the Quest Browser."_s
                                  : u"The VisIVO VR app does not come with this build: Open on Headset "
                                    u"opens the page in the Quest Browser."_s);
        return;
    }
    const QString build = m_app.development ? u" (development build)"_s : QString();
    using VrHeadsetApp::Installed;
    switch (m_appState) {
    case Installed::Unknown:
        m_appLabel->setText(m_deviceReady && !m_appCheckedSerial.isEmpty()
                                    ? u"VisIVO VR %1%2: checking the headset…"_s.arg(m_app.versionName, build)
                                    : u"VisIVO VR %1%2 can be installed on the headset."_s.arg(m_app.versionName,
                                                                                              build));
        break;
    case Installed::Absent:
        m_appLabel->setText(u"VisIVO VR %1%2 is not installed on the headset: Open on Headset installs "
                            u"it, then starts it."_s.arg(m_app.versionName, build));
        m_installButton->setText(u"Install"_s);
        m_installButton->setVisible(true);
        break;
    case Installed::Older:
        m_appLabel->setText(u"The headset has an older VisIVO VR (version code %1; this computer has %2, "
                            u"code %3%4): Open on Headset updates it."_s.arg(m_appInstalledVersion)
                                    .arg(m_app.versionName)
                                    .arg(m_app.versionCode)
                                    .arg(build));
        m_installButton->setText(u"Update"_s);
        m_installButton->setVisible(true);
        break;
    case Installed::Current:
        m_appLabel->setText(u"VisIVO VR%1 is installed and current on the headset: Open on Headset puts "
                            u"you straight in VR."_s.arg(build));
        break;
    }
}

void VrHeadsetDialog::installApp()
{
    if (m_process || m_launcher->busy() || !m_app.ok)
        return;
    const QString serial = selectedSerial();
    if (serial.isEmpty() || !m_deviceReady || !m_readySerials.contains(serial)) {
        setResult(u"The chosen headset is not ready: see the state above."_s, true);
        return;
    }
    m_launcher->install(appTarget(serial));
    setBusy(true);
}

void VrHeadsetDialog::appFinished(VrAppLauncher::Outcome outcome, const QString &message,
                                  const QString &client)
{
    Q_UNUSED(client)
    using O = VrAppLauncher::Outcome;
    if (outcome == O::Cancelled) {
        setBusy(m_process && !m_backgroundRun);
        return;
    }
    const bool ok = outcome == O::InVr || outcome == O::Shown || outcome == O::Installed;
    // The launcher's messages hold no ticket; redacted all the same, as
    // everything shown here.
    const QString text = redacted(message);
    setResult(text, !ok);
    if (outcome == O::InVr || outcome == O::Shown) {
        QSettings().setValue(kLastSerialKey, m_lastOpenSerial);
        // The page in the hub now: the connected-headset view follows.
        checkHeadsets(/*quiet=*/true);
    }
    // The USB section may be hidden behind that view already (the page's
    // hello came before the launch status said so): said there too.
    if (m_pairSection->isHidden() && (outcome == O::InVr || outcome == O::Shown)) {
        m_hubResult->setVisible(true);
        m_hubResult->setStyleSheet(QString());
        m_hubResult->setText(text);
    }
    showApp();
    setBusy(m_process && !m_backgroundRun);
}

void VrHeadsetDialog::showFromUsb(const QString &client)
{
    if (m_usbShowing || client.isEmpty())
        return;
    m_usbShowing = true;
    setBusy(true);
    setResult(u"A headset page is already connected: sending the cube to it…"_s, false);
    const QJsonObject body = VrHub::showCommandBody(m_inputs, client);
    QPointer<VrHeadsetDialog> self(this);
    runPairRequest(
            [body](const BackendClient &c) {
                const BackendVrHubReply hub = c.sendVrHeadsetCommand(body);
                BackendVrPairReply reply;
                reply.httpStatus = hub.httpStatus;
                reply.error = hub.error;
                reply.body = hub.body;
                return reply;
            },
            [this](const BackendVrPairReply &reply) {
                m_usbShowing = false;
                const VrHub::CommandResult r = VrHub::interpretCommand(reply.httpStatus, reply.body, reply.error);
                if (r.outcome == VrHub::CommandResult::Outcome::Sent) {
                    setResult(u"Sent: the headset shows this cube now."_s, false);
                    checkHeadsets(/*quiet=*/true);
                } else {
                    if (r.outcome == VrHub::CommandResult::Outcome::NoHeadset)
                        m_headsets.clear();   // the next Open opens the page instead
                    setResult(r.message + u" Press Open on Headset again."_s, true);
                }
                setBusy(m_process && !m_backgroundRun);
            },
            [self](const BackendVrPairReply &, const BackendClient &) {
                if (self) {
                    self->m_usbShowing = false;
                    self->setBusy(self->m_process && !self->m_backgroundRun);
                }
            });
}

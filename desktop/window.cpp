#include "window.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QIntValidator>
#include <QJsonDocument>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QVersionNumber>

namespace rp {
static QPushButton* button(const QString& label, const QString& icon = {}) {
    auto* b = new QPushButton(label);
    b->setFocusPolicy(Qt::NoFocus);
    b->setCursor(Qt::PointingHandCursor);
    if (!icon.isEmpty())
        b->setIcon(QIcon(":/icons/" + icon + ".svg"));
    return b;
}
static QLabel* label(QString text, QString role = "") {
    auto* l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(role);
    return l;
}
Window::Window(const QString& host, quint16 port) {
    setWindowTitle("RemotePhone");
    setCentralWidget(&pages);
    pages.addWidget(&setup);
    pages.addWidget(&viewer);
    resize(470, 700);
    setStyleSheet(R"(
        QWidget{background:#101116;color:#F1F2FA;font-size:14px;}
        QLabel#title{font-size:25px;font-weight:700;}
        QLabel#subtitle{font-size:17px;font-weight:600;}
        QLabel#muted,QLabel#stats{color:#A8ACBF;font-size:13px;}
        QLabel#state{color:#9FE7C8;font-size:13px;font-weight:600;}
        QLabel#section{font-size:11px;font-weight:700;letter-spacing:1px;color:#ACA3E6;}
        QLineEdit,QPushButton{padding:9px 12px;border:1px solid #373846;border-radius:8px;background:#20222D;}
        QPushButton:hover{background:#313343;} QPushButton:pressed{background:#383A51;}
        QPushButton:disabled{color:#898A93;}
        QLineEdit{background:#161721;selection-background-color:#6348CC;}
        QLineEdit:focus{border-color:#9077EB;}
        QPushButton#primary,QPushButton:checked{background:#7451D7;border-color:#8860EA;color:white;font-weight:600;}
        QPushButton#primary:hover{background:#8564ED;}
        QPushButton#small{padding:6px 8px;font-size:12px;}
        QCheckBox{spacing:10px;padding:5px 0px;}
        QScrollArea{border:none;}
        QToolTip{background:#21232F;color:white;border:1px solid #474A57;}
    )");
    buildSetup();
    buildViewer();
    address.setText(QSettings().value("last_ip").toString());
    portEdit.setText(QString::number(port));
    connect(&scanner, &Discovery::done, this, [this](const Discovery::Phones& phones) {
        scan.setEnabled(true);
        scan.setText("Scan again");
        if (session.active())
            return;
        status.setText(phones.isEmpty() ? "No phone found. Check Wi-Fi and start mirroring on the phone."
                                        : "Choose a phone below.");
        for (auto it = phones.begin(); it != phones.end(); ++it) {
            auto ip = it.key();
            auto* b = button(it.value().left(38).replace('&', "&&") + "   ·   " + ip, "phone");
            results->addWidget(b);
            connect(b, &QPushButton::clicked, this, [this, ip] { begin(ip); });
        }
        if (phones.size() == 1)
            begin(phones.firstKey());
    });
    connect(&session, &Session::info, this, &Window::updateInfo);
    connect(&session, &Session::pending, this,
            [this] { status.setText("Waiting for approval on " + name + ". Tap Allow on the phone."); });
    connect(&session, &Session::granted, this, &Window::beginStream);
    connect(&session, &Session::lost, this, &Window::reset);
    connect(&session, &Session::message, this, &Window::receive);
    connect(&session, &Session::packet, this, [this](int t, quint32 ts, const QByteArray& data) {
        if (t == 0x11)
            audio.feed(data);
        else if (decoder)
            decoder->feed(t, ts, data);
    });
    if (!host.isEmpty())
        begin(host);
    else if (QSettings().value("auto_scan", true).toBool()) {
        // A second TLS handshake immediately after discovery can stall on older Android phones.
        // Reuse the saved address directly, with the same pairing challenge as a manual connection.
        if (address.text().isEmpty())
            discover();
        else
            begin(address.text());
    }
    if (QSettings().value("check_updates", true).toBool())
        checkUpdate();
}
Window::~Window() {
    session.stop();
    scanner.cancel();
    delete decoder;
}
void Window::buildSetup() {
    auto* base = new QVBoxLayout(&setup);
    base->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    base->addWidget(scroll);
    auto* area = new QWidget;
    scroll->setWidget(area);
    auto* row = new QHBoxLayout(area);
    auto* panel = new QWidget;
    panel->setMaximumWidth(510);
    row->addWidget(panel);
    auto* box = new QVBoxLayout(panel);
    box->setContentsMargins(18, 24, 18, 20);
    box->setSpacing(14);
    auto* header = new QHBoxLayout;
    auto* icon = new QLabel;
    icon->setPixmap(QPixmap(":/icon-128.png").scaled(48, 48, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    header->addWidget(icon);
    header->addSpacing(6);
    header->addWidget(label("RemotePhone", "title"));
    header->addStretch();
    header->addWidget(label(PHONE_VERSION, "muted"));
    box->addLayout(header);
    box->addSpacing(14);
    box->addWidget(label("Connect your phone", "subtitle"));
    auto* steps =
        label("On the same Wi-Fi network, open RemotePhone Local and tap Start mirroring.", "muted");
    steps->setWordWrap(true);
    box->addWidget(steps);
    auto* discovery = new QHBoxLayout;
    discovery->addWidget(label("NEARBY PHONES", "section"));
    discovery->addStretch();
    scan.setText("Scan again");
    scan.setObjectName("small");
    scan.setIcon(QIcon(":/icons/refresh.svg"));
    discovery->addWidget(&scan);
    box->addLayout(discovery);
    results = new QVBoxLayout;
    box->addLayout(results);
    box->addWidget(label("PHONE ADDRESS", "section"));
    auto* fields = new QHBoxLayout;
    address.setPlaceholderText("IP address or hostname");
    address.setAccessibleName("Phone address");
    portEdit.setAccessibleName("Port");
    portEdit.setValidator(new QIntValidator(1, 65535, this));
    portEdit.setMaximumWidth(84);
    fields->addWidget(&address, 1);
    fields->addWidget(&portEdit);
    box->addLayout(fields);
    connectButton.setText("Connect to address");
    connectButton.setObjectName("primary");
    box->addWidget(&connectButton);
    status.setWordWrap(true);
    status.setTextFormat(Qt::PlainText);
    status.setObjectName("state");
    status.setText("Ready to connect");
    box->addWidget(&status);
    box->addStretch();
    box->addWidget(label("PREFERENCES", "section"));
    for (auto key : {"auto_scan", "check_updates"}) {
        auto* cb = new QCheckBox(QString(key) == "auto_scan" ? "Connect to the last phone at launch"
                                                             : "Check GitHub for new releases");
        cb->setChecked(QSettings().value(key, true).toBool());
        connect(cb, &QCheckBox::toggled, this, [key](bool on) { QSettings().setValue(key, on); });
        box->addWidget(cb);
    }
    connect(&scan, &QPushButton::clicked, this, [this] {
        if (session.active()) {
            session.stop();
            reset("Disconnected", false);
        }
        discover();
    });
    connect(&connectButton, &QPushButton::clicked, this, [this] {
        if (session.active()) {
            session.stop();
            reset("Disconnected", false);
        } else
            begin(address.text());
    });
    connect(&address, &QLineEdit::returnPressed, &connectButton, &QPushButton::click);
    connect(&portEdit, &QLineEdit::returnPressed, &connectButton, &QPushButton::click);
}
void Window::buildViewer() {
    auto* layout = new QVBoxLayout(&viewer);
    layout->setContentsMargins(8, 8, 8, 6);
    auto* top = new QHBoxLayout;
    device.setTextFormat(Qt::PlainText);
    device.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    top->addWidget(&device, 1);
    pill.setObjectName("state");
    top->addWidget(&pill);
    speaker.setCheckable(true);
    speaker.setFocusPolicy(Qt::NoFocus);
    speaker.setObjectName("small");
    speaker.setIcon(QIcon(":/icons/volume.svg"));
    speaker.setToolTip("Mirror phone audio");
    speaker.setAccessibleName("Mirror audio");
    top->addWidget(&speaker);
    auto* leave = button("Disconnect");
    leave->setObjectName("small");
    top->addWidget(leave);
    connect(leave, &QPushButton::clicked, this, [this] {
        session.stop();
        reset("Disconnected", false);
    });
    connect(&speaker, &QPushButton::clicked, this, [this](bool on) {
        requestedAudio = on;
        session.send({{"type", "toggle_audio"}, {"enabled", on}});
    });
    layout->addLayout(top);
    layout->addWidget(&screen, 1);
    connect(&screen, &Screen::command, this, [this](const QJsonObject& command) {
        if (control)
            session.send(command);
    });
    auto* nav = new QHBoxLayout;
    for (const auto& spec : QStringList{"Back back back", "Home home home", "Recent recents recents",
                                        "Alerts notifications alerts", "Lock power lock"}) {
        auto list = spec.split(' ');
        auto* b = button(list[0], list[2]);
        b->setObjectName("small");
        connect(b, &QPushButton::clicked, this, [this, action = list[1]] {
            if (control)
                session.send({{"type", "key"}, {"action", action}});
        });
        nav->addWidget(b);
    }
    layout->addLayout(nav);
    auto* footer = new QHBoxLayout;
    stats.setObjectName("stats");
    stats.setWordWrap(true);
    footer->addWidget(&stats, 1);
    auto* help = button("?");
    help->setObjectName("small");
    help->setToolTip("Keyboard shortcuts");
    footer->addWidget(help);
    layout->addLayout(footer);
    connect(help, &QPushButton::clicked, this, [this] {
        QMessageBox::information(
            this, "RemotePhone shortcuts",
            "Click, hold, drag or scroll to control your phone.\nRight / middle click or Esc   Back\nHome   "
            "Home screen\nF2   Recent apps\nF5   Notifications\nF6   Quick Settings\nF10   Lock screen\nF11  "
            " Fullscreen\nCtrl+A / C / X / V   Select, copy, cut or paste\n\nUse Cmd on macOS.\n\n"
            "If the app is black but the phone bars are visible, the app may block screen sharing. "
            "Finish that step on the phone.\n\n"
            "Tap the RemotePhone keyboard strip on the phone to switch keyboards.");
    });
    connect(&fps, &QTimer::timeout, this, &Window::updateStats);
}

// A shared frame has no window flags. Look for a black app area with visible system
// bars, and only offer a possible explanation after two consecutive samples.
static bool blankAppArea(const QImage& image) {
    const int w = image.width(), h = image.height();
    if (w < 100 || h < 100)
        return false;
    for (int y = h / 12; y < h * 5 / 6; y += h / 80) {
        for (int x = w / 32; x < w * 31 / 32; x += w / 64) {
            const QRgb pixel = image.pixel(x, y);
            if (qMax(qRed(pixel), qMax(qGreen(pixel), qBlue(pixel))) > 12)
                return false;
        }
    }
    for (int y = 0; y < h / 20; y += 2) {
        for (int x = 0; x < w; x += 3) {
            if (qGray(image.pixel(x, y)) > 100 || qGray(image.pixel(x, h - 1 - y)) > 100)
                return true;
        }
    }
    return false;
}

void Window::updateStats() {
    const bool blank = blankAppArea(screen.frame);
    if (control && (!notice.isValid() || notice.elapsed() > 4000)) {
        if (blank && blankLastTick)
            stats.setText("This app may block sharing. Check your phone.");
        else
            stats.setText(QString("%1 × %2  ·  %3 fps")
                              .arg(resolution.width())
                              .arg(resolution.height())
                              .arg(frameCount));
    }
    blankLastTick = blank;
    frameCount = 0;
}
void Window::discover() {
    if (session.active())
        return;
    while (results->count()) {
        auto* item = results->takeAt(0);
        item->widget()->deleteLater();
        delete item;
    }
    status.setText("Looking for RemotePhone…");
    scan.setText("Scanning…");
    scan.setEnabled(false);
    scanner.scan(portNumber(portEdit.text()));
}
void Window::begin(const QString& host) {
    if (session.active())
        return;
    auto url = endpoint(host, portNumber(portEdit.text()));
    if (!url.isValid() || url.host().isEmpty()) {
        status.setText("Enter the phone’s address.");
        return;
    }
    scanner.cancel();
    scan.setEnabled(false);
    scan.setText("Scan again");
    address.setText(url.host());
    portEdit.setText(QString::number(url.port()));
    name = url.host();
    connectButton.setText("Cancel");
    status.setText("Connecting to " + name + "…");
    session.start(url);
}
void Window::updateInfo(QJsonObject obj) {
    name = obj["device"].toVariant().toString().left(80);
    if (name.isEmpty())
        name = address.text();
    device.setText(name);
    device.setToolTip(name + " · " + address.text());
    liveTouch = obj["liveTouch"].toBool();
    canPauseVideo = obj["videoPause"].toBool();
    screen.input.live = liveTouch;
    speaker.setEnabled(obj["audioAvailable"].toBool());
    if (live)
        setWindowTitle("RemotePhone · " + name);
}
void Window::beginStream() {
    if (decoder)
        return;
    live = true;
    control = true;
    screen.input.live = liveTouch;
    setWindowTitle("RemotePhone · " + name);
    pages.setCurrentWidget(&viewer);
    screen.setFocus();
    pill.setText("● Live");
    syncVideo();
    decoder = new Decoder;
    // Use a per-session receiver so queued frames cannot leak across reconnects.
    connect(
        decoder, &Decoder::imageReady, decoder, [this] { showFrame(decoder->takeImage()); },
        Qt::QueuedConnection);
    connect(
        decoder, &Decoder::needKey, decoder, [this] { session.send({{"type", "request_keyframe"}}); },
        Qt::QueuedConnection);
    connect(
        decoder, &Decoder::error, this,
        [this](QString msg) {
            if (sender() != decoder)
                return;
            session.stop();
            reset(msg, false);
        },
        Qt::QueuedConnection);
    decoder->start();
}
void Window::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && live)
        syncVideo();
}
void Window::syncVideo() {
    blankLastTick = false;
    frameCount = 0;
    if (isMinimized())
        fps.stop();
    else
        fps.start(1000);
    if (canPauseVideo)
        session.send({{"type", "toggle_video"}, {"enabled", !isMinimized()}});
}
void Window::showFrame(QImage frame) {
    if (!live || frame.isNull())
        return;
    const bool resized = resolution != frame.size();
    if (resized) {
        blankLastTick = false;
        resolution = frame.size();
        if (!isFullScreen() && !isMaximized() && !isMinimized()) {
            auto bounds = QMainWindow::screen()->availableGeometry();
            QSize target = resolution.scaled(qRound(bounds.width() * .85), qRound(bounds.height() * .78),
                                             Qt::KeepAspectRatio);
            resize(qMax(400, target.width() + 16), target.height() + 132);
            move(bounds.center() - rect().center());
        }
        emit displayed(resolution);
    }
    ++frameCount;
    screen.frame = std::move(frame);
    screen.update(resized ? screen.rect() : fitPicture(screen.size(), resolution));
}
void Window::reset(const QString& reason, bool again) {
    live = false;
    control = true;
    liveTouch = false;
    canPauseVideo = false;
    requestedAudio = false;
    notice.invalidate();
    delete decoder;
    decoder = nullptr;
    screen.reset();
    audio.enable(false);
    speaker.setChecked(false);
    frameCount = 0;
    fps.stop();
    resolution = {};
    stats.clear();
    if (isFullScreen())
        showNormal();
    pages.setCurrentWidget(&setup);
    setWindowTitle("RemotePhone");
    scan.setEnabled(true);
    status.setText(again ? reason + " · Reconnecting…" : reason);
    connectButton.setText(again ? "Cancel" : "Connect to address");
}
void Window::hint(const QString& text) {
    if (control) {
        stats.setText(text);
        notice.start();
    }
}
void Window::receive(QJsonObject obj) {
    auto type = obj["type"].toString();
    bool on = obj["enabled"].toBool();
    if (type == "control") {
        control = on;
        pill.setText(on ? "● Live" : "Control off");
        notice.invalidate();
        stats.setText(on ? "" : "Remote control is off on the phone");
    } else if (type == "audio") {
        if (requestedAudio && !on)
            hint("Allow audio in the phone app first.");
        requestedAudio = false;
        speaker.setChecked(on);
        audio.enable(on);
        if (on && !audio.active()) {
            session.send({{"type", "toggle_audio"}, {"enabled", false}});
            hint("Audio output unavailable");
        }
    } else if (type == "clipboard" && obj["content"].isString()) {
        QApplication::clipboard()->setText(obj["content"].toString());
        hint("Copied to clipboard");
    }
}
void Window::keyPressEvent(QKeyEvent* e) {
    if (!live) {
        QMainWindow::keyPressEvent(e);
        return;
    }
    if (e->key() == Qt::Key_F11 && !e->isAutoRepeat()) {
        fullscreen();
        return;
    }
    if (!control)
        return;
    auto cmd = keyCommand(*e);
    if (cmd["type"] == "paste" && !QApplication::clipboard()->text().isEmpty())
        cmd = {{"type", "text"}, {"content", QApplication::clipboard()->text()}};
    session.send(cmd);
}
void Window::fullscreen() {
    if (isFullScreen())
        showNormal();
    else
        showFullScreen();
}
void Window::checkUpdate() {
    auto* manager = new QNetworkAccessManager(this);
    QNetworkRequest request(QUrl("https://api.github.com/repos/yaroslavchybar/remote-phone/releases/latest"));
    request.setTransferTimeout(6000);
    auto* reply = manager->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, manager, reply] {
        manager->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;
        auto tag = QJsonDocument::fromJson(reply->readAll()).object()["tag_name"].toString();
        if (tag.startsWith('v'))
            tag.remove(0, 1);
        if (QVersionNumber::fromString(tag) <= QVersionNumber::fromString(PHONE_VERSION))
            return;
        auto* update = button("Download update");
        static_cast<QVBoxLayout*>(connectButton.parentWidget()->layout())->addWidget(update);
        connect(update, &QPushButton::clicked, this, [] {
            QDesktopServices::openUrl(QUrl("https://github.com/yaroslavchybar/remote-phone/releases/latest"));
        });
    });
}
} // namespace rp

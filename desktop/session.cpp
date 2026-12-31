#include "session.h"
#include <QHostInfo>
#include <QJsonDocument>
#include <QMessageAuthenticationCode>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QSettings>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QUuid>
#include <QtEndian>

namespace rp {
quint16 portNumber(const QString& s) {
    const auto port = s.toUShort();
    return port ? port : 8765;
}
bool retryClose(int code) {
    return code != 1000 && code != 1001 && code != 1008;
}
QByteArray answer(const QByteArray& nonce, const QByteArray& fp, const QByteArray& secret) {
    return QMessageAuthenticationCode::hash(nonce + '|' + fp, secret, QCryptographicHash::Sha256).toHex();
}
QUrl endpoint(const QString& host, quint16 port) {
    QUrl url;
    url.setScheme("wss");
    url.setHost(host.trimmed());
    url.setPort(port);
    return url;
}
static void prepare(QWebSocket* socket) {
    // The phone creates its own certificate. Its digest scopes the pairing and proof.
    auto ssl = QSslConfiguration::defaultConfiguration();
    ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
    socket->setSslConfiguration(ssl);
    socket->setProxy(QNetworkProxy::NoProxy);
    socket->setMaxAllowedIncomingFrameSize(16 * 1024 * 1024);
    socket->setMaxAllowedIncomingMessageSize(16 * 1024 * 1024);
}
Session::Session(QObject* parent) : QObject(parent) {
    retry.setSingleShot(true);
    timeout.setSingleShot(true);
    connect(&retry, &QTimer::timeout, this, &Session::open);
    connect(&timeout, &QTimer::timeout, this, [this] { fail("Connection timed out"); });
    connect(&keepalive, &QTimer::timeout, this, [this] {
        if (waitingPong) {
            fail("Phone stopped responding");
            return;
        }
        waitingPong = true;
        socket->ping();
    });
}
Session::~Session() {
    stop();
}
void Session::start(const QUrl& address) {
    stop();
    url = address;
    delay = 1000;
    open();
}
void Session::stop() {
    url.clear();
    dispose();
}
void Session::dispose() {
    retry.stop();
    timeout.stop();
    keepalive.stop();
    allowed = false;
    waitingPong = false;
    if (!socket)
        return;
    socket->disconnect(this);
    socket->close();
    socket->deleteLater();
    socket = nullptr;
}
void Session::fail(const QString& reason, bool again) {
    if (!socket)
        return;
    dispose();
    if (again) {
        retry.start(delay);
        delay = qMin(10000, delay * 3 / 2);
    } else
        url.clear();
    emit lost(reason, again);
}
void Session::open() {
    socket = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
    prepare(socket);
    connect(socket, &QWebSocket::connected, this, [this] {
        auto cert = socket->sslConfiguration().peerCertificate();
        if (cert.isNull()) {
            fail("No server certificate", false);
            return;
        }
        fingerprint = cert.digest(QCryptographicHash::Sha256).toHex().toUpper();
        key = "phones/" + QString::fromLatin1(fingerprint) + "/";
        QSettings settings;
        QString id = settings.value(key + "id").toString();
        if (id.isEmpty()) {
            id = QUuid::createUuid().toString(QUuid::Id128);
            settings.setValue(key + "id", id);
        }
        write({{"type", "hello"},
               {"client", "RemotePhone on " + QHostInfo::localHostName()},
               {"version", 1},
               {"id", id},
               {"maxFps", 60},
               {"maxWidth", 1920},
               {"maxHeight", 1920},
               {"videoBitrate", 20000000},
               {"audioBitrate", 128000}});
        keepalive.start(5000);
    });
    connect(socket, &QWebSocket::pong, this, [this] { waitingPong = false; });
    connect(socket, &QWebSocket::textMessageReceived, this, &Session::text);
    connect(socket, &QWebSocket::binaryMessageReceived, this, [this](const QByteArray& b) {
        if (!allowed || b.size() < 9 || qFromBigEndian<quint32>(b.constData() + 5) != b.size() - 9)
            return;
        emit packet(quint8(b[0]), qFromBigEndian<quint32>(b.constData() + 1), b.mid(9));
    });
    connect(socket, &QWebSocket::disconnected, this, [this] {
        int code = socket->closeCode();
        QString reason = socket->closeReason();
        // Qt also reports its initial Normal code for a TCP failure without a close frame.
        // RemotePhone always sends a reason when it intentionally closes with 1000.
        bool transportLost =
            code == 1000 && reason.isEmpty() &&
            (!keepalive.isActive() || socket->error() != QAbstractSocket::UnknownSocketError);
        if (reason.isEmpty())
            reason = code == 1001 ? "Mirroring stopped on the phone" : "Disconnected";
        fail(reason, transportLost || retryClose(code));
    });
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError error) {
#else
    connect(socket, qOverload<QAbstractSocket::SocketError>(&QWebSocket::error), this,
            [this](QAbstractSocket::SocketError error) {
#endif
        if (error != QAbstractSocket::RemoteHostClosedError)
            fail(socket->errorString());
    });
    timeout.start(10000);
    socket->open(url);
}
void Session::write(const QJsonObject& msg) {
    if (socket)
        socket->sendTextMessage(QString::fromUtf8(QJsonDocument(msg).toJson(QJsonDocument::Compact)));
}
void Session::send(const QJsonObject& msg) {
    if (allowed && !msg.isEmpty())
        write(msg);
}
void Session::text(const QString& json) {
    const auto obj = QJsonDocument::fromJson(json.toUtf8()).object();
    const auto type = obj["type"].toString();
    if (type == "info") {
        emit info(obj);
        return;
    }
    if (!allowed && type == "challenge") {
        auto secret = QSettings().value(key + "secret").toString().toUtf8();
        write({{"type", "auth"},
               {"mac", QString::fromLatin1(answer(obj["nonce"].toString().toUtf8(), fingerprint, secret))}});
    } else if (!allowed && type == "approval") {
        if (obj["state"] == "pending") {
            timeout.start(65000);
            emit pending();
        }
        if (obj["state"] == "granted") {
            auto secret = obj["secret"].toString();
            if (!secret.isEmpty())
                QSettings().setValue(key + "secret", secret);
            QSettings().setValue("last_ip", url.host());
            timeout.stop();
            delay = 1000;
            allowed = true;
            emit granted();
        }
    } else if (allowed)
        emit message(obj);
}

void Discovery::cancel() {
    if (batch) {
        batch->deleteLater();
        batch = nullptr;
    }
    pending.clear();
    found.clear();
    inFlight = 0;
}
void Discovery::scan(quint16 p) {
    cancel();
    port = p;
    batch = new QObject(this);
    QSet<quint32> prefixes;
    for (auto ip : QNetworkInterface::allAddresses()) {
        if (ip.protocol() != QAbstractSocket::IPv4Protocol)
            continue;
        quint32 v = ip.toIPv4Address();
        if (v >> 24 == 10 || v >> 20 == 0xac1 || v >> 16 == 0xc0a8)
            prefixes.insert(v & 0xffffff00u);
    }
    for (auto prefix : prefixes)
        for (int i = 1; i < 255; ++i)
            pending.enqueue(QHostAddress(prefix + i).toString());
    next();
}
void Discovery::next() {
    while (!pending.isEmpty() && inFlight < 40)
        probe(pending.dequeue());
    if (!inFlight && batch) {
        auto result = found;
        cancel();
        emit done(result);
    }
}
void Discovery::probe(QString address) {
    // Discovery speaks only the application's identification handshake, never requests control.
    ++inFlight;
    auto* ws = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, batch);
    prepare(ws);
    auto finish = [this, address, ws, owner = batch](const QString& name = {}) {
        if (owner != batch || ws->property("finished").toBool())
            return;
        ws->setProperty("finished", true);
        if (!name.isEmpty()) {
            found[address] = name;
        }
        ws->deleteLater();
        --inFlight;
        QTimer::singleShot(0, batch, [this, owner] {
            if (batch == owner)
                next();
        });
    };
    connect(ws, &QWebSocket::connected, ws, [ws] {
        ws->sendTextMessage(R"({"type":"hello","version":1,"probe":true,"client":"RemotePhone-Scan"})");
    });
    connect(ws, &QWebSocket::textMessageReceived, ws, [finish, address](const QString& s) {
        auto obj = QJsonDocument::fromJson(s.toUtf8()).object();
        if (obj["type"] == "info")
            finish(obj["device"].toString(address));
    });
    connect(ws, &QWebSocket::disconnected, ws, [finish] { finish(); });
    // TLS on a waking phone can take longer than a local network probe.
    const int deadline = address == QSettings().value("last_ip").toString() ? 5000 : 1250;
    QTimer::singleShot(deadline, ws, [finish] { finish(); });
    ws->open(endpoint(address, port));
}
} // namespace rp

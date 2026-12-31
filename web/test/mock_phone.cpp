// Loopback-only protocol fixture. Requires the ffmpeg CLI and, for --tls, openssl.
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageAuthenticationCode>
#include <QProcess>
#include <QSslKey>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QtEndian>
#include <cmath>

static QByteArray randomHex() {
    return (QUuid::createUuid().toByteArray(QUuid::Id128) + QUuid::createUuid().toByteArray(QUuid::Id128));
}
static QByteArray packet(int kind, const QByteArray& data, quint32 ms = 0) {
    QByteArray header(9, '\0');
    header[0] = char(kind);
    qToBigEndian(ms, header.data() + 1);
    qToBigEndian(quint32(data.size()), header.data() + 5);
    return header + data;
}
static QByteArray run(QString program, QStringList arguments) {
    QProcess proc;
    proc.start(program, arguments);
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0)
        qFatal("%s failed: %s %s", qPrintable(program), qPrintable(proc.errorString()),
               proc.readAllStandardError().constData());
    return proc.readAllStandardOutput();
}

struct Pattern {
    QByteArray config;
    QList<QPair<int, QByteArray>> frames;
    Pattern() {
        auto bytes = run("ffmpeg", {"-v",           "error",
                                    "-f",           "lavfi",
                                    "-i",           "testsrc2=size=540x1170:rate=30",
                                    "-frames:v",    "300",
                                    "-c:v",         "libx264",
                                    "-pix_fmt",     "yuv420p",
                                    "-preset",      "ultrafast",
                                    "-tune",        "zerolatency",
                                    "-profile:v",   "baseline",
                                    "-x264-params", "aud=1:keyint=30:scenecut=0",
                                    "-f",           "h264",
                                    "pipe:1"});
        QByteArray start("\0\0\1", 3);
        for (auto i = bytes.indexOf(start); i >= 0 && i + 3 < bytes.size();) {
            auto next = bytes.indexOf(start, i + 3);
            auto end = next < 0 ? bytes.size() : next;
            if (end > i + 3 && bytes[end - 1] == '\0')
                --end;
            auto nal = QByteArray(1, '\0') + bytes.mid(i, end - i);
            int type = bytes[i + 3] & 31;
            if (type == 9)
                frames.emplaceBack(2, QByteArray());
            if ((type == 7 || type == 8) && frames.size() == 1)
                config += nal;
            if ((type == 1 || type == 5) && !frames.isEmpty()) {
                if (type == 5)
                    frames.last().first = 1;
                frames.last().second += nal;
            }
            i = next;
        }
        if (frames.size() != 300 || config.isEmpty() || frames.first().first != 1)
            qFatal("Expected Annex B video with AUD");
    }
};

class Client : public QObject {
    QWebSocket* ws;
    const Pattern& pattern;
    const QByteArray fingerprint;
    QHash<QString, QByteArray>& approved;
    QString id;
    QByteArray nonce;
    int n = 0;
    bool audio = false, started = false, video = true;
    int picture = 0;
    QTimer timer;
    QElapsedTimer elapsed;
    void send(QJsonObject obj) {
        ws->sendTextMessage(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
    }
    void grant(bool first) {
        if (ws->state() != QAbstractSocket::ConnectedState || started)
            return;
        started = true;
        QJsonObject msg{{"type", "approval"}, {"state", "granted"}};
        if (first) {
            approved[id] = randomHex();
            msg["secret"] = QString::fromLatin1(approved[id]);
        }
        send(msg);
        ws->sendBinaryMessage(packet(0, pattern.config));
        elapsed.start();
        timer.start(0);
    }
    void tick() {
        if (video) {
            auto& f = pattern.frames[picture++ % pattern.frames.size()];
            ws->sendBinaryMessage(packet(f.first, f.second, elapsed.elapsed()));
        }
        if (audio && n % 3 == 0) {
            QByteArray tone(4410 * 4, '\0');
            for (int k = 0; k < 4410; ++k) {
                auto sample = qint16(3000 * std::sin(6.283185307 * 440 * k / 44100));
                qToLittleEndian(sample, tone.data() + k * 4);
                qToLittleEndian(sample, tone.data() + k * 4 + 2);
            }
            ws->sendBinaryMessage(packet(0x11, tone, elapsed.elapsed()));
        }
        ++n;
        timer.start(int(qMax<qint64>(0, n * 1000LL / 30 - elapsed.elapsed())));
    }
    void handle(QString text) {
        const auto obj = QJsonDocument::fromJson(text.toUtf8()).object();
        auto type = obj["type"].toString();
        if (type == "hello" && id.isEmpty()) {
            send({{"type", "info"},
                  {"device", "Mock Pixel"},
                  {"screenWidth", 540},
                  {"screenHeight", 1170},
                  {"audioAvailable", true},
                  {"videoPause", true},
                  {"androidVersion", "15"},
                  {"liveTouch", true}});
            if (obj["probe"].toBool())
                return;
            id = obj["id"].toString();
            if (id.isEmpty())
                return;
            if (approved.contains(id)) {
                nonce = randomHex();
                send({{"type", "challenge"}, {"nonce", QString::fromLatin1(nonce)}});
            } else {
                send({{"type", "approval"}, {"state", "pending"}});
                QTimer::singleShot(1000, this, [this] { grant(true); });
            }
        } else if (type == "auth" && !nonce.isEmpty()) {
            auto expected = QMessageAuthenticationCode::hash(nonce + '|' + fingerprint, approved[id],
                                                             QCryptographicHash::Sha256)
                                .toHex();
            nonce.clear();
            if (expected != obj["mac"].toString().toLatin1())
                ws->close(QWebSocketProtocol::CloseCodePolicyViolated, "Authentication failed");
            else
                grant(false);
        } else if (started) {
            qInfo().noquote() << "<-" << text;
            if (type == "toggle_audio") {
                audio = obj["enabled"].toBool() && !qEnvironmentVariableIsSet("MOCK_REFUSE_AUDIO");
                send({{"type", "audio"}, {"enabled", audio}});
            }
            if (type == "copy")
                send({{"type", "clipboard"}, {"content", "hola desde el móvil"}});
            if (type == "toggle_video") {
                video = obj["enabled"].toBool();
                if (video)
                    picture = 0;
            }
            if (type == "request_keyframe")
                picture = (picture + 29) / 30 * 30;
        }
    }

  public:
    Client(QWebSocket* socket, const Pattern& stream, QByteArray fp, QHash<QString, QByteArray>& known)
        : QObject(socket), ws(socket), pattern(stream), fingerprint(fp), approved(known) {
        connect(socket, &QWebSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QWebSocket::textMessageReceived, this, &Client::handle);
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, this, &Client::tick);
    }
};
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCommandLineParser args;
    args.addHelpOption();
    args.addOption({"port", "Port", "port", "8765"});
    args.addOption({"tls", "Generate a temporary TLS certificate"});
    args.process(app);
    bool tls = args.isSet("tls");
    Pattern pattern;
    QHash<QString, QByteArray> approved;
    QByteArray fp = QByteArray("AB").repeated(32);
    QWebSocketServer server("Mock", tls ? QWebSocketServer::SecureMode : QWebSocketServer::NonSecureMode);
    if (tls) {
        QTemporaryDir temp;
        if (!temp.isValid())
            return 1;
        QFile cert(temp.filePath("cert.pem")), key(temp.filePath("key.pem"));
        run("openssl", {"req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key.fileName(), "-out",
                        cert.fileName(), "-days", "2", "-subj", "/CN=localhost"});
        if (!cert.open(QFile::ReadOnly) || !key.open(QFile::ReadOnly))
            return 1;
        QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
        cfg.setLocalCertificate(QSslCertificate(&cert));
        cfg.setPrivateKey(QSslKey(&key, QSsl::Rsa));
        cfg.setPeerVerifyMode(QSslSocket::VerifyNone);
        server.setSslConfiguration(cfg);
        fp = cfg.localCertificate().digest(QCryptographicHash::Sha256).toHex().toUpper();
        qInfo().noquote() << "fingerprint" << fp;
    }
    QObject::connect(&server, &QWebSocketServer::newConnection, &app,
                     [&] { new Client(server.nextPendingConnection(), pattern, fp, approved); });
    if (!server.listen(QHostAddress::LocalHost, args.value("port").toUShort()))
        qFatal("Cannot listen on port");
    qInfo() << server.serverUrl() << "ready";
    return app.exec();
}

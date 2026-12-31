#pragma once
#include <QJsonObject>
#include <QQueue>
#include <QTimer>
#include <QWebSocket>

namespace rp {
quint16 portNumber(const QString& text);
bool retryClose(int code);
QByteArray answer(const QByteArray& nonce, const QByteArray& fingerprint, const QByteArray& secret);
QUrl endpoint(const QString& host, quint16 port);

class Session : public QObject {
    Q_OBJECT
    friend class ClientTests;

  public:
    explicit Session(QObject* parent = nullptr);
    ~Session() override;
    void start(const QUrl& address);
    void stop();
    bool active() const { return !url.isEmpty(); }
    void send(const QJsonObject& command);
  signals:
    void info(QJsonObject);
    void pending();
    void granted();
    void message(QJsonObject);
    void packet(int type, quint32 timestamp, QByteArray bytes);
    void lost(QString reason, bool retry);

  private:
    void open();
    void dispose();
    void fail(const QString& reason, bool retry = true);
    void write(const QJsonObject& object);
    void text(const QString& json);
    QTimer retry, timeout, keepalive;
    QUrl url;
    QWebSocket* socket = nullptr;
    QString key;
    QByteArray fingerprint;
    int delay = 1000;
    bool allowed = false, waitingPong = false;
};

class Discovery : public QObject {
    Q_OBJECT
  public:
    using Phones = QMap<QString, QString>;
    void scan(quint16 port);
    void cancel();
  signals:
    void done(Phones phones);

  private:
    void next();
    void probe(QString address);
    QObject* batch = nullptr;
    QQueue<QString> pending;
    Phones found;
    quint16 port = 8765;
    int inFlight = 0;
};
} // namespace rp

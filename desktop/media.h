#pragma once
#include <QAudioSink>
#include <QImage>
#include <QMutex>
#include <QQueue>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>
#include <memory>

namespace rp {
class Pacer {
    double lead = 0;
    bool started = false;

  public:
    double hold(quint32 timestamp, double nowMs);
};
class Decoder : public QThread {
    Q_OBJECT
  public:
    ~Decoder() override;
    void feed(int type, quint32 timestamp, QByteArray bytes);
    void stop();
  signals:
    void image(QImage image);
    void needKey();
    void error(QString message);

  private:
    struct Packet {
        int type;
        quint32 timestamp;
        QByteArray data;
    };
    QMutex mutex;
    QWaitCondition ready;
    QQueue<Packet> queue;
    QByteArray config;
    bool stopping = false;
    bool overflow = false;
    void run() override;
};
class Audio : public QObject {
    Q_OBJECT
  public:
    void enable(bool on);
    void feed(QByteArray pcm);
    static void enqueue(QQueue<QByteArray>& queue, QByteArray chunk);
    bool active() const { return device != nullptr; }

  private:
    QQueue<QByteArray> queue;
    std::unique_ptr<QAudioSink> sink;
    QIODevice* device = nullptr;
    QTimer pump;
    void drain();
};
} // namespace rp

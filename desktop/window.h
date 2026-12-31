#pragma once
#include "input.h"
#include "media.h"
#include "session.h"
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace rp {
class Window : public QMainWindow {
    Q_OBJECT
    friend class ClientTests;

  public:
    explicit Window(const QString& host = {}, quint16 port = 8765);
    ~Window() override;
  signals:
    void displayed(QSize size);

  protected:
    void keyPressEvent(QKeyEvent*) override;
    void changeEvent(QEvent*) override;

  private:
    Session session;
    Discovery scanner;
    Audio audio;
    Decoder* decoder = nullptr;
    QStackedWidget pages;
    QWidget setup, viewer;
    QVBoxLayout* results;
    QLineEdit address, portEdit;
    QPushButton scan, connectButton, speaker;
    QLabel status, device, pill, stats;
    Screen screen;
    QTimer fps;
    QElapsedTimer notice;
    QString name;
    QSize resolution;
    int frameCount = 0;
    bool blankLastTick = false;
    bool live = false, control = true, requestedAudio = false, liveTouch = false;
    bool canPauseVideo = false;
    void syncVideo();
    void updateStats();
    void buildSetup();
    void buildViewer();
    void begin(const QString& host);
    void discover();
    void beginStream();
    void reset(const QString& reason, bool retrying);
    void updateInfo(QJsonObject info);
    void receive(QJsonObject obj);
    void showFrame(QImage frame);
    void hint(const QString& text);
    void checkUpdate();
    void fullscreen();
};
} // namespace rp

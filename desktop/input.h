#pragma once
#include <QElapsedTimer>
#include <QJsonObject>
#include <QKeyEvent>
#include <QWidget>
#include <optional>

namespace rp {
QJsonObject keyCommand(const QKeyEvent& event);
QRect fitPicture(QSize viewport, QSize frame);
std::optional<QPointF> phonePoint(QPointF point, QSize viewport, QSize frame);
struct Gesture {
    bool live = false, pressing = false, moved = false, backSent = false;
    QPointF origin, last;
    qint64 start = 0, lastScroll = -1000, lastHorizontal = -1000;
    double horizontal = 0, vertical = 0, travel = 0;
    std::optional<QPointF> finger;
    QJsonObject press(QPointF p, qint64 now);
    QJsonObject move(QPointF p);
    QJsonObject release(std::optional<QPointF> p, qint64 now);
    QList<QJsonObject> scroll(QPointF p, QPoint delta, qint64 now, Qt::ScrollPhase phase = Qt::NoScrollPhase,
                              double drag = 0, int height = 0);
};
class Screen : public QWidget {
    Q_OBJECT
  public:
    Screen();
    Gesture input;
    QImage frame;
    void reset();
  signals:
    void command(QJsonObject);

  protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void focusOutEvent(QFocusEvent*) override;

  private:
    QElapsedTimer clock;
};
} // namespace rp

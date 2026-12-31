#include "input.h"
#include <QPainter>
#include <cmath>
namespace rp {
QJsonObject keyCommand(const QKeyEvent& e) {
    static const QMap<int, QString> actions = {{Qt::Key_Escape, "back"},       {Qt::Key_Home, "home"},
                                               {Qt::Key_F2, "recents"},        {Qt::Key_F5, "notifications"},
                                               {Qt::Key_F6, "quick_settings"}, {Qt::Key_F10, "power"}};
    static const QMap<int, QString> edits = {
        {Qt::Key_A, "select_all"}, {Qt::Key_C, "copy"}, {Qt::Key_X, "cut"}, {Qt::Key_V, "paste"}};
    int k = e.key();
    if (actions.contains(k))
        return e.isAutoRepeat() ? QJsonObject{} : QJsonObject{{"type", "key"}, {"action", actions[k]}};
    if (k == Qt::Key_Backspace || k == Qt::Key_Delete)
        return {{"type", k == Qt::Key_Delete ? "delete" : "backspace"}};
    if (k == Qt::Key_Return || k == Qt::Key_Enter)
        return {{"type", "text"}, {"content", "\n"}};
    if (e.modifiers().testFlag(Qt::ControlModifier) && edits.contains(k))
        return e.isAutoRepeat() ? QJsonObject{} : QJsonObject{{"type", edits[k]}};
    if (!e.text().isEmpty() && e.text()[0].unicode() >= 32)
        return {{"type", "text"}, {"content", e.text()}};
    return {};
}
QRect fitPicture(QSize viewport, QSize frame) {
    if (viewport.isEmpty() || frame.isEmpty())
        return {};
    QSize size = frame.scaled(viewport, Qt::KeepAspectRatio);
    return {(viewport.width() - size.width()) / 2, (viewport.height() - size.height()) / 2, size.width(),
            size.height()};
}
std::optional<QPointF> phonePoint(QPointF p, QSize viewport, QSize frame) {
    auto r = fitPicture(viewport, frame);
    p -= r.topLeft();
    if (p.x() < 0 || p.y() < 0 || p.x() >= r.width() || p.y() >= r.height())
        return {};
    return QPointF(p.x() * frame.width() / r.width(), p.y() * frame.height() / r.height());
}
static QJsonObject touch(const QString& action, QPointF p) {
    return {{"type", "touch"}, {"action", action}, {"x", p.x()}, {"y", p.y()}};
}
QJsonObject Gesture::press(QPointF p, qint64 now) {
    pressing = now - lastScroll >= 400;
    origin = last = p;
    start = now;
    moved = false;
    return live && pressing ? touch("down", p) : QJsonObject{};
}
QJsonObject Gesture::move(QPointF p) {
    if (!pressing)
        return {};
    last = p;
    moved |= qAbs(p.x() - origin.x()) > 10 || qAbs(p.y() - origin.y()) > 10;
    return live ? touch("move", p) : QJsonObject{};
}
QJsonObject Gesture::release(std::optional<QPointF> pos, qint64 now) {
    if (!pressing)
        return {};
    pressing = false;
    auto p = pos.value_or(last);
    if (live)
        return touch("up", p);
    if (now - lastScroll < 400)
        return {};
    int ms = int(now - start);
    if (moved)
        return {{"type", "swipe"}, {"x1", origin.x()}, {"y1", origin.y()},
                {"x2", p.x()},     {"y2", p.y()},      {"duration", qBound(100, ms, 2000)}};
    QJsonObject cmd{{"type", ms >= 500 ? "long_press" : "tap"}, {"x", origin.x()}, {"y", origin.y()}};
    if (ms >= 500)
        cmd["duration"] = ms;
    return cmd;
}
QList<QJsonObject> Gesture::scroll(QPointF p, QPoint d, qint64 now, Qt::ScrollPhase phase, double drag,
                                   int h) {
    auto lift = [this] {
        auto cmd = touch("up", *finger);
        finger.reset();
        travel = 0;
        return cmd;
    };
    bool sideways = qAbs(d.x()) > qAbs(d.y());
    if (phase == Qt::ScrollBegin) {
        horizontal = vertical = 0;
        backSent = false;
    }
    if (live && h && phase != Qt::NoScrollPhase) {
        if (phase == Qt::ScrollBegin || phase == Qt::ScrollEnd) {
            travel = 0;
            if (finger)
                return {lift()};
            if (phase == Qt::ScrollEnd)
                return {};
        } else if (phase == Qt::ScrollMomentum && !sideways) {
            lastScroll = now;
            return {};
        } else if (finger || (!sideways && drag != 0)) {
            lastScroll = now;
            if (!finger) {
                travel += drag;
                if (qAbs(travel) < 48)
                    return {};
                p.setY(qBound(.25 * h, p.y(), .75 * h));
                finger = QPointF(p.x(), qBound(.05 * h, p.y() + travel, .95 * h));
                travel = 0;
                return {touch("down", p), touch("move", *finger)};
            }
            double y = finger->y() + drag;
            if (y < .05 * h || y > .95 * h)
                return {lift()};
            finger->setY(y);
            return {touch("move", *finger)};
        }
    }
    if (sideways) {
        if (now - lastHorizontal > 500) {
            horizontal = 0;
            backSent = false;
        }
        lastScroll = lastHorizontal = now;
        horizontal += d.x();
        if (!backSent && horizontal > 400) {
            backSent = true;
            return {QJsonObject{{"type", "key"}, {"action", "back"}}};
        }
    } else if (d.y()) {
        if (now - lastScroll > 300)
            vertical = 0;
        lastScroll = now;
        vertical += d.y();
        if (qAbs(vertical) >= 60) {
            double step = vertical;
            vertical = 0;
            return {QJsonObject{
                {"type", "scroll"}, {"x", p.x()}, {"y", p.y()}, {"dx", d.x()}, {"dy", -2.5 * step}}};
        }
    }
    return {};
}

Screen::Screen() {
    clock.start();
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(200, 150);
}
void Screen::reset() {
    frame = {};
    input = {};
    update();
}
void Screen::paintEvent(QPaintEvent* event) {
    QPainter paint(this);
    paint.setRenderHint(QPainter::SmoothPixmapTransform);
    if (!frame.isNull()) {
        // RGB32 covers the whole picture. Only clear the surrounding letterbox.
        auto picture = fitPicture(size(), frame.size());
        if (!picture.contains(event->rect())) {
            for (const auto& bar : event->region().subtracted(picture))
                paint.fillRect(bar, Qt::black);
        }
        paint.drawImage(picture, frame);
    } else {
        paint.fillRect(rect(), Qt::black);
        paint.setPen(Qt::lightGray);
        paint.drawText(rect(), Qt::AlignCenter, "Waiting for video…");
    }
}
void Screen::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::RightButton || e->button() == Qt::MiddleButton) {
        emit command({{"type", "key"}, {"action", "back"}});
        return;
    }
    auto p = phonePoint(e->position(), size(), frame.size());
    if (p && e->button() == Qt::LeftButton)
        emit command(input.press(*p, clock.elapsed()));
}
void Screen::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton)
        emit command(input.release(phonePoint(e->position(), size(), frame.size()), clock.elapsed()));
}
void Screen::mouseMoveEvent(QMouseEvent* e) {
    auto p = phonePoint(e->position(), size(), frame.size());
    if (p && input.pressing)
        emit command(input.move(*p));
}
void Screen::wheelEvent(QWheelEvent* e) {
    auto p = phonePoint(e->position(), size(), frame.size());
    if (!p && !(input.finger && e->phase() == Qt::ScrollEnd))
        return;
    double scale = double(frame.height()) / qMax(1, fitPicture(size(), frame.size()).height());
    double drag = e->pixelDelta().y() ? e->pixelDelta().y() : e->angleDelta().y() / 2.;
    for (auto cmd : input.scroll(p.value_or(QPointF()), e->angleDelta(), clock.elapsed(), e->phase(),
                                 drag * scale, frame.height()))
        emit command(cmd);
}
void Screen::focusOutEvent(QFocusEvent* e) {
    if (input.live && (input.pressing || input.finger))
        emit command(touch("cancel", {}));
    input.pressing = false;
    input.finger.reset();
    input.travel = 0;
    QWidget::focusOutEvent(e);
}
} // namespace rp

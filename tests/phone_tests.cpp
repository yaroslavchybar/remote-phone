#include "window.h"
#include <QClipboard>
#include <QMessageAuthenticationCode>
#include <QPainter>
#include <QSettings>
#include <QTemporaryDir>
#include <QVersionNumber>
#include <QtTest>

namespace rp {
class ClientTests : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
  private slots:
    void initTestCase() {
        QVERIFY(temp.isValid());
        QCoreApplication::setOrganizationName("RemotePhoneTests");
        QCoreApplication::setApplicationName("Client");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        QSettings().setValue("auto_scan", false);
        QSettings().setValue("check_updates", false);
    }
    void gestures() {
        Gesture g;
        QVERIFY(g.press({10, 15}, 0).isEmpty());
        QCOMPARE(g.release({}, 10)["type"].toString(), "tap");
        g.press({10, 15}, 100);
        QCOMPARE(g.release({}, 600)["type"].toString(), "long_press");
        g.press({10, 15}, 700);
        g.move({150, 40});
        auto swipe = g.release({}, 800);
        QCOMPARE(swipe["type"].toString(), "swipe");
        QCOMPARE(swipe["x2"].toInt(), 150);
        g.live = true;
        QCOMPARE(g.press({10, 15}, 900)["action"].toString(), "down");
        QCOMPARE(g.move({60, 30})["action"].toString(), "move");
        auto up = g.release({}, 920);
        QCOMPARE(up["action"].toString(), "up");
        QCOMPARE(up["x"].toInt(), 60);
        QCOMPARE(g.scroll({}, QPoint(0, 120), 1000).first()["dy"].toInt(), -300);
        QVERIFY(g.press({}, 1100).isEmpty());
        QVERIFY(g.move({10, 40}).isEmpty());
        QVERIFY(g.release({}, 1200).isEmpty());
    }
    void wheel() {
        Gesture g;
        int count = 0;
        for (int i = 0; i < 20; ++i)
            count += int(g.scroll({}, QPoint(60, 0), i * 10).size());
        QCOMPARE(count, 1);
        g.scroll({}, QPoint(), 205, Qt::ScrollBegin);
        QCOMPARE(g.scroll({}, QPoint(420, 0), 210).first()["action"].toString(), "back");
        QVERIFY(g.scroll({}, QPoint(0, 30), 225).isEmpty());
        QCOMPARE(g.scroll({}, QPoint(0, 30), 240).first()["dy"].toInt(), -150);
    }
    void trackpad() {
        Gesture g;
        g.live = true;
        auto scroll = [&](int drag, Qt::ScrollPhase phase = Qt::ScrollUpdate) {
            return g.scroll({500, 1200}, QPoint(0, 8), 10, phase, drag, 2400);
        };
        QVERIFY(scroll(20).isEmpty());
        QVERIFY(scroll(0, Qt::ScrollEnd).isEmpty());
        QVERIFY(scroll(30).isEmpty());
        auto first = scroll(30);
        QCOMPARE(first.size(), 2);
        QCOMPARE(first.first()["action"].toString(), "down");
        QCOMPARE(first.last()["y"].toInt(), 1260);
        QCOMPARE(scroll(-80).first()["y"].toInt(), 1180);
        QCOMPARE(scroll(0, Qt::ScrollEnd).first()["action"].toString(), "up");
        QVERIFY(scroll(20, Qt::ScrollMomentum).isEmpty());
        QCOMPARE(scroll(100).size(), 2);
        QCOMPARE(scroll(1200).first()["action"].toString(), "up");
    }
    void keys() {
        auto key = [](int k, QString s = {}, Qt::KeyboardModifiers m = {}) {
            return keyCommand(QKeyEvent(QEvent::KeyPress, k, m, s));
        };
        QCOMPARE(key(Qt::Key_Escape)["action"].toString(), "back");
        QCOMPARE(key(Qt::Key_Return)["content"].toString(), "\n");
        QCOMPARE(key(Qt::Key_V, {}, Qt::ControlModifier)["type"].toString(), "paste");
        QCOMPARE(key(Qt::Key_A, "ñ")["content"].toString(), "ñ");
        QCOMPARE(key(Qt::Key_Delete)["type"].toString(), "delete");
        QVERIFY(key(Qt::Key_F11).isEmpty());
        QVERIFY(keyCommand(QKeyEvent(QEvent::KeyPress, Qt::Key_F10, Qt::NoModifier, "", true)).isEmpty());
    }
    void picture() {
        for (auto sz : {QSize(720, 1440), QSize(1440, 720)}) {
            auto center = phonePoint({300, 300}, {600, 600}, sz);
            QVERIFY(center.has_value());
            QCOMPARE(center->x(), sz.width() / 2.);
            QCOMPARE(center->y(), sz.height() / 2.);
            QVERIFY(!phonePoint({0, 0}, {600, 600}, sz));
        }
        QVERIFY(!phonePoint({10, 10}, {100, 100}, {}));
        QVERIFY(!phonePoint({450, 200}, {600, 600}, {720, 1440}));
    }
    void pacing() {
        Pacer p;
        QCOMPARE(p.hold(0, 1000), 8.);
        for (int i = 1; i <= 30; ++i) {
            double delta = i % 3 * 5;
            double hold = p.hold(i * 33, 1000 + i * 33 + delta);
            QVERIFY(qAbs(hold - qMax(0., 8. - delta)) < 1);
        }
        QCOMPARE(p.hold(1023, 2200), 0.);
        QCOMPARE(p.hold(1, 50000), 8.);
    }
    void screenPainting() {
        Screen screen;
        screen.resize(300, 300);
        QImage result(screen.size(), QImage::Format_RGB32);
        for (auto size : {QSize(100, 200), QSize(200, 100), QSize(300, 300)}) {
            screen.frame = QImage(size, QImage::Format_RGB32);
            screen.frame.fill(Qt::red);
            result.fill(Qt::green);
            screen.render(&result);
            QCOMPARE(result.pixelColor(150, 150), QColor(Qt::red));
            QCOMPARE(result.pixelColor(5, 150), QColor(size.width() < size.height() ? Qt::black : Qt::red));
            QCOMPARE(result.pixelColor(150, 5), QColor(size.width() > size.height() ? Qt::black : Qt::red));
        }
    }
    void latestImage() {
        Decoder d;
        QSignalSpy images(&d, &Decoder::imageReady);
        for (int i = 1; i <= 100; ++i)
            d.publish(QImage(i, i, QImage::Format_RGB32));
        QCOMPARE(images.size(), 1);
        QCOMPARE(d.takeImage().size(), QSize(100, 100));
        QVERIFY(d.takeImage().isNull());
        d.publish(QImage(20, 20, QImage::Format_RGB32));
        QCOMPARE(images.size(), 2);
        d.stop();
        QVERIFY(d.takeImage().isNull());
    }
    void backlog() {
        QQueue<QByteArray> q;
        for (int i = 0; i < 5; i++)
            Audio::enqueue(q, QByteArray::number(i));
        QCOMPARE(q.size(), 1);
        QCOMPARE(q.first(), "4");
        Decoder d;
        QSignalSpy ask(&d, &Decoder::needKey);
        for (int i = 0; i < 40; i++)
            d.feed(2, i, "x");
        d.start();
        QTRY_COMPARE(ask.size(), 1);
        d.stop();
        for (int i = 0; i < 5; i++)
            d.feed(2, i, "x");
        d.start();
        QTest::qWait(50);
        d.stop();
        QCOMPARE(ask.size(), 1);
    }
    void protocol() {
        QVERIFY(!retryClose(1000));
        QVERIFY(!retryClose(1001));
        QVERIFY(!retryClose(1008));
        QVERIFY(retryClose(1006));
        QCOMPARE(portNumber("87x5"), 8765);
        QCOMPARE(portNumber("99999"), 8765);
        QCOMPARE(portNumber("0"), 8765);
        QCOMPARE(endpoint(" 192.168.0.2 ", 8765).toString(), "wss://192.168.0.2:8765");
        QCOMPARE(
            answer("challenge", "CERT", "secret"),
            QMessageAuthenticationCode::hash("challenge|CERT", "secret", QCryptographicHash::Sha256).toHex());
        Session s;
        QSignalSpy pending(&s, &Session::pending), granted(&s, &Session::granted),
            events(&s, &Session::message);
        s.key = "phones/TEST/";
        s.text(R"({"type":"clipboard","content":"ignored"})");
        QCOMPARE(events.count(), 0);
        s.text(R"({"type":"approval","state":"pending"})");
        QCOMPARE(pending.count(), 1);
        s.text(R"({"type":"approval","state":"granted","secret":"token"})");
        QCOMPARE(granted.count(), 1);
        QCOMPARE(QSettings().value(s.key + "secret").toString(), "token");
        s.text(R"({"type":"control","enabled":"true"})");
        QCOMPARE(events.count(), 1);
        QVERIFY(!events.first().first().toJsonObject()["enabled"].toBool());
        s.stop();
        QVERIFY(!s.active());
    }
    void windowFlow() {
        QSettings().setValue("last_ip", "192.168.1.1");
        Window w;
        QCOMPARE(w.address.text(), "192.168.1.1");
        QCOMPARE(w.pages.currentWidget(), &w.setup);
        w.updateInfo({{"device", "<b>Phone</b>"}, {"screenWidth", "invalid"}, {"liveTouch", true}});
        QCOMPARE(w.device.textFormat(), Qt::PlainText);
        w.beginStream();
        QCOMPARE(w.pages.currentWidget(), &w.viewer);
        QVERIFY(w.screen.input.live);
        w.receive({{"type", "control"}, {"enabled", false}});
        QCOMPARE(w.pill.text(), "Control off");
        w.hint("text");
        QCOMPARE(w.stats.text(), "Remote control is off on the phone");
        w.receive({{"type", "control"}, {"enabled", true}});
        QVERIFY(w.control);
        w.requestedAudio = true;
        w.receive({{"type", "audio"}, {"enabled", false}});
        QVERIFY(w.stats.text().contains("Allow audio"));
        w.reset("offline", true);
        QVERIFY(w.status.text().contains("Reconnecting"));
        QVERIFY(!w.requestedAudio);
        QVERIFY(!w.live);
        QVERIFY(!w.screen.input.live);
        QVERIFY(!w.speaker.isChecked());
        w.reset("Disconnected on the phone", false);
        QCOMPARE(w.pages.currentWidget(), &w.setup);
        QCOMPARE(w.status.text(), "Disconnected on the phone");
        QVERIFY(QVersionNumber::fromString("2.10.0") > QVersionNumber::fromString("2.9.1"));
    }
    void blackAppHint() {
        Window w;
        w.beginStream();
        QImage picture(480, 960, QImage::Format_RGB32);
        picture.fill(Qt::black);
        w.showFrame(picture);
        w.updateStats();
        w.updateStats();
        QVERIFY(w.stats.text().contains("fps"));
        QPainter painter(&picture);
        painter.fillRect(30, 5, 50, 16, Qt::white);
        painter.fillRect(0, 850, 480, 60, Qt::darkGray);
        painter.end();
        w.showFrame(picture);
        w.updateStats();
        QVERIFY(w.stats.text().contains("fps"));
        w.updateStats();
        QVERIFY(w.stats.text().contains("may block sharing"));
        picture.fill(Qt::darkGray);
        w.showFrame(picture);
        w.updateStats();
        QVERIFY(w.stats.text().contains("fps"));
        w.reset("Done", false);
    }
    void loopback() {
        const auto port = qEnvironmentVariableIntValue("REMOTE_PHONE_TEST_PORT");
        if (!port)
            QSKIP("Start the TLS mock and set REMOTE_PHONE_TEST_PORT to test the full protocol");
        for (int connection = 0; connection < 2; ++connection) {
            Window w("127.0.0.1", quint16(port));
            QSignalSpy video(&w, &Window::displayed);
            QSignalSpy approval(&w.session, &Session::pending);
            QTRY_VERIFY_WITH_TIMEOUT(!video.isEmpty(), 12000);
            QCOMPARE(video.first().first().toSize(), QSize(540, 1170));
            QCOMPARE(approval.count(), connection == 0 ? 1 : 0);
            QVERIFY(w.live && w.control && w.screen.input.live);
            QVERIFY(!w.screen.frame.isNull());
            QVERIFY(w.canPauseVideo);
            QSignalSpy packets(&w.session, &Session::packet);
            QTRY_VERIFY(packets.size() >= 5);
            w.setWindowState(Qt::WindowMinimized);
            QVERIFY(!w.fps.isActive());
            QTest::qWait(200);
            packets.clear();
            QTest::qWait(250);
            QVERIFY(packets.isEmpty());
            w.setWindowState(Qt::WindowNoState);
            QVERIFY(w.fps.isActive());
            QTRY_VERIFY(packets.size() >= 5 && w.frameCount >= 3);
            QCOMPARE(packets.first().first().toInt(), 1);
            w.session.stop();
        }
    }
    void retry() {
        Session s;
        QSignalSpy disconnected(&s, &Session::lost);
        s.start(endpoint("127.0.0.1", 1));
        QTRY_VERIFY_WITH_TIMEOUT(!disconnected.isEmpty(), 5000);
        QVERIFY(disconnected.first()[1].toBool());
        QVERIFY(s.active());
        s.stop();
        QVERIFY(!s.retry.isActive());
        QVERIFY(!s.timeout.isActive());
    }
};
} // namespace rp
QTEST_MAIN(rp::ClientTests)
#include "phone_tests.moc"

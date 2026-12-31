#include "window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QTextStream>
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("RemotePhone");
    app.setOrganizationName("RemotePhone");
    app.setApplicationVersion(PHONE_VERSION);
    app.setWindowIcon(QIcon(":/icon-256.png"));
    app.setStyle("Fusion");
    QCommandLineParser args;
    args.addHelpOption();
    args.addVersionOption();
    args.addOption({"connect", "Connect directly to this phone", "host"});
    args.addOption({"port", "Phone port", "port", "8765"});
    args.addOption({"verify", "Exit successfully after the first decoded video frame"});
    args.addOption({"verbose", "Print video dimensions on stream changes"});
    args.process(app);
    rp::Window w(args.value("connect"), rp::portNumber(args.value("port")));
    QObject::connect(&w, &rp::Window::displayed, &app, [&](QSize size) {
        if (args.isSet("verbose") || args.isSet("verify"))
            QTextStream(stdout) << "Video " << size.width() << "x" << size.height() << Qt::endl;
        if (args.isSet("verify"))
            QTimer::singleShot(50, &app, &QCoreApplication::quit);
    });
    if (args.isSet("verify"))
        QTimer::singleShot(25000, &app, [] { QCoreApplication::exit(2); });
    else
        w.show();
    return app.exec();
}

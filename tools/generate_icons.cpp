// Run from the repository root. The icon and wordmark outlines are the source artwork.
#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

static QByteArray read(QString path) {
    QFile file(path);
    if (!file.open(QFile::ReadOnly))
        qFatal("Missing source artwork: %s", qPrintable(path));
    return file.readAll();
}
static void save(QString path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (!f.open(QFile::WriteOnly) || f.write(data) != data.size())
        qFatal("Cannot write %s", qPrintable(path));
}
static QByteArray png(const QImage& img) {
    QByteArray result;
    QBuffer buffer(&result);
    buffer.open(QIODevice::WriteOnly);
    if (!img.save(&buffer, "PNG"))
        qFatal("PNG encoder failed");
    return result;
}
static QImage render(QByteArray svg, int w, int h) {
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QSvgRenderer renderer(svg);
    if (!renderer.isValid())
        qFatal("Invalid SVG");
    renderer.render(&p, QRectF(0, 0, w, h));
    return image;
}
static QByteArray vectorXml(QByteArray svg, bool background) {
    QByteArray output;
    QXmlStreamWriter out(&output);
    out.setAutoFormatting(true);
    out.writeStartDocument();
    out.writeStartElement("vector");
    out.writeNamespace("http://schemas.android.com/apk/res/android", "android");
    for (auto dimension : {"Width", "Height"}) {
        out.writeAttribute(QString("android:") + QString(dimension).toLower(), "108dp");
        out.writeAttribute(QString("android:viewport") + dimension, "512");
    }
    if (background) {
        out.writeEmptyElement("path");
        out.writeAttribute("android:fillColor", "#16162B");
        out.writeAttribute("android:pathData", "M0 0H512V512H0Z");
    } else {
        out.writeStartElement("group");
        for (auto axis : {"X", "Y"}) {
            out.writeAttribute(QString("android:pivot") + axis, "256");
            out.writeAttribute(QString("android:scale") + axis, QString::number(.82 / 1.18));
        }
        QXmlStreamReader xml(svg);
        int index = 0;
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement() || xml.name() != u"path" || ++index == 1)
                continue;
            auto a = xml.attributes();
            out.writeEmptyElement("path");
            out.writeAttribute("android:pathData", a.value("d").toString());
            if (a.hasAttribute("stroke")) {
                out.writeAttribute("android:strokeColor", a.value("stroke").toString());
                out.writeAttribute("android:strokeWidth", a.value("stroke-width").toString());
                out.writeAttribute("android:strokeLineCap", "round");
            } else
                out.writeAttribute("android:fillColor", a.value("fill").toString());
        }
        out.writeEndElement();
    }
    out.writeEndElement();
    out.writeEndDocument();
    return output;
}
int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    QString dest = "remotephone/assets/", res = "android/app/src/main/res/";
    auto icon = read(dest + "icon.svg"), word = read("assets/wordmark.svg");
    if (argc > 1) {
        if (!QDir().mkpath(argv[1]) || !QDir::setCurrent(argv[1]))
            return 1;
    }
    save(dest + "icon.svg", icon);
    for (int side : {64, 128, 256, 512})
        save(dest + QString("icon-%1.png").arg(side), png(render(icon, side, side)));
    QByteArray ico, images;
    QDataStream out(&ico, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out << quint16(0) << quint16(1) << quint16(7);
    for (int side : {16, 24, 32, 48, 64, 128, 256}) {
        auto glyph = icon;
        if (side <= 32) {
            int i = glyph.indexOf("<path fill=\"#6B7280\"");
            if (i >= 0)
                glyph.remove(i, glyph.indexOf("/>", i) + 2 - i);
        }
        auto data = png(render(glyph, side, side));
        out << quint8(side) << quint8(side) << quint16(0) << quint16(1) << quint16(32) << quint32(data.size())
            << quint32(118 + images.size());
        images += data;
    }
    save(dest + "icon.ico", ico + images);
    QByteArray icns;
    for (auto pair :
         QList<QPair<int, QByteArray>>{{128, "ic07"}, {256, "ic08"}, {512, "ic09"}, {1024, "ic10"}}) {
        auto data = png(render(icon, pair.first, pair.first));
        icns += pair.second;
        QDataStream(&icns, QIODevice::Append) << quint32(8 + data.size());
        icns += data;
    }
    QByteArray header = "icns";
    QDataStream(&header, QIODevice::Append) << quint32(8 + icns.size());
    save(dest + "icon.icns", header + icns);
    save(res + "drawable/ic_launcher_background.xml", vectorXml(icon, true));
    save(res + "drawable/ic_launcher_foreground.xml", vectorXml(icon, false));
    auto paths = icon.mid(icon.indexOf("<path"));
    paths.truncate(paths.indexOf("</svg>"));
    auto mark = paths.mid(paths.indexOf("/>") + 2);
    auto shape = [&](QByteArray bg, double scale) {
        auto s = QByteArray::number(scale / 1.18);
        return QByteArray("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 512 512\">") + bg +
               "<g transform=\"translate(256 256) scale(" + s + ") translate(-256 -256)\">" + mark +
               "</g></svg>";
    };
    auto square = png(render(shape("<rect width=\"512\" height=\"512\" fill=\"#16162B\"/>", 1), 512, 512));
    save("android/app/src/main/ic_launcher-playstore.png", square);
    save("fastlane/metadata/android/en-US/images/icon.png", square);
    for (auto pair : QList<QPair<QString, int>>{
             {"mdpi", 48}, {"hdpi", 72}, {"xhdpi", 96}, {"xxhdpi", 144}, {"xxxhdpi", 192}}) {
        auto prefix = res + "mipmap-" + pair.first + "/ic_launcher";
        save(prefix + ".png",
             png(render(shape(paths.left(paths.indexOf("/>") + 2), 1.12), pair.second, pair.second)));
        save(prefix + "_round.png",
             png(render(shape("<circle cx=\"256\" cy=\"256\" r=\"256\" fill=\"#16162B\"/>", 1.12),
                        pair.second, pair.second)));
    }
    auto letters = word.mid(word.indexOf("<g "));
    letters.truncate(letters.indexOf("</svg>"));
    QByteArray logo =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 698 128\"><g transform=\"scale(.25)\">" +
        paths + "</g><g transform=\"translate(162 94.01) scale(.839)\">" +
        letters.replace("currentColor", "#FFFFFF") + "</g></svg>";
    save("assets/logo.svg", logo);
    QImage dark = render(logo, 1396, 256);
    save("assets/logo-dark.png", png(dark));
    save("assets/logo-light.png",
         png(render(logo.replace("<g fill=\"#FFFFFF\"", "<g fill=\"#1A1A2E\""), 1396, 256)));
    QImage badge(1620, 432, QImage::Format_ARGB32);
    badge.fill(Qt::transparent);
    QPainter p(&badge);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#0D0D0F"));
    p.drawRoundedRect(badge.rect(), 56, 56);
    p.drawImage(112, 88, dark);
    p.end();
    save("assets/logo-badge.png", png(badge));
    QImage social(1280, 640, QImage::Format_RGB32);
    social.fill(QColor("#0D0D0F"));
    p.begin(&social);
    p.drawImage(QRect(182, 216, 916, 168), dark);
    p.setPen(QColor("#9CA3AF"));
    QFont f;
    f.setPixelSize(30);
    p.setFont(f);
    p.drawText(QRect(0, 408, 1280, 70), Qt::AlignCenter, "Mirror and control your Android phone over WiFi");
    p.fillRect(0, 634, 1280, 6, QColor("#7C3AED"));
    p.end();
    save("assets/social-preview.png", png(social));
}

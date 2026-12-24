// SPDX-License-Identifier: GPL-3.0-or-later
#include "decoder.h"
#include "viewer.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <QScreen>
#include <QTranslator>

using namespace Qt::StringLiterals;

class Icons : public QQuickImageProvider
{
public:
    Icons()
        : QQuickImageProvider(Pixmap)
    {
    }
    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &wanted) override
    {
        const QSize side = wanted.isValid() ? wanted : QSize(32, 32);
        const QIcon other = QIcon::fromTheme(u"application-x-executable"_s);
        const QPixmap pixmap = (id.startsWith(u'/') ? QIcon(id) : QIcon::fromTheme(id, other)).pixmap(side, 1);
        *size = pixmap.size();
        return pixmap;
    }
};

int main(int argc, char *argv[])
{
    if (argc == 2 && !qstrcmp(argv[1], "--decoder"))
        return Decoder::run(argc, argv);

    QApplication app(argc, argv); // the file dialog of KDE is only for programs with widgets
    app.setOrganizationName(u"vitro-images"_s);
    app.setApplicationName(u"vitro-images"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setApplicationDisplayName(u"Vitro Images"_s);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(u":/icon.svg"_s)));

    QTranslator translator;
    if (translator.load(QLocale(), u"vitro-images"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(u"file"_s, QCoreApplication::translate("main", "The image or folder to open"), u"[file]"_s);
    const QCommandLineOption slides(u"slideshow"_s, QCoreApplication::translate("main", "Start with the slideshow"));
    parser.addOption(slides);
    parser.process(app);

    Viewer viewer;
    QSize box;
    for (const QScreen *screen : app.screens())
        box = box.expandedTo((QSizeF(screen->size()) * screen->devicePixelRatio()).toSize());
    viewer.setBox(box);
    // while the window is being made, the image is being read
    const QStringList files = parser.positionalArguments();
    if (files.isEmpty())
        viewer.pool()->warm();
    else if (const QUrl url = QUrl::fromUserInput(files.first(), QDir::currentPath(), QUrl::AssumeLocalFile); url.isLocalFile())
        viewer.openPath(url.toLocalFile());

    QQmlApplicationEngine engine;
    engine.addImageProvider(u"icon"_s, new Icons);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{u"viewer"_s, QVariant::fromValue(&viewer)}, {u"slides"_s, parser.isSet(slides)}});
    engine.loadFromModule("VitroImages", "Main");
    return engine.rootObjects().isEmpty() ? 1 : app.exec();
}

// SPDX-License-Identifier: GPL-3.0-or-later
#include "confine.h"
#include "queue.h"
#include "stage.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
#include <QTranslator>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;

// There is one window. A second start, by the menu of Dolphin or by Dynamic Island, gives it the files.
class Door : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroConvert")

public:
    using QObject::QObject;

public Q_SLOTS:
    Q_SCRIPTABLE void Open(const QStringList &paths) { Q_EMIT asked(paths); }

Q_SIGNALS:
    void asked(const QStringList &paths);
};

int main(int argc, char *argv[])
{
    if (argc > 1 && !qstrcmp(argv[1], "--confined"))
        return Confine::run(argc, argv);

    QApplication app(argc, argv); // the file dialog of KDE is only for programs with widgets
    app.setOrganizationName(u"vitro-convert"_s);
    app.setApplicationName(u"vitro-convert"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setApplicationDisplayName(u"Vitro Convert"_s);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(u":/icon.svg"_s)));
    app.setQuitOnLastWindowClosed(false); // it may go on without its window

    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-convert_en.qm"_s)) // "1 file", "2 files"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-convert"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(u"files"_s, QCoreApplication::translate("main", "The files to convert, or folders with them."), u"[files...]"_s);
    parser.process(app);
    QStringList files;
    for (const QString &given : parser.positionalArguments()) {
        const QUrl url = given.startsWith("file:"_L1) ? QUrl(given) : QUrl();
        files.append(QDir::cleanPath(QDir::current().absoluteFilePath(url.isLocalFile() ? url.toLocalFile() : given)));
    }

    Door door;
    const QString name = QStringLiteral(APP_ID);
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(u"/Window"_s, &door, QDBusConnection::ExportScriptableContents);
    if (bus.isConnected() && !bus.registerService(name)) {
        bus.call(QDBusMessage::createMethodCall(name, u"/Window"_s, name, u"Open"_s) << files);
        return 0;
    }

    Stage::ledger = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + u"/vitro-convert/unfinished"_s;
    const QFuture<void> sweep = QtConcurrent::run(&Stage::sweep); // what a crash left
    Queue queue;
    queue.add(files);
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &queue, [&queue](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive)
            queue.lookAgain(); // a program may have been installed meanwhile
    });
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{u"queue"_s, QVariant::fromValue(&queue)}});
    engine.loadFromModule("VitroConvert", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    QObject::connect(&door, &Door::asked, &queue, [&](const QStringList &paths) {
        queue.add(paths);
        QMetaObject::invokeMethod(engine.rootObjects().constFirst(), "come");
    });
    return app.exec();
}

#include "main.moc"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include "analyzer.h"
#include "views.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("SoundScope"));
    QGuiApplication::setOrganizationName(QStringLiteral("SoundScope"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));


    qmlRegisterType<SpectrumView>("SoundScope", 1, 0, "SpectrumView");
    qmlRegisterType<SpectrogramView>("SoundScope", 1, 0, "SpectrogramView");
    qmlRegisterType<EchoView>("SoundScope", 1, 0, "EchoView");
    qmlRegisterUncreatableType<Analyzer>("SoundScope", 1, 0, "Analyzer", QStringLiteral("use the 'analyzer' context property"));

    Analyzer analyzer;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("analyzer"), &analyzer);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    // Self-test used for CI / headless checks: SOUNDSCOPE_SELFTEST=/path/shot.png
    const QString shot = qEnvironmentVariable("SOUNDSCOPE_SELFTEST");
    if (!shot.isEmpty()) {
        analyzer.start(analyzer.defaultInput(), analyzer.defaultOutput());
        analyzer.setTone(true, 15000);
        QTimer::singleShot(1500, &analyzer, [&] { analyzer.ping(2000, 20000, 20, 6); });
        QTimer::singleShot(4000, &app, [&] {
            auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            if (w) w->grabWindow().save(shot);
            qInfo("status: %s", qPrintable(analyzer.status()));
            qInfo("peak: %s", qPrintable(analyzer.peakText()));
            qInfo("ping: %s", qPrintable(analyzer.pingText()));
            app.quit();
        });
    }
    return app.exec();
}

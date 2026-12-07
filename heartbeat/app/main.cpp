#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include "heart_bridge.h"
#include "heart_views.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("HeartScope"));
    QGuiApplication::setOrganizationName(QStringLiteral("SoundScope"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    qmlRegisterType<PulseView>("HeartScope", 1, 0, "PulseView");
    qmlRegisterType<HeartSpectrumView>("HeartScope", 1, 0, "HeartSpectrumView");
    qmlRegisterType<TrendView>("HeartScope", 1, 0, "TrendView");
    qmlRegisterUncreatableType<Heart>("HeartScope", 1, 0, "Heart", QStringLiteral("use the 'heart' context property"));

    Heart heart;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("heart"), &heart);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    // Headless check: HEARTSCOPE_SELFTEST=/path/shot.png runs 40 s of a simulated patient and saves a screenshot.
    const QString shot = qEnvironmentVariable("HEARTSCOPE_SELFTEST");
    if (!shot.isEmpty()) {
        heart.setProperty("simulate", true);
        heart.start(-1, -1);
        heart.fastForward(40);
        QTimer::singleShot(1500, &app, [&] {
            auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            if (w) w->grabWindow().save(shot);
            qInfo("status: %s", qPrintable(heart.status()));
            qInfo("quality=%d bpm=%.1f snr=%.1f dB regularity=%.2f", heart.quality(), heart.bpm(), heart.snr(), heart.regularity());
            qInfo("%s", qPrintable(heart.details()));
            app.quit();
        });
    }
    return app.exec();
}

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include "doppler_bridge.h"
#include "doppler_views.h"

// The same program builds two apps: DopplerScope (full, qml/Main.qml) and DopplerScope Simple (qml/Simple.qml).
#ifndef DOPPLER_QML
#define DOPPLER_QML "qrc:/qml/Main.qml"
#endif

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("DopplerScope"));
    QGuiApplication::setOrganizationName(QStringLiteral("SoundScope"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    qmlRegisterType<WaterfallView>("DopplerScope", 1, 0, "WaterfallView");
    qmlRegisterType<DopSpectrumView>("DopplerScope", 1, 0, "DopSpectrumView");
    qmlRegisterType<SpeedTraceView>("DopplerScope", 1, 0, "SpeedTraceView");
    qmlRegisterUncreatableType<Doppler>("DopplerScope", 1, 0, "Doppler", QStringLiteral("use 'doppler'"));

    Doppler doppler;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("doppler"), &doppler);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral(DOPPLER_QML)));
    if (engine.rootObjects().isEmpty()) return 1;

    // Headless check: SCOPE_SELFTEST=/path/shot.png runs 20 s of the simulated walk and saves a screenshot.
    const QString shot = qEnvironmentVariable("SCOPE_SELFTEST");
    if (!shot.isEmpty()) {
        doppler.setProperty("simulate", true);
        doppler.start(-1, -1);
        doppler.fastForward(qEnvironmentVariableIntValue("SCOPE_SECONDS") > 0 ? qEnvironmentVariableIntValue("SCOPE_SECONDS") : 20);
        QTimer::singleShot(1500, &app, [&] {
            auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            if (w) w->grabWindow().save(shot);
            qInfo("status: %s", qPrintable(doppler.status()));
            qInfo("motion=%d speed=%.2f m/s snr=%.1f dB updates-with-motion=%d", doppler.motion(), doppler.speed(), doppler.snr(),
                  doppler.motionCount());
            app.quit();
        });
    }
    return app.exec();
}

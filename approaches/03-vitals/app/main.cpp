#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include "vitals_bridge.h"
#include "vitals_views.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("VitalScope"));
    QGuiApplication::setOrganizationName(QStringLiteral("SoundScope"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    qmlRegisterType<TraceView>("VitalScope", 1, 0, "TraceView");
    qmlRegisterType<RateSpectrumView>("VitalScope", 1, 0, "RateSpectrumView");
    qmlRegisterType<IqView>("VitalScope", 1, 0, "IqView");
    qmlRegisterUncreatableType<Vitals>("VitalScope", 1, 0, "Vitals", QStringLiteral("use the 'vitals' context property"));

    Vitals vitals;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("vitals"), &vitals);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    // Headless check: VITALSCOPE_SELFTEST=/path/shot.png runs 40 s of simulated breathing and saves a screenshot.
    const QString shot = qEnvironmentVariable("VITALSCOPE_SELFTEST");
    if (!shot.isEmpty()) {
        vitals.setProperty("simulate", true);
        vitals.start(-1, -1);
        vitals.fastForward(40);
        QTimer::singleShot(1500, &app, [&] {
            auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            if (w) w->grabWindow().save(shot);
            qInfo("status: %s", qPrintable(vitals.status()));
            qInfo("breathing=%d rate=%.2f/min snr=%.1f dB heart=%.1f/min (%.1f dB)", vitals.breathing(), vitals.breathRate(),
                  vitals.breathSnr(), vitals.heartRate(), vitals.heartSnr());
            qInfo("%s", qPrintable(vitals.details()));
            app.quit();
        });
    }
    return app.exec();
}

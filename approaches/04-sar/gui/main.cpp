#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include "sar_bridge.h"
#include "sar_views.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("SARScope"));
    QGuiApplication::setOrganizationName(QStringLiteral("SoundScope"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    qmlRegisterType<SarImageView>("SARScope", 1, 0, "SarImageView");
    qmlRegisterType<BScanView>("SARScope", 1, 0, "BScanView");
    qmlRegisterType<ProfileView>("SARScope", 1, 0, "ProfileView");
    qmlRegisterUncreatableType<Sar>("SARScope", 1, 0, "Sar", QStringLiteral("use 'sar'"));

    Sar sar;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("sar"), &sar);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    // Headless check: SCOPE_SELFTEST=/path/shot.png runs the simulated scan and saves a screenshot.
    const QString shot = qEnvironmentVariable("SCOPE_SELFTEST");
    if (!shot.isEmpty()) {
        sar.runSimScan();
        auto *poll = new QTimer(&app);
        QObject::connect(poll, &QTimer::timeout, &app, [&, poll] {
            if (sar.busy()) return;
            poll->stop();
            QTimer::singleShot(500, &app, [&] {
                auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
                if (w) w->grabWindow().save(shot);
                qInfo("status: %s", qPrintable(sar.status()));
                qInfo("positions=%d brightest x=%.3f y=%.3f (true targets 0.25,1.40 and 0.75,2.00)", sar.positionsDone(), sar.peakX(), sar.peakY());
                app.quit();
            });
        });
        poll->start(100);
    }
    return app.exec();
}

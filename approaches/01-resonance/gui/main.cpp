#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include "res_bridge.h"
#include "res_views.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("ResonanceScope"));
    QGuiApplication::setOrganizationName(QStringLiteral("SoundScope"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    qmlRegisterType<ResponseView>("ResonanceScope", 1, 0, "ResponseView");
    qmlRegisterType<ChangeView>("ResonanceScope", 1, 0, "ChangeView");
    qmlRegisterType<ScoreHistoryView>("ResonanceScope", 1, 0, "ScoreHistoryView");
    qmlRegisterUncreatableType<Resonance>("ResonanceScope", 1, 0, "Resonance", QStringLiteral("use 'res'"));

    Resonance res;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("res"), &res);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    // Headless check: SCOPE_SELFTEST=/path/shot.png: 40 s empty (calibration), 25 s empty, 40 s with a person, 15 s empty.
    const QString shot = qEnvironmentVariable("SCOPE_SELFTEST");
    if (!shot.isEmpty()) {
        res.setProperty("simulate", true);
        res.start(-1, -1);
        res.fastForward(40); res.fastForward(25);
        res.setSimPerson(true); res.fastForward(40);
        res.setSimPerson(false); res.fastForward(15);
        int tp = 0, fp = 0, fn = 0, tn = 0;
        for (const auto &h : res.hist) (h.truth ? (h.present ? tp : fn) : (h.present ? fp : tn))++;
        QTimer::singleShot(1500, &app, [&, tp, fp, fn, tn] {
            auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            if (w) w->grabWindow().save(shot);
            qInfo("status: %s", qPrintable(res.status()));
            qInfo("person in: detected %d, missed %d | empty: false alarm %d, quiet %d", tp, fn, fp, tn);
            app.quit();
        });
    }
    return app.exec();
}

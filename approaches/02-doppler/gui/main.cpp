#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <algorithm>
#include "doppler_bridge.h"
#include "doppler_views.h"
#ifdef DOPPLER_SWITCH
#include "view_switcher.h"
#endif

// The same program builds three apps: DopplerScope (full, qml/Main.qml), DopplerScope Simple (qml/Simple.qml)
// DopplerScope Switch (DOPPLER_SWITCH: both views, a button switches between them) and
// DopplerScope Dual (DOPPLER_DUAL: both windows open at once, sharing one detector and its settings).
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
#ifdef DOPPLER_SWITCH
    ViewSwitcher switcher;
    engine.rootContext()->setContextProperty(QStringLiteral("switcher"), &switcher);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    engine.setInitialProperties({{QStringLiteral("visible"), false}});
    engine.load(QUrl(QStringLiteral("qrc:/qml/Simple.qml")));
    if (engine.rootObjects().size() < 2) return 1;
    switcher.setWindows(qobject_cast<QQuickWindow *>(engine.rootObjects().at(0)), qobject_cast<QQuickWindow *>(engine.rootObjects().at(1)));
#elif defined(DOPPLER_DUAL)
    // both windows at once, one detector: the full view for us, the simple view for the judges
    // (on the second screen, maximized, if there is one; otherwise to the right of the full view)
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    engine.load(QUrl(QStringLiteral("qrc:/qml/Simple.qml")));
    if (engine.rootObjects().size() < 2) return 1;
    {
        auto *full = qobject_cast<QQuickWindow *>(engine.rootObjects().at(0));
        auto *simple = qobject_cast<QQuickWindow *>(engine.rootObjects().at(1));
        const auto screens = QGuiApplication::screens();
        if (full && simple && screens.size() > 1) {
            QScreen *second = screens.at(1) == full->screen() ? screens.at(0) : screens.at(1);
            simple->setScreen(second);
            simple->setGeometry(second->availableGeometry().adjusted(40, 40, -40, -40));
            simple->showMaximized();
        } else if (full && simple) {
            // one screen: side by side if both fit at their minimum widths, otherwise the simple
            // window sits on top, shifted right, so both title bars stay reachable
            const QRect a = full->screen()->availableGeometry();
            const int need = full->minimumWidth() + simple->minimumWidth() + 8;
            if (a.width() >= need) {
                const int wf = std::max(full->minimumWidth(), a.width() - simple->minimumWidth() - 8 - (a.width() - need) / 2);
                full->setGeometry(a.x(), a.y() + 30, wf, a.height() - 60);
                simple->setGeometry(a.x() + wf + 8, a.y() + 30, a.width() - wf - 8, a.height() - 60);
            } else {
                // place both explicitly (left untouched, macOS sometimes put the full window off-screen)
                full->setGeometry(a.x() + 10, a.y() + 30, std::min(full->width(), a.width() - 20), std::min(full->height(), a.height() - 40));
                simple->setPosition(a.x() + std::max(0, a.width() - simple->width() - 10), a.y() + 60);
            }
        }
    }
#else
    engine.load(QUrl(QStringLiteral(DOPPLER_QML)));
    if (engine.rootObjects().isEmpty()) return 1;
#endif

    // Headless check: SCOPE_SELFTEST=/path/shot.png runs 20 s of the simulated walk and saves a screenshot.
    const QString shot = qEnvironmentVariable("SCOPE_SELFTEST");
    if (!shot.isEmpty()) {
        doppler.setProperty("simulate", true);
        doppler.start(doppler.inputIndex(), doppler.outputIndex());
        doppler.fastForward(qEnvironmentVariableIntValue("SCOPE_SECONDS") > 0 ? qEnvironmentVariableIntValue("SCOPE_SECONDS") : 20);
        QTimer::singleShot(1500, &app, [&] {
            auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            if (w) w->grabWindow().save(shot);
#ifdef DOPPLER_DUAL
            if (auto *s2 = qobject_cast<QQuickWindow *>(engine.rootObjects().at(1))) {
                QString shot2 = shot; shot2.replace(QStringLiteral(".png"), QStringLiteral("-simple.png"));
                s2->grabWindow().save(shot2);
                qInfo("dual: full visible=%d simple visible=%d", w->isVisible(), s2->isVisible());
            }
#endif
#ifdef DOPPLER_SWITCH
            // also check the switch: flip to the simple view and save it as <shot>-simple.png
            switcher.toggle();
            auto *s2 = qobject_cast<QQuickWindow *>(engine.rootObjects().at(1));
            QString shot2 = shot; shot2.replace(QStringLiteral(".png"), QStringLiteral("-simple.png"));
            qInfo("switched: simple=%d full visible=%d simple visible=%d", switcher.simple(), w->isVisible(), s2 && s2->isVisible());
            QTimer::singleShot(500, &app, [s2, shot2] { if (s2) s2->grabWindow().save(shot2); });
#endif
            qInfo("status: %s", qPrintable(doppler.status()));
            qInfo("motion=%d speed=%.2f m/s snr=%.1f dB updates-with-motion=%d", doppler.motion(), doppler.speed(), doppler.snr(),
                  doppler.motionCount());
            QTimer::singleShot(800, &app, [&] { app.quit(); });
        });
    }
    return app.exec();
}

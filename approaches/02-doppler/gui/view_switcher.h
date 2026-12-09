// DopplerScope Switch: both views (full Main.qml and simple Simple.qml) live in one app and share
// one detector. toggle() shows the other window in the same place; the run keeps going.
#pragma once
#include <QObject>
#include <QPointer>
#include <QQuickWindow>

class ViewSwitcher : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool simple READ simple NOTIFY switched)
public:
    using QObject::QObject;
    void setWindows(QQuickWindow *full, QQuickWindow *simple) { m_full = full; m_simple = simple; }
    bool simple() const { return m_showSimple; }
    Q_INVOKABLE void toggle()
    {
        QQuickWindow *from = m_showSimple ? m_simple : m_full, *to = m_showSimple ? m_full : m_simple;
        if (!from || !to) return;
        to->setGeometry(from->geometry());
        if (from->visibility() == QWindow::FullScreen) to->showFullScreen();
        else if (from->visibility() == QWindow::Maximized) to->showMaximized();
        else to->show();
        to->raise();
        to->requestActivate();
        from->hide();
        m_showSimple = !m_showSimple;
        emit switched();
    }
signals:
    void switched();
private:
    QPointer<QQuickWindow> m_full, m_simple;
    bool m_showSimple = false;
};

// QML-visible plots for HeartScope, painted with QPainter from the last analysis.
#pragma once
#include <QPointer>
#include <QQuickPaintedItem>
#include "heart_bridge.h"

class HPlot : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Heart *source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit HPlot(QQuickItem *parent = nullptr);
    Heart *source() const { return m_h; }
    void setSource(Heart *h);
signals:
    void sourceChanged();
protected:
    void frame(QPainter *p, QRectF &plot, const QString &title);
    QPointer<Heart> m_h;
};

// pulse: chest velocity in the heart band over the last 10 s
class PulseView : public HPlot {
    Q_OBJECT
public:
    using HPlot::HPlot;
    void paint(QPainter *p) override;
};

// spectrum 0-4 Hz (0-240 /min) with the heart band and the picked rate
class HeartSpectrumView : public HPlot {
    Q_OBJECT
public:
    using HPlot::HPlot;
    void paint(QPainter *p) override;
};

// heart-rate trend since Start, coloured by quality
class TrendView : public HPlot {
    Q_OBJECT
public:
    using HPlot::HPlot;
    void paint(QPainter *p) override;
};

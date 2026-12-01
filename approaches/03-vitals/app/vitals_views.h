// QML-visible plots for VitalScope, painted with QPainter from the last analysis.
#pragma once
#include <QPointer>
#include <QQuickPaintedItem>
#include "vitals_bridge.h"

class VPlot : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Vitals *source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit VPlot(QQuickItem *parent = nullptr);
    Vitals *source() const { return m_v; }
    void setSource(Vitals *v);
signals:
    void sourceChanged();
protected:
    void frame(QPainter *p, QRectF &plot, const QString &title);
    QPointer<Vitals> m_v;
};

// chest-motion trace over the analysis window: raw (grey), breathing band (teal), heart band (pink)
class TraceView : public VPlot {
    Q_OBJECT
public:
    using VPlot::VPlot;
    void paint(QPainter *p) override;
};

// spectrum of the motion signal 0-3 Hz with the breathing / heart bands and the picked peaks
class RateSpectrumView : public VPlot {
    Q_OBJECT
public:
    using VPlot::VPlot;
    void paint(QPainter *p) override;
};

// I/Q plane of the moving part of the echo (static echoes removed): an arc = something moving
class IqView : public VPlot {
    Q_OBJECT
public:
    using VPlot::VPlot;
    void paint(QPainter *p) override;
};

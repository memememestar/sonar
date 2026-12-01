#pragma once
#include <QPointer>
#include <QQuickPaintedItem>
#include "doppler_bridge.h"

class DPlot : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Doppler *source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit DPlot(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) { setAntialiasing(true); setOpaquePainting(true); }
    Doppler *source() const { return m_d; }
    void setSource(Doppler *d)
    {
        if (m_d == d) return;
        if (m_d) disconnect(m_d, nullptr, this, nullptr);
        m_d = d;
        if (m_d) {
            connect(m_d, &Doppler::updated, this, [this] { update(); });
            connect(m_d, &Doppler::runningChanged, this, [this] { update(); });
        }
        emit sourceChanged();
        update();
    }
signals:
    void sourceChanged();
protected:
    QPointer<Doppler> m_d;
};

// time x speed waterfall (like SoundScope's spectrogram, but the y axis is speed)
class WaterfallView : public DPlot { Q_OBJECT public: using DPlot::DPlot; void paint(QPainter *p) override; };
// current Doppler spectrum vs speed
class DopSpectrumView : public DPlot { Q_OBJECT public: using DPlot::DPlot; void paint(QPainter *p) override; };
// detected speed over time (and the simulator's true speed)
class SpeedTraceView : public DPlot { Q_OBJECT public: using DPlot::DPlot; void paint(QPainter *p) override; };

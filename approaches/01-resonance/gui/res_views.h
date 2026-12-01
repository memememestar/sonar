#pragma once
#include <QPointer>
#include <QQuickPaintedItem>
#include "res_bridge.h"

class RPlot : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Resonance *source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit RPlot(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) { setAntialiasing(true); setOpaquePainting(true); }
    Resonance *source() const { return m_r; }
    void setSource(Resonance *r)
    {
        if (m_r == r) return;
        if (m_r) disconnect(m_r, nullptr, this, nullptr);
        m_r = r;
        if (m_r) {
            connect(m_r, &Resonance::updated, this, [this] { update(); });
            connect(m_r, &Resonance::runningChanged, this, [this] { update(); });
        }
        emit sourceChanged();
        update();
    }
signals:
    void sourceChanged();
protected:
    QPointer<Resonance> m_r;
};

// the room's response at each probe frequency, now vs the empty-room baseline
class ResponseView : public RPlot { Q_OBJECT public: using RPlot::RPlot; void paint(QPainter *p) override; };
// per-frequency change vs baseline, in units of the baseline's own wobble
class ChangeView : public RPlot { Q_OBJECT public: using RPlot::RPlot; void paint(QPainter *p) override; };
// presence score over time with the threshold
class ScoreHistoryView : public RPlot { Q_OBJECT public: using RPlot::RPlot; void paint(QPainter *p) override; };

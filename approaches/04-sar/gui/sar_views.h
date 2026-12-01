#pragma once
#include <QPointer>
#include <QQuickPaintedItem>
#include "sar_bridge.h"

class SPlot : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Sar *source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit SPlot(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) { setAntialiasing(true); setOpaquePainting(true); }
    Sar *source() const { return m_s; }
    void setSource(Sar *s)
    {
        if (m_s == s) return;
        if (m_s) disconnect(m_s, nullptr, this, nullptr);
        m_s = s;
        if (m_s) {
            connect(m_s, &Sar::updated, this, [this] { update(); });
            connect(m_s, &Sar::settingsChanged, this, [this] { update(); });
        }
        emit sourceChanged();
        update();
    }
signals:
    void sourceChanged();
protected:
    QPointer<Sar> m_s;
};

// top-down picture of the area behind the wall (backprojection)
class SarImageView : public SPlot {
    Q_OBJECT
public:
    using SPlot::SPlot;
    void paint(QPainter *p) override;
    // pixel -> metres (x along the wall, y away from the sensor); returns (-1,-1) outside
    Q_INVOKABLE QPointF toMetres(double px, double py) const;
private:
    QRectF plotRect() const;
};
// raw echoes: distance vs scan position
class BScanView : public SPlot { Q_OBJECT public: using SPlot::SPlot; void paint(QPainter *p) override; };
// last range profile
class ProfileView : public SPlot { Q_OBJECT public: using SPlot::SPlot; void paint(QPainter *p) override; };

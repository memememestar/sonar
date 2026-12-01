#include "sar_views.h"
#include <QPainterPath>
#include <cmath>
#include "scope_style.h"

using namespace scope;

QRectF SarImageView::plotRect() const
{
    QRectF r(kPadL, kPadT, width() - kPadL - kPadR, height() - kPadT - kPadB);
    if (!m_s) return r;
    // keep metres square
    double wx = m_s->imgX1 - m_s->imgX0, wy = m_s->imgY1 - 0.0;
    double sc = std::min(r.width() / wx, r.height() / wy);
    return QRectF(r.center().x() - wx * sc / 2, r.top() + (r.height() - wy * sc) / 2, wx * sc, wy * sc);
}

QPointF SarImageView::toMetres(double px, double py) const
{
    if (!m_s) return QPointF(-1, -1);
    QRectF r = plotRect();
    if (!r.contains(px, py)) return QPointF(-1, -1);
    double x = m_s->imgX0 + (px - r.left()) / r.width() * (m_s->imgX1 - m_s->imgX0);
    double y = (r.bottom() - py) / r.height() * m_s->imgY1;
    return QPointF(x, y);
}

void SarImageView::paint(QPainter *p)
{
    frame(p, boundingRect(), QStringLiteral("PICTURE BEHIND THE WALL  ·  top view, you are at the bottom"),
          m_s && m_s->simulateMode() ? QStringLiteral("○ real object   + brightest spot") : QStringLiteral("+ brightest spot"));
    if (!m_s) return;
    QRectF r = plotRect();
    auto X = [&](double x) { return r.left() + (x - m_s->imgX0) / (m_s->imgX1 - m_s->imgX0) * r.width(); };
    auto Y = [&](double y) { return r.bottom() - y / m_s->imgY1 * r.height(); };
    p->fillRect(r, Qt::black);
    if (!m_s->image.isNull()) p->drawImage(QRectF(QPointF(r.left(), Y(m_s->imgY1)), QPointF(r.right(), Y(m_s->imgY0))), m_s->image);
    // grid
    for (double y = 0; y <= m_s->imgY1 + 1e-9; y += 0.5) {
        p->setPen(QColor(255, 255, 255, 25)); p->drawLine(QPointF(r.left(), Y(y)), QPointF(r.right(), Y(y)));
        p->setPen(kText); p->drawText(QRectF(r.left() - kPadL, Y(y) - 8, kPadL - 4, 16), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1 m").arg(y, 0, 'g', 2));
    }
    for (double x = std::ceil(m_s->imgX0 * 2) / 2; x <= m_s->imgX1 + 1e-9; x += 0.5) {
        p->setPen(QColor(255, 255, 255, 25)); p->drawLine(QPointF(X(x), r.top()), QPointF(X(x), r.bottom()));
        p->setPen(kText); p->drawText(QRectF(X(x) - 25, r.bottom() + 2, 50, kPadB - 4), Qt::AlignCenter, QString::number(x, 'g', 2));
    }
    // scan line: where the mic + speaker were
    p->setPen(Qt::NoPen); p->setBrush(kAccent);
    for (double x : m_s->scanX) p->drawEllipse(QPointF(X(x), Y(0) - 3), 2.5, 2.5);
    p->setBrush(Qt::NoBrush);
    // wall
    if (m_s->wallY() > 0) {
        p->setPen(QPen(QColor(0x63, 0xb3, 0xed), 1.5, Qt::DashLine));
        p->drawLine(QPointF(r.left(), Y(m_s->wallY())), QPointF(r.right(), Y(m_s->wallY())));
        p->drawText(QRectF(r.left() + 4, Y(m_s->wallY()) - 16, 80, 14), Qt::AlignLeft, QStringLiteral("wall"));
    }
    // true targets (simulation)
    p->setPen(QPen(QColor(0x68, 0xd3, 0x91), 2));
    for (const QPointF &t : m_s->trueTargets()) p->drawEllipse(QPointF(X(t.x()), Y(t.y())), 12, 12);
    if (m_s->hasImage()) {
        QPointF pk(X(m_s->peakX()), Y(m_s->peakY()));
        p->setPen(QPen(Qt::white, 1.2));
        p->drawLine(pk + QPointF(-7, 0), pk + QPointF(7, 0));
        p->drawLine(pk + QPointF(0, -7), pk + QPointF(0, 7));
    } else {
        centerText(p, r, m_s->simulateMode() ? QStringLiteral("press 'Run simulated scan'") : QStringLiteral("measure at least 2 positions"));
    }
}

void BScanView::paint(QPainter *p)
{
    QRectF r = frame(p, boundingRect(), QStringLiteral("RAW ECHOES (B-SCAN)  ·  distance vs position"));
    if (!m_s) return;
    p->fillRect(r, Qt::black);
    if (!m_s->bscan.isNull()) p->drawImage(r, m_s->bscan);
    for (double d = 0; d <= m_s->bsR + 1e-9; d += 1) ytick(p, r, r.bottom() - d / m_s->bsR * r.height(), QStringLiteral("%1 m").arg(d));
    if (!m_s->bscan.isNull()) {
        p->setPen(kText);
        p->drawText(QRectF(r.left(), r.bottom() + 2, 60, kPadB - 4), Qt::AlignLeft, QStringLiteral("x %1").arg(m_s->bsX0, 0, 'f', 2));
        p->drawText(QRectF(r.right() - 60, r.bottom() + 2, 60, kPadB - 4), Qt::AlignRight, QStringLiteral("%1 m").arg(m_s->bsX1, 0, 'f', 2));
    }
}

void ProfileView::paint(QPainter *p)
{
    QRectF r = frame(p, boundingRect(), QStringLiteral("LAST PING  ·  echo strength by distance (dB vs direct sound)"));
    if (!m_s) return;
    const double R = m_s->property("rangeM").toDouble(), dbMin = -80;
    auto xAt = [&](double d) { return r.left() + d / R * r.width(); };
    auto yAt = [&](double db) { return r.top() + std::clamp(-db / -dbMin, 0.0, 1.0) * r.height(); };
    for (int db = 0; db >= dbMin; db -= 20) ytick(p, r, yAt(db), QString::number(db));
    for (int d = 0; d <= R; d++) xtick(p, r, xAt(d), QStringLiteral("%1 m").arg(d));
    if (m_s->profDist.size() < 2) { centerText(p, r, QStringLiteral("no ping yet")); return; }
    QPainterPath path; bool first = true;
    for (int i = 0; i < m_s->profDist.size(); i++) {
        double d = m_s->profDist[i];
        if (d < 0 || d > R) continue;
        QPointF pt(xAt(d), yAt(m_s->profDb[i]));
        if (first) { path.moveTo(pt); first = false; } else path.lineTo(pt);
    }
    p->setPen(QPen(kAccent, 1.3));
    p->drawPath(path);
}

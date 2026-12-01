#include "doppler_views.h"
#include <QPainterPath>
#include <cmath>
#include "scope_style.h"

using namespace scope;

static void speedAxis(QPainter *p, const QRectF &r, double vmax)
{
    double step = vmax > 3 ? 1.0 : 0.5;
    for (double v = -vmax; v <= vmax + 1e-9; v += step) {
        double y = r.center().y() - v / vmax * r.height() / 2;
        ytick(p, r, y, QString::number(v, 'g', 2));
    }
}

void WaterfallView::paint(QPainter *p)
{
    QRectF r = frame(p, boundingRect(), QStringLiteral("SPEED WATERFALL  ·  up = moving TOWARD the mic, down = AWAY  (m/s)"),
                     QStringLiteral("last 30 s"));
    if (!m_d) return;
    p->drawImage(r, m_d->waterfall);
    speedAxis(p, r, m_d->vmax());
    p->setPen(QPen(QColor(255, 255, 255, 60), 1, Qt::DashLine));
    p->drawLine(QPointF(r.left(), r.center().y()), QPointF(r.right(), r.center().y()));
    for (int s = 0; s <= 30; s += 5) {
        double x = r.right() - r.width() * s / 30.0;
        p->setPen(kText);
        p->drawText(QRectF(x - 25, r.bottom() + 2, 50, kPadB - 4), Qt::AlignCenter, s ? QStringLiteral("-%1 s").arg(s) : QStringLiteral("now"));
    }
    if (!m_d->running() && m_d->histV.isEmpty()) centerText(p, r, QStringLiteral("press Start"));
}

void DopSpectrumView::paint(QPainter *p)
{
    QRectF r = frame(p, boundingRect(), QStringLiteral("DOPPLER SPECTRUM  ·  dB above noise"));
    if (!m_d) return;
    const double vmax = m_d->vmax(), dbMax = 50;
    auto xAt = [&](double v) { return r.center().x() + v / vmax * r.width() / 2; };
    auto yAt = [&](double db) { return r.bottom() - std::clamp(db, 0.0, dbMax) / dbMax * r.height(); };
    for (int db = 0; db <= dbMax; db += 10) ytick(p, r, yAt(db), QString::number(db));
    for (double v = -vmax; v <= vmax + 1e-9; v += (vmax > 3 ? 1 : 0.5)) xtick(p, r, xAt(v), QString::number(v, 'g', 2));
    p->setPen(kText);
    p->drawText(QRectF(r.left() + 4, r.top() + 2, 100, 14), Qt::AlignLeft, QStringLiteral("← away"));
    p->drawText(QRectF(r.right() - 104, r.top() + 2, 100, 14), Qt::AlignRight, QStringLiteral("toward →"));
    // detection threshold
    double thr = m_d->property("detectDb").toDouble();
    p->setPen(QPen(kWarn, 1, Qt::DashLine));
    p->drawLine(QPointF(r.left(), yAt(thr)), QPointF(r.right(), yAt(thr)));
    if (m_d->specV.size() < 2) return;
    QPainterPath path;
    for (int i = 0; i < m_d->specV.size(); i++) {
        QPointF pt(xAt(m_d->specV[i]), yAt(m_d->specDb[i]));
        if (i) path.lineTo(pt); else path.moveTo(pt);
    }
    p->setPen(QPen(kAccent, 1.6));
    p->drawPath(path);
    if (m_d->motion()) {
        double x = xAt(m_d->speed());
        p->setPen(QPen(kPink, 1.4));
        p->drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
        p->drawText(QRectF(x + 4, r.top() + 16, 90, 14), Qt::AlignLeft, QStringLiteral("%1 m/s").arg(m_d->speed(), 0, 'f', 2));
    }
}

void SpeedTraceView::paint(QPainter *p)
{
    const bool sim = m_d && m_d->property("simulate").toBool();
    QRectF r = frame(p, boundingRect(), sim ? QStringLiteral("DETECTED SPEED  ·  teal: measured   grey: what the pretend person really did")
                                           : QStringLiteral("DETECTED SPEED  (m/s, + = toward)"));
    if (!m_d) return;
    const double vmax = m_d->vmax();
    speedAxis(p, r, vmax);
    const int N = Doppler::kHist, n = m_d->histV.size();
    auto xAt = [&](int i) { return r.right() - r.width() * double(n - 1 - i) / (N - 1); };
    auto yAt = [&](double v) { return r.center().y() - std::clamp(v / vmax, -1.0, 1.0) * r.height() / 2; };
    // shade motion periods
    for (int i = 0; i < n; i++)
        if (m_d->histMotion[i]) p->fillRect(QRectF(xAt(i) - r.width() / N, r.top(), r.width() / N + 1, r.height()), QColor(0x4f, 0xd1, 0xc5, 22));
    // true speed
    QPainterPath t; bool on = false;
    for (int i = 0; i < n; i++) {
        float v = m_d->histTrue[i];
        if (std::isnan(v)) { on = false; continue; }
        if (on) t.lineTo(xAt(i), yAt(v)); else { t.moveTo(xAt(i), yAt(v)); on = true; }
    }
    p->setPen(QPen(kDim, 2));
    p->drawPath(t);
    // measured
    p->setPen(Qt::NoPen);
    p->setBrush(kAccent);
    for (int i = 0; i < n; i++)
        if (!std::isnan(m_d->histV[i])) p->drawEllipse(QPointF(xAt(i), yAt(m_d->histV[i])), 2.2, 2.2);
    p->setBrush(Qt::NoBrush);
}

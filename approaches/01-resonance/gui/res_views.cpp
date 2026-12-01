#include "res_views.h"
#include <QPainterPath>
#include <cmath>
#include "scope_style.h"

using namespace scope;

static void freqAxis(QPainter *p, const QRectF &r, double f0, double f1)
{
    for (int f = 40; f <= 100; f += 10) {
        double x = r.left() + r.width() * (f - f0) / (f1 - f0);
        xtick(p, r, x, QStringLiteral("%1 Hz").arg(f));
    }
}

void ResponseView::paint(QPainter *p)
{
    QRectF r = frame(p, boundingRect(), QStringLiteral("ROOM RESPONSE (dBFS) · teal: now · grey: empty room"));
    if (!m_r || m_r->level.isEmpty()) { freqAxis(p, r, 39, 101); centerText(p, r, m_r && m_r->running() ? QStringLiteral("waiting for the first reading…") : QStringLiteral("press Start")); return; }
    const auto &F = m_r->freqs, &L = m_r->level, &M = m_r->baseMean, &S = m_r->baseSpread;
    const double f0 = F.first() - 1, f1 = F.last() + 1;
    double lo = 1e9, hi = -1e9;
    for (double v : L) { lo = std::min(lo, v); hi = std::max(hi, v); }
    for (int i = 0; i < M.size(); i++) { lo = std::min(lo, M[i] - 2 * S[i]); hi = std::max(hi, M[i] + 2 * S[i]); }
    lo = std::floor(lo / 5) * 5 - 5; hi = std::ceil(hi / 5) * 5 + 5;
    auto xAt = [&](double f) { return r.left() + r.width() * (f - f0) / (f1 - f0); };
    auto yAt = [&](double db) { return r.bottom() - (db - lo) / (hi - lo) * r.height(); };
    double step = (hi - lo) > 40 ? 10 : 5;
    for (double d = lo; d <= hi; d += step) ytick(p, r, yAt(d), QString::number(d, 'f', 0));
    freqAxis(p, r, f0, f1);
    if (!M.isEmpty()) {
        QPolygonF band;
        for (int i = 0; i < F.size(); i++) band << QPointF(xAt(F[i]), yAt(M[i] + 2 * S[i]));
        for (int i = F.size() - 1; i >= 0; i--) band << QPointF(xAt(F[i]), yAt(M[i] - 2 * S[i]));
        p->setPen(Qt::NoPen); p->setBrush(QColor(0x5a, 0x6b, 0x7e, 90)); p->drawPolygon(band); p->setBrush(Qt::NoBrush);
        QPainterPath mp;
        for (int i = 0; i < F.size(); i++) { QPointF pt(xAt(F[i]), yAt(M[i])); if (i) mp.lineTo(pt); else mp.moveTo(pt); }
        p->setPen(QPen(kDim, 1.2, Qt::DashLine)); p->drawPath(mp);
    }
    QPainterPath lp;
    for (int i = 0; i < F.size(); i++) { QPointF pt(xAt(F[i]), yAt(L[i])); if (i) lp.lineTo(pt); else lp.moveTo(pt); }
    p->setPen(QPen(m_r->present() ? kPink : kAccent, 2)); p->drawPath(lp);
    p->setBrush(m_r->present() ? kPink : kAccent);
    for (int i = 0; i < F.size(); i++) p->drawEllipse(QPointF(xAt(F[i]), yAt(L[i])), 2.2, 2.2);
    p->setBrush(Qt::NoBrush);
}

void ChangeView::paint(QPainter *p)
{
    QRectF r = frame(p, boundingRect(), QStringLiteral("CHANGE PER FREQUENCY (in units of normal wobble)"));
    const double zmax = 8;
    auto yAt = [&](double z) { return r.center().y() - std::clamp(z / zmax, -1.0, 1.0) * r.height() / 2; };
    for (int z = -8; z <= 8; z += 4) ytick(p, r, yAt(z), QString::number(z));
    freqAxis(p, r, 39, 101);
    if (!m_r || m_r->delta.isEmpty() || m_r->baseSpread.isEmpty()) {
        centerText(p, r, m_r && m_r->phase() == 2 ? QStringLiteral("learning the empty room…") : QString());
        return;
    }
    const auto &F = m_r->freqs, &D = m_r->delta, &S = m_r->baseSpread;
    const double f0 = F.first() - 1, f1 = F.last() + 1;
    double bw = r.width() / F.size() * 0.7;
    for (int i = 0; i < F.size(); i++) {
        double z = D[i] / std::max(S[i], 1e-3);
        double x = r.left() + r.width() * (F[i] - f0) / (f1 - f0);
        QColor c = std::fabs(z) > 3 ? kPink : kAccent;
        p->fillRect(QRectF(QPointF(x - bw / 2, yAt(std::max(0.0, z))), QPointF(x + bw / 2, yAt(std::min(0.0, z)))), c);
    }
    p->setPen(QPen(kWarn, 1, Qt::DashLine));
    p->drawLine(QPointF(r.left(), yAt(3)), QPointF(r.right(), yAt(3)));
    p->drawLine(QPointF(r.left(), yAt(-3)), QPointF(r.right(), yAt(-3)));
}

void ScoreHistoryView::paint(QPainter *p)
{
    const bool sim = m_r && m_r->property("simulate").toBool();
    QRectF r = frame(p, boundingRect(), sim ? QStringLiteral("PRESENCE SCORE OVER TIME  ·  pink: detected   grey stripe: pretend person really inside")
                                           : QStringLiteral("PRESENCE SCORE OVER TIME  ·  pink shading = detected"),
                     QStringLiteral("orange line = threshold"));
    if (!m_r) return;
    const auto &H = m_r->hist;
    double zmax = 5;
    for (const auto &h : H) zmax = std::max({ zmax, h.z * 1.15, h.thr * 1.3 });
    auto yAt = [&](double z) { return r.bottom() - std::clamp(z / zmax, 0.0, 1.0) * r.height(); };
    double zs = zmax > 20 ? 10 : zmax > 10 ? 5 : 1;
    for (double z = 0; z <= zmax; z += zs) ytick(p, r, yAt(z), QString::number(z));
    if (H.size() < 1) { centerText(p, r, m_r->running() ? QStringLiteral("starts after the empty room is learned") : QString()); return; }
    const double t1 = H.last().t, span = std::max(60.0, t1 - H.first().t), t0 = t1 - span;
    auto xAt = [&](double t) { return r.left() + r.width() * (t - t0) / span; };
    double tick = span > 300 ? 60 : span > 120 ? 30 : 10;
    for (double t = std::ceil(t0 / tick) * tick; t <= t1; t += tick) xtick(p, r, xAt(t), QStringLiteral("%1 s").arg(t, 0, 'f', 0));
    double dw = m_r->readingSeconds();
    for (const auto &h : H) {
        if (h.truth) p->fillRect(QRectF(xAt(h.t - dw), r.bottom() - 6, xAt(h.t) - xAt(h.t - dw) + 1, 6), kDim);
        if (h.present) p->fillRect(QRectF(xAt(h.t - dw), r.top(), xAt(h.t) - xAt(h.t - dw) + 1, r.height() - 7), QColor(0xf6, 0x87, 0xb3, 40));
    }
    QPainterPath th, zp;
    for (int i = 0; i < H.size(); i++) {
        QPointF a(xAt(H[i].t), yAt(H[i].thr)), b(xAt(H[i].t), yAt(H[i].z));
        if (i) { th.lineTo(a); zp.lineTo(b); } else { th.moveTo(a); zp.moveTo(b); }
    }
    p->setPen(QPen(kWarn, 1.2, Qt::DashLine)); p->drawPath(th);
    p->setPen(QPen(kAccent, 2)); p->drawPath(zp);
    p->setBrush(kAccent); p->setPen(Qt::NoPen);
    for (const auto &h : H) { p->setBrush(h.present ? kPink : kAccent); p->drawEllipse(QPointF(xAt(h.t), yAt(h.z)), 3, 3); }
    p->setBrush(Qt::NoBrush);
}

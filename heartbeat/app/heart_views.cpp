#include "heart_views.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace {
const QColor kBg(0x0d, 0x13, 0x1b), kGrid(0x1f, 0x2b, 0x38), kText(0x7d, 0x8f, 0xa3),
    kHeart(0xf6, 0x87, 0xb3), kWeak(0xf6, 0xad, 0x55), kNone(0x4a, 0x58, 0x68), kBandH(0x2a, 0x1c, 0x2a), kLine(0xd9, 0xe3, 0xee);
constexpr double kPadL = 44, kPadB = 22, kPadT = 22, kPadR = 10;
}

HPlot::HPlot(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setOpaquePainting(true);
}

void HPlot::setSource(Heart *h)
{
    if (m_h == h) return;
    if (m_h) disconnect(m_h, nullptr, this, nullptr);
    m_h = h;
    if (m_h) {
        connect(m_h, &Heart::updated, this, [this] { update(); });
        connect(m_h, &Heart::runningChanged, this, [this] { update(); });
    }
    emit sourceChanged();
    update();
}

void HPlot::frame(QPainter *p, QRectF &plot, const QString &title)
{
    p->fillRect(boundingRect(), kBg);
    plot = QRectF(kPadL, kPadT, width() - kPadL - kPadR, height() - kPadT - kPadB);
    QFont f = p->font(); f.setPixelSize(11); p->setFont(f);
    p->setPen(kText);
    p->drawText(QRectF(kPadL, 2, plot.width(), kPadT - 4), Qt::AlignLeft | Qt::AlignVCenter, title);
}

static QColor qColor(int q) { return q == HB_GOOD ? kHeart : q == HB_WEAK ? kWeak : kNone; }

void PulseView::paint(QPainter *p)
{
    QRectF r;
    frame(p, r, QStringLiteral("PULSE  ·  chest movement speed in the heart band, last 10 s (each bump = one beat)"));
    const double secs = 10;
    p->setPen(kGrid);
    p->drawLine(QPointF(r.left(), r.center().y()), QPointF(r.right(), r.center().y()));
    for (int s = 0; s <= int(secs); s += 2) {
        double x = r.right() - r.width() * s / secs;
        p->setPen(kGrid);
        p->drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
        p->setPen(kText);
        p->drawText(QRectF(x - 20, r.bottom() + 2, 40, kPadB - 4), Qt::AlignCenter, s ? QStringLiteral("-%1 s").arg(s) : QStringLiteral("now"));
    }
    const int span = int(secs * HB_RATE);
    if (!m_h || m_h->pulse.size() < span / 2) {
        p->setPen(kText);
        p->drawText(r, Qt::AlignCenter, m_h && m_h->running() ? QStringLiteral("collecting… patient keeps still") : QStringLiteral("press Start"));
        return;
    }
    // light smoothing for display (100 ms moving average) so each beat reads as one bump
    QVector<float> y(m_h->pulse.size());
    {
        const auto &x = m_h->pulse;
        const int H = 2;
        for (int i = 0; i < x.size(); i++) {
            double s = 0; int c = 0;
            for (int j = std::max(0, i - H); j <= std::min<int>(x.size() - 1, i + H); j++) { s += x[j]; c++; }
            y[i] = float(s / c);
        }
    }
    const int n = std::min<int>(span, y.size()), i0 = y.size() - n;
    double mx = 1e-9;
    for (int i = i0; i < y.size(); i++) mx = std::max(mx, std::fabs(double(y[i])));
    QPainterPath path;
    for (int i = 0; i < n; i++) {
        double x = r.right() - r.width() * (n - 1 - i) / span;
        double v = r.center().y() - std::clamp(y[i0 + i] / (1.1 * mx), -1.0, 1.0) * r.height() / 2;
        if (i) path.lineTo(x, v); else path.moveTo(x, v);
    }
    QColor c = qColor(m_h->quality());
    p->setPen(QPen(c, 1.8));
    p->drawPath(path);
}

void HeartSpectrumView::paint(QPainter *p)
{
    QRectF r;
    frame(p, r, QStringLiteral("RATE SPECTRUM  (beats per minute)"));
    auto xAt = [&](double hz) { return r.left() + r.width() * hz / HB_SPEC_MAX_HZ; };
    if (m_h) p->fillRect(QRectF(QPointF(xAt(m_h->params().hr_lo), r.top()), QPointF(xAt(m_h->params().hr_hi), r.bottom())), kBandH);
    const double dbMin = -30;
    for (int db = 0; db >= dbMin; db -= 10) {
        double y = r.top() + r.height() * (-db) / -dbMin;
        p->setPen(kGrid); p->drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
        p->setPen(kText); p->drawText(QRectF(0, y - 8, kPadL - 4, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(db));
    }
    for (int bpm = 0; bpm <= 240; bpm += 30) {
        double x = xAt(bpm / 60.0);
        p->setPen(kGrid); p->drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
        p->setPen(kText); p->drawText(QRectF(x - 16, r.bottom() + 2, 32, kPadB - 4), Qt::AlignCenter, QString::number(bpm));
    }
    if (!m_h || m_h->spec.isEmpty()) return;
    QPainterPath path;
    const auto &s = m_h->spec;
    for (int i = 0; i < s.size(); i++) {
        double x = r.left() + r.width() * i / (s.size() - 1);
        double y = r.top() + r.height() * std::clamp(-double(s[i]) / -dbMin, 0.0, 1.0);
        if (i) path.lineTo(x, y); else path.moveTo(x, y);
    }
    p->setPen(QPen(kLine, 1.3));
    p->drawPath(path);
    if (m_h->bpmSpec() > 0) {
        double x = xAt(m_h->bpmSpec() / 60);
        QColor c = qColor(m_h->quality());
        p->setPen(QPen(c, 1.4, m_h->quality() ? Qt::SolidLine : Qt::DashLine));
        p->drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
        p->drawText(QRectF(x + 3, r.top() + 2, 120, 14), Qt::AlignLeft, QStringLiteral("%1 /min").arg(m_h->bpmSpec(), 0, 'f', 0));
    }
}

void TrendView::paint(QPainter *p)
{
    QRectF r;
    frame(p, r, QStringLiteral("HEART RATE TREND  (pink = good, orange = weak, grey = no reading)"));
    double lo = 40, hi = 160;
    if (m_h) for (int i = 0; i < m_h->histBpm.size(); i++) if (m_h->histQ[i]) { lo = std::min(lo, m_h->histBpm[i] - 10.0); hi = std::max(hi, m_h->histBpm[i] + 10.0); }
    auto yAt = [&](double b) { return r.bottom() - r.height() * (b - lo) / (hi - lo); };
    for (int b = int(std::ceil(lo / 20) * 20); b <= hi; b += 20) {
        p->setPen(kGrid); p->drawLine(QPointF(r.left(), yAt(b)), QPointF(r.right(), yAt(b)));
        p->setPen(kText); p->drawText(QRectF(0, yAt(b) - 8, kPadL - 4, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(b));
    }
    if (!m_h || m_h->histT.isEmpty()) return;
    const auto &t = m_h->histT;
    double t1 = std::max<double>(t.last(), 60), t0 = std::max<double>(0, std::min<double>(t.first(), t1 - 60));
    auto xAt = [&](double s) { return r.left() + r.width() * (s - t0) / (t1 - t0 + 1e-9); };
    p->setPen(kText);
    p->drawText(QRectF(r.left(), r.bottom() + 2, 80, kPadB - 4), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("%1 s").arg(t0, 0, 'f', 0));
    p->drawText(QRectF(r.right() - 80, r.bottom() + 2, 80, kPadB - 4), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1 s").arg(t1, 0, 'f', 0));
    for (int i = 0; i < t.size(); i++) {
        int q = m_h->histQ[i];
        double y = q ? yAt(m_h->histBpm[i]) : r.bottom() - 3;
        p->setPen(Qt::NoPen);
        p->setBrush(qColor(q));
        p->drawEllipse(QPointF(xAt(t[i]), y), q ? 3 : 2, q ? 3 : 2);
    }
}

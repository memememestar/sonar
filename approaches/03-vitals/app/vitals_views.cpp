#include "vitals_views.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace {
const QColor kBg(0x0d, 0x13, 0x1b), kGrid(0x1f, 0x2b, 0x38), kText(0x7d, 0x8f, 0xa3),
    kRaw(0x5a, 0x6b, 0x7e), kBreath(0x4f, 0xd1, 0xc5), kHeart(0xf6, 0x87, 0xb3), kBand(0x17, 0x2a, 0x30),
    kBandH(0x2a, 0x1c, 0x2a);
constexpr double kPadL = 44, kPadB = 22, kPadT = 22, kPadR = 10;
}

VPlot::VPlot(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setOpaquePainting(true);
}

void VPlot::setSource(Vitals *v)
{
    if (m_v == v) return;
    if (m_v) disconnect(m_v, nullptr, this, nullptr);
    m_v = v;
    if (m_v) {
        connect(m_v, &Vitals::updated, this, [this] { update(); });
        connect(m_v, &Vitals::runningChanged, this, [this] { update(); });
    }
    emit sourceChanged();
    update();
}

void VPlot::frame(QPainter *p, QRectF &plot, const QString &title)
{
    p->fillRect(boundingRect(), kBg);
    plot = QRectF(kPadL, kPadT, width() - kPadL - kPadR, height() - kPadT - kPadB);
    QFont f = p->font(); f.setPixelSize(11); p->setFont(f);
    p->setPen(kText);
    p->drawText(QRectF(kPadL, 2, plot.width(), kPadT - 4), Qt::AlignLeft | Qt::AlignVCenter, title);
}

static void polyline(QPainter *p, const QRectF &r, const QVector<float> &y, double ymax, const QColor &c, double w)
{
    if (y.size() < 2) return;
    QPainterPath path;
    for (int i = 0; i < y.size(); i++) {
        double x = r.left() + r.width() * i / (y.size() - 1);
        double v = r.center().y() - std::clamp(double(y[i]) / ymax, -1.0, 1.0) * r.height() / 2;
        if (i) path.lineTo(x, v); else path.moveTo(x, v);
    }
    p->setPen(QPen(c, w));
    p->drawPath(path);
}

void TraceView::paint(QPainter *p)
{
    QRectF r;
    frame(p, r, QStringLiteral("CHEST MOTION  ·  grey: raw   teal: breathing band   pink: heart band (x4, experimental)"));
    // time grid: 5 s
    const int n = m_v ? m_v->raw.size() : 0;
    const double secs = n / SC_VT_AN_RATE;
    p->setPen(kGrid);
    p->drawLine(QPointF(r.left(), r.center().y()), QPointF(r.right(), r.center().y()));
    if (secs > 0)
        for (int s = 0; s <= int(secs); s += 5) {
            double x = r.right() - r.width() * s / secs;
            p->setPen(kGrid);
            p->drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
            p->setPen(kText);
            p->drawText(QRectF(x - 20, r.bottom() + 2, 40, kPadB - 4), Qt::AlignCenter, s ? QStringLiteral("-%1 s").arg(s) : QStringLiteral("now"));
        }
    if (!n) {
        p->setPen(kText);
        p->drawText(r, Qt::AlignCenter, m_v && m_v->running() ? QStringLiteral("collecting… keep still") : QStringLiteral("press Start"));
        return;
    }
    polyline(p, r, m_v->raw, 1.1, kRaw, 1);
    QColor hc = kHeart;
    if (!m_v->heartFound()) hc.setAlphaF(0.3);   // faint until the heart peak is above threshold
    polyline(p, r, m_v->heart, 1.1, hc, 1.2);
    polyline(p, r, m_v->breath, 1.1, kBreath, 2.4);
}

void RateSpectrumView::paint(QPainter *p)
{
    QRectF r;
    frame(p, r, QStringLiteral("RATE SPECTRUM  (per minute)"));
    const sc_vitals_params &pr = m_v ? m_v->params() : sc_vitals_params{};
    auto xAt = [&](double hz) { return r.left() + r.width() * hz / SC_VT_SPEC_MAX_HZ; };
    if (m_v) {
        p->fillRect(QRectF(QPointF(xAt(pr.br_lo), r.top()), QPointF(xAt(pr.br_hi), r.bottom())), kBand);
        p->fillRect(QRectF(QPointF(xAt(pr.hr_lo), r.top()), QPointF(xAt(pr.hr_hi), r.bottom())), kBandH);
    }
    const double dbMin = -40;
    for (int db = 0; db >= dbMin; db -= 10) {
        double y = r.top() + r.height() * (-db) / -dbMin;
        p->setPen(kGrid); p->drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
        p->setPen(kText); p->drawText(QRectF(0, y - 8, kPadL - 4, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(db));
    }
    for (int bpm = 0; bpm <= 180; bpm += 30) {
        double x = xAt(bpm / 60.0);
        p->setPen(kGrid); p->drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
        p->setPen(kText); p->drawText(QRectF(x - 16, r.bottom() + 2, 32, kPadB - 4), Qt::AlignCenter, QString::number(bpm));
    }
    if (!m_v || m_v->spec.isEmpty()) return;
    QPainterPath path;
    const auto &s = m_v->spec;
    for (int i = 0; i < s.size(); i++) {
        double x = r.left() + r.width() * i / (s.size() - 1);
        double y = r.top() + r.height() * std::clamp(-double(s[i]) / -dbMin, 0.0, 1.0);
        if (i) path.lineTo(x, y); else path.moveTo(x, y);
    }
    p->setPen(QPen(kBreath.lighter(120), 1.5));
    p->drawPath(path);
    auto marker = [&](double hz, const QColor &c, bool solid, const QString &label) {
        double x = xAt(hz);
        p->setPen(QPen(c, 1.2, solid ? Qt::SolidLine : Qt::DashLine));
        p->drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
        p->drawText(QRectF(x + 3, r.top() + 2, 120, 14), Qt::AlignLeft, label);
    };
    marker(m_v->breathHz(), kBreath, m_v->breathing(), QStringLiteral("%1/min").arg(m_v->breathRate(), 0, 'f', 1));
    marker(m_v->heartHz(), kHeart, m_v->heartFound(), QStringLiteral("%1/min").arg(m_v->heartRate(), 0, 'f', 0));
}

void IqView::paint(QPainter *p)
{
    QRectF r;
    frame(p, r, QStringLiteral("ECHO I/Q  (moving part)"));
    // square plot area
    double side = std::min(r.width(), r.height());
    QRectF sq(r.center().x() - side / 2, r.center().y() - side / 2, side, side);
    p->setPen(kGrid);
    p->drawRect(sq);
    p->drawLine(QPointF(sq.center().x(), sq.top()), QPointF(sq.center().x(), sq.bottom()));
    p->drawLine(QPointF(sq.left(), sq.center().y()), QPointF(sq.right(), sq.center().y()));
    if (!m_v || m_v->iqRe.size() < 2) return;
    const auto &a = m_v->iqRe, &b = m_v->iqIm;
    double m = 1e-12;
    for (int i = 0; i < a.size(); i++) m = std::max({ m, std::fabs(double(a[i])), std::fabs(double(b[i])) });
    m *= 1.1;
    const int n = a.size();
    for (int i = 1; i < n; i++) {
        double age = double(i) / n;   // 0 old .. 1 new
        QColor c = kBreath; c.setAlphaF(0.15 + 0.85 * age);
        p->setPen(QPen(c, 1.3));
        p->drawLine(QPointF(sq.center().x() + a[i - 1] / m * side / 2, sq.center().y() - b[i - 1] / m * side / 2),
                    QPointF(sq.center().x() + a[i] / m * side / 2, sq.center().y() - b[i] / m * side / 2));
    }
    p->setPen(kText);
    p->drawText(QRectF(sq.left() + 4, sq.bottom() - 16, side - 8, 14), Qt::AlignLeft,
                QStringLiteral("±%1 (rel. to static echo)").arg(m, 0, 'g', 2));
}

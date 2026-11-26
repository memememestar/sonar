#include "views.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
const QColor kBg(0x0d, 0x13, 0x1b), kGrid(0x1f, 0x2b, 0x38), kText(0x7d, 0x8f, 0xa3),
    kTrace(0x4f, 0xd1, 0xc5), kHold(0xf6, 0xad, 0x55), kMark(0xf6, 0xad, 0x55);
constexpr double kPadL = 40, kPadB = 20, kFmin = 20;

// perceptual dark-to-bright colour map (magma-like)
const QRgb *lut()
{
    static QRgb t[256];
    static bool init = false;
    if (!init) {
        const int st[8][3] = {{0, 0, 4}, {40, 11, 84}, {101, 21, 110}, {159, 42, 99}, {212, 72, 66}, {245, 125, 21}, {250, 193, 39}, {252, 255, 164}};
        for (int i = 0; i < 256; i++) {
            double x = i / 255.0 * 7; int j = std::min(6, int(x)); double f = x - j;
            int c[3];
            for (int k = 0; k < 3; k++) c[k] = int(std::lround(st[j][k] + (st[j + 1][k] - st[j][k]) * f));
            t[i] = qRgb(c[0], c[1], c[2]);
        }
        init = true;
    }
    return t;
}
}

PlotBase::PlotBase(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setOpaquePainting(true);
}

void PlotBase::setAnalyzer(Analyzer *a)
{
    if (m_a == a) return;
    if (m_a) disconnect(m_a, nullptr, this, nullptr);
    m_a = a;
    if (m_a) {
        connect(m_a, &Analyzer::settingsChanged, this, [this] { update(); });
        connect(m_a, &Analyzer::runningChanged, this, [this] { update(); });
        connectAnalyzer();
    }
    emit analyzerChanged();
    update();
}

double PlotBase::freqAt(double u) const
{
    const double fmax = m_a ? m_a->nyquist() : 24000;
    return (m_a && m_a->logAxisOn()) ? kFmin * std::pow(fmax / kFmin, u) : fmax * u;
}

double PlotBase::uAt(double f) const
{
    const double fmax = m_a ? m_a->nyquist() : 24000;
    return (m_a && m_a->logAxisOn()) ? std::log(std::max(f, kFmin) / kFmin) / std::log(fmax / kFmin) : f / fmax;
}

QList<double> PlotBase::freqTicks() const
{
    const double fmax = m_a ? m_a->nyquist() : 24000;
    QList<double> t;
    if (m_a && m_a->logAxisOn()) {
        for (double f : {20., 50., 100., 200., 500., 1000., 2000., 5000., 10000., 20000.}) if (f <= fmax) t << f;
    } else {
        for (double f = 0; f <= fmax; f += 2000) t << f;
    }
    return t;
}

QString PlotBase::fmtFreq(double f)
{
    return f >= 1000 ? QString::number(f / 1000) + QLatin1Char('k') : QString::number(f);
}

/* ---------------- spectrum ---------------- */
SpectrumView::SpectrumView(QQuickItem *parent) : PlotBase(parent)
{
    setAcceptHoverEvents(true);
}

void SpectrumView::connectAnalyzer()
{
    connect(m_a, &Analyzer::spectrumUpdated, this, [this] { update(); });
}

void SpectrumView::hoverMoveEvent(QHoverEvent *e)
{
    m_cursorX = e->position().x();
    update();
}

void SpectrumView::hoverLeaveEvent(QHoverEvent *)
{
    m_cursorX = -1;
    update();
}

void SpectrumView::paint(QPainter *p)
{
    const double W = width(), H = height(), pw = W - kPadL, ph = H - kPadB;
    const double floor = m_a ? m_a->floorDbValue() : -140;
    p->fillRect(boundingRect(), kBg);
    QFont font = p->font(); font.setPixelSize(10); p->setFont(font);
    p->setPen(QPen(kGrid, 1));
    const int step = floor <= -120 ? 20 : 10;
    for (int d = 0; d >= floor; d -= step) {
        double y = ph * d / floor;
        p->setPen(kGrid); p->drawLine(QPointF(kPadL, y), QPointF(W, y));
        p->setPen(kText); p->drawText(QRectF(0, std::clamp(y - 7, 0.0, ph - 14), kPadL - 5, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(d));
    }
    for (double f : freqTicks()) {
        double x = kPadL + uAt(f) * pw;
        p->setPen(kGrid); p->drawLine(QPointF(x, 0), QPointF(x, ph));
        p->setPen(kText); p->drawText(QRectF(x - 25, ph + 3, 50, 14), Qt::AlignCenter, fmtFreq(f));
    }
    const sc_spectrum *s = m_a ? m_a->spectrum() : nullptr;
    if (!m_a || !m_a->running() || !s || !s->primed) {
        p->setPen(kText); font.setPixelSize(14); p->setFont(font);
        p->drawText(QRectF(kPadL, 0, pw, ph), Qt::AlignCenter, QStringLiteral("Press Start"));
        return;
    }
    const double df = s->sample_rate / s->n;
    const int K = s->n / 2;
    auto trace = [&](const double *db, const QColor &c, double w) {
        QPainterPath path;
        const int cols = int(pw);
        for (int i = 0; i < cols; i++) {
            int a = int(std::lround(freqAt(double(i) / cols) / df)), b = int(std::lround(freqAt(double(i + 1) / cols) / df)) - 1;
            a = std::clamp(a, 1, K); b = std::clamp(b, a, K);
            double m = -1e9;
            for (int k = a; k <= b; k++) m = std::max(m, db[k]);
            double y = std::clamp(ph * m / floor, 0.0, ph);
            if (i == 0) path.moveTo(kPadL, y); else path.lineTo(kPadL + i, y);
        }
        p->setPen(QPen(c, w)); p->setBrush(Qt::NoBrush); p->drawPath(path);
    };
    p->setClipRect(QRectF(kPadL, 0, pw, ph));
    if (m_a->peakHoldOn()) trace(s->hold_db, kHold, 1);
    trace(s->avg_db, kTrace, 1.5);
    p->setClipping(false);

    if (m_cursorX >= kPadL && m_cursorX <= W) {
        double u = (m_cursorX - kPadL) / pw, f = freqAt(u);
        int k = std::clamp(int(std::lround(f / df)), 1, K);
        p->setPen(QPen(QColor(255, 255, 255, 120), 1));
        p->drawLine(QPointF(m_cursorX, 0), QPointF(m_cursorX, ph));
        QString label = QStringLiteral("%1 Hz  %2 dB").arg(qRound(f)).arg(s->avg_db[k], 0, 'f', 1);
        QRectF r(std::min(m_cursorX + 6, W - 130), 4, 124, 18);
        p->fillRect(r, QColor(0, 0, 0, 170));
        p->setPen(Qt::white); p->drawText(r, Qt::AlignCenter, label);
    }
}

/* ---------------- spectrogram ---------------- */
SpectrogramView::SpectrogramView(QQuickItem *parent) : PlotBase(parent) {}

void SpectrogramView::connectAnalyzer()
{
    connect(m_a, &Analyzer::spectrumUpdated, this, [this] { addColumn(); update(); });
    connect(m_a, &Analyzer::settingsChanged, this, [this] { m_img.fill(Qt::black); });
}

void SpectrogramView::geometryChange(const QRectF &n, const QRectF &o)
{
    PlotBase::geometryChange(n, o);
    const int w = std::max(1, int(n.width() - kPadL)), h = std::max(1, int(n.height()));
    if (m_img.width() != w || m_img.height() != h) {
        m_img = QImage(w, h, QImage::Format_RGB32);
        m_img.fill(Qt::black);
    }
}

void SpectrogramView::addColumn()
{
    const sc_spectrum *s = m_a ? m_a->spectrum() : nullptr;
    if (!s || m_img.isNull()) return;
    const int w = m_img.width(), h = m_img.height(), K = s->n / 2;
    const double df = s->sample_rate / s->n, floor = m_a->floorDbValue();
    const QRgb *L = lut();
    for (int y = 0; y < h; y++) {
        QRgb *row = reinterpret_cast<QRgb *>(m_img.scanLine(y));
        std::memmove(row, row + 1, sizeof(QRgb) * size_t(w - 1));
        int r = h - 1 - y;
        int a = int(std::lround(freqAt(double(r) / h) / df)), b = int(std::lround(freqAt(double(r + 1) / h) / df)) - 1;
        a = std::clamp(a, 1, K); b = std::clamp(b, a, K);
        double m = -1e9;
        for (int k = a; k <= b; k++) m = std::max(m, s->cur_db[k]);
        int v = std::clamp(int(255 * (1 - m / floor)), 0, 255);
        row[w - 1] = L[v];
    }
}

void SpectrogramView::paint(QPainter *p)
{
    p->fillRect(boundingRect(), kBg);
    p->drawImage(QPointF(kPadL, 0), m_img);
    QFont font = p->font(); font.setPixelSize(10); p->setFont(font);
    const double H = height();
    for (double f : freqTicks()) {
        double y = H - uAt(f) * H;
        p->setPen(kText);
        p->drawLine(QPointF(kPadL - 4, y), QPointF(kPadL, y));
        p->drawText(QRectF(0, std::clamp(y - 7, 0.0, H - 14), kPadL - 6, 14), Qt::AlignRight | Qt::AlignVCenter, fmtFreq(f));
    }
}

/* ---------------- echo profile ---------------- */
EchoView::EchoView(QQuickItem *parent) : PlotBase(parent) {}

void EchoView::connectAnalyzer()
{
    connect(m_a, &Analyzer::pingUpdated, this, [this] { update(); });
}

void EchoView::paint(QPainter *p)
{
    const double W = width(), H = height(), pw = W - kPadL, ph = H - kPadB;
    p->fillRect(boundingRect(), kBg);
    QFont font = p->font(); font.setPixelSize(10); p->setFont(font);
    const sc_ping *P = m_a ? m_a->lastPing() : nullptr;
    if (!P) {
        p->setPen(kText); font.setPixelSize(14); p->setFont(font);
        p->drawText(boundingRect(), Qt::AlignCenter,
                    m_a && m_a->running() ? QStringLiteral("Press Ping to send a chirp and see the echoes") : QStringLiteral("Start audio, then press Ping"));
        return;
    }
    const double floor = -60, x0 = -0.3, x1 = P->p.range_m, mps = P->p.c / 2 / P->sample_rate;
    auto xOf = [&](double m) { return kPadL + (m - x0) / (x1 - x0) * pw; };
    auto yOf = [&](double d) { return std::clamp(ph * d / floor, 0.0, ph); };
    for (int d = 0; d >= floor; d -= 10) {
        double y = yOf(d);
        p->setPen(kGrid); p->drawLine(QPointF(kPadL, y), QPointF(W, y));
        p->setPen(kText); p->drawText(QRectF(0, std::clamp(y - 7, 0.0, ph - 14), kPadL - 5, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(d));
    }
    const double st = x1 > 12 ? 2 : x1 > 4 ? 1 : 0.5;
    for (double m = 0; m <= x1 + 1e-9; m += st) {
        double x = xOf(m);
        p->setPen(kGrid); p->drawLine(QPointF(x, 0), QPointF(x, ph));
        p->setPen(kText); p->drawText(QRectF(x - 25, ph + 3, 50, 14), Qt::AlignCenter, QString::number(m) + (m == 0 ? QStringLiteral(" m") : QString()));
    }
    const long j0 = std::max(0L, long(std::floor(P->jd + x0 / mps)));
    const long j1 = std::min(long(P->n) - 1, long(std::ceil(P->jd + x1 / mps)));
    const double ref = P->env[P->jd] > 0 ? P->env[P->jd] : 1e-30;
    QPainterPath path;
    for (long j = j0; j <= j1; j++) {
        double m = (j - long(P->jd)) * mps, d = 20 * std::log10(P->env[j] / ref + 1e-12);
        if (j == j0) path.moveTo(xOf(m), yOf(d)); else path.lineTo(xOf(m), yOf(d));
    }
    p->setClipRect(QRectF(kPadL, 0, pw, ph));
    p->setPen(QPen(kTrace, 1.5)); p->drawPath(path);
    p->setClipping(false);
    for (int i = 0; i < P->necho; i++) {
        QPointF c(xOf(P->echoes[i].metres), yOf(P->echoes[i].db));
        p->setPen(Qt::NoPen); p->setBrush(kMark); p->drawEllipse(c, 3.5, 3.5);
        p->setPen(kMark); p->drawText(QRectF(c.x() - 30, c.y() - 18, 60, 14), Qt::AlignCenter, QString::number(P->echoes[i].metres, 'f', 2));
    }
}

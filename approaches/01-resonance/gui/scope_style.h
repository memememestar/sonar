// Shared look for the SoundScope-style prototype apps (same colours as SoundScope / VitalScope).
#pragma once
#include <QColor>
#include <QPainter>
#include <QQuickPaintedItem>
#include <algorithm>
#include <cmath>

namespace scope {
inline const QColor kBg(0x0d, 0x13, 0x1b), kGrid(0x1f, 0x2b, 0x38), kText(0x7d, 0x8f, 0xa3),
    kAccent(0x4f, 0xd1, 0xc5), kPink(0xf6, 0x87, 0xb3), kWarn(0xf6, 0xad, 0x55), kDim(0x5a, 0x6b, 0x7e),
    kBand(0x17, 0x2a, 0x30), kRed(0xf5, 0x65, 0x65);
constexpr double kPadL = 48, kPadB = 22, kPadT = 22, kPadR = 12;

// background + title; returns the plot rectangle
inline QRectF frame(QPainter *p, const QRectF &bounds, const QString &title, const QString &right = QString())
{
    p->fillRect(bounds, kBg);
    QRectF plot(kPadL, kPadT, bounds.width() - kPadL - kPadR, bounds.height() - kPadT - kPadB);
    QFont f = p->font(); f.setPixelSize(11); p->setFont(f);
    p->setPen(kText);
    p->drawText(QRectF(kPadL, 2, plot.width(), kPadT - 4), Qt::AlignLeft | Qt::AlignVCenter, title);
    if (!right.isEmpty())
        p->drawText(QRectF(kPadL, 2, plot.width(), kPadT - 4), Qt::AlignRight | Qt::AlignVCenter, right);
    return plot;
}

// horizontal grid line + label on the left axis
inline void ytick(QPainter *p, const QRectF &r, double y, const QString &label)
{
    p->setPen(kGrid); p->drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
    p->setPen(kText); p->drawText(QRectF(0, y - 8, kPadL - 4, 16), Qt::AlignRight | Qt::AlignVCenter, label);
}
// vertical grid line + label under the plot
inline void xtick(QPainter *p, const QRectF &r, double x, const QString &label)
{
    p->setPen(kGrid); p->drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
    p->setPen(kText); p->drawText(QRectF(x - 30, r.bottom() + 2, 60, kPadB - 4), Qt::AlignCenter, label);
}

// black -> purple -> orange -> yellow (the "inferno"-like map SoundScope uses), t in 0..1
inline QRgb heat(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    static const double s[5][3] = { { 0, 0, 0 }, { 60, 15, 110 }, { 185, 50, 100 }, { 245, 140, 30 }, { 252, 250, 165 } };
    double x = t * 4; int i = std::min(3, int(x)); double f = x - i;
    return qRgb(int(s[i][0] + f * (s[i + 1][0] - s[i][0])), int(s[i][1] + f * (s[i + 1][1] - s[i][1])),
                int(s[i][2] + f * (s[i + 1][2] - s[i][2])));
}

inline void centerText(QPainter *p, const QRectF &r, const QString &s)
{
    p->setPen(kText);
    p->drawText(r, Qt::AlignCenter, s);
}
} // namespace scope

// QML-visible plots, painted with QPainter from the C core's buffers.
#pragma once
#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>
#include "analyzer.h"

class PlotBase : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Analyzer *source READ analyzer WRITE setAnalyzer NOTIFY analyzerChanged)
public:
    explicit PlotBase(QQuickItem *parent = nullptr);
    Analyzer *analyzer() const { return m_a; }
    void setAnalyzer(Analyzer *a);
signals:
    void analyzerChanged();
protected:
    virtual void connectAnalyzer() {}
    // frequency axis helpers (u in [0,1])
    double freqAt(double u) const;
    double uAt(double f) const;
    QList<double> freqTicks() const;
    static QString fmtFreq(double f);
    QPointer<Analyzer> m_a;
};

class SpectrumView : public PlotBase {
    Q_OBJECT
public:
    explicit SpectrumView(QQuickItem *parent = nullptr);
    void paint(QPainter *p) override;
protected:
    void connectAnalyzer() override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
private:
    double m_cursorX = -1;
};

class SpectrogramView : public PlotBase {
    Q_OBJECT
public:
    explicit SpectrogramView(QQuickItem *parent = nullptr);
    void paint(QPainter *p) override;
protected:
    void connectAnalyzer() override;
    void geometryChange(const QRectF &n, const QRectF &o) override;
private:
    void addColumn();
    QImage m_img;
};

class EchoView : public PlotBase {
    Q_OBJECT
public:
    explicit EchoView(QQuickItem *parent = nullptr);
    void paint(QPainter *p) override;
protected:
    void connectAnalyzer() override;
};

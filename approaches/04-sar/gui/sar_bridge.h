// SARScope: Qt bridge over the approach-4 C core (core/sc_vna.c, core/sc_sar.c) and the shared
// SoundScope audio + chirp ping (mac/core). Signal processing stays in the C core; this file only
// sequences pings, keeps the scan in memory and turns results into pictures.
#pragma once
#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <vector>

extern "C" {
#include "sc_audio.h"
#include "sc_dsp.h"
#include "sc_ping.h"
#include "sc_sar.h"
#include "sc_vna.h"
}

class Sar : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY devicesChanged)
    Q_PROPERTY(int defaultInput READ defaultInput NOTIFY devicesChanged)
    Q_PROPERTY(int defaultOutput READ defaultOutput NOTIFY devicesChanged)
    Q_PROPERTY(bool audioOn READ audioOn NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // settings
    Q_PROPERTY(bool simulate MEMBER m_simulate NOTIFY settingsChanged)
    Q_PROPERTY(double f0 MEMBER m_f0 NOTIFY settingsChanged)
    Q_PROPERTY(double f1 MEMBER m_f1 NOTIFY settingsChanged)
    Q_PROPERTY(double rangeM MEMBER m_range NOTIFY settingsChanged)
    Q_PROPERTY(int nPos MEMBER m_nPos NOTIFY settingsChanged)
    Q_PROPERTY(double stepCm MEMBER m_stepCm NOTIFY settingsChanged)
    Q_PROPERTY(int avg MEMBER m_avg NOTIFY settingsChanged)
    Q_PROPERTY(bool removeWall READ removeWall WRITE setRemoveWall NOTIFY settingsChanged)
    Q_PROPERTY(double dbRange READ dbRange WRITE setDbRange NOTIFY settingsChanged)
    // simulator scene
    Q_PROPERTY(double simWall MEMBER m_wall NOTIFY settingsChanged)
    Q_PROPERTY(double t1x MEMBER m_t1x NOTIFY settingsChanged)
    Q_PROPERTY(double t1y MEMBER m_t1y NOTIFY settingsChanged)
    Q_PROPERTY(double t2x MEMBER m_t2x NOTIFY settingsChanged)
    Q_PROPERTY(double t2y MEMBER m_t2y NOTIFY settingsChanged)
    Q_PROPERTY(bool t2on MEMBER m_t2on NOTIFY settingsChanged)
    // results
    Q_PROPERTY(int positionsDone READ positionsDone NOTIFY updated)
    Q_PROPERTY(double nextX READ nextX NOTIFY updated)
    Q_PROPERTY(bool hasImage READ hasImage NOTIFY updated)
    Q_PROPERTY(double peakX READ peakX NOTIFY updated)
    Q_PROPERTY(double peakY READ peakY NOTIFY updated)
    Q_PROPERTY(double lastSnr READ lastSnr NOTIFY updated)
    Q_PROPERTY(double lastDirectMs READ lastDirectMs NOTIFY updated)
    Q_PROPERTY(QString echoes READ echoes NOTIFY updated)

public:
    explicit Sar(QObject *parent = nullptr);
    ~Sar() override;

    QStringList inputDevices() const { return m_inputs; }
    QStringList outputDevices() const { return m_outputs; }
    int defaultInput() const { return m_defIn; }
    int defaultOutput() const { return m_defOut; }
    bool audioOn() const { return m_audioOn; }
    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    bool removeWall() const { return m_meansub; }
    void setRemoveWall(bool b) { m_meansub = b; emit settingsChanged(); rebuildImage(); }
    double dbRange() const { return m_db; }
    void setDbRange(double d) { m_db = d; emit settingsChanged(); rebuildImage(); }
    int positionsDone() const { return int(m_pos.size()); }
    double nextX() const { return m_pos.size() * m_stepCm / 100; }
    bool hasImage() const { return !image.isNull(); }
    double peakX() const { return m_peakX; }
    double peakY() const { return m_peakY; }
    double lastSnr() const { return m_lastSnr; }
    double lastDirectMs() const { return m_lastDirectMs; }
    QString echoes() const { return m_echoes; }
    bool simulateMode() const { return m_simulate; }

    // for the views
    QImage image, bscan;
    double imgX0 = 0, imgX1 = 1, imgY0 = 0.2, imgY1 = 4, bsX0 = 0, bsX1 = 1, bsR = 4;
    QVector<double> scanX;                 // positions measured
    QVector<float> profDist, profDb;       // last range profile, dB re direct
    double wallY() const { return m_simulate ? m_wall : 0; }
    QVector<QPointF> trueTargets() const;

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void openAudio(int input, int output);
    Q_INVOKABLE void closeAudio();
    Q_INVOKABLE void testPing();
    Q_INVOKABLE void measureHere();
    Q_INVOKABLE void undoLast();
    Q_INVOKABLE void clearScan();
    Q_INVOKABLE void runSimScan();
    Q_INVOKABLE void moveTargetTo(double x, double y);   // simulator: click on the picture

signals:
    void devicesChanged();
    void stateChanged();
    void statusChanged();
    void settingsChanged();
    void updated();

private:
    struct Pos { double x; sc_vna v; };
    void tick();
    void setStatus(const QString &s);
    void setBusy(bool b) { if (m_busy != b) { m_busy = b; emit stateChanged(); } }
    bool simCapture(double xk, sc_vna *out);
    void addPosition(double x, sc_vna &v);
    void showProfile(const sc_vna &v);
    void rebuildImage();
    void freeScan();

    QStringList m_inputs, m_outputs;
    int m_defIn = 0, m_defOut = 0;
    bool m_audioOn = false, m_busy = false;
    QString m_status, m_echoes;
    bool m_simulate = true, m_meansub = true, m_t2on = true;
    double m_f0 = 2000, m_f1 = 8000, m_len = 0.1, m_range = 4, m_stepCm = 2, m_db = 25, m_c = 343;
    int m_nPos = 41, m_avg = 2;
    double m_wall = 0.6, m_t1x = 0.25, m_t1y = 1.4, m_t2x = 0.75, m_t2y = 2.0;
    double m_peakX = 0, m_peakY = 0, m_lastSnr = 0, m_lastDirectMs = 0;

    std::vector<Pos> m_pos;
    QTimer m_timer;
    // live ping sequencing
    enum Job { None, Test, Measure } m_job = None;
    sc_ping m_ping{};
    bool m_pinging = false;
    int m_pingsLeft = 0, m_pingsDone = 0;
    sc_vna m_acc{};
    QElapsedTimer m_wait;
    double m_waitMs = 0;
    // simulated scan animation
    int m_simK = -1;
    unsigned m_seed = 1;
};

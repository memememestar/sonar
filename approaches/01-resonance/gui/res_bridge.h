// ResonanceScope: Qt bridge over the approach-1 C core (res_core.c, res_audio.c). No DSP here.
#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <vector>

extern "C" {
#include "res_audio.h"
#include "res_core.h"
}

class Resonance : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY devicesChanged)
    Q_PROPERTY(int defaultInput READ defaultInput NOTIFY devicesChanged)
    Q_PROPERTY(int defaultOutput READ defaultOutput NOTIFY devicesChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // settings
    Q_PROPERTY(double amp MEMBER m_amp NOTIFY settingsChanged)
    Q_PROPERTY(int readings MEMBER m_readings NOTIFY settingsChanged)
    Q_PROPERTY(bool simulate MEMBER m_simulate NOTIFY settingsChanged)
    Q_PROPERTY(bool simPerson READ simPerson WRITE setSimPerson NOTIFY settingsChanged)
    Q_PROPERTY(double simShiftPct READ simShiftPct WRITE setSimShiftPct NOTIFY settingsChanged)
    Q_PROPERTY(bool simFast MEMBER m_simFast NOTIFY settingsChanged)
    // results
    Q_PROPERTY(int phase READ phase NOTIFY updated)          // 0 idle, 1 warming up, 2 calibrating, 3 monitoring
    Q_PROPERTY(int calibCount READ calibCount NOTIFY updated)
    Q_PROPERTY(bool present READ present NOTIFY updated)
    Q_PROPERTY(double z READ z NOTIFY updated)
    Q_PROPERTY(double threshold READ threshold NOTIFY updated)
    Q_PROPERTY(double snr READ snr NOTIFY updated)
    Q_PROPERTY(double changeDb READ changeDb NOTIFY updated)
    Q_PROPERTY(double worstHz READ worstHz NOTIFY updated)
    Q_PROPERTY(double seconds READ seconds NOTIFY updated)
    Q_PROPERTY(double readingSeconds READ readingSeconds NOTIFY updated)
    Q_PROPERTY(double nextReadingIn READ nextReadingIn NOTIFY progress)

public:
    explicit Resonance(QObject *parent = nullptr);
    ~Resonance() override;

    QStringList inputDevices() const { return m_inputs; }
    QStringList outputDevices() const { return m_outputs; }
    int defaultInput() const { return m_defIn; }
    int defaultOutput() const { return m_defOut; }
    bool running() const { return m_running; }
    QString status() const { return m_status; }
    bool simPerson() const { return m_simPerson; }
    void setSimPerson(bool b);
    double simShiftPct() const { return m_simShift; }
    void setSimShiftPct(double v);
    int phase() const { return m_phase; }
    int calibCount() const { return m_det ? res_detector_baseline_count(m_det) : 0; }
    bool present() const { return m_score.present; }
    double z() const { return m_score.z; }
    double threshold() const { return m_score.threshold; }
    double snr() const { return m_snr; }
    double changeDb() const { return m_score.rms_db; }
    double worstHz() const { return m_worstHz; }
    double seconds() const { return m_t; }
    double readingSeconds() const { return m_probe ? res_probe_seconds_per_reading(m_probe) : 2.7; }
    double nextReadingIn() const;

    // for the views
    QVector<double> freqs, level, baseMean, baseSpread, delta;
    struct Hist { double t, z, thr; bool present, truth; };
    QVector<Hist> hist;

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void start(int input, int output);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void recalibrate();
    void fastForward(double seconds);

signals:
    void devicesChanged();
    void runningChanged();
    void statusChanged();
    void settingsChanged();
    void updated();
    void progress();

private:
    void tick();
    void feedPeriod(const float *x);
    void onReading(const res_reading &rd);
    void setStatus(const QString &s);
    void applySim();

    QStringList m_inputs, m_outputs;
    int m_defIn = 0, m_defOut = 0;
    bool m_running = false;
    QString m_status;
    double m_amp = 0.5;
    int m_readings = 12;
    bool m_simulate = false, m_simPerson = false, m_simFast = true;
    double m_simShift = 0.2;

    res_probe *m_probe = nullptr;
    res_detector *m_det = nullptr;
    res_room *m_room = nullptr;
    res_score m_score{};
    int m_phase = 0;
    double m_snr = 0, m_worstHz = 0, m_t = 0;
    double m_sr = 48000;
    uint32_t m_n = 0;
    uint64_t m_pos = 0;          // live: next mic frame to read
    double m_simPeriods = 0;     // sim: periods produced
    int m_periodsInReading = 0;
    QTimer m_timer;
    QElapsedTimer m_clock;
    std::vector<float> m_x, m_y;
    QVector<double> m_rawSum;
};

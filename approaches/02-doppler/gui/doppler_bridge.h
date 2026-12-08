// DopplerScope: Qt bridge over the approach-2 C core (src/sc_doppler.c) and the shared SoundScope
// audio I/O (mac/core/sc_audio.c). All signal processing stays in the C core.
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
#include "sc_doppler.h"
}

class Doppler : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY devicesChanged)
    Q_PROPERTY(int defaultInput READ defaultInput NOTIFY devicesChanged)
    Q_PROPERTY(int defaultOutput READ defaultOutput NOTIFY devicesChanged)
    // the chosen mic / speaker, shared by every window of the app
    Q_PROPERTY(int inputIndex READ inputIndex NOTIFY devicesChanged)
    Q_PROPERTY(int outputIndex READ outputIndex NOTIFY devicesChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // settings
    Q_PROPERTY(double tone READ tone WRITE setTone NOTIFY settingsChanged)
    Q_PROPERTY(double amp READ amp WRITE setAmp NOTIFY settingsChanged)
    Q_PROPERTY(double vmax MEMBER m_vmax NOTIFY settingsChanged)
    Q_PROPERTY(double detectDb READ detectDb WRITE setDetectDb NOTIFY settingsChanged)
    Q_PROPERTY(bool simulate READ simulate WRITE setSimulate NOTIFY settingsChanged)
    // simulator (live adjustable)
    Q_PROPERTY(int simMode MEMBER m_simMode NOTIFY settingsChanged)        // 0 auto walk, 1 still, 2 toward, 3 away, 4 nobody
    Q_PROPERTY(double simSpeed MEMBER m_simSpeed NOTIFY settingsChanged)
    Q_PROPERTY(double simEchoDb MEMBER m_simEchoDb NOTIFY settingsChanged)
    Q_PROPERTY(double simRange READ simRange NOTIFY updated)
    Q_PROPERTY(double simTrueSpeed READ simTrueSpeed NOTIFY updated)
    // results
    Q_PROPERTY(bool valid READ valid NOTIFY updated)
    Q_PROPERTY(bool motion READ motion NOTIFY updated)
    Q_PROPERTY(double speed READ speed NOTIFY updated)
    Q_PROPERTY(double snr READ snr NOTIFY updated)
    Q_PROPERTY(double carrierDb READ carrierDb NOTIFY updated)
    Q_PROPERTY(double peakDbc READ peakDbc NOTIFY updated)
    Q_PROPERTY(double seconds READ seconds NOTIFY updated)
    Q_PROPERTY(QString details READ details NOTIFY updated)
    Q_PROPERTY(int motionCount READ motionCount NOTIFY updated)

public:
    explicit Doppler(QObject *parent = nullptr);
    ~Doppler() override;

    QStringList inputDevices() const { return m_inputs; }
    QStringList outputDevices() const { return m_outputs; }
    int defaultInput() const { return m_defIn; }
    int defaultOutput() const { return m_defOut; }
    int inputIndex() const { return m_in; }
    int outputIndex() const { return m_out; }
    bool running() const { return m_running; }
    QString status() const { return m_status; }
    double amp() const { return m_amp; }
    void setAmp(double a);
    // Settings can change while running: tone, sensitivity, simulate and devices restart the
    // detector (and audio, if needed) a moment later, so the run carries on with the new values.
    double tone() const { return m_f0; }
    void setTone(double f);
    double detectDb() const { return m_detectDb; }
    void setDetectDb(double d);
    bool simulate() const { return m_simulate; }
    void setSimulate(bool s);
    Q_INVOKABLE void setDevices(int input, int output);
    double simRange() const { return m_simR; }
    double simTrueSpeed() const { return m_simV; }
    bool valid() const { return m_valid; }
    bool motion() const { return m_valid && m_fr.motion; }
    double speed() const { return m_fr.v_mps; }
    double snr() const { return m_fr.snr_db; }
    double carrierDb() const { return m_fr.carrier_db; }
    double peakDbc() const { return m_fr.peak_dbc; }
    double seconds() const { return m_fr.t; }
    QString details() const { return m_details; }
    int motionCount() const { return m_motionCount; }
    double vmax() const { return m_vmax; }

    // for the views
    QVector<float> specV, specDb;       // current Doppler spectrum: speed (m/s) and level (dB re floor)
    QImage waterfall;                   // columns = time (newest right), rows = speed (+vmax top)
    QVector<float> histV, histTrue;     // speed history (NaN = no motion), true sim speed
    QVector<char> histMotion;
    static constexpr int kHist = 300;   // columns (0.1 s each = 30 s)

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void start(int input, int output);
    Q_INVOKABLE void stop();
    void fastForward(double seconds);

signals:
    void devicesChanged();
    void runningChanged();
    void statusChanged();
    void settingsChanged();
    void updated();

private:
    void tick();
    void simulateChunk(float *x, uint32_t n);
    void feed(const float *x, uint32_t n);
    void analyze();
    void setStatus(const QString &s);
    void restartSoon();

    QStringList m_inputs, m_outputs;
    int m_defIn = 0, m_defOut = 0;
    bool m_running = false, m_valid = false;
    QString m_status, m_details;
    double m_f0 = 1500, m_amp = 0.3, m_vmax = 2, m_detectDb = 15;
    bool m_simulate = false;
    int m_simMode = 0;
    double m_simSpeed = 1.0, m_simEchoDb = -50;

    sc_doppler *m_d = nullptr;
    sc_dop_frame m_fr{};
    double m_sr = 48000, m_fed = 0, m_lastAn = 0;
    uint64_t m_rd = 0;
    QTimer m_timer, m_restart;
    int m_in = -1, m_out = -1;
    QElapsedTimer m_clock;
    std::vector<float> m_buf;
    int m_motionCount = 0;
    // simulator state
    double m_simT = 0, m_simR = 2.5, m_simV = 0, m_simPhase = 0;
    unsigned m_seed = 1;
};

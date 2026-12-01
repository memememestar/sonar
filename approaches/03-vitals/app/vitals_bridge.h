// Thin Qt bridge over the C core (core/sc_vitals.c, core/vt_audio.c). No signal processing here.
#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVector>

extern "C" {
#include "sc_vitals.h"
#include "sc_wav.h"
#include "vt_audio.h"
}

class Vitals : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY devicesChanged)
    Q_PROPERTY(int defaultInput READ defaultInput NOTIFY devicesChanged)
    Q_PROPERTY(int defaultOutput READ defaultOutput NOTIFY devicesChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // settings (applied on Start)
    Q_PROPERTY(QString tones MEMBER m_tones NOTIFY settingsChanged)
    Q_PROPERTY(double amp READ amp WRITE setAmp NOTIFY settingsChanged)
    Q_PROPERTY(double windowS MEMBER m_window NOTIFY settingsChanged)
    Q_PROPERTY(bool simulate MEMBER m_simulate NOTIFY settingsChanged)
    Q_PROPERTY(bool simPerson MEMBER m_simPerson NOTIFY settingsChanged)
    Q_PROPERTY(double simEchoDb MEMBER m_simEchoDb NOTIFY settingsChanged)
    // results
    Q_PROPERTY(bool valid READ valid NOTIFY updated)
    Q_PROPERTY(bool breathing READ breathing NOTIFY updated)
    Q_PROPERTY(double breathRate READ breathRate NOTIFY updated)
    Q_PROPERTY(double breathSnr READ breathSnr NOTIFY updated)
    Q_PROPERTY(bool heartFound READ heartFound NOTIFY updated)
    Q_PROPERTY(double heartRate READ heartRate NOTIFY updated)
    Q_PROPERTY(double heartSnr READ heartSnr NOTIFY updated)
    Q_PROPERTY(bool motion READ motion NOTIFY updated)
    Q_PROPERTY(double seconds READ seconds NOTIFY updated)
    Q_PROPERTY(double detectDb READ detectDb CONSTANT)
    Q_PROPERTY(QString details READ details NOTIFY updated)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(QString saveFolder READ saveFolder CONSTANT)

public:
    explicit Vitals(QObject *parent = nullptr);
    ~Vitals() override;

    QStringList inputDevices() const { return m_inputs; }
    QStringList outputDevices() const { return m_outputs; }
    int defaultInput() const { return m_defIn; }
    int defaultOutput() const { return m_defOut; }
    bool running() const { return m_running; }
    QString status() const { return m_status; }
    double amp() const { return m_amp; }
    void setAmp(double a);
    bool valid() const { return m_res.valid; }
    bool breathing() const { return m_res.breathing; }
    double breathRate() const { return m_res.breath_bpm; }
    double breathSnr() const { return m_res.breath_snr_db; }
    bool heartFound() const { return m_res.heart_found; }
    double heartRate() const { return m_res.heart_bpm; }
    double heartSnr() const { return m_res.heart_snr_db; }
    bool motion() const { return m_res.motion > 1; }
    double seconds() const { return m_res.seconds; }
    double detectDb() const { return m_params.detect_db; }
    QString details() const { return m_details; }
    bool recording() const { return m_rec.fp != nullptr; }
    QString saveFolder() const;

    // for the views (copies of the last analysis)
    QVector<float> raw, breath, heart, spec, iqRe, iqIm;
    double breathHz() const { return m_res.valid ? m_res.breath_bpm / 60 : 0; }
    double heartHz() const { return m_res.valid ? m_res.heart_bpm / 60 : 0; }
    const sc_vitals_params &params() const { return m_params; }

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void start(int input, int output);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void startRecording();
    Q_INVOKABLE void stopRecording();
    Q_INVOKABLE void openSaveFolder();
    // headless self-test: feed `seconds` of simulated data at once and analyse
    void fastForward(double seconds);

signals:
    void devicesChanged();
    void runningChanged();
    void statusChanged();
    void settingsChanged();
    void updated();
    void recordingChanged();

private:
    void tick();
    void feed(const float *x, uint32_t n);
    void analyze();
    void setStatus(const QString &s);

    QStringList m_inputs, m_outputs;
    int m_defIn = 0, m_defOut = 0;
    bool m_running = false;
    QString m_status, m_details;
    QString m_tones = QStringLiteral("1500, 1700");
    double m_amp = 0.3, m_window = 30;
    bool m_simulate = false, m_simPerson = true;
    double m_simEchoDb = -40;

    sc_vitals_params m_params;
    sc_vitals *m_v = nullptr;
    sc_vitals_result m_res{};
    sc_vitals_sim m_sim{};
    double m_sr = 48000;
    double m_refPhase[SC_VT_MAX_TONES] = {};
    sc_wav m_rec{};
    QTimer m_timer;
    QElapsedTimer m_clock;
    double m_fed = 0, m_lastAnalysis = 0;
    std::vector<float> m_buf, m_ref, m_st;
};

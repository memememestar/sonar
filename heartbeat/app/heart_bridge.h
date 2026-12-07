// Thin Qt bridge over the C core (core/hb_heart.c + approach 3 audio). No signal processing here.
#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <vector>

extern "C" {
#include "hb_heart.h"
#include "sc_wav.h"
#include "vt_audio.h"
}

class Heart : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY devicesChanged)
    Q_PROPERTY(int defaultInput READ defaultInput NOTIFY devicesChanged)
    Q_PROPERTY(int defaultOutput READ defaultOutput NOTIFY devicesChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // settings (tones/window applied on Start; volume and simulator live)
    Q_PROPERTY(QString tones MEMBER m_tones NOTIFY settingsChanged)
    Q_PROPERTY(double amp READ amp WRITE setAmp NOTIFY settingsChanged)
    Q_PROPERTY(double windowS MEMBER m_window NOTIFY settingsChanged)
    Q_PROPERTY(bool simulate MEMBER m_simulate NOTIFY settingsChanged)
    Q_PROPERTY(bool simPerson MEMBER m_simPerson NOTIFY settingsChanged)
    Q_PROPERTY(double simBpm MEMBER m_simBpm NOTIFY settingsChanged)
    Q_PROPERTY(bool simHold MEMBER m_simHold NOTIFY settingsChanged)
    Q_PROPERTY(double simEchoDb MEMBER m_simEchoDb NOTIFY settingsChanged)
    // results
    Q_PROPERTY(bool valid READ valid NOTIFY updated)
    Q_PROPERTY(int quality READ quality NOTIFY updated)          // 0 none, 1 weak, 2 good
    Q_PROPERTY(double bpm READ bpm NOTIFY updated)
    Q_PROPERTY(double bpmSpec READ bpmSpec NOTIFY updated)
    Q_PROPERTY(double bpmAcf READ bpmAcf NOTIFY updated)
    Q_PROPERTY(double snr READ snr NOTIFY updated)
    Q_PROPERTY(double regularity READ regularity NOTIFY updated)
    Q_PROPERTY(bool breathing READ breathing NOTIFY updated)
    Q_PROPERTY(double breathRate READ breathRate NOTIFY updated)
    Q_PROPERTY(bool motion READ motion NOTIFY updated)
    Q_PROPERTY(double levelDb READ levelDb NOTIFY updated)
    Q_PROPERTY(double seconds READ seconds NOTIFY updated)
    Q_PROPERTY(double goodDb READ goodDb CONSTANT)
    Q_PROPERTY(QString details READ details NOTIFY updated)
    Q_PROPERTY(QString hint READ hint NOTIFY updated)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(QString saveFolder READ saveFolder CONSTANT)

public:
    explicit Heart(QObject *parent = nullptr);
    ~Heart() override;

    QStringList inputDevices() const { return m_inputs; }
    QStringList outputDevices() const { return m_outputs; }
    int defaultInput() const { return m_defIn; }
    int defaultOutput() const { return m_defOut; }
    bool running() const { return m_running; }
    QString status() const { return m_status; }
    double amp() const { return m_amp; }
    void setAmp(double a);
    bool valid() const { return m_res.valid; }
    int quality() const { return m_res.quality; }
    double bpm() const { return m_res.bpm; }
    double bpmSpec() const { return m_res.bpm_spec; }
    double bpmAcf() const { return m_res.bpm_acf; }
    double snr() const { return m_res.snr_db; }
    double regularity() const { return m_res.acf; }
    bool breathing() const { return m_res.breathing; }
    double breathRate() const { return m_res.breath_bpm; }
    bool motion() const { return m_res.motion; }
    double levelDb() const { return m_res.level_db; }
    double seconds() const { return m_res.valid ? m_res.seconds : (m_h ? hb_seconds(m_h) : 0); }
    double goodDb() const { return m_params.good_db; }
    QString details() const { return m_details; }
    QString hint() const { return m_hint; }
    bool recording() const { return m_rec.fp != nullptr; }
    QString saveFolder() const;

    // for the views (copies of the last analysis)
    QVector<float> pulse, spec;
    QVector<float> histT, histBpm;   // trend: time (s since start) and bpm (0 = no reading)
    QVector<int> histQ;
    const hb_params &params() const { return m_params; }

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
    void applySim();
    void setStatus(const QString &s);

    QStringList m_inputs, m_outputs;
    int m_defIn = 0, m_defOut = 0;
    bool m_running = false;
    QString m_status, m_details, m_hint;
    QString m_tones = QStringLiteral("16000, 16500");
    double m_amp = 0.2, m_window = 20;
    bool m_simulate = false, m_simPerson = true, m_simHold = false;
    double m_simBpm = 72, m_simEchoDb = -20;

    hb_params m_params;
    hb *m_h = nullptr;
    hb_result m_res{};
    hb_sim m_sim{};
    double m_sr = 48000;
    double m_refPhase[SC_VT_MAX_TONES] = {};
    sc_wav m_rec{};
    QTimer m_timer;
    QElapsedTimer m_clock;
    double m_fed = 0, m_lastAnalysis = 0;
    std::vector<float> m_buf, m_ref, m_st;
};

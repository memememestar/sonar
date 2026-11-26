// Thin Qt bridge over the C core. All signal processing lives in core/*.c.
#pragma once
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QElapsedTimer>
#include <vector>

extern "C" {
#include "sc_audio.h"
#include "sc_dsp.h"
#include "sc_ping.h"
#include "sc_wav.h"
}

class Analyzer : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY devicesChanged)
    Q_PROPERTY(int defaultInput READ defaultInput NOTIFY devicesChanged)
    Q_PROPERTY(int defaultOutput READ defaultOutput NOTIFY devicesChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(int sampleRate READ sampleRate NOTIFY runningChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(int fftSize READ fftSize WRITE setFftSize NOTIFY settingsChanged)
    Q_PROPERTY(double smoothing MEMBER m_smoothing NOTIFY settingsChanged)
    Q_PROPERTY(bool peakHold MEMBER m_peakHold NOTIFY settingsChanged)
    Q_PROPERTY(bool logAxis MEMBER m_logAxis NOTIFY settingsChanged)
    Q_PROPERTY(double floorDb MEMBER m_floorDb NOTIFY settingsChanged)
    Q_PROPERTY(bool frozen MEMBER m_frozen NOTIFY settingsChanged)
    Q_PROPERTY(QString peakText READ peakText NOTIFY spectrumUpdated)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(double recordSeconds READ recordSeconds NOTIFY spectrumUpdated)
    Q_PROPERTY(QString saveFolder READ saveFolder CONSTANT)
    Q_PROPERTY(QString pingText READ pingText NOTIFY pingUpdated)
    Q_PROPERTY(bool hasPing READ hasPing NOTIFY pingUpdated)
    Q_PROPERTY(bool autoPing READ autoPing WRITE setAutoPing NOTIFY autoPingChanged)
    Q_PROPERTY(bool toneOn READ toneOn NOTIFY toneChanged)

public:
    explicit Analyzer(QObject *parent = nullptr);
    ~Analyzer() override;

    QStringList inputDevices() const { return m_inputs; }
    QStringList outputDevices() const { return m_outputs; }
    int defaultInput() const { return m_defIn; }
    int defaultOutput() const { return m_defOut; }
    bool running() const { return m_running; }
    int sampleRate() const { return int(m_sr); }
    QString status() const { return m_status; }
    int fftSize() const { return m_fft; }
    void setFftSize(int n);
    QString peakText() const { return m_peakText; }
    bool recording() const { return m_rec.fp != nullptr; }
    double recordSeconds() const { return m_sr ? double(m_rec.frames) / m_sr : 0; }
    QString saveFolder() const;
    QString pingText() const { return m_pingText; }
    bool hasPing() const { return m_ping.env != nullptr; }
    bool autoPing() const { return m_autoPing; }
    void setAutoPing(bool on);
    bool toneOn() const { return m_toneOn; }

    // for the views
    const sc_spectrum *spectrum() const { return m_spec; }
    const sc_ping *lastPing() const { return m_ping.env ? &m_ping : nullptr; }
    bool logAxisOn() const { return m_logAxis; }
    bool peakHoldOn() const { return m_peakHold; }
    double floorDbValue() const { return m_floorDb; }
    double nyquist() const { return m_sr > 0 ? m_sr / 2 : 24000; }

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void start(int input, int output);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void startRecording();
    Q_INVOKABLE void stopRecording();
    Q_INVOKABLE void ping(double f0, double f1, double lengthMs, double rangeM);
    Q_INVOKABLE void setTone(bool on, double freq);
    Q_INVOKABLE void savePing();
    Q_INVOKABLE void openSaveFolder();
    Q_INVOKABLE void resetHold();

signals:
    void devicesChanged();
    void runningChanged();
    void statusChanged();
    void settingsChanged();
    void spectrumUpdated();
    void recordingChanged();
    void pingUpdated();
    void autoPingChanged();
    void toneChanged();

private:
    void tick();
    void setStatus(const QString &s);
    QString newPath(const QString &prefix) const;

    QStringList m_inputs, m_outputs;
    int m_defIn = -1, m_defOut = -1;
    bool m_running = false;
    double m_sr = 0;
    QString m_status;
    int m_fft = 8192;
    double m_smoothing = 0.6;
    bool m_peakHold = false, m_logAxis = true, m_frozen = false;
    double m_floorDb = -140;
    QString m_peakText = QStringLiteral("–");
    sc_spectrum *m_spec = nullptr;
    std::vector<float> m_buf;
    QTimer m_timer;

    sc_wav m_rec{};
    uint64_t m_recNext = 0;

    sc_ping m_job{};
    bool m_jobActive = false;
    sc_ping m_ping{};
    sc_ping_params m_pingParams{};
    QString m_pingText;
    bool m_autoPing = false;
    QElapsedTimer m_sincePing;
    bool m_toneOn = false;
};

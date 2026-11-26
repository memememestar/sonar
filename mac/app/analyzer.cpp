#include "analyzer.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QStandardPaths>
#include <QUrl>
#include <cmath>
#include <cstring>

Analyzer::Analyzer(QObject *parent) : QObject(parent)
{
    if (sc_audio_init() != 0)
        setStatus(QStringLiteral("Audio system unavailable: %1").arg(sc_audio_last_error()));
    else
        setStatus(QStringLiteral("Pick a microphone and press Start. An iPhone shows up here once Continuity is on."));
    refreshDevices();
    m_pingParams = sc_ping_defaults();
    connect(&m_timer, &QTimer::timeout, this, &Analyzer::tick);
    m_timer.setTimerType(Qt::PreciseTimer);
}

Analyzer::~Analyzer()
{
    stop();
    sc_ping_free(&m_job);
    sc_ping_free(&m_ping);
    sc_spectrum_destroy(m_spec);
    sc_audio_shutdown();
}

void Analyzer::setStatus(const QString &s)
{
    if (s == m_status) return;
    m_status = s;
    emit statusChanged();
}

void Analyzer::refreshDevices()
{
    if (m_running) return;   // device list memory is owned by the audio context
    sc_audio_refresh_devices();
    m_inputs.clear(); m_outputs.clear(); m_defIn = m_defOut = 0;
    for (int i = 0; i < sc_audio_capture_count(); i++) {
        m_inputs << QString::fromUtf8(sc_audio_capture_name(i));
        if (sc_audio_capture_is_default(i)) m_defIn = i;
    }
    for (int i = 0; i < sc_audio_playback_count(); i++) {
        m_outputs << QString::fromUtf8(sc_audio_playback_name(i));
        if (sc_audio_playback_is_default(i)) m_defOut = i;
    }
    // Prefer an iPhone microphone (Continuity) if one is connected
    for (int i = 0; i < m_inputs.size(); i++)
        if (m_inputs[i].contains(QStringLiteral("iPhone"), Qt::CaseInsensitive)) { m_defIn = i; break; }
    emit devicesChanged();
}

void Analyzer::setFftSize(int n)
{
    if (n < 256 || (n & (n - 1))) return;
    m_fft = n;
    if (m_sr > 0) {
        sc_spectrum_destroy(m_spec);
        m_spec = sc_spectrum_create(m_fft, m_sr);
        m_buf.assign(size_t(m_fft), 0.f);
    }
    emit settingsChanged();
}

void Analyzer::start(int input, int output)
{
    if (m_running) stop();
    if (sc_audio_start(input, output, 0) != 0) {
        setStatus(QStringLiteral("Could not start audio: %1. If this is the first run, allow microphone access in System Settings › Privacy & Security › Microphone.")
                      .arg(QString::fromUtf8(sc_audio_last_error())));
        return;
    }
    m_sr = sc_audio_sample_rate();
    m_running = true;
    setFftSize(m_fft);
    const QString in = (input >= 0 && input < m_inputs.size()) ? m_inputs[input] : QStringLiteral("default input");
    QString s = QStringLiteral("%1 · %2 Hz · highest visible frequency %3 kHz")
                    .arg(in).arg(int(m_sr)).arg(m_sr / 2000.0, 0, 'f', 1);
    if (m_sr < 44100) s += QStringLiteral(" · warning: this device runs below 44.1 kHz, high frequencies are cut off");
    setStatus(s);
    m_timer.start(16);
    emit runningChanged();
}

void Analyzer::stop()
{
    if (!m_running) return;
    setAutoPing(false);
    if (recording()) stopRecording();
    if (m_toneOn) setTone(false, 0);
    m_timer.stop();
    sc_audio_stop();
    if (m_jobActive) { sc_ping_free(&m_job); m_jobActive = false; }
    m_running = false;
    setStatus(QStringLiteral("Stopped."));
    emit runningChanged();
}

QString Analyzer::saveFolder() const
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (base.isEmpty()) base = QDir::homePath();
    return base + QStringLiteral("/SoundScope");
}

QString Analyzer::newPath(const QString &prefix) const
{
    QDir().mkpath(saveFolder());
    return saveFolder() + QLatin1Char('/') + prefix + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) + QStringLiteral(".wav");
}

void Analyzer::openSaveFolder()
{
    QDir().mkpath(saveFolder());
    QDesktopServices::openUrl(QUrl::fromLocalFile(saveFolder()));
}

void Analyzer::startRecording()
{
    if (!m_running || recording()) return;
    const QString path = newPath(QStringLiteral("rec-%1Hz-").arg(int(m_sr)));
    if (sc_wav_open(&m_rec, path.toUtf8().constData(), uint32_t(m_sr), 1) != 0) {
        setStatus(QStringLiteral("Cannot write %1").arg(path));
        return;
    }
    m_recNext = sc_audio_frames();
    setStatus(QStringLiteral("Recording to %1").arg(path));
    emit recordingChanged();
}

void Analyzer::stopRecording()
{
    if (!recording()) return;
    tick();   // drain what is left
    const double secs = recordSeconds();
    sc_wav_close(&m_rec);
    setStatus(QStringLiteral("Saved %1 s, mono 32-bit float, %2 Hz, in %3").arg(secs, 0, 'f', 1).arg(int(m_sr)).arg(saveFolder()));
    emit recordingChanged();
}

void Analyzer::ping(double f0, double f1, double lengthMs, double rangeM)
{
    if (!m_running || m_jobActive) return;
    m_pingParams.f0 = f0;
    m_pingParams.f1 = f1;
    m_pingParams.length_s = lengthMs / 1000.0;
    m_pingParams.range_m = rangeM;
    if (sc_ping_begin(&m_job, &m_pingParams) == 0) m_jobActive = true;
    m_sincePing.start();
}

void Analyzer::setAutoPing(bool on)
{
    if (on == m_autoPing) return;
    m_autoPing = on && m_running;
    emit autoPingChanged();
}

void Analyzer::setTone(bool on, double freq)
{
    m_toneOn = on && m_running;
    sc_audio_tone(freq, m_toneOn ? 0.5 : 0.0);
    emit toneChanged();
}

void Analyzer::savePing()
{
    if (!m_ping.env) return;
    const QString path = newPath(QStringLiteral("ping-%1-%2Hz-%3ms-").arg(int(m_ping.p.f0)).arg(int(m_ping.p.f1)).arg(int(std::lround(m_ping.p.length_s * 1000))));
    sc_wav w;
    if (sc_wav_open(&w, path.toUtf8().constData(), m_ping.sample_rate, 2) != 0) { setStatus(QStringLiteral("Cannot write %1").arg(path)); return; }
    std::vector<float> st(size_t(m_ping.n) * 2);
    for (uint32_t i = 0; i < m_ping.n; i++) { st[2 * i] = m_ping.rx[i]; st[2 * i + 1] = m_ping.ref[i]; }
    sc_wav_write(&w, st.data(), m_ping.n);
    sc_wav_close(&w);
    setStatus(QStringLiteral("Saved ping (left = mic, right = reference chirp) to %1").arg(path));
}

void Analyzer::resetHold()
{
    if (m_spec) sc_spectrum_reset_hold(m_spec);
}

void Analyzer::tick()
{
    if (!m_running) return;
    const uint64_t frames = sc_audio_frames();

    // recording: drain ring buffer to the WAV file
    if (m_rec.fp) {
        std::vector<float> chunk(8192);
        while (m_recNext < frames) {
            uint32_t n = uint32_t(std::min<uint64_t>(chunk.size(), frames - m_recNext));
            if (sc_audio_read(m_recNext, n, chunk.data()) != 0) {   // fell too far behind
                m_recNext = frames; break;
            }
            sc_wav_write(&m_rec, chunk.data(), n);
            m_recNext += n;
        }
    }

    // spectrum
    if (!m_frozen && m_spec && frames >= uint64_t(m_fft)) {
        if (sc_audio_read(frames - m_fft, uint32_t(m_fft), m_buf.data()) == 0) {
            sc_spectrum_process(m_spec, m_buf.data(), m_smoothing);
            double f, l;
            sc_spectrum_peak(m_spec, 20, &f, &l);
            m_peakText = QStringLiteral("peak %1 Hz · %2 dBFS").arg(QLocale().toString(qRound(f))).arg(l, 0, 'f', 1);
            emit spectrumUpdated();
        }
    }

    // ping
    if (m_jobActive && sc_ping_ready(&m_job)) {
        m_jobActive = false;
        if (sc_ping_finish(&m_job) == 0) {
            sc_ping_free(&m_ping);
            m_ping = m_job;
            std::memset(&m_job, 0, sizeof m_job);
            QString t = QStringLiteral("direct %1 ms · res %2 cm · SNR %3 dB")
                            .arg(m_ping.direct_ms, 0, 'f', 1).arg(m_ping.resolution_cm, 0, 'f', 1).arg(m_ping.snr_db, 0, 'f', 0);
            if (m_ping.necho) {
                QStringList e;
                for (int i = 0; i < m_ping.necho && i < 3; i++) e << QString::number(m_ping.echoes[i].metres, 'f', 2);
                t += QStringLiteral(" · echoes ") + e.join(QStringLiteral(", ")) + QStringLiteral(" m");
            }
            m_pingText = t;
            emit pingUpdated();
        } else {
            sc_ping_free(&m_job);
            setStatus(QStringLiteral("Ping failed: capture data not available."));
        }
    }
    if (m_jobActive && m_sincePing.elapsed() > 10000) {   // device stalled
        sc_ping_free(&m_job); m_jobActive = false;
        setStatus(QStringLiteral("Ping timed out: no microphone data arrived."));
    }
    if (m_autoPing && !m_jobActive && m_sincePing.elapsed() > 300)
        ping(m_pingParams.f0, m_pingParams.f1, m_pingParams.length_s * 1000, m_pingParams.range_m);
}

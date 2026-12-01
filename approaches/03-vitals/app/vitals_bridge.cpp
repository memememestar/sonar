#include "vitals_bridge.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cmath>

Vitals::Vitals(QObject *parent) : QObject(parent)
{
    m_params = sc_vitals_defaults();
    m_buf.resize(1 << 17); m_ref.resize(1 << 17); m_st.resize(1 << 18);
    if (vt_audio_init() != 0) setStatus(QStringLiteral("Audio init failed: %1").arg(vt_audio_last_error()));
    refreshDevices();
    m_timer.setInterval(50);
    connect(&m_timer, &QTimer::timeout, this, &Vitals::tick);
    connect(this, &Vitals::settingsChanged, this, [this] {
        // live-adjustable simulator settings
        m_sim.chest_amp = m_simPerson ? m_sim.direct_amp * std::pow(10, m_simEchoDb / 20) : 0;
    });
}

Vitals::~Vitals()
{
    stop();
    vt_audio_shutdown();
}

void Vitals::setStatus(const QString &s)
{
    if (s == m_status) return;
    m_status = s;
    emit statusChanged();
}

void Vitals::setAmp(double a)
{
    m_amp = std::clamp(a, 0.0, 1.0);
    if (m_running && !m_simulate) vt_audio_set_amp(m_amp);
    emit settingsChanged();
}

void Vitals::refreshDevices()
{
    vt_audio_refresh();
    m_inputs.clear(); m_outputs.clear();
    for (int i = 0; i < vt_audio_capture_count(); i++) m_inputs << QString::fromUtf8(vt_audio_capture_name(i));
    for (int i = 0; i < vt_audio_playback_count(); i++) m_outputs << QString::fromUtf8(vt_audio_playback_name(i));
    m_defIn = vt_audio_capture_default();
    for (int i = 0; i < m_inputs.size(); i++)
        if (m_inputs[i].contains(QStringLiteral("iPhone"), Qt::CaseInsensitive)) { m_defIn = i; break; }
    m_defOut = vt_audio_playback_default();
    emit devicesChanged();
}

QString Vitals::saveFolder() const
{
    return QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + QStringLiteral("/VitalScope");
}

void Vitals::openSaveFolder()
{
    QDir().mkpath(saveFolder());
    QDesktopServices::openUrl(QUrl::fromLocalFile(saveFolder()));
}

void Vitals::start(int input, int output)
{
    stop();
    sc_vitals_params p = sc_vitals_defaults();
    p.ntones = 0;
    for (const QString &t : m_tones.split(QRegularExpression(QStringLiteral("[,; ]+")), Qt::SkipEmptyParts)) {
        bool ok; double f = t.toDouble(&ok);
        if (ok && f > 20 && p.ntones < SC_VT_MAX_TONES) p.tones_hz[p.ntones++] = f;
    }
    if (!p.ntones) { setStatus(QStringLiteral("Enter 1–4 tone frequencies in Hz, e.g. 1500, 1700")); return; }
    p.window_s = m_window;
    m_params = p;

    if (m_simulate) {
        m_sr = 48000;
    } else {
        if (vt_audio_start(input, output, 0, &p, m_amp) != 0) {
            setStatus(QStringLiteral("Could not start audio: %1").arg(vt_audio_last_error()));
            return;
        }
        m_sr = vt_audio_sample_rate();
    }
    for (int k = 0; k < p.ntones; k++)
        if (p.tones_hz[k] >= m_sr / 2) { stop(); setStatus(QStringLiteral("Tone %1 Hz is above Nyquist (%2 Hz)").arg(p.tones_hz[k]).arg(m_sr / 2)); return; }
    m_v = sc_vitals_create(m_sr, &p);
    m_sim = sc_vitals_sim_defaults(m_sr);
    m_sim.drift_ppm = 15;
    emit settingsChanged();   // applies person / echo level to m_sim
    std::fill(std::begin(m_refPhase), std::end(m_refPhase), 0.0);
    m_res = sc_vitals_result{};
    m_fed = m_lastAnalysis = 0;
    m_clock.start();
    m_timer.start();
    m_running = true;
    emit runningChanged();
    emit updated();
    QString tones;
    for (int k = 0; k < p.ntones; k++) tones += QString::number(p.tones_hz[k]) + (k + 1 < p.ntones ? QStringLiteral(", ") : QString());
    setStatus(m_simulate ? QStringLiteral("SIMULATION (no audio): tones %1 Hz. First estimate after 8 s.").arg(tones)
                         : QStringLiteral("Playing %1 Hz at %2 Hz sample rate. First estimate after 8 s; keep still.").arg(tones).arg(m_sr));
}

void Vitals::stop()
{
    m_timer.stop();
    if (m_running && !m_simulate) { vt_audio_set_amp(0); vt_audio_stop(); }
    stopRecording();
    if (m_running) { m_running = false; emit runningChanged(); setStatus(QStringLiteral("Stopped.")); }
    if (m_v) { sc_vitals_destroy(m_v); m_v = nullptr; }
}

void Vitals::startRecording()
{
    if (!m_running || m_rec.fp) return;
    QDir().mkpath(saveFolder());
    const QString path = saveFolder() + QStringLiteral("/vitals-%1.wav").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    if (sc_wav_open(&m_rec, path.toUtf8().constData(), uint32_t(m_sr), 2) != 0) { setStatus(QStringLiteral("Cannot write %1").arg(path)); return; }
    setStatus(QStringLiteral("Recording to %1 (L = mic, R = tones)").arg(path));
    emit recordingChanged();
}

void Vitals::stopRecording()
{
    if (!m_rec.fp) return;
    sc_wav_close(&m_rec);
    m_rec = sc_wav{};
    emit recordingChanged();
}

void Vitals::feed(const float *x, uint32_t n)
{
    sc_vitals_push(m_v, x, n);
    if (m_rec.fp) {
        sc_vitals_gen_tones(&m_params, m_sr, m_amp, m_refPhase, m_ref.data(), n);
        for (uint32_t i = 0; i < n; i++) { m_st[2 * i] = x[i]; m_st[2 * i + 1] = m_ref[i]; }
        sc_wav_write(&m_rec, m_st.data(), n);
    }
    m_fed += n / m_sr;
}

void Vitals::tick()
{
    if (!m_v) return;
    if (m_simulate) {
        double target = m_clock.elapsed() / 1000.0;
        while (m_fed < target) {
            uint32_t n = uint32_t(std::min<double>(m_buf.size(), std::ceil((target - m_fed) * m_sr)));
            n = std::max<uint32_t>(n, 1);
            sc_vitals_sim_run(&m_sim, &m_params, m_amp, m_buf.data(), n);
            feed(m_buf.data(), n);
        }
    } else {
        uint32_t n;
        while ((n = vt_audio_read(m_buf.data(), uint32_t(m_buf.size()))) > 0) feed(m_buf.data(), n);
    }
    if (m_fed - m_lastAnalysis >= 0.5) { m_lastAnalysis = m_fed; analyze(); }
}

void Vitals::fastForward(double seconds)
{
    if (!m_v || !m_simulate) return;
    for (double t = 0; t < seconds; t += 0.1) {
        uint32_t n = uint32_t(m_sr / 10);
        sc_vitals_sim_run(&m_sim, &m_params, m_amp, m_buf.data(), n);
        feed(m_buf.data(), n);
    }
    // continue in real time from here
    m_clock.start();
    m_fed = 0; m_lastAnalysis = 0;
    analyze();
}

void Vitals::analyze()
{
    sc_vitals_analyze(m_v, &m_res);
    const sc_vitals_result &r = m_res;
    raw = QVector<float>(r.raw, r.raw + r.ntrace);
    breath = QVector<float>(r.breath, r.breath + r.ntrace);
    heart = QVector<float>(r.heart, r.heart + r.ntrace);
    spec = r.valid ? QVector<float>(r.spec, r.spec + SC_VT_SPEC_N) : QVector<float>();
    iqRe = QVector<float>(r.iq_re, r.iq_re + r.iq_n);
    iqIm = QVector<float>(r.iq_im, r.iq_im + r.iq_n);
    QStringList d;
    if (r.valid) {
        for (int k = 0; k < m_params.ntones; k++)
            d << QStringLiteral("%1%2 Hz: level %3 dBFS · moving part %4 dB · breathing SNR %5 dB · drift %6 ppm%7")
                     .arg(k == r.best ? QStringLiteral("▶ ") : QStringLiteral("   "))
                     .arg(m_params.tones_hz[k], 0, 'f', 0)
                     .arg(r.level_db[k], 0, 'f', 1).arg(r.mod_db[k], 0, 'f', 1).arg(r.snr_db[k], 0, 'f', 1)
                     .arg(r.drift_ppm[k], 0, 'f', 1)
                     .arg(r.method[k] ? QStringLiteral(" · phase wraps: chest motion %1 mm").arg(r.depth_mm[k], 0, 'f', 1) : QString());
        d << QStringLiteral("phase wobble %1 mrad rms · window %2 s").arg(r.phase_mrad, 0, 'f', 2).arg(r.seconds, 0, 'f', 0);
    } else {
        d << QStringLiteral("Collecting data: %1 s of 8 s").arg(sc_vitals_seconds(m_v), 0, 'f', 1);
    }
    m_details = d.join(QLatin1Char('\n'));
    if (!m_simulate && vt_audio_dropped()) setStatus(QStringLiteral("Warning: %1 audio samples dropped").arg(vt_audio_dropped()));
    emit updated();
}

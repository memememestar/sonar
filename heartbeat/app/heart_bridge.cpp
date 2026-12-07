#include "heart_bridge.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cmath>

Heart::Heart(QObject *parent) : QObject(parent)
{
    m_params = hb_defaults();
    m_buf.resize(1 << 17); m_ref.resize(1 << 17); m_st.resize(1 << 18);
    if (vt_audio_init() != 0) setStatus(QStringLiteral("Audio init failed: %1").arg(vt_audio_last_error()));
    refreshDevices();
    m_timer.setInterval(50);
    connect(&m_timer, &QTimer::timeout, this, &Heart::tick);
    connect(this, &Heart::settingsChanged, this, &Heart::applySim);
    if (m_status.isEmpty())
        setStatus(QStringLiteral("Place the patient 20–40 cm in front of the Mac, then press Start. Prototype, not a medical device."));
}

Heart::~Heart()
{
    stop();
    vt_audio_shutdown();
}

void Heart::applySim()
{
    // live-adjustable simulator settings
    m_sim.chest_amp = m_simPerson ? m_sim.direct_amp * std::pow(10, m_simEchoDb / 20) : 0;
    m_sim.heart_bpm = m_simBpm;
    m_sim.breath_mm = m_simHold ? 0 : 4;
}

void Heart::setStatus(const QString &s)
{
    if (s == m_status) return;
    m_status = s;
    emit statusChanged();
}

void Heart::setAmp(double a)
{
    m_amp = std::clamp(a, 0.0, 1.0);
    if (m_running && !m_simulate) vt_audio_set_amp(m_amp);
    emit settingsChanged();
}

void Heart::refreshDevices()
{
    vt_audio_refresh();
    m_inputs.clear(); m_outputs.clear();
    for (int i = 0; i < vt_audio_capture_count(); i++) m_inputs << QString::fromUtf8(vt_audio_capture_name(i));
    for (int i = 0; i < vt_audio_playback_count(); i++) m_outputs << QString::fromUtf8(vt_audio_playback_name(i));
    // default: the Mac's own mic (one clock with the speaker, no call processing)
    m_defIn = vt_audio_capture_default();
    for (int i = 0; i < m_inputs.size(); i++)
        if (m_inputs[i].contains(QStringLiteral("MacBook"), Qt::CaseInsensitive) && m_inputs[i].contains(QStringLiteral("Micro"), Qt::CaseInsensitive)) { m_defIn = i; break; }
    m_defOut = vt_audio_playback_default();
    emit devicesChanged();
}

QString Heart::saveFolder() const
{
    return QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + QStringLiteral("/HeartScope");
}

void Heart::openSaveFolder()
{
    QDir().mkpath(saveFolder());
    QDesktopServices::openUrl(QUrl::fromLocalFile(saveFolder()));
}

void Heart::start(int input, int output)
{
    stop();
    hb_params p = hb_defaults();
    p.ntones = 0;
    for (const QString &t : m_tones.split(QRegularExpression(QStringLiteral("[,; ]+")), Qt::SkipEmptyParts)) {
        bool ok; double f = t.toDouble(&ok);
        if (ok && f > 20 && p.ntones < SC_VT_MAX_TONES) p.tones_hz[p.ntones++] = f;
    }
    if (!p.ntones) { setStatus(QStringLiteral("Enter 1–4 tone frequencies in Hz, e.g. 18000, 18500")); return; }
    p.window_s = m_window;
    m_params = p;
    sc_vitals_params vp = hb_tone_params(&p);

    if (m_simulate) {
        m_sr = 48000;
    } else {
        if (vt_audio_start(input, output, 48000, &vp, m_amp) != 0) {
            setStatus(QStringLiteral("Could not start audio: %1").arg(vt_audio_last_error()));
            return;
        }
        m_sr = vt_audio_sample_rate();
    }
    for (int k = 0; k < p.ntones; k++)
        if (p.tones_hz[k] >= m_sr / 2) { stop(); setStatus(QStringLiteral("Tone %1 Hz is above Nyquist (%2 Hz): use a 44.1/48 kHz mic").arg(p.tones_hz[k]).arg(m_sr / 2)); return; }
    m_h = hb_create(m_sr, &p);
    if (!m_h) { stop(); setStatus(QStringLiteral("Unsupported sample rate %1 Hz").arg(m_sr)); return; }
    m_sim = hb_sim_defaults(m_sr);
    m_sim.drift_ppm = 15;
    applySim();
    std::fill(std::begin(m_refPhase), std::end(m_refPhase), 0.0);
    m_res = hb_result{};
    pulse.clear(); spec.clear(); histT.clear(); histBpm.clear(); histQ.clear();
    m_fed = m_lastAnalysis = 0;
    m_clock.start();
    m_timer.start();
    m_running = true;
    emit runningChanged();
    analyze();
    QString tones;
    for (int k = 0; k < p.ntones; k++) tones += QString::number(p.tones_hz[k]) + (k + 1 < p.ntones ? QStringLiteral(", ") : QString());
    setStatus(m_simulate ? QStringLiteral("SIMULATION (no audio): tones %1 Hz. First reading after 10 s.").arg(tones)
                         : QStringLiteral("Playing %1 Hz at %2 Hz sample rate. First reading after 10 s; patient keeps still.").arg(tones).arg(m_sr));
}

void Heart::stop()
{
    m_timer.stop();
    if (m_running && !m_simulate) { vt_audio_set_amp(0); vt_audio_stop(); }
    stopRecording();
    if (m_running) { m_running = false; emit runningChanged(); setStatus(QStringLiteral("Stopped.")); }
    if (m_h) { hb_destroy(m_h); m_h = nullptr; }
}

void Heart::startRecording()
{
    if (!m_running || m_rec.fp) return;
    QDir().mkpath(saveFolder());
    const QString path = saveFolder() + QStringLiteral("/heart-%1.wav").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    if (sc_wav_open(&m_rec, path.toUtf8().constData(), uint32_t(m_sr), 2) != 0) { setStatus(QStringLiteral("Cannot write %1").arg(path)); return; }
    setStatus(QStringLiteral("Recording to %1 (L = mic, R = tones)").arg(path));
    emit recordingChanged();
}

void Heart::stopRecording()
{
    if (!m_rec.fp) return;
    sc_wav_close(&m_rec);
    m_rec = sc_wav{};
    emit recordingChanged();
}

void Heart::feed(const float *x, uint32_t n)
{
    hb_push(m_h, x, n);
    if (m_rec.fp) {
        sc_vitals_params vp = hb_tone_params(&m_params);
        sc_vitals_gen_tones(&vp, m_sr, m_amp, m_refPhase, m_ref.data(), n);
        for (uint32_t i = 0; i < n; i++) { m_st[2 * i] = x[i]; m_st[2 * i + 1] = m_ref[i]; }
        sc_wav_write(&m_rec, m_st.data(), n);
    }
    m_fed += n / m_sr;
}

void Heart::tick()
{
    if (!m_h) return;
    if (m_simulate) {
        double target = m_clock.elapsed() / 1000.0;
        while (m_fed < target) {
            uint32_t n = uint32_t(std::min<double>(m_buf.size(), std::ceil((target - m_fed) * m_sr)));
            n = std::max<uint32_t>(n, 1);
            hb_sim_run(&m_sim, &m_params, m_amp, m_buf.data(), n);
            feed(m_buf.data(), n);
        }
    } else {
        uint32_t n;
        while ((n = vt_audio_read(m_buf.data(), uint32_t(m_buf.size()))) > 0) feed(m_buf.data(), n);
    }
    if (m_fed - m_lastAnalysis >= 1.0) { m_lastAnalysis = m_fed; analyze(); }
}

void Heart::fastForward(double seconds)
{
    if (!m_h || !m_simulate) return;
    for (double t = 0; t < seconds; t += 0.1) {
        uint32_t n = uint32_t(m_sr / 10);
        hb_sim_run(&m_sim, &m_params, m_amp, m_buf.data(), n);
        feed(m_buf.data(), n);
        if (m_fed - m_lastAnalysis >= 1.0) { m_lastAnalysis = m_fed; analyze(); }
    }
    m_clock.start();
    m_fed = 0; m_lastAnalysis = 0;
}

void Heart::analyze()
{
    if (!m_h) return;
    hb_analyze(m_h, &m_res);
    const hb_result &r = m_res;
    pulse = QVector<float>(r.pulse, r.pulse + r.ntrace);
    spec = r.valid ? QVector<float>(r.spec, r.spec + HB_SPEC_N) : QVector<float>();
    if (r.valid) {
        histT << float(hb_seconds(m_h)); histBpm << float(r.bpm); histQ << r.quality;
        if (histT.size() > 900) { histT.removeFirst(); histBpm.removeFirst(); histQ.removeFirst(); }
    }
    QStringList d;
    if (r.valid) {
        d << QStringLiteral("spectrum %1 / autocorrelation %2 bpm").arg(r.bpm_spec, 0, 'f', 1).arg(r.bpm_acf, 0, 'f', 1);
        d << QStringLiteral("tone %1 Hz · level %2 dBFS · clock drift %3 ppm").arg(r.tone_hz, 0, 'f', 0).arg(r.level_db, 0, 'f', 1).arg(r.drift_ppm, 0, 'f', 2);
        d << (r.phase_mode ? QStringLiteral("exact phase mode · breathing moves the chest %1 mm peak-to-peak").arg(r.breath_mm, 0, 'f', 1)
                           : QStringLiteral("small-motion mode (breath held or weak echo)"));
        d << QStringLiteral("window %1 s").arg(r.seconds, 0, 'f', 0);
    } else {
        d << QStringLiteral("Collecting data: %1 s of 10 s").arg(hb_seconds(m_h), 0, 'f', 1);
    }
    m_details = d.join(QLatin1Char('\n'));
    QString h;
    if (r.valid) {
        if (r.level_db < -60) h = QStringLiteral("The mic barely hears the tone: turn the volume up or move the Mac closer.");
        else if (r.motion) h = QStringLiteral("Motion: wait a few seconds with the patient still.");
        else if (!r.quality && r.breathing) h = QStringLiteral("Breathing seen, heartbeat not yet: ask the patient to hold their breath ~15 s, or move closer.");
        else if (!r.quality) h = QStringLiteral("No heartbeat found: check the distance (20–40 cm) and that the speaker faces the chest.");
        else if (r.quality == HB_WEAK) h = QStringLiteral("Weak reading: double-check with a pulse oximeter.");
    }
    m_hint = h;
    if (!m_simulate && vt_audio_dropped()) setStatus(QStringLiteral("Warning: %1 audio samples dropped").arg(vt_audio_dropped()));
    emit updated();
}

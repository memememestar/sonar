#include "doppler_bridge.h"
#include "scope_style.h"
#include <algorithm>
#include <cmath>
#include <limits>

static constexpr int kRows = 160;   // waterfall speed resolution

Doppler::Doppler(QObject *parent) : QObject(parent)
{
    m_buf.resize(1 << 16);
    if (sc_audio_init() != 0) setStatus(QStringLiteral("Audio init failed: %1").arg(sc_audio_last_error()));
    refreshDevices();
    m_timer.setInterval(30);
    connect(&m_timer, &QTimer::timeout, this, &Doppler::tick);
    m_restart.setSingleShot(true);
    m_restart.setInterval(300);   // wait for the user to finish typing / dragging
    connect(&m_restart, &QTimer::timeout, this, [this] {
        if (!m_running) return;
        start(m_in, m_out);
        if (m_running) setStatus(QStringLiteral("Settings changed, restarted: ") + m_status);
    });
    waterfall = QImage(kHist, kRows, QImage::Format_RGB32);
    waterfall.fill(Qt::black);
    if (m_status.isEmpty()) setStatus(QStringLiteral("Pick a mic and speaker and press Start, or tick Simulate to try it without hardware."));
}

Doppler::~Doppler()
{
    stop();
    sc_audio_shutdown();
}

void Doppler::setStatus(const QString &s)
{
    if (s == m_status) return;
    m_status = s;
    emit statusChanged();
}

void Doppler::setAmp(double a)
{
    m_amp = std::clamp(a, 0.0, 1.0);
    if (m_running && !m_simulate) sc_audio_tone(m_f0, m_amp);
    emit settingsChanged();
}

void Doppler::restartSoon()
{
    if (m_running) m_restart.start();
}

void Doppler::setTone(double f)
{
    if (f == m_f0) return;
    m_f0 = f;
    emit settingsChanged();
    restartSoon();
}

void Doppler::setDetectDb(double d)
{
    if (d == m_detectDb) return;
    m_detectDb = d;
    emit settingsChanged();
    restartSoon();
}

void Doppler::setSimulate(bool s)
{
    if (s == m_simulate) return;
    // stop with the old mode (it decides whether real audio has to be shut down), then switch
    const bool wasRunning = m_running;
    if (wasRunning) stop();
    m_simulate = s;
    emit settingsChanged();
    if (wasRunning) start(m_in, m_out);
}

void Doppler::setDevices(int input, int output)
{
    if (input == m_in && output == m_out) return;
    m_in = input; m_out = output;
    emit devicesChanged();
    if (m_running && !m_simulate) m_restart.start();
}

void Doppler::refreshDevices()
{
    sc_audio_refresh_devices();
    m_inputs.clear(); m_outputs.clear();
    m_defIn = m_defOut = 0;
    for (int i = 0; i < sc_audio_capture_count(); i++) {
        m_inputs << QString::fromUtf8(sc_audio_capture_name(i));
        if (sc_audio_capture_is_default(i)) m_defIn = i;
    }
    // the built-in mic is the safest first choice (aggregate devices often have odd channel layouts)
    for (int i = 0; i < m_inputs.size(); i++)
        if (m_inputs[i].contains(QStringLiteral("MacBook"), Qt::CaseInsensitive)) { m_defIn = i; break; }
    for (int i = 0; i < sc_audio_playback_count(); i++) {
        m_outputs << QString::fromUtf8(sc_audio_playback_name(i));
        if (sc_audio_playback_is_default(i)) m_defOut = i;
    }
    m_in = m_defIn; m_out = m_defOut;
    emit devicesChanged();
}

void Doppler::start(int input, int output)
{
    stop();
    m_restart.stop();
    if (input != m_in || output != m_out) { m_in = input; m_out = output; emit devicesChanged(); }
    if (m_simulate) {
        m_sr = 48000;
    } else {
        if (sc_audio_start(input, output, 0) != 0) {
            setStatus(QStringLiteral("Could not start audio: %1").arg(sc_audio_last_error()));
            return;
        }
        m_sr = sc_audio_sample_rate();
    }
    if (m_f0 >= m_sr / 2 - 500) { stop(); setStatus(QStringLiteral("Tone too high for %1 Hz sample rate").arg(m_sr)); return; }
    sc_dop_params p = sc_doppler_defaults(m_sr);
    p.f0 = m_f0;
    p.detect_db = m_detectDb;
    m_d = sc_doppler_create(&p);
    if (!m_d) { if (!m_simulate) sc_audio_stop(); setStatus(QStringLiteral("Bad settings for this sample rate")); return; }
    if (!m_simulate) {
        sc_audio_tone(m_f0, m_amp);
        m_rd = sc_audio_frames() + uint64_t(0.3 * m_sr);   // skip the first 0.3 s while the tone starts
    }
    m_fr = sc_dop_frame{};
    m_valid = false;
    m_fed = m_lastAn = 0;
    m_simT = 0; m_simR = 4.0; m_simV = 0; m_simPhase = 0;
    m_motionCount = 0;
    histV.clear(); histTrue.clear(); histMotion.clear();
    specV.clear(); specDb.clear();
    waterfall.fill(Qt::black);
    m_clock.start();
    m_timer.start();
    m_running = true;
    emit runningChanged();
    emit updated();
    const double res = sc_doppler_hz_to_mps(m_d, sc_doppler_bb_rate(m_d) / p.nfft);
    setStatus(m_simulate
                  ? QStringLiteral("SIMULATION (no audio): %1 Hz tone, a pretend person walks in front of a wall. Speed resolution %2 m/s.")
                        .arg(m_f0).arg(res, 0, 'f', 2)
                  : QStringLiteral("Playing %1 Hz at %2 Hz sample rate. Move toward or away from the speaker. Speed resolution %3 m/s.")
                        .arg(m_f0).arg(m_sr).arg(res, 0, 'f', 2));
}

void Doppler::stop()
{
    m_timer.stop();
    m_restart.stop();
    if (m_running && !m_simulate) { sc_audio_tone(0, 0); sc_audio_stop(); }
    if (m_running) { m_running = false; emit runningChanged(); setStatus(QStringLiteral("Stopped.")); }
    if (m_d) { sc_doppler_destroy(m_d); m_d = nullptr; }
}

// Pretend scene: a strong static echo (wall + speaker leakage) and one person whose echo is
// simEchoDb below it, at a distance that changes with their walking speed.
void Doppler::simulateChunk(float *x, uint32_t n)
{
    const double c = 343, dt = 1 / m_sr, w = 2 * M_PI * m_f0;
    const double As = 0.3, Ap = (m_simMode == 4) ? 0 : As * std::pow(10, m_simEchoDb / 20), noise = 1e-4;
    for (uint32_t i = 0; i < n; i++) {
        double v = 0;   // + = approaching
        switch (m_simMode) {
        case 0: { double q = std::fmod(m_simT, 12.0); v = (q >= 3 && q < 6) ? m_simSpeed : (q >= 6 && q < 9) ? -m_simSpeed : 0; break; }
        case 2: v = m_simSpeed; break;
        case 3: v = -m_simSpeed; break;
        default: v = 0;
        }
        // keep the walker inside the room
        if (m_simR < 0.5 && v > 0) v = 0;
        if (m_simR > 8 && v < 0) v = 0;
        m_simV = v;
        m_simR -= v * dt;
        // uniform noise with the right rms (cheap)
        m_seed = m_seed * 1664525u + 1013904223u;
        double u = ((m_seed >> 8) / 16777216.0 - 0.5) * 3.4641;
        x[i] = float(As * std::cos(w * m_simT + 0.7) + Ap * std::cos(w * (m_simT - 2 * m_simR / c)) + noise * u);
        m_simT += dt;
    }
}

void Doppler::feed(const float *x, uint32_t n)
{
    // push in hop-sized pieces so the analysis happens every 0.1 s of audio
    const double hop = 0.1;
    uint32_t done = 0;
    while (done < n) {
        double untilNext = (m_lastAn + hop) - m_fed;
        uint32_t k = std::min<uint32_t>(n - done, std::max<uint32_t>(1, uint32_t(std::ceil(untilNext * m_sr))));
        sc_doppler_push(m_d, x + done, k);
        done += k;
        m_fed += k / m_sr;
        if (m_fed >= m_lastAn + hop - 1e-9) { m_lastAn += hop; analyze(); }
    }
}

void Doppler::tick()
{
    if (!m_d) return;
    if (m_simulate) {
        double target = m_clock.elapsed() / 1000.0;
        while (m_fed < target - 1e-6) {
            uint32_t n = uint32_t(std::min<double>(m_buf.size(), std::ceil((target - m_fed) * m_sr)));
            n = std::max<uint32_t>(n, 1);
            simulateChunk(m_buf.data(), n);
            feed(m_buf.data(), n);
        }
    } else {
        uint64_t f = sc_audio_frames();
        if (f < m_rd) return;
        if (f - m_rd > sc_audio_ring_capacity() / 2) { m_rd = f; setStatus(QStringLiteral("Warning: fell behind the audio, skipped some")); return; }
        while (m_rd < f) {
            uint32_t n = uint32_t(std::min<uint64_t>(f - m_rd, m_buf.size()));
            if (sc_audio_read(m_rd, n, m_buf.data()) != 0) break;
            m_rd += n;
            feed(m_buf.data(), n);
        }
    }
}

void Doppler::fastForward(double seconds)
{
    if (!m_d || !m_simulate) return;
    uint32_t n = uint32_t(m_sr / 100);
    for (double t = 0; t < seconds; t += 0.01) { simulateChunk(m_buf.data(), n); feed(m_buf.data(), n); }
    m_clock.start();
    m_fed = 0; m_lastAn = 0;
}

void Doppler::analyze()
{
    sc_dop_frame fr;
    if (sc_doppler_analyze(m_d, &fr) != 0) {
        m_details = QStringLiteral("Collecting the first second of sound…");
        emit updated();
        return;
    }
    m_fr = fr;
    m_valid = true;
    if (fr.motion) m_motionCount++;
    double df;
    const double *s = sc_doppler_spectrum(m_d, &df);
    const int nfft = sc_doppler_params(m_d)->nfft;
    specV.clear(); specDb.clear();
    for (int i = 0; i < nfft; i++) {
        double v = sc_doppler_hz_to_mps(m_d, (i - nfft / 2) * df);
        if (std::fabs(v) > m_vmax) continue;
        specV << float(v);
        specDb << float(s[i] - fr.floor_db);
    }
    // waterfall: scroll left one column, paint the newest on the right
    {
        QImage img(waterfall.size(), waterfall.format());
        for (int y = 0; y < kRows; y++) {
            const QRgb *src = reinterpret_cast<const QRgb *>(waterfall.constScanLine(y));
            QRgb *dst = reinterpret_cast<QRgb *>(img.scanLine(y));
            std::copy(src + 1, src + kHist, dst);
            // speed at this row (top = +vmax)
            double v = m_vmax * (1 - 2.0 * (y + 0.5) / kRows);
            double fd = v / sc_doppler_hz_to_mps(m_d, 1.0);
            int bin = int(std::lround(fd / df)) + nfft / 2;
            double db = (bin >= 0 && bin < nfft) ? s[bin] - fr.floor_db : 0;
            dst[kHist - 1] = scope::heat(db / 35.0);
        }
        waterfall = img;
    }
    histV << (fr.motion ? float(fr.v_mps) : std::numeric_limits<float>::quiet_NaN());
    histTrue << (m_simulate ? float(m_simV) : std::numeric_limits<float>::quiet_NaN());
    histMotion << char(fr.motion);
    while (histV.size() > kHist) { histV.removeFirst(); histTrue.removeFirst(); histMotion.removeFirst(); }

    QString warn;
    if (fr.carrier_db > -3) warn = QStringLiteral("  ⚠ mic close to clipping: lower the volume");
    else if (fr.carrier_db < -70) warn = QStringLiteral("  ⚠ tone not heard: check speaker and volume");
    m_details = QStringLiteral("tone level %1 dBFS · strongest mover %2 dB below the wall echo · noise floor %3 dBFS · %4 s%5")
                    .arg(fr.carrier_db, 0, 'f', 1).arg(-fr.peak_dbc, 0, 'f', 0).arg(fr.floor_db, 0, 'f', 0)
                    .arg(fr.t, 0, 'f', 1).arg(warn);
    emit updated();
}

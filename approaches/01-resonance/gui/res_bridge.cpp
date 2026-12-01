#include "res_bridge.h"
#include <algorithm>
#include <cmath>

static constexpr int kWarmup = 2;   // periods to let the room and device latency settle (as the CLI)

Resonance::Resonance(QObject *parent) : QObject(parent)
{
    if (res_audio_init() != 0) setStatus(QStringLiteral("Audio init failed: %1").arg(res_audio_last_error()));
    refreshDevices();
    m_timer.setInterval(40);
    connect(&m_timer, &QTimer::timeout, this, &Resonance::tick);
    if (m_status.isEmpty())
        setStatus(QStringLiteral("Leave the room empty and press Start: it learns the empty room first. Or tick Simulate to try it without hardware."));
}

Resonance::~Resonance()
{
    stop();
    res_audio_shutdown();
}

void Resonance::setStatus(const QString &s)
{
    if (s == m_status) return;
    m_status = s;
    emit statusChanged();
}

void Resonance::refreshDevices()
{
    // res_audio has no separate refresh: re-initialise when idle
    if (!m_running) { res_audio_shutdown(); res_audio_init(); }
    m_inputs.clear(); m_outputs.clear();
    m_defIn = m_defOut = 0;
    for (int i = 0; i < res_audio_capture_count(); i++) {
        m_inputs << QString::fromUtf8(res_audio_capture_name(i));
        if (res_audio_capture_is_default(i)) m_defIn = i;
    }
    for (int i = 0; i < m_inputs.size(); i++)
        if (m_inputs[i].contains(QStringLiteral("MacBook"), Qt::CaseInsensitive)) { m_defIn = i; break; }
    for (int i = 0; i < res_audio_playback_count(); i++) {
        m_outputs << QString::fromUtf8(res_audio_playback_name(i));
        if (res_audio_playback_is_default(i)) m_defOut = i;
    }
    emit devicesChanged();
}

void Resonance::setSimPerson(bool b) { m_simPerson = b; applySim(); emit settingsChanged(); }
void Resonance::setSimShiftPct(double v) { m_simShift = v; applySim(); emit settingsChanged(); }
void Resonance::applySim()
{
    if (m_room) res_room_set_person(m_room, m_simPerson ? m_simShift / 100 : 0, m_simPerson ? 0.9 : 1);
}

void Resonance::start(int input, int output)
{
    stop();
    res_params p = res_defaults();
    p.amp = m_amp;
    if (m_simulate) {
        m_sr = 48000;
    } else {
        if (res_audio_start(input, output, 0) != 0) {
            setStatus(QStringLiteral("Could not start audio: %1").arg(res_audio_last_error()));
            return;
        }
        m_sr = res_audio_sample_rate();
    }
    m_probe = res_probe_create(&p, uint32_t(m_sr));
    if (!m_probe) { if (!m_simulate) res_audio_stop(); setStatus(QStringLiteral("Bad probe settings for %1 Hz").arg(m_sr)); return; }
    m_n = res_probe_period(m_probe);
    m_x.assign(m_n, 0); m_y.assign(m_n, 0);
    const int nb = res_probe_bins(m_probe);
    freqs.resize(nb);
    for (int i = 0; i < nb; i++) freqs[i] = res_probe_freq(m_probe, i);
    m_rawSum.clear();
    level.clear(); baseMean.clear(); baseSpread.clear(); delta.clear(); hist.clear();
    m_det = res_detector_create(nb, 1);
    m_score = res_score{};
    m_snr = m_worstHz = m_t = 0;
    m_periodsInReading = 0;
    if (m_simulate) {
        m_room = res_room_create(uint32_t(m_sr), 0.05, 7);
        applySim();
        for (int i = 0; i < kWarmup; i++) res_room_process(m_room, res_probe_signal(m_probe), m_y.data(), m_n);
        m_simPeriods = 0;
    } else {
        res_audio_loop(res_probe_signal(m_probe), m_n);
        m_pos = res_audio_frames() + uint64_t(kWarmup) * m_n;
    }
    m_phase = m_simulate ? 2 : 1;
    m_clock.start();
    m_timer.start();
    m_running = true;
    emit runningChanged();
    emit updated();
    setStatus(QStringLiteral("%1Learning the EMPTY room: %2 readings, one every %3 s. %4")
                  .arg(m_simulate ? QStringLiteral("SIMULATION (no audio). ") : QString())
                  .arg(m_readings).arg(readingSeconds(), 0, 'f', 1)
                  .arg(m_simulate ? QStringLiteral("Then tick 'Person in the room'.") : QStringLiteral("Stay out of the room until it says MONITORING.")));
}

void Resonance::stop()
{
    m_timer.stop();
    if (m_running && !m_simulate) { res_audio_loop(nullptr, 0); res_audio_stop(); }
    if (m_running) { m_running = false; m_phase = 0; emit runningChanged(); emit updated(); setStatus(QStringLiteral("Stopped.")); }
    if (m_det) { res_detector_destroy(m_det); m_det = nullptr; }
    if (m_probe) { res_probe_destroy(m_probe); m_probe = nullptr; }
    if (m_room) { res_room_destroy(m_room); m_room = nullptr; }
}

void Resonance::recalibrate()
{
    if (!m_running) return;
    res_detector_destroy(m_det);
    m_det = res_detector_create(res_probe_bins(m_probe), 1);
    m_score = res_score{};
    baseMean.clear(); baseSpread.clear(); delta.clear(); m_rawSum.clear();
    m_phase = 2;
    emit updated();
    setStatus(QStringLiteral("Re-learning the empty room (%1 readings). Make sure nobody is inside.").arg(m_readings));
}

double Resonance::nextReadingIn() const
{
    if (!m_running || !m_probe) return 0;
    double per = m_n / m_sr;
    double done = m_simulate ? std::fmod(m_simPeriods, 1.0) * per
                             : (double(res_audio_frames()) - double(m_pos)) / m_sr;
    int avg = res_defaults().avg_periods;
    return std::max(0.0, (avg - m_periodsInReading) * per - std::max(0.0, done));
}

void Resonance::tick()
{
    if (!m_probe) return;
    if (m_simulate) {
        double target = m_clock.elapsed() / 1000.0 * (m_simFast ? 4 : 1) / (m_n / m_sr);   // in periods
        while (m_simPeriods + 1 <= target) {
            res_room_process(m_room, res_probe_signal(m_probe), m_y.data(), m_n);
            m_simPeriods += 1;
            feedPeriod(m_y.data());
        }
    } else {
        if (m_phase == 1 && res_audio_frames() >= m_pos) { m_phase = 2; emit updated(); }
        while (res_audio_frames() >= m_pos + m_n) {
            if (res_audio_read(m_pos, m_n, m_x.data()) != 0) {
                m_pos = res_audio_frames(); res_probe_reset(m_probe); m_periodsInReading = 0;
                setStatus(QStringLiteral("Warning: fell behind the audio stream, resynced"));
                break;
            }
            m_pos += m_n;
            feedPeriod(m_x.data());
        }
    }
    emit progress();
}

void Resonance::fastForward(double seconds)
{
    if (!m_simulate || !m_probe) return;
    int periods = int(seconds / (m_n / m_sr));
    for (int i = 0; i < periods; i++) {
        res_room_process(m_room, res_probe_signal(m_probe), m_y.data(), m_n);
        feedPeriod(m_y.data());
    }
    m_clock.start(); m_simPeriods = 0;
}

void Resonance::feedPeriod(const float *x)
{
    m_t += m_n / m_sr;
    res_reading rd;
    m_periodsInReading++;
    if (res_probe_feed(m_probe, x, &rd)) { m_periodsInReading = 0; onReading(rd); }
}

void Resonance::onReading(const res_reading &rd)
{
    const int nb = res_probe_bins(m_probe);
    level = QVector<double>(rd.level_db, rd.level_db + nb);
    m_snr = rd.snr_db;
    if (m_phase <= 2) {
        m_phase = 2;
        res_detector_add_baseline(m_det, rd.level_db);
        if (m_rawSum.size() != nb) m_rawSum = QVector<double>(nb, 0.0);
        for (int i = 0; i < nb; i++) m_rawSum[i] += rd.level_db[i];
        const int n = res_detector_baseline_count(m_det);
        if (n >= m_readings && res_detector_finish_baseline(m_det, 3.0, 0) == 0) {
            m_phase = 3;
            // plot the raw (not level-normalised) empty-room average; the spread comes from the detector
            baseMean = m_rawSum;
            for (double &v : baseMean) v /= n;
            m_rawSum.clear();
            baseSpread = QVector<double>(res_detector_spread(m_det), res_detector_spread(m_det) + nb);
            setStatus(QStringLiteral("MONITORING. Threshold z = %1. %2").arg(res_detector_threshold(m_det), 0, 'f', 2)
                          .arg(m_simulate ? QStringLiteral("Tick 'Person in the room' and watch it change.")
                                          : QStringLiteral("Now walk in (or have someone walk in) and watch the score.")));
        } else {
            setStatus(QStringLiteral("Learning the empty room: %1 of %2 readings · signal-to-noise %3 dB%4")
                          .arg(n).arg(m_readings).arg(rd.snr_db, 0, 'f', 1)
                          .arg(rd.snr_db < 10 ? QStringLiteral("  ⚠ too quiet: turn the speaker up or use one with real bass") : QString()));
        }
        emit updated();
        return;
    }
    delta.resize(nb);
    m_score = res_detector_score(m_det, rd.level_db, delta.data());
    m_worstHz = res_probe_freq(m_probe, m_score.worst_bin);
    hist.append({ m_t, m_score.z, m_score.threshold, bool(m_score.present), m_simulate && m_simPerson });
    while (hist.size() > 200) hist.removeFirst();
    emit updated();
}

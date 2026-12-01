#include "sar_bridge.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "scope_style.h"

Sar::Sar(QObject *parent) : QObject(parent)
{
    if (sc_audio_init() != 0) setStatus(QStringLiteral("Audio init failed: %1").arg(sc_audio_last_error()));
    refreshDevices();
    m_timer.setInterval(15);
    connect(&m_timer, &QTimer::timeout, this, &Sar::tick);
    m_timer.start();
    if (m_status.isEmpty())
        setStatus(QStringLiteral("Simulation is on: press 'Run simulated scan' to image two hidden objects behind a pretend wall."));
}

Sar::~Sar()
{
    closeAudio();
    freeScan();
    sc_vna_free(&m_acc);
    sc_audio_shutdown();
}

void Sar::setStatus(const QString &s)
{
    if (s == m_status) return;
    m_status = s;
    emit statusChanged();
}

void Sar::refreshDevices()
{
    if (!m_audioOn) sc_audio_refresh_devices();
    m_inputs.clear(); m_outputs.clear();
    m_defIn = m_defOut = 0;
    for (int i = 0; i < sc_audio_capture_count(); i++) {
        m_inputs << QString::fromUtf8(sc_audio_capture_name(i));
        if (sc_audio_capture_is_default(i)) m_defIn = i;
    }
    for (int i = 0; i < m_inputs.size(); i++)
        if (m_inputs[i].contains(QStringLiteral("MacBook"), Qt::CaseInsensitive)) { m_defIn = i; break; }
    for (int i = 0; i < sc_audio_playback_count(); i++) {
        m_outputs << QString::fromUtf8(sc_audio_playback_name(i));
        if (sc_audio_playback_is_default(i)) m_defOut = i;
    }
    emit devicesChanged();
}

void Sar::openAudio(int input, int output)
{
    closeAudio();
    if (sc_audio_start(input, output, 0) != 0) {
        setStatus(QStringLiteral("Could not start audio: %1").arg(sc_audio_last_error()));
        return;
    }
    m_audioOn = true;
    emit stateChanged();
    setStatus(QStringLiteral("Audio on (%1 Hz). Press 'Test ping' to check the setup, then 'Measure here' at each position.")
                  .arg(sc_audio_sample_rate()));
}

void Sar::closeAudio()
{
    if (m_pinging) { sc_ping_free(&m_ping); m_pinging = false; }
    m_job = None;
    setBusy(false);
    if (m_audioOn) { sc_audio_stop(); m_audioOn = false; emit stateChanged(); }
}

void Sar::freeScan()
{
    for (auto &p : m_pos) sc_vna_free(&p.v);
    m_pos.clear();
    scanX.clear();
}

void Sar::clearScan()
{
    m_simK = -1;
    freeScan();
    image = QImage(); bscan = QImage();
    profDist.clear(); profDb.clear();
    m_peakX = m_peakY = 0;
    setBusy(false);
    emit updated();
}

void Sar::undoLast()
{
    if (m_pos.empty() || m_busy) return;
    sc_vna_free(&m_pos.back().v);
    m_pos.pop_back();
    scanX.removeLast();
    rebuildImage();
}

QVector<QPointF> Sar::trueTargets() const
{
    QVector<QPointF> t;
    if (!m_simulate) return t;
    t << QPointF(m_t1x, m_t1y);
    if (m_t2on) t << QPointF(m_t2x, m_t2y);
    return t;
}

void Sar::moveTargetTo(double x, double y)
{
    if (!m_simulate || m_busy) return;
    // move whichever target is closer
    if (m_t2on && std::hypot(x - m_t2x, y - m_t2y) < std::hypot(x - m_t1x, y - m_t1y)) { m_t2x = x; m_t2y = y; }
    else { m_t1x = x; m_t1y = y; }
    if (y <= m_wall) m_wall = std::max(0.2, y - 0.2);
    emit settingsChanged();
    runSimScan();
}

// ---------------------------------------------------------------- simulation
// Same physics as `sarscan simulate`: direct path, wall echo (image source), targets seen
// through the wall twice with a transmission that falls as 1/f (mass law), random device latency.
bool Sar::simCapture(double xk, sc_vna *out)
{
    const double sr = 48000, tw = 0.3, noise = 1e-3, micDx = 0.10;
    uint32_t nc; float *chirp = sc_chirp(sr, m_f0, m_f1, m_len, 0.9, &nc);
    uint32_t pre = uint32_t(0.05 * sr);
    uint32_t n = pre + nc + uint32_t((2 * m_range / m_c + 0.3 + 0.2) * sr);
    int N = 1; while (uint32_t(N) < n) N <<= 1;
    sc_fft *f = sc_fft_create(N);
    std::vector<double> Rr(N, 0), Ri(N, 0), Xr(N), Xi(N);
    std::vector<float> ref(n, 0), rx(n);
    for (uint32_t i = 0; i < nc; i++) { ref[pre + i] = chirp[i]; Rr[pre + i] = chirp[i]; }
    sc_fft_run(f, Rr.data(), Ri.data(), 0);
    auto urand = [&] { m_seed = m_seed * 1664525u + 1013904223u; return (m_seed >> 8) / 16777216.0; };
    auto gauss = [&] { double u1; do { u1 = urand(); } while (u1 <= 0); double u2 = urand(); return std::sqrt(-2 * std::log(u1)) * std::cos(2 * M_PI * u2); };
    double latency = 0.05 + 0.15 * urand();
    double sx = xk, sy = 0, mx = xk + micDx, my = 0, d = std::hypot(sx - mx, sy - my);
    double pt[8], pa[8]; int pth[8], np = 0;
    pt[np] = d / m_c; pa[np] = 0.1 / std::max(d, 0.05); pth[np++] = 0;
    if (m_wall > 0) { double L = std::hypot(sx - mx, 2 * m_wall - sy - my); pt[np] = L / m_c; pa[np] = 0.8 * 0.1 / L; pth[np++] = 0; }
    for (const QPointF &t : trueTargets()) {
        double rs = std::hypot(t.x() - sx, t.y() - sy), rm = std::hypot(t.x() - mx, t.y() - my);
        pt[np] = (rs + rm) / m_c; pa[np] = 0.01 / (rs * rm); pth[np++] = (m_wall > 0 && t.y() > m_wall) ? 1 : 0;
    }
    for (int b = 0; b <= N / 2; b++) {
        double fr = b * sr / N, gr = 0, gi = 0, T = fr > 0 ? std::min(1.0, tw * 2000.0 / fr) : 1.0;
        for (int q = 0; q < np; q++) {
            double amp = pa[q] * (pth[q] ? T * T : 1.0), ph = -2 * M_PI * fr * (pt[q] + latency);
            gr += amp * std::cos(ph); gi += amp * std::sin(ph);
        }
        Xr[b] = Rr[b] * gr - Ri[b] * gi; Xi[b] = Rr[b] * gi + Ri[b] * gr;
        if (b > 0 && b < N / 2) { Xr[N - b] = Xr[b]; Xi[N - b] = -Xi[b]; }
    }
    sc_fft_run(f, Xr.data(), Xi.data(), 1);
    for (uint32_t i = 0; i < n; i++) rx[i] = float(Xr[i] + noise * gauss());
    sc_fft_destroy(f); free(chirp);
    if (sc_vna_measure(out, rx.data(), ref.data(), n, sr, m_f0, m_f1) || sc_vna_align(out, -10)) return false;
    double amp = out->direct_amp, snr = out->snr_db;
    sc_vna_normalize(out);
    out->direct_amp = amp; out->snr_db = snr;
    return true;
}

void Sar::runSimScan()
{
    if (!m_simulate) return;
    clearScan();
    m_seed = 1;
    m_simK = 0;
    setBusy(true);
    setStatus(QStringLiteral("Simulating a scan: the pretend mic + speaker slide along the wall in %1 cm steps…").arg(m_stepCm));
}

// ---------------------------------------------------------------- live pings
void Sar::testPing()
{
    if (!m_audioOn || m_busy) return;
    m_job = Test; m_pingsLeft = 1; m_pingsDone = 0;
    setBusy(true);
    setStatus(QStringLiteral("Pinging… keep quiet"));
}

void Sar::measureHere()
{
    if (!m_audioOn || m_busy) return;
    m_job = Measure; m_pingsLeft = std::max(1, m_avg); m_pingsDone = 0;
    sc_vna_free(&m_acc); m_acc = sc_vna{};
    setBusy(true);
    setStatus(QStringLiteral("Measuring position %1 at x = %2 m (%3 pings)… keep still")
                  .arg(m_pos.size() + 1).arg(nextX(), 0, 'f', 2).arg(m_pingsLeft));
}

void Sar::tick()
{
    // simulated scan: a few positions per tick so the picture builds up visibly
    if (m_simK >= 0) {
        for (int i = 0; i < 2 && m_simK < m_nPos; i++, m_simK++) {
            sc_vna v{};
            double x = m_simK * m_stepCm / 100;
            if (simCapture(x, &v)) addPosition(x, v);
        }
        if (m_simK >= m_nPos) {
            m_simK = -1;
            setBusy(false);
            setStatus(QStringLiteral("Done: %1 positions. Brightest spot at x = %2 m, %3 m away. Toggle 'Remove wall' to compare; click the picture to move a hidden object.")
                          .arg(m_pos.size()).arg(m_peakX, 0, 'f', 2).arg(m_peakY, 0, 'f', 2));
        }
        return;
    }
    if (m_job == None || !m_audioOn) return;
    if (!m_pinging) {
        if (m_wait.isValid() && m_wait.elapsed() < m_waitMs) return;
        sc_ping_params pp = sc_ping_defaults();
        pp.f0 = m_f0; pp.f1 = m_f1; pp.length_s = m_len; pp.range_m = m_range; pp.c = m_c; pp.latency_pad_s = 0.6;
        std::memset(&m_ping, 0, sizeof m_ping);
        if (sc_ping_begin(&m_ping, &pp) != 0) return;   // speaker busy: try again next tick
        m_pinging = true;
        return;
    }
    if (!sc_ping_ready(&m_ping)) return;
    m_pinging = false;
    sc_vna v{};
    bool ok = sc_ping_finish(&m_ping) == 0
              && sc_vna_measure(&v, m_ping.rx, m_ping.ref, m_ping.n, sc_audio_sample_rate(), m_f0, m_f1) == 0
              && sc_vna_align(&v, -10) == 0;
    float pk = 0;
    if (ok) for (uint32_t i = 0; i < m_ping.n; i++) pk = std::max(pk, std::fabs(m_ping.rx[i]));
    sc_ping_free(&m_ping);
    m_wait.start(); m_waitMs = 150;   // let the room ring down
    if (!ok) {
        m_job = None; setBusy(false);
        setStatus(QStringLiteral("Ping failed: no clear direct sound. Check the speaker volume and that the mic hears it."));
        return;
    }
    double amp = v.direct_amp, snr = v.snr_db;
    sc_vna_normalize(&v);
    v.direct_amp = amp; v.snr_db = snr;
    m_lastSnr = snr; m_lastDirectMs = v.direct_s * 1000;
    QString warn = pk > 0.98f ? QStringLiteral("  ⚠ mic clipped: turn the volume down") : pk < 0.01f ? QStringLiteral("  ⚠ very quiet: turn the volume up") : QString();
    if (m_job == Test) {
        showProfile(v);
        sc_vna_free(&v);
        m_job = None; setBusy(false);
        setStatus(QStringLiteral("Test ping: direct sound after %1 ms, signal-to-noise %2 dB (want 40+).%3")
                      .arg(m_lastDirectMs, 0, 'f', 1).arg(snr, 0, 'f', 1).arg(warn));
        emit updated();
        return;
    }
    if (m_pingsDone == 0) sc_vna_copy(&m_acc, &v); else sc_vna_accumulate(&m_acc, &v, 1.0);
    sc_vna_free(&v);
    m_pingsDone++;
    if (--m_pingsLeft > 0) return;
    for (int k = 0; k < m_acc.nb; k++) { m_acc.hr[k] /= m_pingsDone; m_acc.hi[k] /= m_pingsDone; }
    m_job = None; setBusy(false);
    double x = nextX();
    addPosition(x, m_acc);
    m_acc = sc_vna{};
    if (int(m_pos.size()) >= m_nPos)
        setStatus(QStringLiteral("Scan complete (%1 positions). The picture shows what is behind the wall.%2").arg(m_pos.size()).arg(warn));
    else
        setStatus(QStringLiteral("Saved position %1 (SNR %2 dB). Now move the mic + speaker %3 cm along the wall to x = %4 m and press 'Measure here'.%5")
                      .arg(m_pos.size()).arg(snr, 0, 'f', 1).arg(m_stepCm).arg(nextX(), 0, 'f', 2).arg(warn));
}

// ---------------------------------------------------------------- results
void Sar::addPosition(double x, sc_vna &v)
{
    m_pos.push_back({ x, v });   // takes ownership of v's buffers
    scanX << x;
    showProfile(v);
    rebuildImage();
}

void Sar::showProfile(const sc_vna &v)
{
    sc_profile p{};
    if (sc_vna_profile(&v, -0.002, 2 * m_range / m_c, 4, 1, &p) != 0) return;
    profDist.clear(); profDb.clear();
    std::vector<double> mag(p.n);
    int j0 = std::max(0, int(std::lround(-p.t0 / p.dt)));
    for (int i = 0; i < p.n; i++) mag[i] = std::hypot(p.re[i], p.im[i]);
    double ref = mag[j0] > 0 ? mag[j0] : 1e-15;
    for (int i = 0; i < p.n; i++) {
        profDist << float(m_c * (p.t0 + i * p.dt) / 2);
        profDb << float(20 * std::log10(mag[i] / ref + 1e-15));
    }
    sc_echo e[5];
    double res = m_c / (2 * (v.f1 - v.f0)), sep = std::max(0.05, 2 * res);
    int ne = sc_find_echoes(mag.data(), uint32_t(p.n), uint32_t(j0), 1.0 / p.dt, m_c, 0.10, m_range, sep, -60, e, 5);
    QStringList s;
    for (int i = 0; i < ne; i++) s << QStringLiteral("%1 m  %2 dB").arg(e[i].metres, 5, 'f', 2).arg(e[i].db, 5, 'f', 1);
    m_echoes = s.join(QLatin1Char('\n'));
    sc_profile_free(&p);
}

void Sar::rebuildImage()
{
    const int n = int(m_pos.size());
    if (n < 2) { image = QImage(); bscan = QImage(); emit updated(); return; }
    // working copies so 'Remove wall' can be toggled without re-measuring
    std::vector<sc_vna> v(n);
    std::vector<double> xs(n);
    for (int j = 0; j < n; j++) { sc_vna_copy(&v[j], &m_pos[j].v); xs[j] = m_pos[j].x; }
    if (m_meansub) {
        // the direct path and the flat wall look the same at every position: subtract the mean
        const int nb = v[0].nb;
        for (int k = 0; k < nb; k++) {
            double mr = 0, mi = 0;
            for (int j = 0; j < n; j++) { mr += v[j].hr[k]; mi += v[j].hi[k]; }
            mr /= n; mi /= n;
            for (int j = 0; j < n; j++) { v[j].hr[k] -= mr; v[j].hi[k] -= mi; }
        }
    }
    sc_sar_params p = sc_sar_defaults();
    p.c = m_c;
    p.mic_dx = m_simulate ? 0.10 : 0;
    double xmid = 0.5 * (xs.front() + xs.back()), half = 0.5 * std::fabs(xs.back() - xs.front()) + 0.5;
    p.x0 = xmid - half; p.x1 = xmid + half; p.y0 = 0.2; p.y1 = m_range; p.res = 0.01;
    std::vector<sc_profile> prof(n);
    double tmax = 2.0 * std::hypot(p.x1 - p.x0 + 1, p.y1 + 1) / p.c;
    for (int j = 0; j < n; j++) sc_vna_profile(&v[j], -0.002, tmax, 4, 1, &prof[j]);

    auto toImage = [&](const std::vector<double> &mag, int nx, int ny) {
        double mx = 1e-30;
        for (double m : mag) mx = std::max(mx, m);
        QImage img(nx, ny, QImage::Format_RGB32);
        for (int iy = 0; iy < ny; iy++) {
            QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(ny - 1 - iy));   // y up
            for (int ix = 0; ix < nx; ix++) {
                double db = 20 * std::log10(mag[size_t(iy) * nx + ix] / mx + 1e-15);
                row[ix] = scope::heat(1 + db / m_db);
            }
        }
        return img;
    };
    // B-scan: |profile| vs position and one-way distance
    const int nr = int(m_range / 0.01) + 1;
    std::vector<double> bs(size_t(nr) * n);
    for (int ir = 0; ir < nr; ir++)
        for (int j = 0; j < n; j++) { double re, im; sc_profile_at(&prof[j], 2 * ir * 0.01 / m_c, &re, &im); bs[size_t(ir) * n + j] = std::hypot(re, im); }
    bscan = toImage(bs, n, nr);
    bsX0 = xs.front(); bsX1 = xs.back(); bsR = m_range;

    sc_sar_image im{};
    if (sc_sar_backproject(&p, n, xs.data(), prof.data(), &im) == 0) {
        std::vector<double> mag(size_t(im.nx) * im.ny);
        for (size_t i = 0; i < mag.size(); i++) mag[i] = std::hypot(im.re[i], im.im[i]);
        image = toImage(mag, im.nx, im.ny);
        imgX0 = p.x0; imgX1 = p.x1; imgY0 = p.y0; imgY1 = p.y1;
        sc_sar_image_peak(&im, &m_peakX, &m_peakY);
        sc_sar_image_free(&im);
    }
    for (auto &pr : prof) sc_profile_free(&pr);
    for (auto &x : v) sc_vna_free(&x);
    emit updated();
}

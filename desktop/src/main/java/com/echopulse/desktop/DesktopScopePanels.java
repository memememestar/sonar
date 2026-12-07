package com.echopulse.desktop;

import javax.swing.JPanel;
import java.awt.BasicStroke;
import java.awt.Color;
import java.awt.Font;
import java.awt.Graphics;
import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.geom.Path2D;
import java.util.Collections;
import java.util.List;

/**
 * Anti-aliased Java2D scientific oscilloscopes for EchoPulse Desktop:
 * - Beamformed In-Phase / Quadrature Cardiac Wave + Beat Segment Markers (Wang et al. Fig. 2)
 * - Beat-to-Beat R-R Interval Time Series (Fig. 6)
 * - 0-2 m Channel Impulse Response + Raised-Cosine Suppression Window (Eq. 5)
 * - 16-23 kHz Ultrasonic Reflection Spectrum & Respiration Trace
 */
public final class DesktopScopePanels {

    private DesktopScopePanels() {}

    static final Color BG_CARD = new Color(0x0D1B2A);
    static final Color GRID = new Color(0x1E334A);
    static final Color CORAL = new Color(0xFF5A79);
    static final Color CYAN = new Color(0x22E1FF);
    static final Color TEAL = new Color(0x2EE59D);
    static final Color AMBER = new Color(0xFFB74D);
    static final Color TEXT_MUTED = new Color(0x8FA7BF);

    public static final class CardiacIqPanel extends JPanel {
        private float[] inPhase = new float[0];
        private float[] quadrature = new float[0];
        private float[] boundaries = new float[0];

        public CardiacIqPanel() {
            setBackground(BG_CARD);
        }

        public void updateData(float[] iWave, float[] qWave, float[] segFractions) {
            this.inPhase = iWave;
            this.quadrature = qWave;
            this.boundaries = segFractions;
            repaint();
        }

        @Override
        protected void paintComponent(Graphics g) {
            super.paintComponent(g);
            Graphics2D g2 = (Graphics2D) g.create();
            g2.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
            int w = getWidth(), h = getHeight();
            drawGrid(g2, w, h);

            // Beat boundary dotted lines (Fig. 2)
            g2.setColor(new Color(0xFFB74D));
            g2.setStroke(new BasicStroke(1.2f, BasicStroke.CAP_BUTT, BasicStroke.JOIN_BEVEL, 0f, new float[]{4f, 4f}, 0f));
            for (float frac : boundaries) {
                int x = Math.round(frac * w);
                g2.drawLine(x, 18, x, h - 14);
            }

            // Quadrature dashed cyan
            if (quadrature.length >= 2) {
                g2.setColor(CYAN);
                g2.setStroke(new BasicStroke(1.8f, BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND, 0f, new float[]{6f, 4f}, 0f));
                g2.draw(buildWavePath(quadrature, w, h));
            }
            // In-Phase solid coral
            if (inPhase.length >= 2) {
                g2.setColor(CORAL);
                g2.setStroke(new BasicStroke(2.2f, BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND));
                g2.draw(buildWavePath(inPhase, w, h));
            }

            g2.setFont(new Font(Font.MONOSPACED, Font.PLAIN, 11));
            g2.setColor(CORAL);
            g2.drawString("I (In-Phase)", 10, 15);
            g2.setColor(CYAN);
            g2.drawString("Q (Quadrature)", 110, 15);
            g2.setColor(AMBER);
            g2.drawString("| Beat Segments", 225, 15);
            g2.dispose();
        }
    }

    public static final class RrSeriesPanel extends JPanel {
        private List<Integer> rrList = Collections.emptyList();

        public RrSeriesPanel() {
            setBackground(BG_CARD);
        }

        public void updateData(List<Integer> rrIntervalsMs) {
            this.rrList = rrIntervalsMs;
            repaint();
        }

        @Override
        protected void paintComponent(Graphics g) {
            super.paintComponent(g);
            Graphics2D g2 = (Graphics2D) g.create();
            g2.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
            int w = getWidth(), h = getHeight();
            drawGrid(g2, w, h);

            int top = 22, bottom = h - 20;
            int minRr = 400, maxRr = 1200;
            g2.setFont(new Font(Font.MONOSPACED, Font.PLAIN, 11));
            g2.setColor(TEXT_MUTED);
            g2.drawString("1200 ms", 8, top + 4);
            g2.drawString("800 ms", 8, (top + bottom) / 2 + 4);
            g2.drawString("400 ms", 8, bottom);

            if (rrList.size() >= 2) {
                int left = 62, right = w - 16;
                Path2D.Float path = new Path2D.Float();
                int n = rrList.size();
                for (int i = 0; i < n; i++) {
                    float x = left + ((float) i / (n - 1)) * (right - left);
                    float norm = (rrList.get(i) - minRr) / (float) (maxRr - minRr);
                    norm = Math.max(0f, Math.min(1f, norm));
                    float y = bottom - norm * (bottom - top);
                    if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
                }
                g2.setColor(CORAL);
                g2.setStroke(new BasicStroke(2.2f, BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND));
                g2.draw(path);

                for (int i = 0; i < n; i++) {
                    float x = left + ((float) i / (n - 1)) * (right - left);
                    float norm = Math.max(0f, Math.min(1f, (rrList.get(i) - minRr) / (float) (maxRr - minRr)));
                    float y = bottom - norm * (bottom - top);
                    g2.setColor(AMBER);
                    g2.fillOval(Math.round(x) - 3, Math.round(y) - 3, 6, 6);
                }
            }
            g2.dispose();
        }
    }

    public static final class ImpulseResponsePanel extends JPanel {
        private float[] profile = new float[0];
        private float maxMeters = 2.0f;
        private float cutoffMeters = 1.0f;

        public ImpulseResponsePanel() {
            setBackground(BG_CARD);
        }

        public void updateData(float[] profile, float maxMeters, float cutoffMeters) {
            this.profile = profile;
            this.maxMeters = maxMeters;
            this.cutoffMeters = cutoffMeters;
            repaint();
        }

        @Override
        protected void paintComponent(Graphics g) {
            super.paintComponent(g);
            Graphics2D g2 = (Graphics2D) g.create();
            g2.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
            int w = getWidth(), h = getHeight();
            drawGrid(g2, w, h);

            int top = 22, bottom = h - 22;
            float cutFrac = Math.max(0.05f, Math.min(1f, cutoffMeters / Math.max(0.5f, maxMeters)));
            int cutX = Math.round(cutFrac * w);

            // Shaded echo suppression zone > cutoffMeters
            g2.setColor(new Color(255, 90, 121, 26));
            g2.fillRect(cutX, top, w - cutX, bottom - top);

            // Raised cosine envelope curve (Eq. 5)
            Path2D.Float winPath = new Path2D.Float();
            for (int x = 0; x <= cutX; x++) {
                double u = (double) x / Math.max(1, cutX);
                double env = 0.5 * (1.0 - Math.cos(2.0 * Math.PI * u));
                float y = (float) (bottom - env * (bottom - top));
                if (x == 0) winPath.moveTo(x, y); else winPath.lineTo(x, y);
            }
            g2.setColor(AMBER);
            g2.setStroke(new BasicStroke(1.5f, BasicStroke.CAP_BUTT, BasicStroke.JOIN_BEVEL, 0f, new float[]{5f, 4f}, 0f));
            g2.draw(winPath);

            // Channel Impulse Response bars
            if (profile.length > 0) {
                g2.setColor(CYAN);
                float barW = Math.max(2f, (float) w / profile.length - 1f);
                for (int i = 0; i < profile.length; i++) {
                    int x = Math.round(((float) i / profile.length) * w);
                    int barH = Math.round(profile[i] * (bottom - top));
                    g2.fillRect(x, bottom - barH, Math.round(barW), barH);
                }
            }

            g2.setFont(new Font(Font.MONOSPACED, Font.PLAIN, 11));
            g2.setColor(TEXT_MUTED);
            g2.drawString("0.0 m (Direct)", 8, h - 6);
            g2.setColor(AMBER);
            g2.drawString(String.format("Cutoff %.1f m", cutoffMeters), Math.max(8, cutX - 42), 14);
            g2.setColor(TEXT_MUTED);
            g2.drawString(String.format("%.1f m", maxMeters), w - 42, h - 6);
            g2.dispose();
        }
    }

    public static final class SimpleWavePanel extends JPanel {
        private float[] wave = new float[0];
        private final Color color;
        private final String title;
        private final boolean isDbSpectrum;
        private float bandStartFrac = 0.35f;
        private float bandEndFrac = 0.72f;

        public SimpleWavePanel(Color color, String title, boolean isDbSpectrum) {
            this.color = color;
            this.title = title;
            this.isDbSpectrum = isDbSpectrum;
            setBackground(BG_CARD);
        }

        public void updateWave(float[] data, float bandStartFrac, float bandEndFrac) {
            this.wave = data;
            this.bandStartFrac = bandStartFrac;
            this.bandEndFrac = bandEndFrac;
            repaint();
        }

        @Override
        protected void paintComponent(Graphics g) {
            super.paintComponent(g);
            Graphics2D g2 = (Graphics2D) g.create();
            g2.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
            int w = getWidth(), h = getHeight();
            drawGrid(g2, w, h);

            if (isDbSpectrum) {
                int x0 = Math.round(bandStartFrac * w);
                int x1 = Math.round(bandEndFrac * w);
                g2.setColor(new Color(34, 225, 255, 28));
                g2.fillRect(x0, 18, Math.max(2, x1 - x0), h - 32);
            }

            if (wave.length >= 2) {
                Path2D.Float p = new Path2D.Float();
                int top = 22, bottom = h - 18;
                for (int i = 0; i < wave.length; i++) {
                    float x = ((float) i / (wave.length - 1)) * w;
                    float y;
                    if (isDbSpectrum) {
                        float norm = Math.max(0f, Math.min(1f, (wave[i] + 96f) / 96f));
                        y = bottom - norm * (bottom - top);
                    } else {
                        float mid = 0.5f * (top + bottom);
                        y = mid - wave[i] * (0.42f * (bottom - top));
                    }
                    if (i == 0) p.moveTo(x, y); else p.lineTo(x, y);
                }
                g2.setColor(color);
                g2.setStroke(new BasicStroke(2.1f, BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND));
                g2.draw(p);
            }

            g2.setFont(new Font(Font.MONOSPACED, Font.PLAIN, 11));
            g2.setColor(color);
            g2.drawString(title, 10, 15);
            g2.dispose();
        }
    }

    private static void drawGrid(Graphics2D g2, int w, int h) {
        g2.setColor(GRID);
        g2.setStroke(new BasicStroke(1f));
        for (int i = 1; i < 4; i++) {
            int y = (h * i) / 4;
            g2.drawLine(0, y, w, y);
        }
        for (int i = 1; i < 6; i++) {
            int x = (w * i) / 6;
            g2.drawLine(x, 0, x, h);
        }
    }

    private static Path2D.Float buildWavePath(float[] samples, int w, int h) {
        Path2D.Float path = new Path2D.Float();
        int top = 22, bottom = h - 14;
        float mid = 0.5f * (top + bottom);
        float amp = 0.44f * (bottom - top);
        for (int i = 0; i < samples.length; i++) {
            float x = ((float) i / (samples.length - 1)) * w;
            float y = mid - samples[i] * amp;
            if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
        }
        return path;
    }
}

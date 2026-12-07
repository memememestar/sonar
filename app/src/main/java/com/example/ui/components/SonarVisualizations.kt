package com.example.ui.components

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.dp
import com.example.sonar.IQPoint
import com.example.sonar.SonarLockState
import com.example.ui.theme.LocalSonarColors
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.min

/**
 * Animated concentric ultrasonic sonar wave visualizer driven by live echo amplitude & lock state.
 */
@Composable
fun SonarRadarCanvas(
    isRunning: Boolean,
    echoAmplitude: Float,
    lockState: SonarLockState,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val primaryColor = when (lockState) {
        SonarLockState.LOCKED -> sonarColors.signalLocked
        SonarLockState.MOTION_ARTIFACT, SonarLockState.WEAK_ECHO -> sonarColors.warningAmber
        SonarLockState.ERROR -> MaterialTheme.colorScheme.error
        else -> sonarColors.respirationWave
    }
    val gridColor = sonarColors.scopeGrid

    val infiniteTransition = rememberInfiniteTransition(label = "sonar_radar_pulse")
    val wavePhase by infiniteTransition.animateFloat(
        initialValue = 0f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 2200, easing = LinearEasing),
            repeatMode = RepeatMode.Restart
        ),
        label = "sonar_wave_phase"
    )

    Canvas(modifier = modifier.fillMaxSize()) {
        val center = Offset(size.width * 0.5f, size.height * 0.5f)
        val maxRadius = min(size.width, size.height) * 0.46f

        val glowAlpha = if (isRunning) (0.14f + echoAmplitude * 0.18f).coerceIn(0.12f, 0.36f) else 0.08f
        drawCircle(
            brush = Brush.radialGradient(
                colors = listOf(primaryColor.copy(alpha = glowAlpha), Color.Transparent),
                center = center,
                radius = maxRadius * 1.15f
            ),
            radius = maxRadius * 1.15f,
            center = center
        )

        listOf(0.32f, 0.62f, 0.92f).forEach { frac ->
            drawCircle(
                color = gridColor.copy(alpha = 0.75f),
                radius = maxRadius * frac,
                center = center,
                style = Stroke(width = 1.dp.toPx())
            )
        }
        drawLine(
            color = gridColor.copy(alpha = 0.45f),
            start = Offset(center.x - maxRadius, center.y),
            end = Offset(center.x + maxRadius, center.y),
            strokeWidth = 1.dp.toPx()
        )
        drawLine(
            color = gridColor.copy(alpha = 0.45f),
            start = Offset(center.x, center.y - maxRadius),
            end = Offset(center.x, center.y + maxRadius),
            strokeWidth = 1.dp.toPx()
        )

        if (isRunning) {
            for (ringIdx in 0 until 3) {
                val p = (wavePhase + ringIdx / 3f) % 1f
                val r = maxRadius * (0.16f + 0.84f * p)
                val alpha = (1f - p) * (0.55f + echoAmplitude * 0.35f)
                drawCircle(
                    color = primaryColor.copy(alpha = alpha.coerceIn(0f, 0.9f)),
                    radius = r,
                    center = center,
                    style = Stroke(width = (2.2f - p * 1.1f).dp.toPx())
                )
            }
        }

        drawCircle(
            color = primaryColor.copy(alpha = if (isRunning) 0.25f else 0.12f),
            radius = maxRadius * (0.17f + if (isRunning) echoAmplitude * 0.08f else 0f),
            center = center
        )
        drawCircle(
            color = primaryColor,
            radius = 5.5.dp.toPx(),
            center = center
        )
    }
}

/**
 * Paper Fig. 2 Visualization: Beamformed complex cardiac rhythm waveform displaying BOTH
 * In-Phase (solid coral) and Quadrature (dashed cyan) components along with vertical dotted
 * beat segmentation boundaries discovered by the rotation-invariant segmenter (Eqs. 11–15).
 */
@Composable
fun BeamformedCardiacIqCanvas(
    inPhase: List<Float>,
    quadrature: List<Float>,
    segmentFractions: List<Float>,
    isRunning: Boolean,
    showGrid: Boolean = true,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val inPhaseColor = sonarColors.cardiacWave
    val quadColor = sonarColors.respirationWave
    val segColor = sonarColors.warningAmber
    val gridColor = sonarColors.scopeGrid
    val mutedColor = sonarColors.textMuted

    Canvas(modifier = modifier.fillMaxSize()) {
        val w = size.width
        val h = size.height
        val midY = h * 0.5f

        if (showGrid) {
            for (i in 1..3) {
                val y = h * (i / 4f)
                drawLine(
                    color = gridColor.copy(alpha = 0.45f),
                    start = Offset(0f, y),
                    end = Offset(w, y),
                    strokeWidth = 0.8.dp.toPx()
                )
            }
        }

        // Zero center baseline
        drawLine(
            color = mutedColor.copy(alpha = 0.25f),
            start = Offset(0f, midY),
            end = Offset(w, midY),
            strokeWidth = 1.dp.toPx(),
            pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 6f))
        )

        // Vertical dotted heartbeat segmentation markers (Fig. 2)
        if (segmentFractions.isNotEmpty() && showGrid) {
            val dottedEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 6f))
            segmentFractions.forEach { frac ->
                val x = frac.coerceIn(0f, 1f) * w
                drawLine(
                    color = segColor.copy(alpha = 0.6f),
                    start = Offset(x, 0f),
                    end = Offset(x, h),
                    strokeWidth = 1.2.dp.toPx(),
                    pathEffect = dottedEffect
                )
            }
        }

        val count = min(inPhase.size, quadrature.size)
        if (count < 2) {
            if (!isRunning) {
                drawLine(
                    color = inPhaseColor.copy(alpha = 0.25f),
                    start = Offset(0f, midY),
                    end = Offset(w, midY),
                    strokeWidth = 1.6.dp.toPx()
                )
            }
            return@Canvas
        }

        val usableHalfH = h * 0.40f
        val stepX = w / (count - 1).coerceAtLeast(1)

        val rePath = Path()
        val imPath = Path()
        var lastReY = midY
        var lastImY = midY
        for (i in 0 until count) {
            val x = i * stepX
            val yRe = midY - inPhase[i].coerceIn(-1f, 1f) * usableHalfH
            val yIm = midY - quadrature[i].coerceIn(-1f, 1f) * usableHalfH
            if (i == 0) {
                rePath.moveTo(x, yRe)
                imPath.moveTo(x, yIm)
            } else {
                val ctrlX = (i - 0.5f) * stepX
                rePath.cubicTo(ctrlX, lastReY, ctrlX, yRe, x, yRe)
                imPath.cubicTo(ctrlX, lastImY, ctrlX, yIm, x, yIm)
            }
            lastReY = yRe
            lastImY = yIm
        }

        // Quadrature component (dashed cyan, matching Fig. 2 dotted/dashed secondary channel)
        drawPath(
            path = imPath,
            color = quadColor.copy(alpha = 0.78f),
            style = Stroke(
                width = 1.6.dp.toPx(),
                cap = StrokeCap.Round,
                pathEffect = PathEffect.dashPathEffect(floatArrayOf(10f, 7f))
            )
        )

        // In-phase component (solid coral primary channel)
        drawPath(
            path = rePath,
            color = inPhaseColor,
            style = Stroke(
                width = 2.2.dp.toPx(),
                cap = StrokeCap.Round,
                join = StrokeJoin.Round
            )
        )
    }
}

/**
 * Paper Fig. 6 Visualization: Beat-to-beat R–R interval time series in milliseconds (400–1300 ms),
 * allowing visual inspection of regular sinus rhythm, respiratory sinus arrhythmia, or irregular AFib.
 */
@Composable
fun RrIntervalSeriesCanvas(
    rrIntervalsMs: List<Int>,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val lineColor = sonarColors.cardiacWave
    val gridColor = sonarColors.scopeGrid
    val mutedColor = sonarColors.textMuted

    Canvas(modifier = modifier.fillMaxSize()) {
        val w = size.width
        val h = size.height
        val minMs = 400f
        val maxMs = 1300f
        val spanMs = maxMs - minMs

        // Horizontal reference lines at 600, 800, 1000, 1200 ms
        listOf(600f, 800f, 1000f, 1200f).forEach { refMs ->
            val norm = (refMs - minMs) / spanMs
            val y = h - norm * h
            drawLine(
                color = gridColor.copy(alpha = 0.55f),
                start = Offset(0f, y),
                end = Offset(w, y),
                strokeWidth = 0.9.dp.toPx()
            )
        }

        if (rrIntervalsMs.isEmpty()) {
            drawLine(
                color = mutedColor.copy(alpha = 0.25f),
                start = Offset(0f, h * 0.5f),
                end = Offset(w, h * 0.5f),
                strokeWidth = 1.2.dp.toPx(),
                pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f, 8f))
            )
            return@Canvas
        }

        val count = rrIntervalsMs.size
        val padX = 10.dp.toPx()
        val usableW = (w - padX * 2f).coerceAtLeast(1f)
        val stepX = if (count > 1) usableW / (count - 1) else 0f

        val path = Path()
        val pts = ArrayList<Offset>(count)

        rrIntervalsMs.forEachIndexed { idx, rr ->
            val x = if (count > 1) padX + idx * stepX else w * 0.5f
            val norm = ((rr.toFloat() - minMs) / spanMs).coerceIn(0.02f, 0.98f)
            val y = h - norm * h
            val pt = Offset(x, y)
            pts.add(pt)
            if (idx == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }

        if (count >= 2) {
            drawPath(
                path = path,
                color = lineColor,
                style = Stroke(width = 2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round)
            )
        }

        pts.forEachIndexed { idx, pt ->
            val isLatest = idx == pts.lastIndex
            if (isLatest) {
                drawCircle(color = lineColor.copy(alpha = 0.30f), radius = 7.dp.toPx(), center = pt)
            }
            drawCircle(
                color = if (isLatest) lineColor else lineColor.copy(alpha = 0.85f),
                radius = if (isLatest) 3.8.dp.toPx() else 2.8.dp.toPx(),
                center = pt
            )
        }
    }
}

/**
 * Paper Fig. 1C / Eq. 5 Visualization: Acoustic channel impulse response energy vs distance (0–2.0 m)
 * with the Raised-Cosine Multipath Echo Suppression Window W(t) overlaid at [cutoffMeters].
 */
@Composable
fun ImpulseResponseCanvas(
    profile: List<Float>,
    maxDistanceMeters: Float,
    cutoffMeters: Float,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val traceColor = sonarColors.respirationWave
    val windowColor = sonarColors.warningAmber
    val gridColor = sonarColors.scopeGrid

    Canvas(modifier = modifier.fillMaxSize()) {
        val w = size.width
        val h = size.height
        val maxD = maxDistanceMeters.coerceAtLeast(0.5f)

        // Vertical distance grid lines at 0.5m, 1.0m, 1.5m
        listOf(0.5f, 1.0f, 1.5f).forEach { dist ->
            val x = (dist / maxD).coerceIn(0f, 1f) * w
            drawLine(
                color = gridColor.copy(alpha = 0.5f),
                start = Offset(x, 0f),
                end = Offset(x, h),
                strokeWidth = 0.9.dp.toPx()
            )
        }

        // Shaded suppression zone (> cutoffMeters)
        val cutoffX = (cutoffMeters / maxD).coerceIn(0.1f, 0.98f) * w
        drawRect(
            color = sonarColors.cardiacGlow.copy(alpha = 0.25f),
            topLeft = Offset(cutoffX, 0f),
            size = Size(w - cutoffX, h)
        )

        // Raised-cosine echo suppression window curve W(t) over [0 .. cutoffMeters]
        val winPath = Path()
        val steps = 48
        for (i in 0..steps) {
            val u = i.toFloat() / steps.toFloat()
            val x = u * cutoffX
            val winVal = (0.5 * (1.0 - cos(2.0 * PI * u))).toFloat()
            val y = h - winVal * (h * 0.88f) - 2.dp.toPx()
            if (i == 0) winPath.moveTo(x, y) else winPath.lineTo(x, y)
        }
        drawPath(
            path = winPath,
            color = windowColor.copy(alpha = 0.85f),
            style = Stroke(
                width = 1.6.dp.toPx(),
                pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f, 6f))
            )
        )

        // Vertical cutoff line at D
        drawLine(
            color = windowColor,
            start = Offset(cutoffX, 0f),
            end = Offset(cutoffX, h),
            strokeWidth = 1.4.dp.toPx()
        )

        if (profile.size < 2) return@Canvas

        val stepX = w / (profile.size - 1).coerceAtLeast(1)
        val linePath = Path()
        val fillPath = Path()
        profile.forEachIndexed { idx, v ->
            val x = idx * stepX
            val y = h - v.coerceIn(0f, 1f) * (h * 0.88f)
            if (idx == 0) {
                linePath.moveTo(x, y)
                fillPath.moveTo(x, h)
                fillPath.lineTo(x, y)
            } else {
                linePath.lineTo(x, y)
                fillPath.lineTo(x, y)
            }
        }
        fillPath.lineTo(w, h)
        fillPath.close()

        drawPath(
            path = fillPath,
            brush = Brush.verticalGradient(
                colors = listOf(traceColor.copy(alpha = 0.30f), traceColor.copy(alpha = 0.02f))
            )
        )
        drawPath(
            path = linePath,
            color = traceColor,
            style = Stroke(width = 2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round)
        )
    }
}

/**
 * Smooth single-channel live waveform canvas (used for Respiration wave).
 */
@Composable
fun LiveWaveformCanvas(
    samples: List<Float>,
    traceColor: Color,
    isRunning: Boolean,
    showGrid: Boolean = true,
    modifier: Modifier = Modifier
) {
    val gridColor = LocalSonarColors.current.scopeGrid
    val mutedColor = LocalSonarColors.current.textMuted

    Canvas(modifier = modifier.fillMaxSize()) {
        val w = size.width
        val h = size.height
        val midY = h * 0.5f

        if (showGrid) {
            for (i in 1..3) {
                val y = h * (i / 4f)
                drawLine(
                    color = gridColor.copy(alpha = 0.45f),
                    start = Offset(0f, y),
                    end = Offset(w, y),
                    strokeWidth = 0.8.dp.toPx()
                )
            }
        }

        drawLine(
            color = mutedColor.copy(alpha = 0.25f),
            start = Offset(0f, midY),
            end = Offset(w, midY),
            strokeWidth = 1.dp.toPx(),
            pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f, 8f))
        )

        if (samples.size < 2) {
            if (!isRunning) {
                drawLine(
                    color = traceColor.copy(alpha = 0.3f),
                    start = Offset(0f, midY),
                    end = Offset(w, midY),
                    strokeWidth = 1.8.dp.toPx()
                )
            }
            return@Canvas
        }

        val usableHalfH = h * 0.38f
        val stepX = w / (samples.size - 1).coerceAtLeast(1)
        val linePath = Path()
        val fillPath = Path()

        var lastX = 0f
        var lastY = midY
        samples.forEachIndexed { idx, value ->
            val x = idx * stepX
            val y = midY - (value.coerceIn(-1f, 1f) * usableHalfH)
            if (idx == 0) {
                linePath.moveTo(x, y)
                fillPath.moveTo(x, h)
                fillPath.lineTo(x, y)
            } else {
                val ctrlX = (idx - 0.5f) * stepX
                linePath.cubicTo(ctrlX, lastY, ctrlX, y, x, y)
                fillPath.cubicTo(ctrlX, lastY, ctrlX, y, x, y)
            }
            lastX = x
            lastY = y
        }
        fillPath.lineTo(lastX, h)
        fillPath.close()

        drawPath(
            path = fillPath,
            brush = Brush.verticalGradient(
                colors = listOf(traceColor.copy(alpha = 0.24f), traceColor.copy(alpha = 0.02f))
            )
        )
        drawPath(
            path = linePath,
            color = traceColor,
            style = Stroke(width = 2.2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round)
        )
        drawCircle(color = traceColor.copy(alpha = 0.35f), radius = 6.dp.toPx(), center = Offset(lastX, lastY))
        drawCircle(color = traceColor, radius = 3.dp.toPx(), center = Offset(lastX, lastY))
    }
}

/**
 * Live 16–23 kHz FMCW Ultrasonic Reflection FFT Spectrum Analyzer highlighting the active 4 kHz sweep band.
 */
@Composable
fun UltrasonicSpectrumCanvas(
    spectrumDb: List<Float>,
    freqStartHz: Float,
    freqEndHz: Float,
    sweepStartHz: Int,
    sweepEndHz: Int,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val traceColor = sonarColors.respirationWave
    val bandColor = sonarColors.warningAmber
    val gridColor = sonarColors.scopeGrid

    Canvas(modifier = modifier.fillMaxSize()) {
        val w = size.width
        val h = size.height
        val spanHz = (freqEndHz - freqStartHz).coerceAtLeast(1f)

        // Shaded 4 kHz FMCW sweep passband (e.g., 18-22 kHz)
        val xStart = (((sweepStartHz - freqStartHz) / spanHz).coerceIn(0f, 1f)) * w
        val xEnd = (((sweepEndHz - freqStartHz) / spanHz).coerceIn(0f, 1f)) * w
        drawRect(
            color = bandColor.copy(alpha = 0.10f),
            topLeft = Offset(xStart, 0f),
            size = Size((xEnd - xStart).coerceAtLeast(1f), h)
        )
        drawLine(
            color = bandColor.copy(alpha = 0.6f),
            start = Offset(xStart, 0f),
            end = Offset(xStart, h),
            strokeWidth = 1.2.dp.toPx(),
            pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f, 6f))
        )
        drawLine(
            color = bandColor.copy(alpha = 0.6f),
            start = Offset(xEnd, 0f),
            end = Offset(xEnd, h),
            strokeWidth = 1.2.dp.toPx(),
            pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f, 6f))
        )

        for (i in 1..3) {
            val y = h * (i / 4f)
            drawLine(
                color = gridColor.copy(alpha = 0.45f),
                start = Offset(0f, y),
                end = Offset(w, y),
                strokeWidth = 0.8.dp.toPx()
            )
        }

        if (spectrumDb.size < 2) return@Canvas

        val stepX = w / (spectrumDb.size - 1).coerceAtLeast(1)
        val linePath = Path()
        val fillPath = Path()

        spectrumDb.forEachIndexed { idx, db ->
            val x = idx * stepX
            val norm = ((db + 96f) / 84f).coerceIn(0f, 1f)
            val y = h - norm * (h * 0.92f)
            if (idx == 0) {
                linePath.moveTo(x, y)
                fillPath.moveTo(x, h)
                fillPath.lineTo(x, y)
            } else {
                linePath.lineTo(x, y)
                fillPath.lineTo(x, y)
            }
        }
        fillPath.lineTo(w, h)
        fillPath.close()

        drawPath(
            path = fillPath,
            brush = Brush.verticalGradient(
                colors = listOf(traceColor.copy(alpha = 0.30f), traceColor.copy(alpha = 0.02f))
            )
        )
        drawPath(
            path = linePath,
            color = traceColor,
            style = Stroke(width = 2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round)
        )
    }
}

/**
 * Polar I/Q baseband constellation canvas displaying dynamic chest-wall phase rotation arc.
 */
@Composable
fun IqConstellationCanvas(
    points: List<IQPoint>,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val gridColor = sonarColors.scopeGrid
    val arcColor = sonarColors.respirationWave
    val tipColor = sonarColors.cardiacWave

    Canvas(modifier = modifier.fillMaxSize()) {
        val center = Offset(size.width * 0.5f, size.height * 0.5f)
        val radius = min(size.width, size.height) * 0.44f

        listOf(0.33f, 0.66f, 1.0f).forEach { frac ->
            drawCircle(
                color = gridColor.copy(alpha = 0.65f),
                radius = radius * frac,
                center = center,
                style = Stroke(width = 1.dp.toPx())
            )
        }
        drawLine(
            color = gridColor.copy(alpha = 0.8f),
            start = Offset(center.x - radius, center.y),
            end = Offset(center.x + radius, center.y),
            strokeWidth = 1.dp.toPx()
        )
        drawLine(
            color = gridColor.copy(alpha = 0.8f),
            start = Offset(center.x, center.y - radius),
            end = Offset(center.x, center.y + radius),
            strokeWidth = 1.dp.toPx()
        )

        if (points.size < 2) return@Canvas

        val total = points.size
        for (idx in 1 until total) {
            val prev = points[idx - 1]
            val curr = points[idx]
            val ageFraction = idx.toFloat() / total.toFloat()
            val p0 = Offset(center.x + prev.i * radius * 0.78f, center.y - prev.q * radius * 0.78f)
            val p1 = Offset(center.x + curr.i * radius * 0.78f, center.y - curr.q * radius * 0.78f)
            drawLine(
                color = arcColor.copy(alpha = 0.12f + 0.85f * ageFraction),
                start = p0,
                end = p1,
                strokeWidth = (1.2f + ageFraction * 1.8f).dp.toPx(),
                cap = StrokeCap.Round
            )
        }

        val last = points.last()
        val tip = Offset(center.x + last.i * radius * 0.78f, center.y - last.q * radius * 0.78f)
        drawLine(
            color = tipColor.copy(alpha = 0.4f),
            start = center,
            end = tip,
            strokeWidth = 1.2.dp.toPx()
        )
        drawCircle(color = tipColor.copy(alpha = 0.3f), radius = 7.dp.toPx(), center = tip)
        drawCircle(color = tipColor, radius = 3.5.dp.toPx(), center = tip)
    }
}

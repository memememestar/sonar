package com.example.ui.screens

import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.HelpOutline
import androidx.compose.material.icons.rounded.Air
import androidx.compose.material.icons.rounded.BookmarkAdd
import androidx.compose.material.icons.rounded.Favorite
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Mic
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Stop
import androidx.compose.material.icons.rounded.WarningAmber
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.scale
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.example.R
import com.example.sonar.BreathPhase
import com.example.sonar.RhythmRegularity
import com.example.sonar.SonarLockState
import com.example.ui.EchoPulseUiState
import com.example.ui.ScopeTraceMode
import com.example.ui.components.BeamformedCardiacIqCanvas
import com.example.ui.components.ImpulseResponseCanvas
import com.example.ui.components.LiveWaveformCanvas
import com.example.ui.components.RrIntervalSeriesCanvas
import com.example.ui.components.SonarRadarCanvas
import com.example.ui.theme.LocalSonarColors
import java.util.Locale
import kotlin.math.roundToInt

@Composable
fun MonitorScreen(
    state: EchoPulseUiState,
    onToggleSonar: () -> Unit,
    onRecalibrateBeamformer: () -> Unit,
    onRequestMicPermission: () -> Unit,
    onSelectTraceMode: (ScopeTraceMode) -> Unit,
    onSaveSnapshot: () -> Unit,
    onOpenGuide: () -> Unit,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val telemetry = state.telemetry
    val config = state.config

    Box(
        modifier = modifier
            .fillMaxSize()
            .background(
                Brush.verticalGradient(
                    colors = listOf(
                        MaterialTheme.colorScheme.background,
                        MaterialTheme.colorScheme.surface
                    )
                )
            ),
        contentAlignment = Alignment.TopCenter
    ) {
        LazyColumn(
            modifier = Modifier
                .fillMaxSize()
                .widthIn(max = 680.dp),
            contentPadding = PaddingValues(horizontal = 16.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            item {
                MonitorHeaderBar(
                    bandLabel = config.bandPreset.displayLabel,
                    micChannels = telemetry.activeMicChannelCount,
                    lockState = telemetry.lockState,
                    onOpenGuide = onOpenGuide
                )
            }

            if (!state.hasMicPermission) {
                item {
                    PermissionPromptCard(onRequestMicPermission = onRequestMicPermission)
                }
            }

            if (telemetry.lockState == SonarLockState.ERROR && telemetry.errorMessage != null) {
                item {
                    ErrorStatusBanner(message = telemetry.errorMessage)
                }
            }

            // Hero FMCW Sonar Radar & Beamformer Convergence Card
            item {
                SonarRadarHeroCard(
                    state = state,
                    onRecalibrateBeamformer = onRecalibrateBeamformer,
                    onOpenGuide = onOpenGuide
                )
            }

            // Dual Vital Signs Cards: Heart Rhythm (BPM + R-R + Regularity) & Breathing + HRV
            item {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    HeartRhythmCard(
                        bpm = telemetry.heartRateBpm,
                        latestRrMs = telemetry.latestRrIntervalMs,
                        regularity = telemetry.rhythmRegularity,
                        confidence = telemetry.heartConfidence,
                        isRunning = telemetry.isRunning,
                        inPhase = telemetry.cardiacInPhaseWave,
                        quadrature = telemetry.cardiacQuadratureWave,
                        modifier = Modifier.weight(1f)
                    )
                    BreathingAndHrvCard(
                        brpm = telemetry.breathingRateBrpm,
                        breathPhase = telemetry.breathPhase,
                        sdnnMs = telemetry.sdnnMs,
                        rmssdMs = telemetry.rmssdMs,
                        isRunning = telemetry.isRunning,
                        wave = telemetry.respirationWave,
                        modifier = Modifier.weight(1f)
                    )
                }
            }

            // Paper 4-Mode Oscilloscope Card (Fig. 2 I/Q Beats, Fig. 6 R-R Series, Breath, Eq. 5 Echo <1m)
            item {
                PaperOscilloscopeCard(
                    state = state,
                    onSelectTraceMode = onSelectTraceMode
                )
            }

            // Primary Action Controls (Start/Stop FMCW + Save Snapshot)
            item {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    val canStart = state.hasMicPermission
                    Button(
                        onClick = {
                            if (canStart) onToggleSonar() else onRequestMicPermission()
                        },
                        modifier = Modifier
                            .weight(1f)
                            .height(56.dp)
                            .testTag("sonar_toggle_button"),
                        shape = RoundedCornerShape(16.dp),
                        colors = if (telemetry.isRunning) {
                            ButtonDefaults.buttonColors(
                                containerColor = MaterialTheme.colorScheme.secondary,
                                contentColor = MaterialTheme.colorScheme.onSecondary
                            )
                        } else {
                            ButtonDefaults.buttonColors(
                                containerColor = MaterialTheme.colorScheme.primary,
                                contentColor = MaterialTheme.colorScheme.onPrimary
                            )
                        }
                    ) {
                        Icon(
                            imageVector = if (telemetry.isRunning) Icons.Rounded.Stop else Icons.Rounded.PlayArrow,
                            contentDescription = null,
                            modifier = Modifier.size(22.dp)
                        )
                        Spacer(modifier = Modifier.width(8.dp))
                        Text(
                            text = if (telemetry.isRunning) {
                                stringResource(R.string.action_stop_sonar)
                            } else {
                                stringResource(R.string.action_start_sonar)
                            },
                            style = MaterialTheme.typography.labelLarge
                        )
                    }

                    val hasReading = telemetry.heartRateBpm != null || telemetry.breathingRateBrpm != null
                    FilledTonalButton(
                        onClick = onSaveSnapshot,
                        enabled = hasReading,
                        modifier = Modifier
                            .height(56.dp)
                            .testTag("save_snapshot_button"),
                        shape = RoundedCornerShape(16.dp),
                        colors = ButtonDefaults.filledTonalButtonColors(
                            containerColor = MaterialTheme.colorScheme.surfaceContainerHigh,
                            contentColor = MaterialTheme.colorScheme.primary
                        )
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.BookmarkAdd,
                            contentDescription = stringResource(R.string.action_save_snapshot),
                            modifier = Modifier.size(22.dp)
                        )
                    }
                }
            }

            item {
                Text(
                    text = stringResource(R.string.medical_disclaimer),
                    style = MaterialTheme.typography.bodySmall,
                    color = sonarColors.textMuted,
                    modifier = Modifier.padding(horizontal = 4.dp, vertical = 4.dp)
                )
            }
        }
    }
}

@Composable
private fun MonitorHeaderBar(
    bandLabel: String,
    micChannels: Int,
    lockState: SonarLockState,
    onOpenGuide: () -> Unit
) {
    val sonarColors = LocalSonarColors.current
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Icon(
                    imageVector = Icons.Rounded.GraphicEq,
                    contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.size(24.dp)
                )
                Text(
                    text = stringResource(R.string.app_name),
                    style = MaterialTheme.typography.titleLarge,
                    color = MaterialTheme.colorScheme.onBackground
                )
            }
            Text(
                text = "FMCW $bandLabel • ${if (micChannels > 1) "2-Mic Array" else "1-Mic"}",
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
        }

        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            LockStatusPill(lockState = lockState)
            IconButton(
                onClick = onOpenGuide,
                modifier = Modifier
                    .size(48.dp)
                    .testTag("positioning_guide_button")
            ) {
                Icon(
                    imageVector = Icons.Outlined.HelpOutline,
                    contentDescription = stringResource(R.string.action_positioning_guide),
                    tint = sonarColors.respirationWave
                )
            }
        }
    }
}

@Composable
private fun LockStatusPill(lockState: SonarLockState) {
    val sonarColors = LocalSonarColors.current
    val (labelRes, dotColor, bgColor) = when (lockState) {
        SonarLockState.LOCKED -> Triple(
            R.string.status_locked,
            sonarColors.signalLocked,
            sonarColors.respirationGlow
        )
        SonarLockState.CALIBRATING_BEAMFORMER -> Triple(
            R.string.status_calibrating,
            sonarColors.respirationWave,
            sonarColors.respirationGlow
        )
        SonarLockState.MOTION_ARTIFACT -> Triple(
            R.string.status_motion,
            sonarColors.warningAmber,
            sonarColors.warningContainer
        )
        SonarLockState.WEAK_ECHO -> Triple(
            R.string.status_weak_echo,
            sonarColors.warningAmber,
            sonarColors.warningContainer
        )
        SonarLockState.PERMISSION_REQUIRED -> Triple(
            R.string.status_permission_needed,
            sonarColors.warningAmber,
            sonarColors.warningContainer
        )
        SonarLockState.ERROR -> Triple(
            R.string.status_error,
            MaterialTheme.colorScheme.error,
            MaterialTheme.colorScheme.errorContainer
        )
        SonarLockState.IDLE -> Triple(
            R.string.status_ready,
            sonarColors.textMuted,
            MaterialTheme.colorScheme.surfaceContainer
        )
    }

    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(50))
            .background(bgColor)
            .border(1.dp, dotColor.copy(alpha = 0.35f), RoundedCornerShape(50))
            .padding(horizontal = 10.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Box(
            modifier = Modifier
                .size(7.dp)
                .clip(CircleShape)
                .background(dotColor)
        )
        Text(
            text = stringResource(labelRes),
            style = MaterialTheme.typography.labelSmall,
            color = dotColor
        )
    }
}

@Composable
private fun PermissionPromptCard(onRequestMicPermission: () -> Unit) {
    val sonarColors = LocalSonarColors.current
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .border(1.dp, sonarColors.warningAmber.copy(alpha = 0.4f), RoundedCornerShape(18.dp)),
        shape = RoundedCornerShape(18.dp),
        color = sonarColors.warningContainer.copy(alpha = 0.55f)
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Icon(
                    imageVector = Icons.Rounded.Mic,
                    contentDescription = null,
                    tint = sonarColors.warningAmber
                )
                Text(
                    text = stringResource(R.string.permission_card_title),
                    style = MaterialTheme.typography.titleMedium,
                    color = MaterialTheme.colorScheme.onSurface
                )
            }
            Text(
                text = stringResource(R.string.permission_card_body),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )
            Button(
                onClick = onRequestMicPermission,
                modifier = Modifier
                    .fillMaxWidth()
                    .height(48.dp)
                    .testTag("grant_mic_permission_button"),
                shape = RoundedCornerShape(12.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = sonarColors.warningAmber,
                    contentColor = MaterialTheme.colorScheme.onTertiary
                )
            ) {
                Text(
                    text = stringResource(R.string.action_grant_microphone),
                    style = MaterialTheme.typography.labelLarge
                )
            }
        }
    }
}

@Composable
private fun ErrorStatusBanner(message: String) {
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(14.dp),
        color = MaterialTheme.colorScheme.errorContainer
    ) {
        Row(
            modifier = Modifier.padding(12.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Icon(
                imageVector = Icons.Rounded.WarningAmber,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.error
            )
            Text(
                text = message,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onErrorContainer
            )
        }
    }
}

@Composable
private fun SonarRadarHeroCard(
    state: EchoPulseUiState,
    onRecalibrateBeamformer: () -> Unit,
    onOpenGuide: () -> Unit
) {
    val sonarColors = LocalSonarColors.current
    val telemetry = state.telemetry
    val config = state.config

    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .border(1.dp, sonarColors.cardBorder, RoundedCornerShape(22.dp)),
        shape = RoundedCornerShape(22.dp),
        color = MaterialTheme.colorScheme.surfaceContainer
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(16.dp),
            horizontalArrangement = Arrangement.spacedBy(14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier.size(116.dp),
                contentAlignment = Alignment.Center
            ) {
                SonarRadarCanvas(
                    isRunning = telemetry.isRunning,
                    echoAmplitude = telemetry.echoAmplitude,
                    lockState = telemetry.lockState
                )
            }

            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                val guidanceText = when (telemetry.lockState) {
                    SonarLockState.IDLE -> "Place phone 40–60 cm facing chest, then start FMCW scan."
                    SonarLockState.PERMISSION_REQUIRED -> "Allow microphone access to capture 18–22 kHz echoes."
                    SonarLockState.CALIBRATING_BEAMFORMER -> "Self-supervised Max-SINR beamformer learning H… (${(telemetry.beamformerProgress * 100).roundToInt()}%)"
                    SonarLockState.LOCKED -> "Max-SINR locked • ${telemetry.detectedBeatCount} beats segmented (<${String.format(Locale.US, "%.1f", config.echoRangeCutoffMeters)}m)."
                    SonarLockState.MOTION_ARTIFACT -> "Body motion detected — stay still for R–R beat lock."
                    SonarLockState.WEAK_ECHO -> "Weak ultrasonic return — raise volume & aim toward chest."
                    SonarLockState.ERROR -> "Audio capture hardware unavailable."
                }
                Text(
                    text = guidanceText,
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurface
                )

                // Beamformer training progress bar while calibrating
                if (telemetry.isRunning && !telemetry.beamformerTrained) {
                    LinearProgressIndicator(
                        progress = { telemetry.beamformerProgress.coerceIn(0f, 1f) },
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(5.dp)
                            .clip(RoundedCornerShape(4.dp)),
                        color = sonarColors.respirationWave,
                        trackColor = MaterialTheme.colorScheme.surface
                    )
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    MiniTelemetryBadge(
                        label = stringResource(R.string.label_carrier_snr),
                        value = if (telemetry.isRunning) {
                            String.format(Locale.US, "%.1f dB", telemetry.carrierSnrDb)
                        } else "-- dB",
                        accent = if (telemetry.carrierSnrDb >= 8f) sonarColors.signalLocked else sonarColors.respirationWave,
                        modifier = Modifier.weight(1f)
                    )
                    MiniTelemetryBadge(
                        label = stringResource(R.string.label_beamformer_sinr),
                        value = if (telemetry.beamformerTrained) {
                            String.format(Locale.US, "%+.1f dB", telemetry.beamformerSinrDb)
                        } else "-- dB",
                        accent = sonarColors.cardiacWave,
                        modifier = Modifier.weight(1f)
                    )
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = String.format(
                            Locale.US,
                            "D<%.1fm • %s",
                            config.echoRangeCutoffMeters,
                            telemetry.activeMicSourceLabel
                        ),
                        style = MaterialTheme.typography.labelSmall,
                        color = sonarColors.textMuted
                    )

                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        if (telemetry.isRunning) {
                            Row(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(6.dp))
                                    .clickable(onClick = onRecalibrateBeamformer)
                                    .padding(horizontal = 6.dp, vertical = 4.dp)
                                    .testTag("recalibrate_beamformer_button"),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(3.dp)
                            ) {
                                Icon(
                                    imageVector = Icons.Rounded.Refresh,
                                    contentDescription = stringResource(R.string.action_recalibrate_beamformer),
                                    tint = MaterialTheme.colorScheme.primary,
                                    modifier = Modifier.size(13.dp)
                                )
                                Text(
                                    text = "Retrain H",
                                    style = MaterialTheme.typography.labelSmall,
                                    color = MaterialTheme.colorScheme.primary
                                )
                            }
                        } else {
                            Text(
                                text = "Guide",
                                style = MaterialTheme.typography.labelSmall,
                                color = MaterialTheme.colorScheme.primary,
                                modifier = Modifier
                                    .clip(RoundedCornerShape(6.dp))
                                    .clickable(onClick = onOpenGuide)
                                    .padding(horizontal = 6.dp, vertical = 4.dp)
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun MiniTelemetryBadge(
    label: String,
    value: String,
    accent: Color,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .background(MaterialTheme.colorScheme.surface)
            .padding(horizontal = 10.dp, vertical = 6.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.labelSmall,
            color = LocalSonarColors.current.textMuted
        )
        Text(
            text = value,
            style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold),
            color = accent
        )
    }
}

@Composable
private fun HeartRhythmCard(
    bpm: Int?,
    latestRrMs: Int?,
    regularity: RhythmRegularity,
    confidence: Float,
    isRunning: Boolean,
    inPhase: List<Float>,
    quadrature: List<Float>,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val pulseDuration = if (bpm != null && bpm > 0) (60_000 / bpm).coerceIn(380, 1200) else 900
    val infiniteTransition = rememberInfiniteTransition(label = "heart_beat_anim")
    val heartScale by infiniteTransition.animateFloat(
        initialValue = 1.0f,
        targetValue = if (isRunning && bpm != null) 1.18f else 1.0f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = pulseDuration / 2),
            repeatMode = RepeatMode.Reverse
        ),
        label = "heart_scale"
    )

    val regColor = when (regularity) {
        RhythmRegularity.REGULAR -> sonarColors.signalLocked
        RhythmRegularity.VARIABLE -> sonarColors.respirationWave
        RhythmRegularity.IRREGULAR -> sonarColors.warningAmber
        RhythmRegularity.UNKNOWN -> sonarColors.textMuted
    }

    Surface(
        modifier = modifier
            .border(1.dp, sonarColors.cardiacWave.copy(alpha = 0.28f), RoundedCornerShape(20.dp))
            .testTag("heart_rate_card"),
        shape = RoundedCornerShape(20.dp),
        color = MaterialTheme.colorScheme.surfaceContainer
    ) {
        Column(
            modifier = Modifier.padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(7.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = stringResource(R.string.label_heart_rate),
                    style = MaterialTheme.typography.titleSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                Box(
                    modifier = Modifier
                        .size(28.dp)
                        .clip(CircleShape)
                        .background(sonarColors.cardiacGlow),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Favorite,
                        contentDescription = null,
                        tint = sonarColors.cardiacWave,
                        modifier = Modifier
                            .size(15.dp)
                            .scale(heartScale)
                    )
                }
            }

            Row(
                verticalAlignment = Alignment.Bottom,
                horizontalArrangement = Arrangement.spacedBy(5.dp)
            ) {
                Text(
                    text = bpm?.toString() ?: stringResource(R.string.label_placeholder_dash),
                    style = MaterialTheme.typography.displayMedium,
                    color = MaterialTheme.colorScheme.onSurface
                )
                Text(
                    text = stringResource(R.string.unit_bpm),
                    style = MaterialTheme.typography.labelMedium,
                    color = sonarColors.cardiacWave,
                    modifier = Modifier.padding(bottom = 6.dp)
                )
            }

            // Latest R-R interval readout
            Text(
                text = latestRrMs?.let { "R–R: $it ms" } ?: "R–R: -- ms",
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant
            )

            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(38.dp)
            ) {
                BeamformedCardiacIqCanvas(
                    inPhase = inPhase.takeLast(90),
                    quadrature = quadrature.takeLast(90),
                    segmentFractions = emptyList(),
                    isRunning = isRunning,
                    showGrid = false
                )
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = regularity.displayLabel,
                    style = MaterialTheme.typography.labelSmall,
                    color = regColor,
                    maxLines = 1
                )
                Text(
                    text = "${(confidence * 100).roundToInt()}%",
                    style = MaterialTheme.typography.labelSmall,
                    color = sonarColors.textMuted
                )
            }
        }
    }
}

@Composable
private fun BreathingAndHrvCard(
    brpm: Float?,
    breathPhase: BreathPhase,
    sdnnMs: Int?,
    rmssdMs: Int?,
    isRunning: Boolean,
    wave: List<Float>,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
    val phaseText = when {
        !isRunning -> stringResource(R.string.status_ready)
        breathPhase == BreathPhase.INHALING -> stringResource(R.string.breath_inhaling)
        breathPhase == BreathPhase.EXHALING -> stringResource(R.string.breath_exhaling)
        else -> stringResource(R.string.breath_neutral)
    }

    Surface(
        modifier = modifier
            .border(1.dp, sonarColors.respirationWave.copy(alpha = 0.28f), RoundedCornerShape(20.dp))
            .testTag("breathing_rate_card"),
        shape = RoundedCornerShape(20.dp),
        color = MaterialTheme.colorScheme.surfaceContainer
    ) {
        Column(
            modifier = Modifier.padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(7.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = stringResource(R.string.label_breathing_rate),
                    style = MaterialTheme.typography.titleSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                Box(
                    modifier = Modifier
                        .size(28.dp)
                        .clip(CircleShape)
                        .background(sonarColors.respirationGlow),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Air,
                        contentDescription = null,
                        tint = sonarColors.respirationWave,
                        modifier = Modifier.size(15.dp)
                    )
                }
            }

            Row(
                verticalAlignment = Alignment.Bottom,
                horizontalArrangement = Arrangement.spacedBy(5.dp)
            ) {
                Text(
                    text = brpm?.let { String.format(Locale.US, "%.1f", it) }
                        ?: stringResource(R.string.label_placeholder_dash),
                    style = MaterialTheme.typography.displayMedium,
                    color = MaterialTheme.colorScheme.onSurface
                )
                Text(
                    text = stringResource(R.string.unit_brpm),
                    style = MaterialTheme.typography.labelMedium,
                    color = sonarColors.respirationWave,
                    modifier = Modifier.padding(bottom = 6.dp)
                )
            }

            Text(
                text = "SDNN ${sdnnMs?.let { "${it}ms" } ?: "--"} • RMSSD ${rmssdMs?.let { "${it}ms" } ?: "--"}",
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 1
            )

            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(38.dp)
            ) {
                LiveWaveformCanvas(
                    samples = wave.takeLast(80),
                    traceColor = sonarColors.respirationWave,
                    isRunning = isRunning,
                    showGrid = false
                )
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = phaseText,
                    style = MaterialTheme.typography.labelSmall,
                    color = sonarColors.respirationWave
                )
                Text(
                    text = "HRV",
                    style = MaterialTheme.typography.labelSmall,
                    color = sonarColors.textMuted
                )
            }
        }
    }
}

@Composable
private fun PaperOscilloscopeCard(
    state: EchoPulseUiState,
    onSelectTraceMode: (ScopeTraceMode) -> Unit
) {
    val sonarColors = LocalSonarColors.current
    val telemetry = state.telemetry
    val config = state.config

    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .border(1.dp, sonarColors.cardBorder, RoundedCornerShape(22.dp)),
        shape = RoundedCornerShape(22.dp),
        color = MaterialTheme.colorScheme.surfaceContainer
    ) {
        Column(
            modifier = Modifier.padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(12.dp))
                    .background(MaterialTheme.colorScheme.surface)
                    .padding(4.dp),
                horizontalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                TraceTabChip(
                    label = stringResource(R.string.trace_cardiac_iq),
                    selected = state.selectedScopeTrace == ScopeTraceMode.CARDIAC_IQ,
                    accent = sonarColors.cardiacWave,
                    onClick = { onSelectTraceMode(ScopeTraceMode.CARDIAC_IQ) },
                    modifier = Modifier.weight(1f).testTag("trace_tab_cardiac_iq")
                )
                TraceTabChip(
                    label = stringResource(R.string.trace_rr_series),
                    selected = state.selectedScopeTrace == ScopeTraceMode.RR_SERIES,
                    accent = sonarColors.cardiacWave,
                    onClick = { onSelectTraceMode(ScopeTraceMode.RR_SERIES) },
                    modifier = Modifier.weight(1f).testTag("trace_tab_rr_series")
                )
                TraceTabChip(
                    label = stringResource(R.string.trace_respiration),
                    selected = state.selectedScopeTrace == ScopeTraceMode.RESPIRATION,
                    accent = sonarColors.respirationWave,
                    onClick = { onSelectTraceMode(ScopeTraceMode.RESPIRATION) },
                    modifier = Modifier.weight(1f).testTag("trace_tab_respiration")
                )
                TraceTabChip(
                    label = stringResource(R.string.trace_impulse_echo),
                    selected = state.selectedScopeTrace == ScopeTraceMode.IMPULSE_ECHO,
                    accent = sonarColors.warningAmber,
                    onClick = { onSelectTraceMode(ScopeTraceMode.IMPULSE_ECHO) },
                    modifier = Modifier.weight(1f).testTag("trace_tab_impulse")
                )
            }

            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(176.dp)
                    .clip(RoundedCornerShape(14.dp))
                    .background(MaterialTheme.colorScheme.surface)
                    .border(1.dp, sonarColors.scopeGrid, RoundedCornerShape(14.dp))
                    .padding(vertical = 8.dp)
            ) {
                when (state.selectedScopeTrace) {
                    ScopeTraceMode.CARDIAC_IQ -> BeamformedCardiacIqCanvas(
                        inPhase = telemetry.cardiacInPhaseWave,
                        quadrature = telemetry.cardiacQuadratureWave,
                        segmentFractions = telemetry.beatSegmentFractions,
                        isRunning = telemetry.isRunning
                    )
                    ScopeTraceMode.RR_SERIES -> RrIntervalSeriesCanvas(
                        rrIntervalsMs = telemetry.rrIntervalsMs
                    )
                    ScopeTraceMode.RESPIRATION -> LiveWaveformCanvas(
                        samples = telemetry.respirationWave,
                        traceColor = sonarColors.respirationWave,
                        isRunning = telemetry.isRunning
                    )
                    ScopeTraceMode.IMPULSE_ECHO -> ImpulseResponseCanvas(
                        profile = telemetry.impulseResponseProfile,
                        maxDistanceMeters = telemetry.impulseMaxDistanceMeters,
                        cutoffMeters = config.echoRangeCutoffMeters
                    )
                }
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                val leftCaption = when (state.selectedScopeTrace) {
                    ScopeTraceMode.CARDIAC_IQ -> "Solid: In-Phase • Dashed: Quad • Dotted: Beats"
                    ScopeTraceMode.RR_SERIES -> "Beat-to-beat R–R (400–1300 ms)"
                    ScopeTraceMode.RESPIRATION -> "Bandpass 0.12–0.58 Hz (7–35 BrPM)"
                    ScopeTraceMode.IMPULSE_ECHO -> "0.0 m → Direct Path"
                }
                val rightCaption = when (state.selectedScopeTrace) {
                    ScopeTraceMode.CARDIAC_IQ -> "HPF >50 CPM"
                    ScopeTraceMode.RR_SERIES -> "${telemetry.rrIntervalsMs.size} beats"
                    ScopeTraceMode.RESPIRATION -> "Near-range phase"
                    ScopeTraceMode.IMPULSE_ECHO -> String.format(
                        Locale.US,
                        "Cutoff %.1fm / 2.0m",
                        config.echoRangeCutoffMeters
                    )
                }
                Text(
                    text = leftCaption,
                    style = MaterialTheme.typography.labelSmall,
                    color = sonarColors.textMuted
                )
                Text(
                    text = rightCaption,
                    style = MaterialTheme.typography.labelSmall,
                    color = sonarColors.textMuted
                )
            }
        }
    }
}

@Composable
private fun TraceTabChip(
    label: String,
    selected: Boolean,
    accent: Color,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    Box(
        modifier = modifier
            .height(38.dp)
            .clip(RoundedCornerShape(9.dp))
            .background(if (selected) accent.copy(alpha = 0.18f) else Color.Transparent)
            .clickable(onClick = onClick),
        contentAlignment = Alignment.Center
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.labelSmall.copy(
                fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal
            ),
            color = if (selected) accent else MaterialTheme.colorScheme.onSurfaceVariant,
            maxLines = 1
        )
    }
}

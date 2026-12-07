package com.example.ui.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.example.R
import com.example.sonar.UltrasonicDspEngine
import com.example.ui.EchoPulseUiState
import com.example.ui.components.ImpulseResponseCanvas
import com.example.ui.components.IqConstellationCanvas
import com.example.ui.components.RrIntervalSeriesCanvas
import com.example.ui.components.UltrasonicSpectrumCanvas
import com.example.ui.theme.LocalSonarColors
import java.util.Locale
import kotlin.math.roundToInt

@Composable
fun SpectrumLabScreen(
    state: EchoPulseUiState,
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
                Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    Text(
                        text = stringResource(R.string.lab_title),
                        style = MaterialTheme.typography.headlineMedium,
                        color = MaterialTheme.colorScheme.onBackground
                    )
                    Text(
                        text = stringResource(R.string.lab_subtitle),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }

            // 1. Acoustic Channel Impulse Response & Raised-Cosine 1 m Echo Suppression (Eq. 4-5)
            item {
                LabSectionCard(
                    title = stringResource(R.string.lab_impulse_title),
                    badge = String.format(Locale.US, "D < %.1f m", config.echoRangeCutoffMeters)
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(158.dp)
                            .clip(RoundedCornerShape(14.dp))
                            .background(MaterialTheme.colorScheme.surface)
                            .border(1.dp, sonarColors.scopeGrid, RoundedCornerShape(14.dp))
                            .padding(vertical = 8.dp)
                    ) {
                        ImpulseResponseCanvas(
                            profile = telemetry.impulseResponseProfile,
                            maxDistanceMeters = telemetry.impulseMaxDistanceMeters,
                            cutoffMeters = config.echoRangeCutoffMeters
                        )
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        listOf("0.0m", "0.5m", "1.0m", "1.5m", "2.0m").forEach { tick ->
                            Text(
                                text = tick,
                                style = MaterialTheme.typography.labelSmall,
                                color = sonarColors.textMuted
                            )
                        }
                    }
                }
            }

            // 2. Beat-to-Beat R-R Interval Time Series & HRV Metrics (Fig. 6)
            item {
                LabSectionCard(
                    title = stringResource(R.string.lab_rr_title),
                    badge = telemetry.rhythmRegularity.displayLabel
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(152.dp)
                            .clip(RoundedCornerShape(14.dp))
                            .background(MaterialTheme.colorScheme.surface)
                            .border(1.dp, sonarColors.scopeGrid, RoundedCornerShape(14.dp))
                            .padding(vertical = 8.dp)
                    ) {
                        RrIntervalSeriesCanvas(rrIntervalsMs = telemetry.rrIntervalsMs)
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        ParameterTile(
                            label = "Mean R–R",
                            value = telemetry.meanRrIntervalMs?.let { "$it ms" } ?: "--",
                            modifier = Modifier.weight(1f)
                        )
                        ParameterTile(
                            label = "SDNN",
                            value = telemetry.sdnnMs?.let { "$it ms" } ?: "--",
                            modifier = Modifier.weight(1f)
                        )
                        ParameterTile(
                            label = "RMSSD",
                            value = telemetry.rmssdMs?.let { "$it ms" } ?: "--",
                            modifier = Modifier.weight(1f)
                        )
                    }
                }
            }

            // 3. FMCW 18-22 kHz Ultrasonic Reflection Spectrum
            item {
                LabSectionCard(
                    title = stringResource(R.string.lab_rf_spectrum_title),
                    badge = if (telemetry.isRunning) {
                        String.format(Locale.US, "SNR %.1f dB", telemetry.carrierSnrDb)
                    } else "STANDBY"
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(150.dp)
                            .clip(RoundedCornerShape(14.dp))
                            .background(MaterialTheme.colorScheme.surface)
                            .border(1.dp, sonarColors.scopeGrid, RoundedCornerShape(14.dp))
                            .padding(vertical = 8.dp)
                    ) {
                        UltrasonicSpectrumCanvas(
                            spectrumDb = telemetry.ultrasonicSpectrumDb,
                            freqStartHz = telemetry.spectrumFreqStartHz,
                            freqEndHz = telemetry.spectrumFreqEndHz,
                            sweepStartHz = config.startFreqHz,
                            sweepEndHz = config.endFreqHz
                        )
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        listOf("16k", "18k", "20k", "22k", "23k Hz").forEach { tick ->
                            Text(
                                text = tick,
                                style = MaterialTheme.typography.labelSmall,
                                color = sonarColors.textMuted
                            )
                        }
                    }
                }
            }

            // 4. Self-Supervised Max-SINR Beamformer & Polar I/Q Constellation
            item {
                LabSectionCard(
                    title = stringResource(R.string.lab_beamformer_title),
                    badge = if (telemetry.beamformerTrained) {
                        String.format(Locale.US, "%+.1f dB", telemetry.beamformerSinrDb)
                    } else "${(telemetry.beamformerProgress * 100).roundToInt()}%"
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(14.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Box(
                            modifier = Modifier
                                .size(144.dp)
                                .clip(RoundedCornerShape(16.dp))
                                .background(MaterialTheme.colorScheme.surface)
                                .border(1.dp, sonarColors.scopeGrid, RoundedCornerShape(16.dp)),
                            contentAlignment = Alignment.Center
                        ) {
                            IqConstellationCanvas(points = telemetry.iqTrail)
                        }
                        Column(
                            modifier = Modifier.weight(1f),
                            verticalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            PhysicsStatRow(
                                label = "Chirp Block / Hop",
                                value = "50 ms / 10 ms"
                            )
                            PhysicsStatRow(
                                label = "Baseband Output",
                                value = "${UltrasonicDspEngine.BASEBAND_RATE_HZ.toInt()} Hz"
                            )
                            PhysicsStatRow(
                                label = "Subcarriers × Mics",
                                value = "${UltrasonicDspEngine.SUBCARRIER_COUNT} × ${telemetry.activeMicChannelCount}"
                            )
                            PhysicsStatRow(
                                label = "Eq. 10 Reg.",
                                value = "k=2.0, γ=0.2, p=0.6"
                            )
                            PhysicsStatRow(
                                label = "Opt. Iterations",
                                value = if (telemetry.beamformerIterations > 0) "${telemetry.beamformerIterations}" else "--"
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun LabSectionCard(
    title: String,
    badge: String,
    content: @Composable () -> Unit
) {
    val sonarColors = LocalSonarColors.current
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .border(1.dp, sonarColors.cardBorder, RoundedCornerShape(20.dp)),
        shape = RoundedCornerShape(20.dp),
        color = MaterialTheme.colorScheme.surfaceContainer
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.titleMedium,
                    color = MaterialTheme.colorScheme.onSurface,
                    modifier = Modifier.weight(1f)
                )
                Text(
                    text = badge,
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.primary,
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .background(MaterialTheme.colorScheme.primaryContainer)
                        .padding(horizontal = 8.dp, vertical = 4.dp)
                )
            }
            content()
        }
    }
}

@Composable
private fun PhysicsStatRow(label: String, value: String) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodySmall,
            color = LocalSonarColors.current.textMuted
        )
        Text(
            text = value,
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurface
        )
    }
}

@Composable
private fun ParameterTile(
    label: String,
    value: String,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(12.dp))
            .background(MaterialTheme.colorScheme.surface)
            .padding(10.dp),
        verticalArrangement = Arrangement.spacedBy(3.dp)
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.labelSmall,
            color = LocalSonarColors.current.textMuted
        )
        Text(
            text = value,
            style = MaterialTheme.typography.labelMedium,
            color = MaterialTheme.colorScheme.primary
        )
    }
}

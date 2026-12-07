package com.example.ui.screens

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.DeleteOutline
import androidx.compose.material.icons.rounded.Air
import androidx.compose.material.icons.rounded.BookmarkBorder
import androidx.compose.material.icons.rounded.Favorite
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.example.R
import com.example.sonar.FmcwBandPreset
import com.example.sonar.MicSourcePreference
import com.example.sonar.VitalSnapshot
import com.example.ui.EchoPulseUiState
import com.example.ui.theme.LocalSonarColors
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.roundToInt

@Composable
fun TuningAndLogScreen(
    state: EchoPulseUiState,
    onBandPresetChange: (FmcwBandPreset) -> Unit,
    onEchoCutoffChange: (Float) -> Unit,
    onTransmitGainChange: (Float) -> Unit,
    onMicSourceChange: (MicSourcePreference) -> Unit,
    onPreferStereoChange: (Boolean) -> Unit,
    onDeleteSnapshot: (String) -> Unit,
    onClearSnapshots: () -> Unit,
    modifier: Modifier = Modifier
) {
    val sonarColors = LocalSonarColors.current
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
                Text(
                    text = stringResource(R.string.tuning_title),
                    style = MaterialTheme.typography.headlineMedium,
                    color = MaterialTheme.colorScheme.onBackground
                )
            }

            // FMCW & Echo Suppression Calibration Card
            item {
                Surface(
                    modifier = Modifier
                        .fillMaxWidth()
                        .border(1.dp, sonarColors.cardBorder, RoundedCornerShape(20.dp)),
                    shape = RoundedCornerShape(20.dp),
                    color = MaterialTheme.colorScheme.surfaceContainer
                ) {
                    Column(
                        modifier = Modifier.padding(16.dp),
                        verticalArrangement = Arrangement.spacedBy(16.dp)
                    ) {
                        // FMCW Sweep Band Preset
                        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                            Text(
                                text = stringResource(R.string.tuning_band_preset),
                                style = MaterialTheme.typography.titleMedium,
                                color = MaterialTheme.colorScheme.onSurface
                            )
                            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                                FmcwBandPreset.entries.forEach { preset ->
                                    val selected = config.bandPreset == preset
                                    FilterChip(
                                        selected = selected,
                                        onClick = { onBandPresetChange(preset) },
                                        label = {
                                            Text(
                                                text = preset.displayLabel,
                                                style = MaterialTheme.typography.labelMedium
                                            )
                                        },
                                        colors = FilterChipDefaults.filterChipColors(
                                            selectedContainerColor = MaterialTheme.colorScheme.primaryContainer,
                                            selectedLabelColor = MaterialTheme.colorScheme.primary
                                        ),
                                        modifier = Modifier.testTag("band_preset_${preset.name.lowercase()}")
                                    )
                                }
                            }
                        }

                        // Echo Suppression Range Cutoff D (default 1.0 m per Eq. 5)
                        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween
                            ) {
                                Text(
                                    text = stringResource(R.string.tuning_echo_cutoff),
                                    style = MaterialTheme.typography.titleMedium,
                                    color = MaterialTheme.colorScheme.onSurface
                                )
                                Text(
                                    text = String.format(Locale.US, "%.1f m", config.echoRangeCutoffMeters),
                                    style = MaterialTheme.typography.labelMedium,
                                    color = MaterialTheme.colorScheme.primary
                                )
                            }
                            Slider(
                                value = config.echoRangeCutoffMeters,
                                onValueChange = onEchoCutoffChange,
                                valueRange = 0.6f..1.5f,
                                steps = 8,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag("echo_cutoff_slider"),
                                colors = SliderDefaults.colors(
                                    thumbColor = MaterialTheme.colorScheme.primary,
                                    activeTrackColor = MaterialTheme.colorScheme.primary
                                )
                            )
                            Text(
                                text = stringResource(R.string.tuning_echo_hint),
                                style = MaterialTheme.typography.bodySmall,
                                color = sonarColors.textMuted
                            )
                        }

                        // Transmit Gain Slider
                        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween
                            ) {
                                Text(
                                    text = stringResource(R.string.tuning_tx_gain),
                                    style = MaterialTheme.typography.titleMedium,
                                    color = MaterialTheme.colorScheme.onSurface
                                )
                                Text(
                                    text = "${(config.transmitGain * 100).roundToInt()}%",
                                    style = MaterialTheme.typography.labelMedium,
                                    color = MaterialTheme.colorScheme.primary
                                )
                            }
                            Slider(
                                value = config.transmitGain,
                                onValueChange = onTransmitGainChange,
                                valueRange = 0.15f..1.0f,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag("tx_gain_slider"),
                                colors = SliderDefaults.colors(
                                    thumbColor = MaterialTheme.colorScheme.primary,
                                    activeTrackColor = MaterialTheme.colorScheme.primary
                                )
                            )
                        }

                        // Stereo Dual-Mic Array Toggle
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Column(
                                modifier = Modifier.weight(1f).padding(end = 12.dp),
                                verticalArrangement = Arrangement.spacedBy(2.dp)
                            ) {
                                Text(
                                    text = stringResource(R.string.tuning_stereo_mics),
                                    style = MaterialTheme.typography.titleMedium,
                                    color = MaterialTheme.colorScheme.onSurface
                                )
                                Text(
                                    text = stringResource(R.string.tuning_stereo_hint),
                                    style = MaterialTheme.typography.bodySmall,
                                    color = sonarColors.textMuted
                                )
                            }
                            Switch(
                                checked = config.preferStereoMics,
                                onCheckedChange = onPreferStereoChange,
                                modifier = Modifier.testTag("stereo_mics_switch")
                            )
                        }

                        // Mic AudioSource selector
                        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                            Text(
                                text = stringResource(R.string.tuning_mic_source),
                                style = MaterialTheme.typography.titleMedium,
                                color = MaterialTheme.colorScheme.onSurface
                            )
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                MicSourcePreference.entries.forEach { source ->
                                    val selected = config.micSource == source
                                    FilterChip(
                                        selected = selected,
                                        onClick = { onMicSourceChange(source) },
                                        label = {
                                            Text(
                                                text = source.displayLabel,
                                                style = MaterialTheme.typography.labelSmall
                                            )
                                        },
                                        colors = FilterChipDefaults.filterChipColors(
                                            selectedContainerColor = MaterialTheme.colorScheme.primaryContainer,
                                            selectedLabelColor = MaterialTheme.colorScheme.primary
                                        ),
                                        modifier = Modifier.testTag("mic_source_${source.name.lowercase()}")
                                    )
                                }
                            }
                        }
                    }
                }
            }

            // Research Principle & Placement Reference Card
            item {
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
                        Text(
                            text = stringResource(R.string.guide_title),
                            style = MaterialTheme.typography.titleMedium,
                            color = MaterialTheme.colorScheme.onSurface
                        )
                        Image(
                            painter = painterResource(id = R.drawable.img_sonar_positioning_1796655334043),
                            contentDescription = stringResource(R.string.cd_positioning_diagram),
                            contentScale = ContentScale.Crop,
                            modifier = Modifier
                                .fillMaxWidth()
                                .aspectRatio(16f / 9f)
                                .clip(RoundedCornerShape(14.dp))
                        )
                        Text(
                            text = "Pipeline: 18–22 kHz FMCW (50 ms) → 1 m Raised-Cosine Echo Suppression → Self-Supervised Max-SINR Beamforming (k=2, γ=0.2, p=0.6) → Rotation-Invariant Beat Segmentation (R–R intervals).",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                }
            }

            // Session Snapshots Header
            item {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        text = stringResource(R.string.log_title),
                        style = MaterialTheme.typography.titleLarge,
                        color = MaterialTheme.colorScheme.onBackground
                    )
                    if (state.snapshots.isNotEmpty()) {
                        TextButton(
                            onClick = onClearSnapshots,
                            modifier = Modifier.testTag("clear_snapshots_button")
                        ) {
                            Text(
                                text = stringResource(R.string.action_clear_log),
                                color = MaterialTheme.colorScheme.error
                            )
                        }
                    }
                }
            }

            if (state.snapshots.isEmpty()) {
                item {
                    Surface(
                        modifier = Modifier
                            .fillMaxWidth()
                            .border(1.dp, sonarColors.cardBorder, RoundedCornerShape(18.dp)),
                        shape = RoundedCornerShape(18.dp),
                        color = MaterialTheme.colorScheme.surfaceContainer
                    ) {
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(24.dp),
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            Icon(
                                imageVector = Icons.Rounded.BookmarkBorder,
                                contentDescription = null,
                                tint = sonarColors.textMuted,
                                modifier = Modifier.size(34.dp)
                            )
                            Text(
                                text = stringResource(R.string.log_empty_title),
                                style = MaterialTheme.typography.titleMedium,
                                color = MaterialTheme.colorScheme.onSurface
                            )
                            Text(
                                text = stringResource(R.string.log_empty_subtitle),
                                style = MaterialTheme.typography.bodySmall,
                                color = sonarColors.textMuted
                            )
                        }
                    }
                }
            } else {
                items(state.snapshots, key = { it.id }) { snapshot ->
                    SnapshotRowCard(
                        snapshot = snapshot,
                        onDelete = { onDeleteSnapshot(snapshot.id) }
                    )
                }
            }
        }
    }
}

@Composable
private fun SnapshotRowCard(
    snapshot: VitalSnapshot,
    onDelete: () -> Unit
) {
    val sonarColors = LocalSonarColors.current
    val timeFormat = SimpleDateFormat("HH:mm:ss", Locale.getDefault())
    val formattedTime = timeFormat.format(Date(snapshot.timestampMs))

    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .border(1.dp, sonarColors.cardBorder, RoundedCornerShape(16.dp)),
        shape = RoundedCornerShape(16.dp),
        color = MaterialTheme.colorScheme.surfaceContainer
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 12.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(5.dp)
            ) {
                Row(
                    horizontalArrangement = Arrangement.spacedBy(14.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Favorite,
                            contentDescription = null,
                            tint = sonarColors.cardiacWave,
                            modifier = Modifier.size(16.dp)
                        )
                        Text(
                            text = snapshot.heartRateBpm?.let { "$it BPM" } ?: "-- BPM",
                            style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                            color = MaterialTheme.colorScheme.onSurface
                        )
                    }
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Air,
                            contentDescription = null,
                            tint = sonarColors.respirationWave,
                            modifier = Modifier.size(16.dp)
                        )
                        Text(
                            text = snapshot.breathingRateBrpm?.let {
                                String.format(Locale.US, "%.1f BrPM", it)
                            } ?: "-- BrPM",
                            style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.SemiBold),
                            color = MaterialTheme.colorScheme.onSurface
                        )
                    }
                }
                Text(
                    text = "R–R ${snapshot.meanRrMs?.let { "${it}ms" } ?: "--"} • SDNN ${snapshot.sdnnMs?.let { "${it}ms" } ?: "--"} • RMSSD ${snapshot.rmssdMs?.let { "${it}ms" } ?: "--"} • ${snapshot.rhythmRegularity.displayLabel}",
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
                Text(
                    text = String.format(
                        Locale.US,
                        "%s • %s • SINR %+.1fdB • %d%% conf",
                        formattedTime,
                        snapshot.bandLabel,
                        snapshot.beamformerSinrDb,
                        snapshot.confidencePct
                    ),
                    style = MaterialTheme.typography.labelSmall,
                    color = sonarColors.textMuted
                )
            }

            IconButton(
                onClick = onDelete,
                modifier = Modifier.size(48.dp)
            ) {
                Icon(
                    imageVector = Icons.Outlined.DeleteOutline,
                    contentDescription = stringResource(R.string.cd_delete_snapshot),
                    tint = sonarColors.textMuted
                )
            }
        }
    }
}

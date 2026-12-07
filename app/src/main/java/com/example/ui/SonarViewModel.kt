package com.example.ui

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.example.data.SonarPreferencesRepository
import com.example.sonar.FmcwBandPreset
import com.example.sonar.MicSourcePreference
import com.example.sonar.SonarConfig
import com.example.sonar.SonarLockState
import com.example.sonar.UltrasonicAudioTransceiver
import com.example.sonar.VitalSnapshot
import com.example.sonar.VitalTelemetry
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import java.util.UUID
import kotlin.math.roundToInt

enum class AppTab {
    MONITOR,
    SPECTRUM,
    TUNING
}

enum class ScopeTraceMode {
    CARDIAC_IQ,
    RR_SERIES,
    RESPIRATION,
    IMPULSE_ECHO
}

data class EchoPulseUiState(
    val selectedTab: AppTab = AppTab.MONITOR,
    val selectedScopeTrace: ScopeTraceMode = ScopeTraceMode.CARDIAC_IQ,
    val hasMicPermission: Boolean = false,
    val showPositioningGuide: Boolean = false,
    val config: SonarConfig = SonarConfig(),
    val telemetry: VitalTelemetry = VitalTelemetry(),
    val snapshots: List<VitalSnapshot> = emptyList(),
    val snapshotSavedBanner: Boolean = false
)

class SonarViewModel(application: Application) : AndroidViewModel(application) {

    private val preferencesRepo = SonarPreferencesRepository(application.applicationContext)
    private val transceiver = UltrasonicAudioTransceiver()

    private val _selectedTab = MutableStateFlow(AppTab.MONITOR)
    private val _selectedScopeTrace = MutableStateFlow(ScopeTraceMode.CARDIAC_IQ)
    private val _hasMicPermission = MutableStateFlow(false)
    private val _showPositioningGuide = MutableStateFlow(false)
    private val _snapshots = MutableStateFlow<List<VitalSnapshot>>(emptyList())
    private val _snapshotSavedBanner = MutableStateFlow(false)

    private val configState: StateFlow<SonarConfig> = preferencesRepo.configFlow.stateIn(
        scope = viewModelScope,
        started = SharingStarted.Eagerly,
        initialValue = SonarConfig()
    )

    val uiState: StateFlow<EchoPulseUiState> = combine(
        combine(_selectedTab, _selectedScopeTrace, _hasMicPermission, _showPositioningGuide) { tab, trace, perm, guide ->
            UiControlsState(tab, trace, perm, guide)
        },
        configState,
        transceiver.telemetry,
        _snapshots,
        _snapshotSavedBanner
    ) { controls, config, rawTelemetry, snapshots, savedBanner ->
        val effectiveTelemetry = if (!controls.hasMicPermission && !rawTelemetry.isRunning) {
            rawTelemetry.copy(lockState = SonarLockState.PERMISSION_REQUIRED)
        } else {
            rawTelemetry
        }
        EchoPulseUiState(
            selectedTab = controls.tab,
            selectedScopeTrace = controls.trace,
            hasMicPermission = controls.hasMicPermission,
            showPositioningGuide = controls.guide,
            config = config,
            telemetry = effectiveTelemetry,
            snapshots = snapshots,
            snapshotSavedBanner = savedBanner
        )
    }.stateIn(
        scope = viewModelScope,
        started = SharingStarted.WhileSubscribed(5000),
        initialValue = EchoPulseUiState()
    )

    private data class UiControlsState(
        val tab: AppTab,
        val trace: ScopeTraceMode,
        val hasMicPermission: Boolean,
        val guide: Boolean
    )

    fun onPermissionStatusChanged(granted: Boolean) {
        _hasMicPermission.value = granted
        if (!granted && transceiver.isRunning()) {
            transceiver.stop()
        }
    }

    fun selectTab(tab: AppTab) {
        _selectedTab.value = tab
    }

    fun selectScopeTrace(mode: ScopeTraceMode) {
        _selectedScopeTrace.value = mode
    }

    fun setPositioningGuideVisible(visible: Boolean) {
        _showPositioningGuide.value = visible
    }

    fun toggleSonar() {
        if (transceiver.isRunning()) {
            transceiver.stop()
        } else if (_hasMicPermission.value) {
            transceiver.start(configState.value)
        }
    }

    fun startSonarIfPermitted() {
        if (_hasMicPermission.value && !transceiver.isRunning()) {
            transceiver.start(configState.value)
        }
    }

    fun stopSonar() {
        if (transceiver.isRunning()) {
            transceiver.stop()
        }
    }

    fun recalibrateBeamformer() {
        transceiver.recalibrateBeamformer()
    }

    fun updateBandPreset(preset: FmcwBandPreset) {
        viewModelScope.launch {
            preferencesRepo.updateBandPreset(preset)
            if (transceiver.isRunning()) {
                transceiver.start(configState.value.copy(bandPreset = preset))
            }
        }
    }

    fun updateEchoCutoffMeters(meters: Float) {
        val snapped = ((meters * 10f).roundToInt() / 10f).coerceIn(0.6f, 1.5f)
        viewModelScope.launch {
            preferencesRepo.updateEchoCutoffMeters(snapped)
            if (transceiver.isRunning()) {
                transceiver.start(configState.value.copy(echoRangeCutoffMeters = snapped))
            }
        }
    }

    fun updateTransmitGain(gain: Float) {
        val clamped = gain.coerceIn(0.25f, 1.0f)
        viewModelScope.launch {
            preferencesRepo.updateTransmitGain(clamped)
            if (transceiver.isRunning()) {
                transceiver.start(configState.value.copy(transmitGain = clamped))
            }
        }
    }

    fun updateMicSource(source: MicSourcePreference) {
        viewModelScope.launch {
            preferencesRepo.updateMicSource(source)
            if (transceiver.isRunning()) {
                transceiver.start(configState.value.copy(micSource = source))
            }
        }
    }

    fun updatePreferStereoMics(preferStereo: Boolean) {
        viewModelScope.launch {
            preferencesRepo.updatePreferStereoMics(preferStereo)
            if (transceiver.isRunning()) {
                transceiver.start(configState.value.copy(preferStereoMics = preferStereo))
            }
        }
    }

    fun saveCurrentSnapshot() {
        val tel = transceiver.telemetry.value
        val cfg = configState.value
        if (tel.heartRateBpm == null && tel.breathingRateBrpm == null) return

        val combinedConfidence = ((tel.heartConfidence * 0.6f + tel.breathConfidence * 0.4f) * 100f)
            .roundToInt()
            .coerceIn(0, 100)

        val snapshot = VitalSnapshot(
            id = UUID.randomUUID().toString(),
            timestampMs = System.currentTimeMillis(),
            heartRateBpm = tel.heartRateBpm,
            breathingRateBrpm = tel.breathingRateBrpm,
            meanRrMs = tel.meanRrIntervalMs,
            rmssdMs = tel.rmssdMs,
            sdnnMs = tel.sdnnMs,
            rhythmRegularity = tel.rhythmRegularity,
            bandLabel = cfg.bandPreset.displayLabel,
            beamformerSinrDb = tel.beamformerSinrDb,
            confidencePct = combinedConfidence
        )
        _snapshots.update { listOf(snapshot) + it }
        _snapshotSavedBanner.value = true
    }

    fun dismissSavedBanner() {
        _snapshotSavedBanner.value = false
    }

    fun deleteSnapshot(id: String) {
        _snapshots.update { list -> list.filterNot { it.id == id } }
    }

    fun clearSnapshots() {
        _snapshots.value = emptyList()
    }

    override fun onCleared() {
        super.onCleared()
        transceiver.release()
    }
}

package com.example.sonar

import androidx.compose.runtime.Immutable

enum class FmcwBandPreset(
    val startHz: Int,
    val bandwidthHz: Int,
    val displayLabel: String
) {
    SMOOTH_18_5_21_1(18_500, 2_600, "18.5–21.1 kHz (Smooth)"),
    PAPER_18_22(18_000, 4_000, "18–22 kHz (Paper)"),
    HIGH_19_0_21_4(19_000, 2_400, "19.0–21.4 kHz (Quiet)");

    val endHz: Int get() = startHz + bandwidthHz
}

enum class MicSourcePreference(val displayLabel: String) {
    UNPROCESSED("Unprocessed"),
    VOICE_RECOGNITION("Voice Rec"),
    DEFAULT_MIC("Default Mic")
}

enum class SonarLockState {
    IDLE,
    PERMISSION_REQUIRED,
    CALIBRATING_BEAMFORMER,
    LOCKED,
    MOTION_ARTIFACT,
    WEAK_ECHO,
    ERROR
}

enum class RhythmRegularity(val displayLabel: String) {
    UNKNOWN("Analyzing"),
    REGULAR("Regular Rhythm"),
    VARIABLE("Variable / RSA"),
    IRREGULAR("Irregular Rhythm")
}

enum class BreathPhase {
    INHALING,
    EXHALING,
    NEUTRAL
}

@Immutable
data class IQPoint(
    val i: Float,
    val q: Float
)

@Immutable
data class SonarConfig(
    val bandPreset: FmcwBandPreset = FmcwBandPreset.SMOOTH_18_5_21_1,
    val echoRangeCutoffMeters: Float = 1.0f, // Paper Eq. 5: D = 1.0 m raised-cosine suppression
    val transmitGain: Float = 0.35f,
    val micSource: MicSourcePreference = MicSourcePreference.UNPROCESSED,
    val preferStereoMics: Boolean = true
) {
    val startFreqHz: Int get() = bandPreset.startHz
    val endFreqHz: Int get() = bandPreset.endHz
    val centerFreqHz: Int get() = bandPreset.startHz + bandPreset.bandwidthHz / 2
    val wavelengthMm: Float get() = 343_000f / centerFreqHz.toFloat()
}

@Immutable
data class VitalTelemetry(
    val isRunning: Boolean = false,
    val lockState: SonarLockState = SonarLockState.IDLE,

    // Cardiac Rhythm & Beat-to-Beat R-R Metrics (Wang et al., 2021)
    val heartRateBpm: Int? = null,
    val instantHeartRateBpm: Int? = null,
    val latestRrIntervalMs: Int? = null,
    val meanRrIntervalMs: Int? = null,
    val sdnnMs: Int? = null,
    val rmssdMs: Int? = null,
    val detectedBeatCount: Int = 0,
    val rhythmRegularity: RhythmRegularity = RhythmRegularity.UNKNOWN,
    val heartConfidence: Float = 0f,

    // Respiration Metrics
    val breathingRateBrpm: Float? = null,
    val breathConfidence: Float = 0f,
    val breathPhase: BreathPhase = BreathPhase.NEUTRAL,

    // Acoustic & Beamformer Telemetry
    val carrierSnrDb: Float = 0f,
    val beamformerSinrDb: Float = 0f,
    val beamformerProgress: Float = 0f, // 0..1 training convergence
    val beamformerTrained: Boolean = false,
    val beamformerIterations: Int = 0,
    val echoAmplitude: Float = 0f,
    val chestDisplacementMm: Float = 0f,
    val motionIndex: Float = 0f,
    val activeMicSourceLabel: String = "Unprocessed",
    val activeMicChannelCount: Int = 1,
    val elapsedSeconds: Int = 0,

    // Live Waveforms & Plots
    // Beamformed complex cardiac signal (Fig. 2): In-phase & Quadrature + beat segmentation indices
    val cardiacInPhaseWave: List<Float> = emptyList(),
    val cardiacQuadratureWave: List<Float> = emptyList(),
    val beatSegmentFractions: List<Float> = emptyList(), // 0..1 x-positions on cardiac trace

    // Beat-to-beat R-R interval series in ms (Fig. 6)
    val rrIntervalsMs: List<Int> = emptyList(),

    // Channel Impulse Response magnitude vs distance (0..2.0 m) & raised-cosine window (Fig. 1C / Eq. 5)
    val impulseResponseProfile: List<Float> = emptyList(),
    val impulseMaxDistanceMeters: Float = 2.0f,

    // Respiration waveform & ultrasonic 16-23 kHz spectrum
    val respirationWave: List<Float> = emptyList(),
    val ultrasonicSpectrumDb: List<Float> = emptyList(),
    val spectrumFreqStartHz: Float = 16_000f,
    val spectrumFreqEndHz: Float = 23_000f,
    val iqTrail: List<IQPoint> = emptyList(),
    val errorMessage: String? = null
)

@Immutable
data class VitalSnapshot(
    val id: String,
    val timestampMs: Long,
    val heartRateBpm: Int?,
    val breathingRateBrpm: Float?,
    val meanRrMs: Int?,
    val rmssdMs: Int?,
    val sdnnMs: Int?,
    val rhythmRegularity: RhythmRegularity,
    val bandLabel: String,
    val beamformerSinrDb: Float,
    val confidencePct: Int
)

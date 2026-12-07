package com.echopulse.desktop;

import java.util.Collections;
import java.util.List;

/**
 * Shared data models for the EchoPulse Desktop active ultrasonic sonar application
 * (Wang et al., Communications Biology, 2021).
 */
public final class DesktopSonarModels {

    private DesktopSonarModels() {}

    public enum FmcwBandPreset {
        SMOOTH_18_5_21_1(18_500, 2_600, "18.5-21.1 kHz (Smooth)"),
        PAPER_18_22(18_000, 4_000, "18.0-22.0 kHz (Paper)"),
        HIGH_19_0_21_4(19_000, 2_400, "19.0-21.4 kHz (Quiet)");

        public final int startHz;
        public final int bandwidthHz;
        public final String displayLabel;

        FmcwBandPreset(int startHz, int bandwidthHz, String displayLabel) {
            this.startHz = startHz;
            this.bandwidthHz = bandwidthHz;
            this.displayLabel = displayLabel;
        }

        public int endHz() {
            return startHz + bandwidthHz;
        }

        @Override
        public String toString() {
            return displayLabel;
        }
    }

    public enum LockState {
        IDLE("Standby"),
        CALIBRATING("Calibrating Beamformer"),
        LOCKED("Signal Locked"),
        MOTION_ARTIFACT("Motion Detected"),
        WEAK_ECHO("Weak Ultrasonic Echo"),
        ERROR("Audio Error");

        public final String label;

        LockState(String label) {
            this.label = label;
        }
    }

    public enum RhythmRegularity {
        UNKNOWN("Analyzing"),
        REGULAR("Regular Rhythm"),
        VARIABLE("Variable / RSA"),
        IRREGULAR("Irregular Rhythm");

        public final String label;

        RhythmRegularity(String label) {
            this.label = label;
        }
    }

    public static final class SonarConfig {
        public final FmcwBandPreset bandPreset;
        public final float echoRangeCutoffMeters;
        public final float transmitGain;
        public final boolean preferStereoMics;
        public final String outputMixerName;
        public final String inputMixerName;

        public SonarConfig() {
            this(FmcwBandPreset.SMOOTH_18_5_21_1, 1.0f, 0.35f, true, null, null);
        }

        public SonarConfig(
                FmcwBandPreset bandPreset,
                float echoRangeCutoffMeters,
                float transmitGain,
                boolean preferStereoMics,
                String outputMixerName,
                String inputMixerName
        ) {
            this.bandPreset = bandPreset;
            this.echoRangeCutoffMeters = Math.max(0.6f, Math.min(1.5f, echoRangeCutoffMeters));
            this.transmitGain = Math.max(0.15f, Math.min(1.0f, transmitGain));
            this.preferStereoMics = preferStereoMics;
            this.outputMixerName = outputMixerName;
            this.inputMixerName = inputMixerName;
        }

        public int startFreqHz() {
            return bandPreset.startHz;
        }

        public int endFreqHz() {
            return bandPreset.endHz();
        }

        public int centerFreqHz() {
            return bandPreset.startHz + bandPreset.bandwidthHz / 2;
        }

        public float wavelengthMm() {
            return 343_000f / centerFreqHz();
        }
    }

    public static final class VitalTelemetry {
        public final boolean running;
        public final LockState lockState;
        public final Integer heartRateBpm;
        public final Integer instantHeartRateBpm;
        public final Integer latestRrIntervalMs;
        public final Integer meanRrIntervalMs;
        public final Integer sdnnMs;
        public final Integer rmssdMs;
        public final int detectedBeatCount;
        public final RhythmRegularity rhythmRegularity;
        public final float heartConfidence;
        public final Float breathingRateBrpm;
        public final float breathConfidence;
        public final String breathPhase;
        public final float carrierSnrDb;
        public final float beamformerSinrDb;
        public final float beamformerProgress;
        public final boolean beamformerTrained;
        public final int beamformerIterations;
        public final float chestDisplacementMm;
        public final float motionIndex;
        public final int activeMicChannels;
        public final int elapsedSeconds;
        public final float[] cardiacInPhaseWave;
        public final float[] cardiacQuadratureWave;
        public final float[] beatSegmentFractions;
        public final List<Integer> rrIntervalsMs;
        public final float[] impulseResponseProfile;
        public final float impulseMaxDistanceMeters;
        public final float[] respirationWave;
        public final float[] ultrasonicSpectrumDb;
        public final String errorMessage;

        public VitalTelemetry(
                boolean running,
                LockState lockState,
                Integer heartRateBpm,
                Integer instantHeartRateBpm,
                Integer latestRrIntervalMs,
                Integer meanRrIntervalMs,
                Integer sdnnMs,
                Integer rmssdMs,
                int detectedBeatCount,
                RhythmRegularity rhythmRegularity,
                float heartConfidence,
                Float breathingRateBrpm,
                float breathConfidence,
                String breathPhase,
                float carrierSnrDb,
                float beamformerSinrDb,
                float beamformerProgress,
                boolean beamformerTrained,
                int beamformerIterations,
                float chestDisplacementMm,
                float motionIndex,
                int activeMicChannels,
                int elapsedSeconds,
                float[] cardiacInPhaseWave,
                float[] cardiacQuadratureWave,
                float[] beatSegmentFractions,
                List<Integer> rrIntervalsMs,
                float[] impulseResponseProfile,
                float impulseMaxDistanceMeters,
                float[] respirationWave,
                float[] ultrasonicSpectrumDb,
                String errorMessage
        ) {
            this.running = running;
            this.lockState = lockState;
            this.heartRateBpm = heartRateBpm;
            this.instantHeartRateBpm = instantHeartRateBpm;
            this.latestRrIntervalMs = latestRrIntervalMs;
            this.meanRrIntervalMs = meanRrIntervalMs;
            this.sdnnMs = sdnnMs;
            this.rmssdMs = rmssdMs;
            this.detectedBeatCount = detectedBeatCount;
            this.rhythmRegularity = rhythmRegularity;
            this.heartConfidence = heartConfidence;
            this.breathingRateBrpm = breathingRateBrpm;
            this.breathConfidence = breathConfidence;
            this.breathPhase = breathPhase;
            this.carrierSnrDb = carrierSnrDb;
            this.beamformerSinrDb = beamformerSinrDb;
            this.beamformerProgress = beamformerProgress;
            this.beamformerTrained = beamformerTrained;
            this.beamformerIterations = beamformerIterations;
            this.chestDisplacementMm = chestDisplacementMm;
            this.motionIndex = motionIndex;
            this.activeMicChannels = activeMicChannels;
            this.elapsedSeconds = elapsedSeconds;
            this.cardiacInPhaseWave = cardiacInPhaseWave;
            this.cardiacQuadratureWave = cardiacQuadratureWave;
            this.beatSegmentFractions = beatSegmentFractions;
            this.rrIntervalsMs = rrIntervalsMs;
            this.impulseResponseProfile = impulseResponseProfile;
            this.impulseMaxDistanceMeters = impulseMaxDistanceMeters;
            this.respirationWave = respirationWave;
            this.ultrasonicSpectrumDb = ultrasonicSpectrumDb;
            this.errorMessage = errorMessage;
        }

        public static VitalTelemetry idle(String errorMessage) {
            return new VitalTelemetry(
                    false,
                    errorMessage == null ? LockState.IDLE : LockState.ERROR,
                    null, null, null, null, null, null, 0,
                    RhythmRegularity.UNKNOWN, 0f,
                    null, 0f, "Neutral",
                    0f, 0f, 0f, false, 0,
                    0f, 0f, 1, 0,
                    new float[0], new float[0], new float[0],
                    Collections.emptyList(),
                    new float[0], 2.0f, new float[0], new float[0],
                    errorMessage
            );
        }
    }
}

package com.example.sonar

import android.annotation.SuppressLint
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.os.Build
import android.os.Process
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.max

/**
 * Full-duplex FMCW active sonar transceiver implementing Wang et al. (2021) Eq. 1:
 * - Emits a continuous looping 50 ms linear FMCW chirp sweeping 18–22 kHz at 48 kHz.
 * - Captures reflected echoes using Stereo (dual-mic array when hardware supports it)
 *   or Mono AudioRecord and streams them into [UltrasonicDspEngine].
 */
class UltrasonicAudioTransceiver {

    private val dspEngine = UltrasonicDspEngine(UltrasonicDspEngine.SAMPLE_RATE_HZ)
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    private var txJob: Job? = null
    private var rxJob: Job? = null

    private val _telemetry = MutableStateFlow(VitalTelemetry())
    val telemetry: StateFlow<VitalTelemetry> = _telemetry.asStateFlow()

    @Volatile
    private var running = false

    fun isRunning(): Boolean = running

    fun recalibrateBeamformer() {
        if (running) {
            dspEngine.triggerBeamformerRecalibration()
        }
    }

    @SuppressLint("MissingPermission")
    fun start(config: SonarConfig) {
        stop()
        running = true

        val captureInit = createBestAudioRecord(config.micSource, config.preferStereoMics)
        if (captureInit == null) {
            running = false
            _telemetry.value = VitalTelemetry(
                isRunning = false,
                lockState = SonarLockState.ERROR,
                errorMessage = "Could not initialize microphone at 48 kHz. Ensure no other app is using audio capture."
            )
            return
        }

        val audioTrack = createUltrasonicTrack()
        if (audioTrack == null) {
            captureInit.record.release()
            running = false
            _telemetry.value = VitalTelemetry(
                isRunning = false,
                lockState = SonarLockState.ERROR,
                errorMessage = "Could not initialize 48 kHz FMCW speaker transmitter."
            )
            return
        }

        dspEngine.reset(config, captureInit.sourceLabel, captureInit.channelCount)
        _telemetry.value = VitalTelemetry(
            isRunning = true,
            lockState = SonarLockState.CALIBRATING_BEAMFORMER,
            activeMicSourceLabel = captureInit.sourceLabel,
            activeMicChannelCount = captureInit.channelCount
        )

        txJob = scope.launch {
            Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO)
            runFmcwTransmitterLoop(audioTrack, config)
        }

        rxJob = scope.launch {
            Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO)
            runReceiverLoop(captureInit.record, captureInit.channelCount)
        }
    }

    fun stop() {
        running = false
        txJob?.cancel()
        rxJob?.cancel()
        txJob = null
        rxJob = null
        val prev = _telemetry.value
        _telemetry.value = prev.copy(
            isRunning = false,
            lockState = if (prev.lockState == SonarLockState.PERMISSION_REQUIRED) {
                SonarLockState.PERMISSION_REQUIRED
            } else {
                SonarLockState.IDLE
            }
        )
    }

    fun release() {
        stop()
        scope.cancel()
    }

    private data class CaptureInit(
        val record: AudioRecord,
        val sourceLabel: String,
        val channelCount: Int
    )

    private fun createUltrasonicTrack(): AudioTrack? {
        val sampleRate = UltrasonicDspEngine.SAMPLE_RATE_HZ
        val minBuf = AudioTrack.getMinBufferSize(
            sampleRate,
            AudioFormat.CHANNEL_OUT_MONO,
            AudioFormat.ENCODING_PCM_16BIT
        )
        if (minBuf <= 0) return null

        // Generous 300 ms ring buffer (6 * 50 ms chirps) prevents any underrun crackles/stutters
        val bufferSize = max(minBuf * 3, UltrasonicDspEngine.CHIRP_SAMPLES * 6 * 2)
        return try {
            val track = AudioTrack.Builder()
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build()
                )
                .setAudioFormat(
                    AudioFormat.Builder()
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .setSampleRate(sampleRate)
                        .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                        .build()
                )
                .setBufferSizeInBytes(bufferSize)
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build()
            if (track.state == AudioTrack.STATE_INITIALIZED) track else {
                track.release()
                null
            }
        } catch (_: Exception) {
            null
        }
    }

    @SuppressLint("MissingPermission")
    private fun createBestAudioRecord(
        preference: MicSourcePreference,
        preferStereo: Boolean
    ): CaptureInit? {
        val sampleRate = UltrasonicDspEngine.SAMPLE_RATE_HZ

        val sourceCandidates = buildList {
            when (preference) {
                MicSourcePreference.UNPROCESSED -> {
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
                        add(MediaRecorder.AudioSource.UNPROCESSED to "Unprocessed")
                    }
                    add(MediaRecorder.AudioSource.VOICE_RECOGNITION to "Voice Rec")
                    add(MediaRecorder.AudioSource.MIC to "Default Mic")
                }
                MicSourcePreference.VOICE_RECOGNITION -> {
                    add(MediaRecorder.AudioSource.VOICE_RECOGNITION to "Voice Rec")
                    add(MediaRecorder.AudioSource.MIC to "Default Mic")
                }
                MicSourcePreference.DEFAULT_MIC -> {
                    add(MediaRecorder.AudioSource.MIC to "Default Mic")
                }
            }
        }

        val channelConfigs = if (preferStereo) {
            listOf(AudioFormat.CHANNEL_IN_STEREO to 2, AudioFormat.CHANNEL_IN_MONO to 1)
        } else {
            listOf(AudioFormat.CHANNEL_IN_MONO to 1)
        }

        for ((channelMask, chCount) in channelConfigs) {
            val minBuf = AudioRecord.getMinBufferSize(
                sampleRate,
                channelMask,
                AudioFormat.ENCODING_PCM_16BIT
            )
            if (minBuf <= 0) continue
            val bufferSize = max(minBuf * 3, UltrasonicDspEngine.CHIRP_SAMPLES * chCount * 4)

            for ((source, label) in sourceCandidates) {
                try {
                    val record = AudioRecord(
                        source,
                        sampleRate,
                        channelMask,
                        AudioFormat.ENCODING_PCM_16BIT,
                        bufferSize
                    )
                    if (record.state == AudioRecord.STATE_INITIALIZED) {
                        return CaptureInit(record, label, chCount)
                    } else {
                        record.release()
                    }
                } catch (_: Exception) {
                    // Try next source/channel configuration
                }
            }
        }
        return null
    }

    /**
     * Synthesizes and loops a C-infinity smooth, constant-envelope Cosine-FM ultrasonic wave
     * spanning [f0, f0 + F] over T = 50 ms (2400 samples) with zero boundary frequency jump,
     * clean distortion-free headroom, and 150 ms cosine fade-in/fade-out ramps.
     */
    private fun runFmcwTransmitterLoop(track: AudioTrack, config: SonarConfig) {
        val sampleRate = UltrasonicDspEngine.SAMPLE_RATE_HZ.toDouble()
        val chirpLen = UltrasonicDspEngine.CHIRP_SAMPLES // 2400 samples = 50 ms
        val f0 = config.startFreqHz.toDouble()
        val bw = config.bandPreset.bandwidthHz.toDouble()
        val gain = config.transmitGain.coerceIn(0.15f, 1.0f).toDouble()
        // Keep clean ~-13 dBFS headroom at default 35% gain so speakers/DACs never clip or buzz
        val maxAmp = 18_000.0 * gain

        val unitPeriod = UltrasonicDspEngine.generateSmoothFmcwPeriod(f0, bw, sampleRate, chirpLen)

        // Batch 4 periods (200 ms) per AudioTrack.write for rock-solid, glitch-free streaming
        val batchPeriods = 4
        val steadyBatch = ShortArray(chirpLen * batchPeriods)
        for (p in 0 until batchPeriods) {
            val base = p * chirpLen
            for (n in 0 until chirpLen) {
                steadyBatch[base + n] = (unitPeriod[n] * maxAmp)
                    .toInt()
                    .coerceIn(-32767, 32767)
                    .toShort()
            }
        }

        // Smooth 150 ms (3-period) cosine fade-in & fade-out ramps -> zero start/stop pops
        val rampLen = chirpLen * 3
        val fadeInRamp = ShortArray(rampLen)
        val fadeOutRamp = ShortArray(rampLen)
        for (i in 0 until rampLen) {
            val x = unitPeriod[i % chirpLen]
            val envIn = 0.5 * (1.0 - cos(PI * i.toDouble() / rampLen.toDouble()))
            val envOut = 0.5 * (1.0 + cos(PI * i.toDouble() / rampLen.toDouble()))
            fadeInRamp[i] = (x * maxAmp * envIn).toInt().coerceIn(-32767, 32767).toShort()
            fadeOutRamp[i] = (x * maxAmp * envOut).toInt().coerceIn(-32767, 32767).toShort()
        }

        try {
            track.play()
            track.write(fadeInRamp, 0, rampLen, AudioTrack.WRITE_BLOCKING)
            while (running && scope.isActive) {
                val written = track.write(steadyBatch, 0, steadyBatch.size, AudioTrack.WRITE_BLOCKING)
                if (written < 0) break
            }
            track.write(fadeOutRamp, 0, rampLen, AudioTrack.WRITE_NON_BLOCKING)
        } catch (_: Exception) {
            // AudioTrack interrupted on stop
        } finally {
            try {
                track.pause()
                track.flush()
                track.stop()
            } catch (_: Exception) {
            }
            track.release()
        }
    }

    private fun runReceiverLoop(record: AudioRecord, channelCount: Int) {
        // Read 4 hops = 1920 frames (40 ms) per read -> steady 25 Hz DSP loop & ~16 FPS UI updates
        val framesPerRead = UltrasonicDspEngine.HOP_SAMPLES * 4
        val pcmBuffer = ShortArray(framesPerRead * channelCount)
        var lastEmitMs = 0L

        try {
            record.startRecording()
            while (running && scope.isActive) {
                val readCount = record.read(pcmBuffer, 0, pcmBuffer.size, AudioRecord.READ_BLOCKING)
                if (readCount > 0) {
                    val snapshot = dspEngine.processAudioFrame(pcmBuffer, readCount)
                    val now = System.currentTimeMillis()
                    if (now - lastEmitMs >= 60L) {
                        lastEmitMs = now
                        _telemetry.value = snapshot
                    }
                } else if (readCount < 0) {
                    _telemetry.value = _telemetry.value.copy(
                        isRunning = false,
                        lockState = SonarLockState.ERROR,
                        errorMessage = "Audio capture stream interrupted (code $readCount)."
                    )
                    running = false
                    break
                }
            }
        } catch (e: Exception) {
            if (running) {
                _telemetry.value = _telemetry.value.copy(
                    isRunning = false,
                    lockState = SonarLockState.ERROR,
                    errorMessage = e.localizedMessage ?: "Audio capture error."
                )
            }
            running = false
        } finally {
            try {
                record.stop()
            } catch (_: Exception) {
            }
            record.release()
        }
    }
}

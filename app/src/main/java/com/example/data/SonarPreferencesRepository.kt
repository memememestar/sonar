package com.example.data

import android.content.Context
import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.floatPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import com.example.sonar.FmcwBandPreset
import com.example.sonar.MicSourcePreference
import com.example.sonar.SonarConfig
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.map

private val Context.sonarDataStore: DataStore<Preferences> by preferencesDataStore(
    name = "echopulse_sonar_prefs"
)

class SonarPreferencesRepository(private val context: Context) {

    private object Keys {
        val BAND_PRESET = stringPreferencesKey("fmcw_band_preset")
        val ECHO_CUTOFF_M = floatPreferencesKey("echo_cutoff_meters")
        val TRANSMIT_GAIN = floatPreferencesKey("transmit_gain")
        val MIC_SOURCE = stringPreferencesKey("mic_source")
        val PREFER_STEREO = booleanPreferencesKey("prefer_stereo_mics")
    }

    val configFlow: Flow<SonarConfig> = context.sonarDataStore.data.map { prefs ->
        val preset = prefs[Keys.BAND_PRESET]?.let { name ->
            FmcwBandPreset.entries.firstOrNull { it.name == name }
        } ?: FmcwBandPreset.SMOOTH_18_5_21_1

        val cutoff = (prefs[Keys.ECHO_CUTOFF_M] ?: 1.0f).coerceIn(0.6f, 1.5f)
        val gain = (prefs[Keys.TRANSMIT_GAIN] ?: 0.35f).coerceIn(0.15f, 1.0f)
        val mic = prefs[Keys.MIC_SOURCE]?.let { name ->
            MicSourcePreference.entries.firstOrNull { it.name == name }
        } ?: MicSourcePreference.UNPROCESSED
        val stereo = prefs[Keys.PREFER_STEREO] ?: true

        SonarConfig(
            bandPreset = preset,
            echoRangeCutoffMeters = cutoff,
            transmitGain = gain,
            micSource = mic,
            preferStereoMics = stereo
        )
    }

    suspend fun updateBandPreset(preset: FmcwBandPreset) {
        context.sonarDataStore.edit { it[Keys.BAND_PRESET] = preset.name }
    }

    suspend fun updateEchoCutoffMeters(meters: Float) {
        context.sonarDataStore.edit { it[Keys.ECHO_CUTOFF_M] = meters.coerceIn(0.6f, 1.5f) }
    }

    suspend fun updateTransmitGain(gain: Float) {
        context.sonarDataStore.edit { it[Keys.TRANSMIT_GAIN] = gain.coerceIn(0.15f, 1.0f) }
    }

    suspend fun updateMicSource(source: MicSourcePreference) {
        context.sonarDataStore.edit { it[Keys.MIC_SOURCE] = source.name }
    }

    suspend fun updatePreferStereoMics(preferStereo: Boolean) {
        context.sonarDataStore.edit { it[Keys.PREFER_STEREO] = preferStereo }
    }
}

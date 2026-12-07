package com.example.ui.theme

import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

@Immutable
data class SonarSemanticColors(
    val respirationWave: Color,
    val respirationGlow: Color,
    val cardiacWave: Color,
    val cardiacGlow: Color,
    val warningAmber: Color,
    val warningContainer: Color,
    val signalLocked: Color,
    val scopeGrid: Color,
    val cardBorder: Color,
    val textMuted: Color
)

val LocalSonarColors = staticCompositionLocalOf {
    SonarSemanticColors(
        respirationWave = SonarCyan,
        respirationGlow = SonarCyanContainer,
        cardiacWave = CardiacCoral,
        cardiacGlow = CardiacCoralContainer,
        warningAmber = SignalAmber,
        warningContainer = SignalAmberContainer,
        signalLocked = SonarSuccess,
        scopeGrid = SonarGridLine,
        cardBorder = SonarOutlineSubtle,
        textMuted = SonarTextMuted
    )
}

private val EchoPulseDarkColorScheme = darkColorScheme(
    primary = SonarCyan,
    onPrimary = OnSonarCyan,
    primaryContainer = SonarCyanContainer,
    onPrimaryContainer = SonarCyan,
    secondary = CardiacCoral,
    onSecondary = OnCardiacCoral,
    secondaryContainer = CardiacCoralContainer,
    onSecondaryContainer = CardiacCoral,
    tertiary = SignalAmber,
    onTertiary = Color(0xFF281A00),
    tertiaryContainer = SignalAmberContainer,
    onTertiaryContainer = SignalAmber,
    background = SonarObsidian,
    onBackground = SonarTextPrimary,
    surface = SonarDeepNavy,
    onSurface = SonarTextPrimary,
    surfaceVariant = SonarSurfaceCard,
    onSurfaceVariant = SonarTextSecondary,
    surfaceContainerLowest = SonarObsidian,
    surfaceContainerLow = SonarDeepNavy,
    surfaceContainer = SonarSurfaceCard,
    surfaceContainerHigh = SonarSurfaceHigh,
    outline = SonarOutline,
    outlineVariant = SonarOutlineSubtle,
    error = CardiacCoral,
    onError = OnCardiacCoral,
    errorContainer = CardiacCoralContainer,
    onErrorContainer = CardiacCoral
)

private val EchoPulseShapes = Shapes(
    small = RoundedCornerShape(10.dp),
    medium = RoundedCornerShape(18.dp),
    large = RoundedCornerShape(24.dp),
    extraLarge = RoundedCornerShape(28.dp)
)

@Composable
fun EchoPulseTheme(
    content: @Composable () -> Unit
) {
    val semanticColors = SonarSemanticColors(
        respirationWave = SonarCyan,
        respirationGlow = SonarCyanContainer,
        cardiacWave = CardiacCoral,
        cardiacGlow = CardiacCoralContainer,
        warningAmber = SignalAmber,
        warningContainer = SignalAmberContainer,
        signalLocked = SonarSuccess,
        scopeGrid = SonarGridLine,
        cardBorder = SonarOutlineSubtle,
        textMuted = SonarTextMuted
    )

    CompositionLocalProvider(LocalSonarColors provides semanticColors) {
        MaterialTheme(
            colorScheme = EchoPulseDarkColorScheme,
            typography = EchoPulseTypography,
            shapes = EchoPulseShapes,
            content = content
        )
    }
}

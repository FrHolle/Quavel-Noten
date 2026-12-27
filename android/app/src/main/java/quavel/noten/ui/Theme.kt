// SPDX-License-Identifier: GPL-3.0-or-later

package quavel.noten.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import quavel.noten.ThemeMode

// Aus dem Blaugrau des Programmsymbols
private val LIGHT = lightColorScheme(
    primary = Color(0xFF2F4858), onPrimary = Color.White,
    primaryContainer = Color(0xFFD3E5F1), onPrimaryContainer = Color(0xFF0B1D28),
    secondary = Color(0xFF50616C), onSecondary = Color.White,
    secondaryContainer = Color(0xFFDCE6ED), onSecondaryContainer = Color(0xFF14222B),
    tertiary = Color(0xFF7A5B16), tertiaryContainer = Color(0xFFF7E5BB), onTertiaryContainer = Color(0xFF2B1F00),
    background = Color(0xFFF7F9FB), onBackground = Color(0xFF191C1E),
    surface = Color(0xFFF7F9FB), onSurface = Color(0xFF191C1E),
    surfaceVariant = Color(0xFFDFE5EA), onSurfaceVariant = Color(0xFF42494E),
    surfaceContainerLowest = Color.White, surfaceContainerLow = Color(0xFFF1F4F6), surfaceContainer = Color(0xFFEBEFF2),
    surfaceContainerHigh = Color(0xFFE5E9ED), surfaceContainerHighest = Color(0xFFDFE4E8),
    outline = Color(0xFF6F787E), outlineVariant = Color(0xFFC2C9CE),
)
private val DARK = darkColorScheme(
    primary = Color(0xFFA9CBE0), onPrimary = Color(0xFF123240),
    primaryContainer = Color(0xFF2F4858), onPrimaryContainer = Color(0xFFD3E5F1),
    secondary = Color(0xFFB8C9D4), onSecondary = Color(0xFF23323C),
    secondaryContainer = Color(0xFF37474F), onSecondaryContainer = Color(0xFFDCE6ED),
    tertiary = Color(0xFFE6C46C), tertiaryContainer = Color(0xFF4A3A10), onTertiaryContainer = Color(0xFFF7E5BB),
    background = Color(0xFF111416), onBackground = Color(0xFFE1E3E5),
    surface = Color(0xFF111416), onSurface = Color(0xFFE1E3E5),
    surfaceVariant = Color(0xFF3F484D), onSurfaceVariant = Color(0xFFBFC8CD),
    surfaceContainerLowest = Color(0xFF0C0F11), surfaceContainerLow = Color(0xFF191C1F), surfaceContainer = Color(0xFF1D2124),
    surfaceContainerHigh = Color(0xFF272B2E), surfaceContainerHighest = Color(0xFF323639),
    outline = Color(0xFF899297), outlineVariant = Color(0xFF3F484D),
)

@Composable
fun isDark(mode: ThemeMode) = mode == ThemeMode.DARK || mode == ThemeMode.AUTO && isSystemInDarkTheme()

@Composable
fun NotenTheme(dark: Boolean, content: @Composable () -> Unit) = MaterialTheme(colorScheme = if (dark) DARK else LIGHT, content = content)

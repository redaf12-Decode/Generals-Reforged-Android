/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2025 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

package com.ports.zerohourreforged.ui.theme

/**
 * The brand palette, as ARGB values.
 *
 * <p>Deliberately plain [Long]s rather than Compose [androidx.compose.ui.graphics.Color]s: this is
 * the single source of truth for every colour the application draws, and keeping it free of Compose
 * types lets `WcagContrastTest` assert the contrast of the exact values that ship, on the host JVM,
 * with no Android or Compose class loading involved.
 *
 * <p>Two coherent schemes, not one palette used twice. A tone that clears the 4.5:1 text minimum
 * against a near-black surface cannot clear it against a near-white one, so every role that carries
 * text is tuned per scheme. `WcagContrastTest` pins the ratios.
 *
 * <p>The identity: deep graphite for the dark scheme, warm grey paper for the light one, a muted
 * military green as the secondary accent, warm metallic gold as the primary, and a warm off-white
 * (or near-black) for text. Gold is used for headings and the primary action, green for supporting
 * structure, never the reverse.
 */
internal object BrandPalette {

    // ---- Dark scheme: deep graphite, gold accent -------------------------------------------
    const val DarkBackground = 0xFF101215L
    const val DarkOnBackground = 0xFFEDEAE2L
    const val DarkSurface = 0xFF16181CL
    const val DarkOnSurface = 0xFFEDEAE2L
    const val DarkSurfaceDim = 0xFF101215L
    const val DarkSurfaceBright = 0xFF33383EL
    const val DarkSurfaceContainerLowest = 0xFF0B0D10L
    const val DarkSurfaceContainerLow = 0xFF1C1F24L
    const val DarkSurfaceContainer = 0xFF212429L
    const val DarkSurfaceContainerHigh = 0xFF272B31L
    const val DarkSurfaceContainerHighest = 0xFF2E3238L
    const val DarkSurfaceVariant = 0xFF31353BL
    const val DarkOnSurfaceVariant = 0xFFC6C0B1L
    const val DarkOutline = 0xFF8F8C81L
    const val DarkOutlineVariant = 0xFF3F454CL

    const val DarkPrimary = 0xFFE8C87CL
    const val DarkOnPrimary = 0xFF241B05L
    const val DarkPrimaryContainer = 0xFF4F3E14L
    const val DarkOnPrimaryContainer = 0xFFF6E4BAL
    const val DarkInversePrimary = 0xFF6E5210L
    const val DarkSecondary = 0xFFB5C6A4L
    const val DarkOnSecondary = 0xFF1E2A15L
    const val DarkSecondaryContainer = 0xFF36432CL
    const val DarkOnSecondaryContainer = 0xFFD7E2CBL
    const val DarkTertiary = 0xFFD6C7A7L
    const val DarkOnTertiary = 0xFF2A2312L
    const val DarkTertiaryContainer = 0xFF463D29L
    const val DarkOnTertiaryContainer = 0xFFEEE3CAL

    const val DarkError = 0xFFF0A18DL
    const val DarkOnError = 0xFF3C0F06L
    const val DarkErrorContainer = 0xFF5E2418L
    const val DarkOnErrorContainer = 0xFFFFDAD1L
    const val DarkInverseSurface = 0xFFEDEAE2L
    const val DarkInverseOnSurface = 0xFF23262BL

    // ---- Light scheme: warm paper, deep gold accent ----------------------------------------
    const val LightBackground = 0xFFF4F1E9L
    const val LightOnBackground = 0xFF191C1FL
    const val LightSurface = 0xFFFBF9F4L
    const val LightOnSurface = 0xFF191C1FL
    const val LightSurfaceDim = 0xFFDCD8CDL
    const val LightSurfaceBright = 0xFFFBF9F4L
    const val LightSurfaceContainerLowest = 0xFFFFFFFFL
    const val LightSurfaceContainerLow = 0xFFF7F4ECL
    const val LightSurfaceContainer = 0xFFF1EEE5L
    const val LightSurfaceContainerHigh = 0xFFEBE8DEL
    const val LightSurfaceContainerHighest = 0xFFE4E1D6L
    const val LightSurfaceVariant = 0xFFE2DDD0L
    const val LightOnSurfaceVariant = 0xFF494A41L
    const val LightOutline = 0xFF6E6C62L
    const val LightOutlineVariant = 0xFFC7C2B4L

    const val LightPrimary = 0xFF6E5210L
    const val LightOnPrimary = 0xFFFFFFFFL
    const val LightPrimaryContainer = 0xFFF2E0B2L
    const val LightOnPrimaryContainer = 0xFF2A2110L
    const val LightInversePrimary = 0xFFE8C87CL
    const val LightSecondary = 0xFF41552FL
    const val LightOnSecondary = 0xFFFFFFFFL
    const val LightSecondaryContainer = 0xFFD9E5C9L
    const val LightOnSecondaryContainer = 0xFF1D2A13L
    const val LightTertiary = 0xFF5A4A2AL
    const val LightOnTertiary = 0xFFFFFFFFL
    const val LightTertiaryContainer = 0xFFEDE2C9L
    const val LightOnTertiaryContainer = 0xFF2A2312L

    const val LightError = 0xFFA0361FL
    const val LightOnError = 0xFFFFFFFFL
    const val LightErrorContainer = 0xFFFBDDD5L
    const val LightOnErrorContainer = 0xFF3C0F06L
    const val LightInverseSurface = 0xFF2E3238L
    const val LightInverseOnSurface = 0xFFF3F0E7L

    // ---- Semantic status tones, dark scheme ------------------------------------------------
    const val DarkSuccess = 0xFFA9D98DL
    const val DarkSuccessContainer = 0xFF2A3D20L
    const val DarkOnSuccessContainer = 0xFFCFE9BAL
    const val DarkWarning = 0xFFEDC77EL
    const val DarkWarningContainer = 0xFF4B3B13L
    const val DarkOnWarningContainer = 0xFFF8E5B8L
    const val DarkDanger = 0xFFF2A48FL
    const val DarkDangerContainer = 0xFF4C2017L
    const val DarkOnDangerContainer = 0xFFFFD9CFL
    const val DarkInfo = 0xFFA8C6DEL
    const val DarkInfoContainer = 0xFF22333FL
    const val DarkOnInfoContainer = 0xFFD2E4F1L
    const val DarkNeutral = 0xFFC3BDAEL
    const val DarkNeutralContainer = 0xFF2E3238L
    const val DarkOnNeutralContainer = 0xFFE5E1D7L

    // ---- Semantic status tones, light scheme -----------------------------------------------
    const val LightSuccess = 0xFF35651FL
    const val LightSuccessContainer = 0xFFDDEBCEL
    const val LightOnSuccessContainer = 0xFF1B3A10L
    const val LightWarning = 0xFF7A5410L
    const val LightWarningContainer = 0xFFF7E6BFL
    const val LightOnWarningContainer = 0xFF3A2A05L
    const val LightDanger = 0xFF9C2F1CL
    const val LightDangerContainer = 0xFFFBDDD5L
    const val LightOnDangerContainer = 0xFF3C0F06L
    const val LightInfo = 0xFF28546FL
    const val LightInfoContainer = 0xFFD8E7F2L
    const val LightOnInfoContainer = 0xFF0F2836L
    const val LightNeutral = 0xFF5A574CL
    const val LightNeutralContainer = 0xFFE2DDD0L
    const val LightOnNeutralContainer = 0xFF2E2C25L

    // ---- Battle footage: the reference launcher's blue-line menu over the game's battle footage ----
    // Ground, Frame, Edge, EdgeLit and Muted are the reference launcher's own values
    // (GeneralsMD/Android .../Look.java), so the port keeps the look it copies. The roles the
    // reference does not name are tuned here and pinned by WcagContrastTest: Outline is the
    // reference Edge lifted to clear 3:1 on the surface, and the containers are the washes its
    // keys draw at full opacity.
    const val BattleGround = 0xFF06080EL
    const val BattleOnGround = 0xFFE8ECF5L
    const val BattleSurface = 0xFF0A0E1AL
    const val BattleOnSurface = 0xFFE8ECF5L
    const val BattleSurfaceDim = 0xFF06080EL
    const val BattleSurfaceBright = 0xFF1B2337L
    const val BattleSurfaceContainerLowest = 0xFF06080EL
    const val BattleSurfaceContainerLow = 0xFF0D1220L
    const val BattleSurfaceContainer = 0xFF111726L
    const val BattleSurfaceContainerHigh = 0xFF161D2EL
    const val BattleSurfaceContainerHighest = 0xFF1B2337L
    const val BattleSurfaceVariant = 0xFF141B2CL
    const val BattleOnSurfaceVariant = 0xFFA4AABEL
    const val BattleOutline = 0xFF4C5BFFL
    const val BattleOutlineVariant = 0xFF2F37A8L

    const val BattlePrimary = 0xFF00E3FFL
    const val BattleOnPrimary = 0xFF06080EL
    const val BattlePrimaryContainer = 0xFF0E3A48L
    const val BattleOnPrimaryContainer = 0xFFBFF4FFL
    const val BattleInversePrimary = 0xFF00677AL
    const val BattleSecondary = 0xFF8FD3FFL
    const val BattleOnSecondary = 0xFF04121FL
    const val BattleSecondaryContainer = 0xFF103A57L
    const val BattleOnSecondaryContainer = 0xFFC6EBFFL
    const val BattleTertiary = 0xFFD6DAE4L
    const val BattleOnTertiary = 0xFF0E1220L
    const val BattleTertiaryContainer = 0xFF232A3BL
    const val BattleOnTertiaryContainer = 0xFFE4E8F2L

    const val BattleError = 0xFFFF9E8EL
    const val BattleOnError = 0xFF3C0F06L
    const val BattleErrorContainer = 0xFF4C1D17L
    const val BattleOnErrorContainer = 0xFFFFD9D2L
    const val BattleInverseSurface = 0xFFE8ECF5L
    const val BattleInverseOnSurface = 0xFF0A0E1AL

    const val BattleSuccess = 0xFFBAFF0CL
    const val BattleSuccessContainer = 0xFF23330AL
    const val BattleOnSuccessContainer = 0xFFD8FFA6L
    const val BattleWarning = 0xFFFFD166L
    const val BattleWarningContainer = 0xFF3A2B08L
    const val BattleOnWarningContainer = 0xFFFFEBBFL
    const val BattleDanger = 0xFFFF9E8EL
    const val BattleDangerContainer = 0xFF4C1D17L
    const val BattleOnDangerContainer = 0xFFFFD9D2L
    const val BattleInfo = 0xFF7FD9FFL
    const val BattleInfoContainer = 0xFF0D2C3AL
    const val BattleOnInfoContainer = 0xFFC6EBFFL
    const val BattleNeutral = 0xFFA4AABEL
    const val BattleNeutralContainer = 0xFF1B2337L
    const val BattleOnNeutralContainer = 0xFFDCE1ECL

    /** The ruler grid the reference draws on its ground: every fifth line stronger. */
    const val BattleGridLine = 0x102F37A8L
    const val BattleGridLineStrong = 0x222F37A8L

    /** The reference's frame and its lit corner stroke, drawn over the footage in both modes. */
    const val BattleFrame = 0xFF2F37A8L
    const val BattleEdgeLit = 0xFF00E3FFL

    /**
     * The same footage, in the light mode.
     *
     * <p>The reference launcher only ever draws its menu dark, so there is nothing to copy here:
     * these are the roles a light ground over the footage needs, tuned so the blue frame and the
     * grid still read on a pale surface and every text pair clears 4.5:1. The accents stay in the
     * reference's blue family - a dark cyan primary, a deep blue secondary - because a lit cyan is
     * unreadable on a light ground.
     */
    const val BattleLightGround = 0xFFF1F4FAL
    const val BattleLightOnGround = 0xFF0A0F1EL
    const val BattleLightSurface = 0xFFF7F9FDL
    const val BattleLightOnSurface = 0xFF0A0F1EL
    const val BattleLightSurfaceDim = 0xFFE8EDF7L
    const val BattleLightSurfaceBright = 0xFFFFFFFFL
    const val BattleLightSurfaceContainerLowest = 0xFFFFFFFFL
    const val BattleLightSurfaceContainerLow = 0xFFEFF3FAL
    const val BattleLightSurfaceContainer = 0xFFE9EEF7L
    const val BattleLightSurfaceContainerHigh = 0xFFE1E7F2L
    const val BattleLightSurfaceContainerHighest = 0xFFD9E0EEL
    const val BattleLightSurfaceVariant = 0xFFE2E8F4L
    const val BattleLightOnSurfaceVariant = 0xFF3F4A60L
    const val BattleLightOutline = 0xFF2F3F86L
    const val BattleLightOutlineVariant = 0xFFB6C0D8L

    const val BattleLightPrimary = 0xFF005F72L
    const val BattleLightOnPrimary = 0xFFFFFFFFL
    const val BattleLightPrimaryContainer = 0xFFBFF4FFL
    const val BattleLightOnPrimaryContainer = 0xFF00323CL
    const val BattleLightInversePrimary = 0xFF00E3FFL
    const val BattleLightSecondary = 0xFF2C4FBFL
    const val BattleLightOnSecondary = 0xFFFFFFFFL
    const val BattleLightSecondaryContainer = 0xFFDCE4FFL
    const val BattleLightOnSecondaryContainer = 0xFF0A2A6BL
    const val BattleLightTertiary = 0xFF3A4356L
    const val BattleLightOnTertiary = 0xFFFFFFFFL
    const val BattleLightTertiaryContainer = 0xFFDDE3EFL
    const val BattleLightOnTertiaryContainer = 0xFF202836L

    const val BattleLightError = 0xFFA61A12L
    const val BattleLightOnError = 0xFFFFFFFFL
    const val BattleLightErrorContainer = 0xFFFFDAD6L
    const val BattleLightOnErrorContainer = 0xFF410E0BL
    const val BattleLightInverseSurface = 0xFF0A0E1AL
    const val BattleLightInverseOnSurface = 0xFFE8ECF5L

    const val BattleLightSuccess = 0xFF2F6B00L
    const val BattleLightSuccessContainer = 0xFFE2F4C9L
    const val BattleLightOnSuccessContainer = 0xFF16330AL
    const val BattleLightWarning = 0xFF7A4B00L
    const val BattleLightWarningContainer = 0xFFFFE9BFL
    const val BattleLightOnWarningContainer = 0xFF3A2400L
    const val BattleLightDanger = 0xFFA61A12L
    const val BattleLightDangerContainer = 0xFFFFDAD6L
    const val BattleLightOnDangerContainer = 0xFF410E0BL
    const val BattleLightInfo = 0xFF005F86L
    const val BattleLightInfoContainer = 0xFFC9E9FAL
    const val BattleLightOnInfoContainer = 0xFF003049L
    const val BattleLightNeutral = 0xFF3F4A60L
    const val BattleLightNeutralContainer = 0xFFE1E7F2L
    const val BattleLightOnNeutralContainer = 0xFF1A2233L
}

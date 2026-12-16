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

package com.ports.zerohourreforged

import com.ports.zerohourreforged.ui.components.KEY_FILL_ALPHA
import com.ports.zerohourreforged.ui.components.PANEL_FILL_ALPHA
import com.ports.zerohourreforged.ui.components.SURFACE_ALPHA_OVER_FOOTAGE
import com.ports.zerohourreforged.ui.theme.BrandContrast
import com.ports.zerohourreforged.ui.theme.BrandPalette
import com.ports.zerohourreforged.ui.theme.CONTENT_ALPHA
import com.ports.zerohourreforged.ui.theme.LIGHT_SCRIM_TOP
import com.ports.zerohourreforged.ui.theme.SCRIM_TOP
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Asserts the shipped palette against WCAG 2.1, on the host JVM.
 *
 * <p>The design system's claim is that every text pair clears 4.5:1 and every boundary clears 3:1 in
 * both schemes. A claim in a comment decays; this test does not. It reads the same
 * [BrandPalette] constants and the same [BrandContrast] maths the theme uses at runtime, so a
 * colour edited in the palette fails here rather than shipping unreadable.
 *
 * <p>Pairs are listed by role rather than by literal hex, so a failure names the pair that broke.
 */
class WcagContrastTest {

    private fun assertTextPair(name: String, foreground: Long, background: Long) {
        val ratio = BrandContrast.contrastRatio(foreground, background)
        assertTrue(
            "$name is %.2f:1, below the 4.5:1 text minimum".format(ratio),
            ratio >= BrandContrast.MIN_TEXT_CONTRAST,
        )
    }

    private fun assertBoundaryPair(name: String, foreground: Long, background: Long) {
        val ratio = BrandContrast.contrastRatio(foreground, background)
        assertTrue(
            "$name is %.2f:1, below the 3:1 non-text minimum".format(ratio),
            ratio >= BrandContrast.MIN_NON_TEXT_CONTRAST,
        )
    }

    @Test
    fun darkSchemeTextClearsWcagAa() {
        assertTextPair("onBackground/background", BrandPalette.DarkOnBackground, BrandPalette.DarkBackground)
        assertTextPair("onSurface/surface", BrandPalette.DarkOnSurface, BrandPalette.DarkSurface)
        assertTextPair(
            "onSurfaceVariant/surfaceVariant",
            BrandPalette.DarkOnSurfaceVariant,
            BrandPalette.DarkSurfaceVariant,
        )
        assertTextPair("primary/background", BrandPalette.DarkPrimary, BrandPalette.DarkBackground)
        assertTextPair("primary/surface", BrandPalette.DarkPrimary, BrandPalette.DarkSurface)
        assertTextPair("onPrimary/primary", BrandPalette.DarkOnPrimary, BrandPalette.DarkPrimary)
        assertTextPair(
            "onPrimaryContainer/primaryContainer",
            BrandPalette.DarkOnPrimaryContainer,
            BrandPalette.DarkPrimaryContainer,
        )
        assertTextPair("onSecondary/secondary", BrandPalette.DarkOnSecondary, BrandPalette.DarkSecondary)
        assertTextPair("error/surface", BrandPalette.DarkError, BrandPalette.DarkSurface)
        assertTextPair("onError/error", BrandPalette.DarkOnError, BrandPalette.DarkError)
    }

    @Test
    fun lightSchemeTextClearsWcagAa() {
        assertTextPair(
            "onBackground/background",
            BrandPalette.LightOnBackground,
            BrandPalette.LightBackground,
        )
        assertTextPair("onSurface/surface", BrandPalette.LightOnSurface, BrandPalette.LightSurface)
        assertTextPair(
            "onSurfaceVariant/surfaceVariant",
            BrandPalette.LightOnSurfaceVariant,
            BrandPalette.LightSurfaceVariant,
        )
        assertTextPair("primary/background", BrandPalette.LightPrimary, BrandPalette.LightBackground)
        assertTextPair("primary/surface", BrandPalette.LightPrimary, BrandPalette.LightSurface)
        assertTextPair("onPrimary/primary", BrandPalette.LightOnPrimary, BrandPalette.LightPrimary)
        assertTextPair(
            "onPrimaryContainer/primaryContainer",
            BrandPalette.LightOnPrimaryContainer,
            BrandPalette.LightPrimaryContainer,
        )
        assertTextPair(
            "onSecondary/secondary",
            BrandPalette.LightOnSecondary,
            BrandPalette.LightSecondary,
        )
        assertTextPair("error/surface", BrandPalette.LightError, BrandPalette.LightSurface)
        assertTextPair("onError/error", BrandPalette.LightOnError, BrandPalette.LightError)
    }

    /**
     * The bottom bar's two states, on the surface the bar itself is painted with.
     *
     * <p>An active label is `primary`, an inactive one `onSurfaceVariant`, and both are drawn on
     * `surfaceContainerLow`, not on `surface`: the scheme tests pin those roles against `surface`,
     * so a palette edit that darkened only the container ramp would otherwise ship an unreadable
     * label under a passing test.
     */
    @Test
    fun navigationBarLabelsClearWcagAaInBothSchemes() {
        assertTextPair(
            "nav active/dark",
            BrandPalette.DarkPrimary,
            BrandPalette.DarkSurfaceContainerLow,
        )
        assertTextPair(
            "nav inactive/dark",
            BrandPalette.DarkOnSurfaceVariant,
            BrandPalette.DarkSurfaceContainerLow,
        )
        assertTextPair(
            "nav active/light",
            BrandPalette.LightPrimary,
            BrandPalette.LightSurfaceContainerLow,
        )
        assertTextPair(
            "nav inactive/light",
            BrandPalette.LightOnSurfaceVariant,
            BrandPalette.LightSurfaceContainerLow,
        )
    }

    /**
     * The text a status card or chip draws on its own fill.
     *
     * <p>These are the pairs the components rely on: [com.ports.zerohourreforged.ui.components.StatusCard]
     * draws `onContainer` on `container`, so a tone whose pair failed would be unreadable inside a
     * card even though the scheme's own roles were fine.
     */
    @Test
    fun darkStatusTonesAreReadableOnTheirContainers() {
        assertTextPair(
            "success",
            BrandPalette.DarkOnSuccessContainer,
            BrandPalette.DarkSuccessContainer,
        )
        assertTextPair(
            "warning",
            BrandPalette.DarkOnWarningContainer,
            BrandPalette.DarkWarningContainer,
        )
        assertTextPair(
            "danger",
            BrandPalette.DarkOnDangerContainer,
            BrandPalette.DarkDangerContainer,
        )
        assertTextPair("info", BrandPalette.DarkOnInfoContainer, BrandPalette.DarkInfoContainer)
        assertTextPair(
            "neutral",
            BrandPalette.DarkOnNeutralContainer,
            BrandPalette.DarkNeutralContainer,
        )
    }

    @Test
    fun lightStatusTonesAreReadableOnTheirContainers() {
        assertTextPair(
            "success",
            BrandPalette.LightOnSuccessContainer,
            BrandPalette.LightSuccessContainer,
        )
        assertTextPair(
            "warning",
            BrandPalette.LightOnWarningContainer,
            BrandPalette.LightWarningContainer,
        )
        assertTextPair(
            "danger",
            BrandPalette.LightOnDangerContainer,
            BrandPalette.LightDangerContainer,
        )
        assertTextPair("info", BrandPalette.LightOnInfoContainer, BrandPalette.LightInfoContainer)
        assertTextPair(
            "neutral",
            BrandPalette.LightOnNeutralContainer,
            BrandPalette.LightNeutralContainer,
        )
    }

    /**
     * The status glyph on the screen background.
     *
     * <p>A status icon is a non-text element, so it needs 3:1, not 4.5:1. It is checked separately
     * because [com.ports.zerohourreforged.ui.components.StatusIcon] tints itself with the
     * tone's `content` colour and can appear outside a card.
     */
    @Test
    fun statusGlyphsClearTheNonTextMinimum() {
        assertBoundaryPair("success/dark", BrandPalette.DarkSuccess, BrandPalette.DarkBackground)
        assertBoundaryPair("warning/dark", BrandPalette.DarkWarning, BrandPalette.DarkBackground)
        assertBoundaryPair("danger/dark", BrandPalette.DarkDanger, BrandPalette.DarkBackground)
        assertBoundaryPair("info/dark", BrandPalette.DarkInfo, BrandPalette.DarkBackground)
        assertBoundaryPair("neutral/dark", BrandPalette.DarkNeutral, BrandPalette.DarkBackground)

        assertBoundaryPair("success/light", BrandPalette.LightSuccess, BrandPalette.LightBackground)
        assertBoundaryPair("warning/light", BrandPalette.LightWarning, BrandPalette.LightBackground)
        assertBoundaryPair("danger/light", BrandPalette.LightDanger, BrandPalette.LightBackground)
        assertBoundaryPair("info/light", BrandPalette.LightInfo, BrandPalette.LightBackground)
        assertBoundaryPair("neutral/light", BrandPalette.LightNeutral, BrandPalette.LightBackground)
    }

    /**
     * The glyph inside a status card, drawn on the card's own fill.
     *
     * <p>This is the composition the components actually produce: [StatusCard] paints `container`
     * and tints the glyph with `content`, so that pair - not the glyph against the screen
     * background - is what a player sees.
     */
    @Test
    fun statusGlyphsAreVisibleOnTheirContainers() {
        assertBoundaryPair("success/dark", BrandPalette.DarkSuccess, BrandPalette.DarkSuccessContainer)
        assertBoundaryPair("warning/dark", BrandPalette.DarkWarning, BrandPalette.DarkWarningContainer)
        assertBoundaryPair("danger/dark", BrandPalette.DarkDanger, BrandPalette.DarkDangerContainer)
        assertBoundaryPair("info/dark", BrandPalette.DarkInfo, BrandPalette.DarkInfoContainer)
        assertBoundaryPair("neutral/dark", BrandPalette.DarkNeutral, BrandPalette.DarkNeutralContainer)

        assertBoundaryPair("success/light", BrandPalette.LightSuccess, BrandPalette.LightSuccessContainer)
        assertBoundaryPair("warning/light", BrandPalette.LightWarning, BrandPalette.LightWarningContainer)
        assertBoundaryPair("danger/light", BrandPalette.LightDanger, BrandPalette.LightDangerContainer)
        assertBoundaryPair("info/light", BrandPalette.LightInfo, BrandPalette.LightInfoContainer)
        assertBoundaryPair("neutral/light", BrandPalette.LightNeutral, BrandPalette.LightNeutralContainer)
    }

    /**
     * The pairs the components compose, as opposed to the scheme's own role pairs.
     *
     * <p>A component draws a role on a surface the scheme defines separately - the section heading is
     * `primary` on `surfaceContainerLow`, an error dialog's title is `error` on
     * `surfaceContainerHigh` - and those combinations are what a player actually reads. The role
     * pairs above cannot catch a bad one, because each half is individually correct.
     */
    @Test
    fun componentCompositionsClearWcagAa() {
        assertTextPair("heading/dark", BrandPalette.DarkPrimary, BrandPalette.DarkSurfaceContainerLow)
        assertTextPair("heading/light", BrandPalette.LightPrimary, BrandPalette.LightSurfaceContainerLow)
        assertTextPair("appbar/dark", BrandPalette.DarkPrimary, BrandPalette.DarkSurface)
        assertTextPair("appbar/light", BrandPalette.LightPrimary, BrandPalette.LightSurface)

        assertTextPair("body/dark", BrandPalette.DarkOnSurfaceVariant, BrandPalette.DarkBackground)
        assertTextPair("body/light", BrandPalette.LightOnSurfaceVariant, BrandPalette.LightBackground)
        assertTextPair(
            "detail/dark",
            BrandPalette.DarkOnSurfaceVariant,
            BrandPalette.DarkSurfaceContainerLowest,
        )
        assertTextPair(
            "detail/light",
            BrandPalette.LightOnSurfaceVariant,
            BrandPalette.LightSurfaceContainerLowest,
        )

        // The error dialog is the one surface a failure is read on, so both its lines are checked.
        assertTextPair("dialogTitle/dark", BrandPalette.DarkError, BrandPalette.DarkSurfaceContainerHigh)
        assertTextPair(
            "dialogTitle/light",
            BrandPalette.LightError,
            BrandPalette.LightSurfaceContainerHigh,
        )
        assertTextPair(
            "dialogBody/dark",
            BrandPalette.DarkOnSurfaceVariant,
            BrandPalette.DarkSurfaceContainerHigh,
        )
        assertTextPair(
            "dialogBody/light",
            BrandPalette.LightOnSurfaceVariant,
            BrandPalette.LightSurfaceContainerHigh,
        )

        // The launcher's identity header: the title sits on the page background, not on a surface.
        assertTextPair("header/dark", BrandPalette.DarkOnBackground, BrandPalette.DarkBackground)
        assertTextPair("header/light", BrandPalette.LightOnBackground, BrandPalette.LightBackground)
        // Its subtitle is the quiet caption beneath the title.
        assertTextPair("subtitle/dark", BrandPalette.DarkOnSurfaceVariant, BrandPalette.DarkBackground)
        assertTextPair("subtitle/light", BrandPalette.LightOnSurfaceVariant, BrandPalette.LightBackground)

        // The confirmation dialog: its title is a statement (onSurface), and the confirming button
        // carries the destructive tint (error) on the same container.
        assertTextPair("confirmTitle/dark", BrandPalette.DarkOnSurface, BrandPalette.DarkSurfaceContainerHigh)
        assertTextPair("confirmTitle/light", BrandPalette.LightOnSurface, BrandPalette.LightSurfaceContainerHigh)
        assertTextPair("confirmAction/dark", BrandPalette.DarkError, BrandPalette.DarkSurfaceContainerHigh)
        assertTextPair("confirmAction/light", BrandPalette.LightError, BrandPalette.LightSurfaceContainerHigh)
    }

    /**
     * The divider that separates the installation rows from the copy note must be visible.
     *
     * <p>It uses `outline`, not `outlineVariant`: `outlineVariant` is Material 3's *decorative*
     * hairline and measures about 1.7:1 here, which is too faint for the one line that tells the
     * player the note below is a different kind of statement. A divider is not text, so it is held to
     * the 3:1 non-text minimum - the same rule as an outline.
     */
    @Test
    fun installationDividerIsVisible() {
        assertBoundaryPair(
            "divider/dark",
            BrandPalette.DarkOutline,
            BrandPalette.DarkSurfaceContainerLow,
        )
        assertBoundaryPair(
            "divider/light",
            BrandPalette.LightOutline,
            BrandPalette.LightSurfaceContainerLow,
        )
    }

    /**
     * The compatibility summary card's outline must be visible on the surface it sits on.
     *
     * <p>It uses `outline` rather than `outlineVariant` for the same reason the installation
     * divider does: this is the border of the verdict itself, the one element a player looks for,
     * and a decorative 1.7:1 hairline would not separate it from the page.
     */
    @Test
    fun compatibilitySummaryOutlineIsVisible() {
        assertBoundaryPair(
            "summaryOutline/dark",
            BrandPalette.DarkOutline,
            BrandPalette.DarkSurfaceContainerLowest,
        )
        assertBoundaryPair(
            "summaryOutline/light",
            BrandPalette.LightOutline,
            BrandPalette.LightSurfaceContainerLowest,
        )
    }

    /** Outlines and dividers must be visible against the surfaces they separate. */
    @Test
    fun outlinesClearTheNonTextMinimum() {
        assertBoundaryPair("outline/background/dark", BrandPalette.DarkOutline, BrandPalette.DarkBackground)
        assertBoundaryPair("outline/surface/dark", BrandPalette.DarkOutline, BrandPalette.DarkSurface)
        assertBoundaryPair("outline/background/light", BrandPalette.LightOutline, BrandPalette.LightBackground)
        assertBoundaryPair("outline/surface/light", BrandPalette.LightOutline, BrandPalette.LightSurface)
    }

    /** Contrast is symmetric: the ratio cannot depend on argument order. */
    @Test
    fun contrastRatioIsSymmetricAndBounded() {
        val a = BrandPalette.DarkOnSurface
        val b = BrandPalette.DarkSurface
        assertTrue(BrandContrast.contrastRatio(a, b) == BrandContrast.contrastRatio(b, a))
        assertTrue(BrandContrast.contrastRatio(a, a) == 1.0)
        assertTrue(BrandContrast.contrastRatio(0xFFFFFFFFL, 0xFF000000L) > 20.0)
    }

    /** A light surface must actually be lighter than a dark one, or the two schemes are swapped. */
    @Test
    fun schemesAreOrderedByLuminance() {
        assertTrue(
            BrandContrast.relativeLuminance(BrandPalette.LightSurface) >
                BrandContrast.relativeLuminance(BrandPalette.DarkSurface),
        )
    }

    /**
     * The battle finish's text, on the ground it draws on.
     *
     * <p>The same role pairs as the two brand schemes, against the reference launcher's own ground
     * and surface. The footage sits behind the ground, so the pairs that carry text are pinned
     * against the ground rather than against a photograph: [theBackdropWashKeepsTextReadableOverABrightFrame]
     * is what proves the photograph cannot spoil them.
     */
    @Test
    fun battleSchemeTextClearsWcagAa() {
        assertTextPair("onBackground/background", BrandPalette.BattleOnGround, BrandPalette.BattleGround)
        assertTextPair("onSurface/surface", BrandPalette.BattleOnSurface, BrandPalette.BattleSurface)
        assertTextPair(
            "onSurfaceVariant/surfaceVariant",
            BrandPalette.BattleOnSurfaceVariant,
            BrandPalette.BattleSurfaceVariant,
        )
        assertTextPair("primary/background", BrandPalette.BattlePrimary, BrandPalette.BattleGround)
        assertTextPair("primary/surface", BrandPalette.BattlePrimary, BrandPalette.BattleSurface)
        assertTextPair("onPrimary/primary", BrandPalette.BattleOnPrimary, BrandPalette.BattlePrimary)
        assertTextPair(
            "onPrimaryContainer/primaryContainer",
            BrandPalette.BattleOnPrimaryContainer,
            BrandPalette.BattlePrimaryContainer,
        )
        assertTextPair("onSecondary/secondary", BrandPalette.BattleOnSecondary, BrandPalette.BattleSecondary)
        assertTextPair(
            "onSecondaryContainer/secondaryContainer",
            BrandPalette.BattleOnSecondaryContainer,
            BrandPalette.BattleSecondaryContainer,
        )
        assertTextPair("error/surface", BrandPalette.BattleError, BrandPalette.BattleSurface)
        assertTextPair("onError/error", BrandPalette.BattleOnError, BrandPalette.BattleError)

        // The components' compositions, as for the brand schemes: a heading on a card, the app bar's
        // title, the quiet body and subtitle, and the two dialogs.
        assertTextPair("heading", BrandPalette.BattlePrimary, BrandPalette.BattleSurfaceContainerLow)
        assertTextPair("appbar", BrandPalette.BattlePrimary, BrandPalette.BattleSurface)
        assertTextPair("body", BrandPalette.BattleOnSurfaceVariant, BrandPalette.BattleGround)
        assertTextPair("detail", BrandPalette.BattleOnSurfaceVariant, BrandPalette.BattleSurfaceContainerLowest)
        assertTextPair("header", BrandPalette.BattleOnGround, BrandPalette.BattleGround)
        assertTextPair("subtitle", BrandPalette.BattleOnSurfaceVariant, BrandPalette.BattleGround)
        assertTextPair(
            "dialogTitle",
            BrandPalette.BattleError,
            BrandPalette.BattleSurfaceContainerHigh,
        )
        assertTextPair(
            "dialogBody",
            BrandPalette.BattleOnSurfaceVariant,
            BrandPalette.BattleSurfaceContainerHigh,
        )
        assertTextPair(
            "confirmTitle",
            BrandPalette.BattleOnSurface,
            BrandPalette.BattleSurfaceContainerHigh,
        )
        assertTextPair(
            "confirmAction",
            BrandPalette.BattleError,
            BrandPalette.BattleSurfaceContainerHigh,
        )
    }

    /** The battle finish's navigation bar, in both of its states. */
    @Test
    fun battleNavigationLabelsClearWcagAa() {
        assertTextPair(
            "nav active",
            BrandPalette.BattlePrimary,
            BrandPalette.BattleSurfaceContainerLow,
        )
        assertTextPair(
            "nav inactive",
            BrandPalette.BattleOnSurfaceVariant,
            BrandPalette.BattleSurfaceContainerLow,
        )
    }

    /** The battle finish's status tones on their containers, and their glyphs on the ground. */
    @Test
    fun battleStatusTonesAreReadable() {
        assertTextPair(
            "success",
            BrandPalette.BattleOnSuccessContainer,
            BrandPalette.BattleSuccessContainer,
        )
        assertTextPair(
            "warning",
            BrandPalette.BattleOnWarningContainer,
            BrandPalette.BattleWarningContainer,
        )
        assertTextPair(
            "danger",
            BrandPalette.BattleOnDangerContainer,
            BrandPalette.BattleDangerContainer,
        )
        assertTextPair("info", BrandPalette.BattleOnInfoContainer, BrandPalette.BattleInfoContainer)
        assertTextPair(
            "neutral",
            BrandPalette.BattleOnNeutralContainer,
            BrandPalette.BattleNeutralContainer,
        )

        assertBoundaryPair("success glyph", BrandPalette.BattleSuccess, BrandPalette.BattleGround)
        assertBoundaryPair("warning glyph", BrandPalette.BattleWarning, BrandPalette.BattleGround)
        assertBoundaryPair("danger glyph", BrandPalette.BattleDanger, BrandPalette.BattleGround)
        assertBoundaryPair("info glyph", BrandPalette.BattleInfo, BrandPalette.BattleGround)
        assertBoundaryPair("neutral glyph", BrandPalette.BattleNeutral, BrandPalette.BattleGround)
    }

    /**
     * The key and the panel keep their labels readable over the footage.
     *
     * <p>Both draw the scheme's surface at a partial alpha over the content's ground, so the pair is
     * the label against that composite rather than against the opaque surface. The brightest frame
     * is the worst case for the dark scheme, as everywhere else here.
     */
    @Test
    fun battleKeysKeepTheirLabelOverTheFootage() {
        val washed = compositeOver(0xFF000000L, SCRIM_TOP, 0xFFFFFFFFL)
        val ground = compositeOver(BrandPalette.BattleGround, CONTENT_ALPHA, washed)
        val key = compositeOver(BrandPalette.BattleSurface, KEY_FILL_ALPHA, ground)
        val panel = compositeOver(BrandPalette.BattleSurface, PANEL_FILL_ALPHA, ground)
        assertTextPair("key label/footage", BrandPalette.BattleOnSurface, key)
        assertTextPair("panel label/footage", BrandPalette.BattleOnSurface, panel)
        assertTextPair("key edge/footage", BrandPalette.BattlePrimary, key)
        assertBoundaryPair("key outline/footage", BrandPalette.BattleOutline, key)
    }

    /**
     * A plain card is a pane over the footage too, and its labels still clear the floor.
     *
     * <p>The plain finish used to be an opaque slab; over the battle backdrop it is now the same
     * thin sheet as the reference's panel, so its text is composed against the card's fill over the
     * washed frame - the brightest frame, as everywhere else here.
     */
    @Test
    fun aPlainCardKeepsItsLabelOverTheFootage() {
        val washed = compositeOver(0xFF000000L, SCRIM_TOP, 0xFFFFFFFFL)
        val ground = compositeOver(BrandPalette.BattleGround, CONTENT_ALPHA, washed)
        val card = compositeOver(
            BrandPalette.BattleSurfaceContainerLow,
            SURFACE_ALPHA_OVER_FOOTAGE,
            ground,
        )
        assertTextPair("card label/footage", BrandPalette.BattleOnSurface, card)
        assertTextPair("card variant/footage", BrandPalette.BattleOnSurfaceVariant, card)
        assertTextPair("card primary/footage", BrandPalette.BattlePrimary, card)
        assertTextPair("card error/footage", BrandPalette.BattleError, card)
    }

    /** The battle finish's outlines and dividers, on the surfaces they separate. */
    @Test
    fun battleOutlinesClearTheNonTextMinimum() {
        assertBoundaryPair(
            "outline/background",
            BrandPalette.BattleOutline,
            BrandPalette.BattleGround,
        )
        assertBoundaryPair("outline/surface", BrandPalette.BattleOutline, BrandPalette.BattleSurface)
        assertBoundaryPair(
            "outline/nav",
            BrandPalette.BattleOutline,
            BrandPalette.BattleSurfaceContainerLow,
        )
        assertBoundaryPair(
            "divider",
            BrandPalette.BattleOutline,
            BrandPalette.BattleSurfaceContainerLow,
        )
    }

    /**
     * The footage cannot spoil a text pair, whatever frame is showing.
     *
     * <p>The backdrop is a photograph, so the palette alone cannot promise anything about it. What
     * can be promised is the composition: a black wash at [SCRIM_TOP] over the footage, and the
     * content's own ground at [CONTENT_ALPHA] over that. This takes the brightest frame possible - pure
     * white - and asserts every text role on the result. A darker frame is darker than this one, so
     * the pair only improves.
     */
    @Test
    fun theBackdropWashKeepsTextReadableOverABrightFrame() {
        val washed = compositeOver(0xFF000000L, SCRIM_TOP, 0xFFFFFFFFL)
        val ground = compositeOver(BrandPalette.BattleGround, CONTENT_ALPHA, washed)
        assertTextPair("onGround/footage", BrandPalette.BattleOnGround, ground)
        assertTextPair("onSurface/footage", BrandPalette.BattleOnSurface, ground)
        assertTextPair("onSurfaceVariant/footage", BrandPalette.BattleOnSurfaceVariant, ground)
        assertTextPair("primary/footage", BrandPalette.BattlePrimary, ground)
        assertTextPair("error/footage", BrandPalette.BattleError, ground)
    }

    /**
     * The same role pairs in the light battle scheme, which the footage can be shown in too.
     *
     * <p>A light finish over a photograph is the harder of the two to keep readable, because the
     * ground is close to white and every accent has to be dark enough to sit on it. The pairs are the
     * brand light scheme's, against the footage palette's own roles.
     */
    @Test
    fun battleLightSchemeTextClearsWcagAa() {
        assertTextPair(
            "onBackground/background",
            BrandPalette.BattleLightOnGround,
            BrandPalette.BattleLightGround,
        )
        assertTextPair(
            "onSurface/surface",
            BrandPalette.BattleLightOnSurface,
            BrandPalette.BattleLightSurface,
        )
        assertTextPair(
            "onSurfaceVariant/surfaceVariant",
            BrandPalette.BattleLightOnSurfaceVariant,
            BrandPalette.BattleLightSurfaceVariant,
        )
        assertTextPair(
            "primary/background",
            BrandPalette.BattleLightPrimary,
            BrandPalette.BattleLightGround,
        )
        assertTextPair(
            "primary/surface",
            BrandPalette.BattleLightPrimary,
            BrandPalette.BattleLightSurface,
        )
        assertTextPair(
            "onPrimary/primary",
            BrandPalette.BattleLightOnPrimary,
            BrandPalette.BattleLightPrimary,
        )
        assertTextPair(
            "onPrimaryContainer/primaryContainer",
            BrandPalette.BattleLightOnPrimaryContainer,
            BrandPalette.BattleLightPrimaryContainer,
        )
        assertTextPair(
            "onSecondary/secondary",
            BrandPalette.BattleLightOnSecondary,
            BrandPalette.BattleLightSecondary,
        )
        assertTextPair(
            "onSecondaryContainer/secondaryContainer",
            BrandPalette.BattleLightOnSecondaryContainer,
            BrandPalette.BattleLightSecondaryContainer,
        )
        assertTextPair(
            "onTertiary/tertiary",
            BrandPalette.BattleLightOnTertiary,
            BrandPalette.BattleLightTertiary,
        )
        assertTextPair(
            "error/surface",
            BrandPalette.BattleLightError,
            BrandPalette.BattleLightSurface,
        )
        assertTextPair(
            "onError/error",
            BrandPalette.BattleLightOnError,
            BrandPalette.BattleLightError,
        )

        // The components' compositions, as for the dark battle scheme.
        assertTextPair(
            "heading",
            BrandPalette.BattleLightPrimary,
            BrandPalette.BattleLightSurfaceContainerLow,
        )
        assertTextPair(
            "body",
            BrandPalette.BattleLightOnSurfaceVariant,
            BrandPalette.BattleLightGround,
        )
        assertTextPair(
            "detail",
            BrandPalette.BattleLightOnSurfaceVariant,
            BrandPalette.BattleLightSurfaceContainerLowest,
        )
        assertTextPair(
            "nav active",
            BrandPalette.BattleLightPrimary,
            BrandPalette.BattleLightSurfaceContainerLow,
        )
        assertTextPair(
            "nav inactive",
            BrandPalette.BattleLightOnSurfaceVariant,
            BrandPalette.BattleLightSurfaceContainerLow,
        )
        assertTextPair(
            "dialogTitle",
            BrandPalette.BattleLightError,
            BrandPalette.BattleLightSurfaceContainerHigh,
        )
        assertTextPair(
            "dialogBody",
            BrandPalette.BattleLightOnSurfaceVariant,
            BrandPalette.BattleLightSurfaceContainerHigh,
        )
    }

    /** The light battle scheme's status tones, on their containers and as glyphs on the ground. */
    @Test
    fun battleLightStatusTonesAreReadable() {
        assertTextPair(
            "success",
            BrandPalette.BattleLightOnSuccessContainer,
            BrandPalette.BattleLightSuccessContainer,
        )
        assertTextPair(
            "warning",
            BrandPalette.BattleLightOnWarningContainer,
            BrandPalette.BattleLightWarningContainer,
        )
        assertTextPair(
            "danger",
            BrandPalette.BattleLightOnDangerContainer,
            BrandPalette.BattleLightDangerContainer,
        )
        assertTextPair(
            "info",
            BrandPalette.BattleLightOnInfoContainer,
            BrandPalette.BattleLightInfoContainer,
        )
        assertTextPair(
            "neutral",
            BrandPalette.BattleLightOnNeutralContainer,
            BrandPalette.BattleLightNeutralContainer,
        )

        assertBoundaryPair("success glyph", BrandPalette.BattleLightSuccess, BrandPalette.BattleLightGround)
        assertBoundaryPair("warning glyph", BrandPalette.BattleLightWarning, BrandPalette.BattleLightGround)
        assertBoundaryPair("danger glyph", BrandPalette.BattleLightDanger, BrandPalette.BattleLightGround)
        assertBoundaryPair("info glyph", BrandPalette.BattleLightInfo, BrandPalette.BattleLightGround)
        assertBoundaryPair("neutral glyph", BrandPalette.BattleLightNeutral, BrandPalette.BattleLightGround)
    }

    /** The light battle scheme's outlines, which carry the frame the reference draws. */
    @Test
    fun battleLightOutlinesClearTheNonTextMinimum() {
        assertBoundaryPair(
            "outline/background",
            BrandPalette.BattleLightOutline,
            BrandPalette.BattleLightGround,
        )
        assertBoundaryPair(
            "outline/surface",
            BrandPalette.BattleLightOutline,
            BrandPalette.BattleLightSurface,
        )
        assertBoundaryPair(
            "outline/nav",
            BrandPalette.BattleLightOutline,
            BrandPalette.BattleLightSurfaceContainerLow,
        )
    }

    /**
     * The light wash cannot spoil a text pair either.
     *
     * <p>The mirror of [theBackdropWashKeepsTextReadableOverABrightFrame]: a white wash at
     * [LIGHT_SCRIM_TOP] over the darkest frame possible - pure black - and the light ground at
     * [CONTENT_ALPHA] over that. A brighter frame composites lighter, so the pair only improves.
     */
    @Test
    fun theLightBackdropWashKeepsTextReadableOverADarkFrame() {
        val washed = compositeOver(0xFFFFFFFFL, LIGHT_SCRIM_TOP, 0xFF000000L)
        val ground = compositeOver(BrandPalette.BattleLightGround, CONTENT_ALPHA, washed)
        assertTextPair("onGround/footage", BrandPalette.BattleLightOnGround, ground)
        assertTextPair("onSurface/footage", BrandPalette.BattleLightOnSurface, ground)
        assertTextPair("onSurfaceVariant/footage", BrandPalette.BattleLightOnSurfaceVariant, ground)
        assertTextPair("primary/footage", BrandPalette.BattleLightPrimary, ground)
        assertTextPair("error/footage", BrandPalette.BattleLightError, ground)
    }

    /** [top] drawn at [alpha] over the opaque [bottom], as an opaque 0xFFRRGGBB. */
    private fun compositeOver(top: Long, alpha: Float, bottom: Long): Long {
        val a = alpha.coerceIn(0f, 1f)
        fun channel(shift: Int): Long {
            val above = ((top shr shift) and 0xFF).toFloat()
            val below = ((bottom shr shift) and 0xFF).toFloat()
            return Math.round(above * a + below * (1 - a)).toLong().coerceIn(0L, 255L)
        }
        return (0xFFL shl 24) or (channel(16) shl 16) or (channel(8) shl 8) or channel(0)
    }
}

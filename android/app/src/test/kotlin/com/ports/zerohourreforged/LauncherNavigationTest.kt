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

import android.os.Environment
import androidx.compose.ui.test.getUnclippedBoundsInRoot
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import com.ports.zerohourreforged.ui.navigation.LauncherDestination
import com.ports.zerohourreforged.ui.screens.launcher.resolutionLabel
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File

/**
 * The launcher's navigation, driven rather than inspected.
 *
 * <p>`LauncherStartupTest` proves the screen composes; this proves it behaves. It taps the real
 * bottom bar of the real [SetupActivity], reads the real Compose semantics tree, and asserts what a
 * player would see: the launch action above the folder card, one page per destination, and a help
 * popup that opens and closes. Labels are read from the same string resources the screen reads, so a
 * wording change does not break the test while a removed control does.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class LauncherNavigationTest {

    @get:Rule
    val rule = createAndroidComposeRule<SetupActivity>()

    private fun string(id: Int): String = rule.activity.getString(id)

    @Test
    fun theLaunchActionIsTheFirstThingOnTheHomePage() {
        val play = rule.onNodeWithText(string(R.string.setup_launch))
        play.assertExists()

        // The game folder section is the next thing below it; comparing the two tops is what
        // "Play comes first" means without pinning the exact layout.
        val folder = rule.onNodeWithText(string(R.string.setup_install_title))
        folder.assertExists()
        assertTrue(
            "the launch action must be drawn above the game folder section",
            play.getUnclippedBoundsInRoot().top < folder.getUnclippedBoundsInRoot().top,
        )
    }

    @Test
    fun everyDestinationOpensItsOwnPage() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()
        rule.onNodeWithText(string(R.string.online_account_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_graphics)).performClick()
        rule.onNodeWithText(string(R.string.graphics_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_settings)).performClick()
        rule.onNodeWithText(string(R.string.appearance_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_advanced)).performClick()
        rule.onNodeWithText(string(R.string.compat_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_help)).performClick()
        rule.onNodeWithText(string(R.string.help_about_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_home)).performClick()
        rule.onNodeWithText(string(R.string.setup_install_title)).assertExists()
        rule.onNodeWithText(string(R.string.help_about_title)).assertDoesNotExist()
    }

    @Test
    fun theGraphicsPageIsNotOnTheSettingsPage() {
        rule.onNodeWithText(string(R.string.nav_settings)).performClick()
        rule.onNodeWithText(string(R.string.graphics_title)).assertDoesNotExist()

        rule.onNodeWithText(string(R.string.nav_graphics)).performClick()
        if (GraphicsSettings.bundledBackends().size > 1) {
            // A unified APK carries both renderers: the page offers both and asks the player which
            // one the next launch should use, instead of naming a single capability.
            rule.onNodeWithText(string(R.string.graphics_backend_vulkan)).assertExists()
            rule.onNodeWithText(string(R.string.graphics_backend_gles)).assertExists()
            rule.onNodeWithText(string(R.string.graphics_backend_choose)).assertExists()
        } else {
            // A single-renderer APK: the page shows that renderer and must not offer the other.
            val compiled = GraphicsSettings.compiledBackend()
            val present = if (compiled == GraphicsBackendValue.GLES) {
                R.string.graphics_backend_gles
            } else {
                R.string.graphics_backend_vulkan
            }
            val absent = if (compiled == GraphicsBackendValue.GLES) {
                R.string.graphics_backend_vulkan
            } else {
                R.string.graphics_backend_gles
            }
            rule.onNodeWithText(string(present)).assertExists()
            rule.onNodeWithText(string(absent)).assertDoesNotExist()
            rule.onNodeWithText(
                rule.activity.getString(R.string.graphics_backend_capability, string(present)),
            ).assertExists()
        }
        rule.onNodeWithText(string(R.string.graphics_resolution_title)).assertExists()
    }

    @Test
    fun theGraphicsTestsSitBelowTheRenderResolution() {
        rule.onNodeWithText(string(R.string.nav_graphics)).performClick()

        val resolution = rule.onNodeWithText(string(R.string.graphics_resolution_title))
        val tests = rule.onNodeWithText(string(R.string.graphics_tests_title))
        resolution.assertExists()
        tests.assertExists()
        assertTrue(
            "the graphics tests must be drawn below the render resolution",
            resolution.getUnclippedBoundsInRoot().top < tests.getUnclippedBoundsInRoot().top,
        )
    }

    @Test
    fun theGameFolderSectionExplainsItselfOnlyWhenAsked() {
        val title = string(R.string.help_game_folder_title)
        rule.onNodeWithText(title).assertDoesNotExist()

        // The note a test build adds pushes this section down, so the control is scrolled into
        // view first - which is also what a player does on a short screen.
        rule.onNodeWithContentDescription(string(R.string.help_open)).performScrollTo().performClick()
        rule.onNodeWithText(title).assertExists()

        rule.onNodeWithText(string(R.string.help_close)).performClick()
        rule.onNodeWithText(title).assertDoesNotExist()
    }

    @Test
    fun theSystemRequirementsLeftTheHomePageForAdvancedOptions() {
        // The compatibility entry belongs to Advanced options, not beside the launch action.
        rule.onNodeWithText(string(R.string.advanced_requirements_action)).assertDoesNotExist()

        rule.onNodeWithText(string(R.string.nav_advanced)).performClick()
        rule.onNodeWithText(string(R.string.compat_title)).assertExists()
        rule.onNodeWithText(string(R.string.advanced_requirements_action)).assertExists()
    }

    @Test
    fun theSystemRequirementsAreNoLongerOnTheHelpPage() {
        rule.onNodeWithText(string(R.string.nav_help)).performClick()

        rule.onNodeWithText(string(R.string.help_about_title)).assertExists()
        rule.onNodeWithText(string(R.string.advanced_requirements_action)).assertDoesNotExist()
        rule.onNodeWithText(string(R.string.compat_title)).assertDoesNotExist()
    }

    @Test
    fun theErrorLogsStayOnTheHelpPage() {
        rule.onNodeWithText(string(R.string.nav_help)).performClick()
        rule.onNodeWithText(string(R.string.help_support_title)).assertExists()
        rule.onNodeWithText(string(R.string.setup_view_logs)).performScrollTo().assertExists()
    }

    @Test
    fun theAdvancedOptionsPageExplainsTheRequirements() {
        rule.onNodeWithText(string(R.string.nav_advanced)).performClick()
        rule.onNodeWithText(string(R.string.advanced_requirements_body)).assertExists()
    }

    @Test
    fun everyResolutionIsOfferedByTheDropdownAndTheChoiceIsSaved() {
        rule.onNodeWithText(string(R.string.nav_graphics)).performClick()

        // The closed field names the saved value; scrolling to it and tapping its label opens the
        // ladder. Scrolling first matters: a tap outside the viewport never reaches the field.
        rule.onNodeWithText(string(R.string.graphics_resolution_field))
            .performScrollTo()
            .performClick()
        DisplayResolution.modes().forEach { mode ->
            rule.onNodeWithText(string(resolutionLabel(mode.id))).assertExists()
        }

        // Choosing an entry persists it through the same store the engine reads.
        val chosen = DisplayResolution.modes().first()
        rule.onNodeWithText(string(resolutionLabel(chosen.id))).performClick()
        rule.runOnIdle {
            assertEquals(chosen.key(), GraphicsSettings.resolution(rule.activity))
        }
    }

    @Test
    fun choosingAResolutionAlsoWritesTheEngineOptionsFile() {
        val shared = requireNotNull(Environment.getExternalStorageDirectory()) {
            "the test needs external storage"
        }
        val root = AppStorage.userDataRoot(shared)
        root.mkdirs()
        val options = File(root, GameOptionsFile.FILE_NAME)
        options.writeText("Gamma = 50\nResolution = 800 600\n")
        try {
            rule.onNodeWithText(string(R.string.nav_graphics)).performClick()
            rule.onNodeWithText(string(R.string.graphics_resolution_field))
                .performScrollTo()
                .performClick()
            val chosen = DisplayResolution.modes().first()
            rule.onNodeWithText(string(resolutionLabel(chosen.id))).performClick()
            rule.runOnIdle {
                val text = options.readText()
                assertTrue(
                    "Options.ini must hold the chosen size, was: $text",
                    text.contains("Resolution = ${chosen.width} ${chosen.height}"),
                )
                assertTrue("every other setting must survive", text.contains("Gamma = 50"))
            }
        } finally {
            options.delete()
        }
    }

    @Test
    fun theSavedResolutionIsShownWhenThePageIsOpenedAgain() {
        GraphicsSettings.setResolution(rule.activity, "1280x720")
        rule.activityRule.scenario.recreate()

        rule.onNodeWithText(string(R.string.nav_graphics)).performClick()
        rule.onNodeWithText(string(resolutionLabel("hd"))).assertExists()
        rule.runOnIdle {
            assertEquals("1280x720", GraphicsSettings.resolution(rule.activity))
        }
    }

    /**
     * The bar takes its own room out of the page, on a screen too short to hold the page.
     *
     * <p>The page scrolls, so on a tall screen every control is above the bar whether the bar was
     * accounted for or not. This runs short on purpose: scrolled to the end, the last control sits
     * against the bottom of whatever the page was given. If `Scaffold` stopped padding the content by
     * the bar's height, that edge would be the screen's edge and the control would be drawn behind
     * the bar, where a tap meant for it lands on a destination instead.
     */
    @Test
    @Config(sdk = [34], application = NativeApplication::class, qualifiers = "w411dp-h600dp-xxhdpi")
    fun theBottomBarDoesNotCoverThePage() {
        rule.onNodeWithText(string(R.string.nav_help)).performClick()
        val last = rule.onNodeWithText(string(R.string.setup_view_logs))
        last.performScrollTo()
        val barTop = rule.onNodeWithText(string(R.string.nav_help)).getUnclippedBoundsInRoot().top
        assertTrue(
            "the page must end above the bottom bar, not behind it",
            last.getUnclippedBoundsInRoot().bottom <= barTop,
        )
    }

    /**
     * Advanced options on a 320dp phone: the fifth item has to fit the bar, and the requirements
     * button has to be reachable above it.
     */
    @Test
    @Config(sdk = [34], application = NativeApplication::class, qualifiers = "w320dp-h480dp-mdpi")
    fun theAdvancedOptionsPageFitsASmallScreen() {
        // Five items in 320dp: every label keeps its own slot, left to right, with no overlap.
        val labels = LauncherDestination.entries.map {
            rule.onNodeWithText(string(it.labelRes)).getUnclippedBoundsInRoot()
        }
        labels.zipWithNext().forEach { (left, right) ->
            assertTrue(
                "the bar labels overlap on a small screen: $left and $right",
                left.right <= right.left,
            )
        }

        rule.onNodeWithText(string(R.string.nav_advanced)).performClick()
        val requirements = rule.onNodeWithText(string(R.string.advanced_requirements_action))
        requirements.performScrollTo()
        val barTop = rule.onNodeWithText(string(R.string.nav_advanced)).getUnclippedBoundsInRoot().top
        assertTrue(
            "the requirements button must be reachable above the bottom bar",
            requirements.getUnclippedBoundsInRoot().bottom <= barTop,
        )
    }
}

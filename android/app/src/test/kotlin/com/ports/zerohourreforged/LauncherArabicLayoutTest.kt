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

import android.content.res.Configuration
import androidx.compose.ui.test.getUnclippedBoundsInRoot
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * The launcher in an Arabic, right-to-left locale.
 *
 * <p>Not a translation check - `ArabicResourceParityTest` covers the strings - but a layout check:
 * the same screen has to come up, the labels have to be the Arabic ones, and the reading direction
 * has to reach both the content and the bar. The bar deliberately keeps Home on the left in every
 * locale, matching the reference launcher, which is why the order is asserted rather than assumed.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class, qualifiers = "ar-rSA-ldrtl")
class LauncherArabicLayoutTest {

    @get:Rule
    val rule = createAndroidComposeRule<SetupActivity>()

    private fun string(id: Int): String = rule.activity.getString(id)

    @Test
    fun theLocaleIsArabicAndRightToLeft() {
        val configuration = rule.activity.resources.configuration
        assertEquals("ar", configuration.locales[0].language)
        assertEquals(Configuration.SCREENLAYOUT_LAYOUTDIR_RTL, configuration.screenLayout and Configuration.SCREENLAYOUT_LAYOUTDIR_MASK)
    }

    @Test
    fun everyDestinationIsLabelledInArabicAndOpens() {
        rule.onNodeWithText(string(R.string.setup_launch)).assertExists()

        rule.onNodeWithText(string(R.string.nav_online)).performClick()
        rule.onNodeWithText(string(R.string.online_account_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_graphics)).performClick()
        rule.onNodeWithText(string(R.string.graphics_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_settings)).performClick()
        rule.onNodeWithText(string(R.string.appearance_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_advanced)).performClick()
        rule.onNodeWithText(string(R.string.compat_title)).assertExists()
        rule.onNodeWithText(string(R.string.advanced_requirements_action)).assertExists()

        rule.onNodeWithText(string(R.string.nav_help)).performClick()
        rule.onNodeWithText(string(R.string.help_about_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_home)).performClick()
        rule.onNodeWithText(string(R.string.setup_install_title)).assertExists()
    }

    @Test
    fun theAdvancedOptionsLabelIsArabic() {
        val label = string(R.string.nav_advanced)
        assertTrue(
            "the advanced-options label must be Arabic, not the English fallback: '$label'",
            label.any { it in '\u0600'..'\u06FF' },
        )
        rule.onNodeWithText(label).assertExists()
    }

    @Test
    fun theBarKeepsHomeOnTheLeftInARightToLeftLayout() {
        val home = rule.onNodeWithText(string(R.string.nav_home)).getUnclippedBoundsInRoot()
        val settings = rule.onNodeWithText(string(R.string.nav_settings)).getUnclippedBoundsInRoot()
        val advanced = rule.onNodeWithText(string(R.string.nav_advanced)).getUnclippedBoundsInRoot()
        val help = rule.onNodeWithText(string(R.string.nav_help)).getUnclippedBoundsInRoot()

        assertTrue("Home must stay left of Settings", home.left < settings.left)
        assertTrue("Settings must stay left of Advanced options", settings.left < advanced.left)
        assertTrue("Advanced options must stay left of Help", advanced.left < help.left)
    }
}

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

import androidx.compose.ui.test.hasSetTextAction
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * The Online page, reached the way a player reaches it: the bottom bar of the real launcher.
 *
 * <p>This is the check that the destination is wired - the bar item exists, it opens this page and
 * not another, and the page's three sections are the ones the feature promises.  It also covers what
 * a fresh installation shows: the site's register and sign-in pages to open, and nothing to fill in.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlinePageTest {

    @get:Rule
    val rule = createAndroidComposeRule<SetupActivity>()

    private fun string(id: Int): String = rule.activity.getString(id)

    @Test
    fun theBottomBarOffersOnlineAndItOpensItsOwnPage() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        rule.onNodeWithText(string(R.string.online_account_title)).assertExists()
        rule.onNodeWithText(string(R.string.online_servers_title)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.online_network_title)).performScrollTo().assertExists()
    }

    @Test
    fun theAccountSectionIsNotOnTheHomePage() {
        rule.onNodeWithText(string(R.string.online_account_title)).assertDoesNotExist()

        rule.onNodeWithText(string(R.string.nav_online)).performClick()
        rule.onNodeWithText(string(R.string.online_account_title)).assertExists()

        rule.onNodeWithText(string(R.string.nav_home)).performClick()
        rule.onNodeWithText(string(R.string.online_account_title)).assertDoesNotExist()
    }

    @Test
    fun theAccountIsTheSitesAndIsReachedFromThePage() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // The site's own pages, not a sign-in form: nothing is typed into this launcher.
        rule.onNodeWithText(string(R.string.online_account_register)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.online_account_sign_in)).performScrollTo().assertExists()
        assertTrue(rule.onAllNodes(hasSetTextAction()).fetchSemanticsNodes().isEmpty())
    }

    @Test
    fun aFreshInstallationIsToldTheListIsBeingRead() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // Nothing has been read yet: the page says it is asking rather than showing an empty list.
        rule.onNodeWithText(string(R.string.online_servers_asking), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
        rule.onNodeWithText(string(R.string.online_servers_refresh)).performScrollTo().assertExists()
    }
}

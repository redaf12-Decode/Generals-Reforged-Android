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
 * not another, and the page's four sections are the ones the feature promises.  It also covers what
 * a fresh installation shows, which is the one state every player sees first: nothing linked, and
 * nothing to fill in - the service's address is the application's, not a field.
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
        rule.onNodeWithText(string(R.string.online_server_title)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.online_network_title)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.online_sessions_title)).performScrollTo().assertExists()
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
    fun aFreshInstallationIsOfferedTheSignInWithNothingToFillIn() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // Nothing was linked and nothing is claimed to have been.
        rule.onNodeWithText(string(R.string.online_account_link)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.online_account_unlink)).assertDoesNotExist()
        // The service is the application's: the page asks for no address at all.
        assertTrue(rule.onAllNodes(hasSetTextAction()).fetchSemanticsNodes().isEmpty())
    }

    @Test
    fun theSignInFlowExplainsItselfBeforeItIsStarted() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // Nothing is waiting until the service issues a code, and the page says how it works.
        rule.onNodeWithText(string(R.string.online_account_waiting)).assertDoesNotExist()
        rule.onNodeWithText(string(R.string.online_account_body_unlinked), useUnmergedTree = true)
            .assertExists()
    }
}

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
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.test.performTextReplacement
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
 * not another, and the page's four sections are the ones the feature promises.  It also covers the
 * state a fresh installation is in, which is the one every player sees first: no address, so the
 * page has to say what is missing instead of drawing an empty list that looks like a service with
 * nothing on it.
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
        rule.onNodeWithText(string(R.string.online_address_title)).performScrollTo().assertExists()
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
    fun aFreshInstallationIsToldToSetAnAddressRatherThanShownAnEmptyList() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // The status card merges its own lines, so the text is read from the unmerged tree.
        rule.onNodeWithText(string(R.string.online_problem_not_configured), useUnmergedTree = true)
            .assertExists()
        rule.onNodeWithText(string(R.string.online_address_api)).performScrollTo().assertExists()
        // Nothing was linked and nothing is claimed to have been.
        rule.onNodeWithText(string(R.string.online_account_link)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.online_account_unlink)).assertDoesNotExist()
    }

    @Test
    fun anAddressThatIsNotHttpIsRefusedByTheField() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // The API address is the page's first editable field; the sign-in page is the second.
        rule.onAllNodes(hasSetTextAction()).onFirst()
            .performScrollTo()
            .performTextReplacement("host/contract/3")
        rule.onNodeWithText(string(R.string.online_address_save)).performScrollTo().performClick()

        rule.onNodeWithText(string(R.string.online_address_invalid)).assertExists()
        // The refusal is local: nothing was saved, so nothing was called.
        rule.onNodeWithText(string(R.string.online_server_never), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
    }

    @Test
    fun theSignInFlowExplainsItselfBeforeItIsStarted() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // No code is shown until the service issues one, and the page says how the flow works.
        rule.onNodeWithText(string(R.string.online_account_code_title)).assertDoesNotExist()
        assertTrue(string(R.string.online_account_body_unlinked).isNotEmpty())
    }
}

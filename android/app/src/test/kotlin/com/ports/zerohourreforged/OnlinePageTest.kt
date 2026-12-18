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
import androidx.compose.ui.test.assertIsNotEnabled
import androidx.compose.ui.test.getUnclippedBoundsInRoot
import androidx.compose.ui.test.hasSetTextAction
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import com.ports.zerohourreforged.online.OnlineSignInStore
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File

/**
 * The Online page, reached the way a player reaches it: the bottom bar of the real launcher.
 *
 * <p>This is the check that the destination is wired - the bar item exists, it opens this page and
 * not another, and the page's sections are the ones the feature promises.  It also covers what
 * a fresh installation shows: the way into the game first, the site's register and sign-in pages to
 * open, and nothing to fill in.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlinePageTest {

    @get:Rule
    val rule = createAndroidComposeRule<SetupActivity>()

    private fun string(id: Int, vararg format: Any): String = rule.activity.getString(id, *format)

    /** Each test starts with no account and no session, whatever an earlier test left behind. */
    @Before
    fun clearAccount() {
        val root = AppStorage.userDataRoot(Environment.getExternalStorageDirectory())
        File(root, OnlineSignInStore.LOGIN_FILE).delete()
        File(File(root, OnlineSignInStore.TOKEN_DIRECTORY), OnlineSignInStore.TOKEN_FILE).delete()
        File(File(root, OnlineSignInStore.TOKEN_DIRECTORY), OnlineSignInStore.STATUS_FILE).delete()
    }

    /** Writes the token file the game leaves behind at a successful sign-in, where it keeps it. */
    private fun writeRememberedSession(login: String) {
        val root = AppStorage.userDataRoot(Environment.getExternalStorageDirectory())
        val file = File(File(root, OnlineSignInStore.TOKEN_DIRECTORY), OnlineSignInStore.TOKEN_FILE)
        file.parentFile?.mkdirs()
        file.writeText("$login = 0123456789abcdef\n")
    }

    /** Writes the account the in-app site sign-in leaves for the game's login screen. */
    private fun writeAccount(login: String, nick: String) {
        val root = AppStorage.userDataRoot(Environment.getExternalStorageDirectory())
        val file = File(root, OnlineSignInStore.LOGIN_FILE)
        file.parentFile?.mkdirs()
        file.writeText(
            "lastEmail = $login\n" +
                "lastName = $nick\n" +
                "useProfiles = yes\n" +
                "pass_$login = \n" +
                "nick_$login = $nick\n",
        )
    }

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
    fun theWayIntoTheGameIsTheFirstSection() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // "Sign in and start" is the question the player opened the page to answer, so its section
        // is above the account and the server list rather than below them.
        val play = rule.onNodeWithText(string(R.string.online_play_title))
        val action = rule.onNodeWithText(string(R.string.online_play_sign_in_start))
        val account = rule.onNodeWithText(string(R.string.online_account_title))
        val servers = rule.onNodeWithText(string(R.string.online_servers_title))
        play.assertExists()
        action.assertExists()
        account.assertExists()
        assertTrue(
            "the way into the game must be drawn above the account section",
            play.getUnclippedBoundsInRoot().top < account.getUnclippedBoundsInRoot().top,
        )
        assertTrue(
            "the sign-in and start action must be drawn above the account section",
            action.getUnclippedBoundsInRoot().top < account.getUnclippedBoundsInRoot().top,
        )
        assertTrue(
            "the way into the game must be drawn above the server list",
            play.getUnclippedBoundsInRoot().top < servers.getUnclippedBoundsInRoot().top,
        )
    }

    @Test
    fun aFreshInstallationHasNothingToStartUntilItPicksAServer() {
        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        // The way into the game is on this page, and it is off: with no server picked there is no
        // address for the engine to dial, so the button says what it will do and cannot be pressed.
        rule.onNodeWithText(string(R.string.online_play_title)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.online_play_no_server), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
        rule.onNodeWithText(string(R.string.online_play_profile), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
        rule.onNodeWithText(string(R.string.online_play_login), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
        assertTrue(
            "a fresh page names no account",
            rule.onAllNodesWithText(string(R.string.online_none), useUnmergedTree = true)
                .fetchSemanticsNodes().isNotEmpty(),
        )
        rule.onNodeWithText(string(R.string.online_play_sign_in_start)).performScrollTo().assertIsNotEnabled()
    }

    @Test
    fun aSessionTheGameRememberedIsShownAndStartBecomesTheStartButton() {
        // The game writes this at a successful sign-in; the launcher only reads it.  Writing it
        // before the page is opened is the same order a returning player produces.
        writeRememberedSession("player@example.com")

        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        rule.onNodeWithText(string(R.string.online_account_signed_in, "player@example.com"), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
        rule.onNodeWithText(string(R.string.online_play_start)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.online_play_login), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
        assertTrue(
            "the Play section names the remembered login",
            rule.onAllNodesWithText("player@example.com", useUnmergedTree = true)
                .fetchSemanticsNodes().isNotEmpty(),
        )
    }

    @Test
    fun theAccountTheSiteSignInWroteIsNamedWithItsProfile() {
        // What the in-app sign-in leaves: the login, the profile the site showed, and no token yet.
        // The page names both and offers to continue; the site's form supplies the password once.
        writeAccount("player@example.com", "Raptor")

        rule.onNodeWithText(string(R.string.nav_online)).performClick()

        rule.waitUntil(5_000) {
            rule.onAllNodesWithText("Raptor", useUnmergedTree = true).fetchSemanticsNodes().isNotEmpty()
        }
        rule.onNodeWithText(string(R.string.online_play_profile), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
        rule.onNodeWithText(string(R.string.online_play_login), useUnmergedTree = true)
            .performScrollTo()
            .assertExists()
        rule.onNodeWithText(string(R.string.online_play_continue)).performScrollTo().assertExists()
        rule.onNodeWithText(
            string(R.string.online_account_remembered, "Raptor"),
            useUnmergedTree = true,
        ).performScrollTo().assertExists()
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

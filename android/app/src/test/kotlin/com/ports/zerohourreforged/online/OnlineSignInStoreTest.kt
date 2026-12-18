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

package com.ports.zerohourreforged.online

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/**
 * Whether a signed-in session is remembered, read from the files the game writes.
 *
 * <p>The files are the engine's own: `GeneralsOnline/OnlineTokens.ini` keyed by login, and the
 * `lastEmail` in `GameSpyLogin.ini`.  What is checked here is the reading - the format the engine
 * writes, the account it will resume, and the sign-out that leaves an empty value behind.
 */
class OnlineSignInStoreTest {

    @get:Rule
    val folder = TemporaryFolder()

    private fun root(): File = folder.root

    private fun tokenFile(): File = File(File(root(), OnlineSignInStore.TOKEN_DIRECTORY), OnlineSignInStore.TOKEN_FILE)

    private fun loginFile(): File = File(root(), OnlineSignInStore.LOGIN_FILE)

    private fun statusFile(): File = File(File(root(), OnlineSignInStore.TOKEN_DIRECTORY), OnlineSignInStore.STATUS_FILE)

    private fun write(file: File, text: String) {
        file.parentFile?.mkdirs()
        file.writeText(text)
    }

    @Test
    fun aTokenForTheLastLoginIsThatSession() {
        write(tokenFile(), "player@example.com = 0123456789abcdef\n")
        write(loginFile(), "lastEmail = player@example.com\n")

        assertEquals("player@example.com", OnlineSignInStore.of(root()).session())
    }

    @Test
    fun aFreshInstallationRemembersNothing() {
        assertNull(OnlineSignInStore.of(root()).session())
    }

    @Test
    fun theEngineFormatIsReadWithItsSpacesAndItsEmptyValues() {
        // UserPreferences writes "key = value" and trims; a signed-out login leaves nothing behind.
        write(
            tokenFile(),
            "player@example.com = 0123456789abcdef\n" +
                "signed.out@example.com = \n" +
                "\n" +
                "second@example.com = fedcba9876543210\n",
        )

        val session = OnlineSignInStore.of(root()).session()
        assertEquals("player@example.com", session)
    }

    @Test
    fun theLoginTheEngineWillResumeIsNamedEvenWhenOthersAreSaved() {
        write(tokenFile(), "a@example.com = 1111\nb@example.com = 2222\n")
        write(loginFile(), "lastEmail = b@example.com\nlastName = B\n")

        assertEquals("b@example.com", OnlineSignInStore.of(root()).session())
    }

    @Test
    fun aTokenForSomeOtherLoginStillCounts() {
        // The engine resumes whatever it has a token for; a stale lastEmail must not hide it.
        write(tokenFile(), "a@example.com = 1111\n")
        write(loginFile(), "lastEmail = gone@example.com\n")

        assertEquals("a@example.com", OnlineSignInStore.of(root()).session())
    }

    @Test
    fun aSignedOutLoginIsNoSession() {
        write(tokenFile(), "player@example.com = \n")
        write(loginFile(), "lastEmail = player@example.com\n")

        assertNull(OnlineSignInStore.of(root()).session())
    }

    @Test
    fun noUserDataFolderRemembersNothing() {
        assertNull(OnlineSignInStore.of(null).session())
    }

    @Test
    fun theSignedInAccountIsReadWithItsCard() {
        // What the engine writes on auth.ok: the state, the account, and the server's own card for it.
        write(
            statusFile(),
            "state = signedin\n" +
                "updated = 1700000090000\n" +
                "nick = Raptor\n" +
                "id = 4711\n" +
                "vip = 0\n" +
                "rating = 1387\n" +
                "elo = 1387\n" +
                "rank = 42\n" +
                "tier = gold\n" +
                "games = 128\n" +
                "wins = 74\n" +
                "losses = 54\n" +
                "badges = s3 h\n" +
                "platform = a\n" +
                "server = eu1.zerohour.gg:8095\n" +
                "serverName = Europe 1\n" +
                "serverCity = Frankfurt\n" +
                "ping = 38\n",
        )

        val profile = OnlineSignInStore.of(root()).profile()

        assertEquals(OnlineSignInState.SIGNED_IN, profile?.state)
        assertEquals("Raptor", profile?.nick)
        assertEquals(4711L, profile?.accountId)
        assertEquals(1387, profile?.rating)
        assertEquals(42, profile?.rank)
        assertEquals("gold", profile?.tier)
        assertEquals(128, profile?.games)
        assertEquals(74, profile?.wins)
        assertEquals(54, profile?.losses)
        assertEquals("s3 h", profile?.badges)
        assertEquals("eu1.zerohour.gg:8095", profile?.server)
        assertEquals("Europe 1", profile?.serverName)
        assertEquals("Frankfurt", profile?.serverCity)
        assertEquals(1700000090000L, profile?.updatedMillis)
        assertEquals(true, profile?.hasCard)
    }

    @Test
    fun aRefusedSignInIsReadWithItsCodeAndTheSitesWords() {
        write(statusFile(), "state = failed\ncode = banned\nreason = Cheating\nupdated = 1700000090000\n")

        val profile = OnlineSignInStore.of(root()).profile()

        assertEquals(OnlineSignInState.FAILED, profile?.state)
        assertEquals("banned", profile?.code)
        assertEquals("Cheating", profile?.reason)
        assertEquals(false, profile?.hasCard)
    }

    @Test
    fun aSignedOutAccountHasNoCardEvenWithAnOldOneBesideIt() {
        // The engine takes the card away when it signs out; a state without one must not be drawn as
        // a signed-in account, whatever the file still holds.
        write(statusFile(), "state = signedout\nupdated = 1700000090000\n")

        val profile = OnlineSignInStore.of(root()).profile()

        assertEquals(OnlineSignInState.SIGNED_OUT, profile?.state)
        assertNull(profile?.nick)
        assertEquals(false, profile?.hasCard)
    }

    @Test
    fun aProfileTheEngineNeverWroteIsNothing() {
        assertNull(OnlineSignInStore.of(root()).profile())
        assertNull(OnlineSignInStore.of(null).profile())

        // A file without a state is a file this build cannot read: nothing, not an empty account.
        write(statusFile(), "nick = Raptor\n")
        assertNull(OnlineSignInStore.of(root()).profile())
    }

    @Test
    fun aCardWithoutNumbersIsStillTheAccount() {
        // A server that keeps no ladder sends no rating and no games; the nick is what matters.
        write(statusFile(), "state = signedin\nnick = Raptor\n")

        val profile = OnlineSignInStore.of(root()).profile()

        assertEquals(true, profile?.hasCard)
        assertNull(profile?.rating)
        assertNull(profile?.games)
        assertEquals(0L, profile?.updatedMillis)
    }

    @Test
    fun theAccountTheLauncherWroteIsReadWithItsProfile() {
        // What the in-app site sign-in writes: the account, the profile the site showed, and the
        // empty password entry that lists the account without inventing a password.
        write(
            loginFile(),
            "lastEmail = player@example.com\n" +
                "lastName = Raptor\n" +
                "useProfiles = yes\n" +
                "pass_player@example.com = \n" +
                "nick_player@example.com = Raptor,Hawk\n",
        )

        val account = OnlineSignInStore.of(root()).account()

        assertEquals("player@example.com", account?.login)
        assertEquals("Raptor", account?.nick)
    }

    @Test
    fun theFirstRememberedProfileNamesAnAccountWithoutALastName() {
        write(loginFile(), "lastEmail = player@example.com\nnick_player@example.com = Raptor,Hawk\n")

        assertEquals("Raptor", OnlineSignInStore.of(root()).account()?.nick)
    }

    @Test
    fun aLoginFileWithoutAnAccountIsNoAccount() {
        assertNull(OnlineSignInStore.of(root()).account())

        write(loginFile(), "lastName = Raptor\nnick_player@example.com = Raptor\n")
        assertNull(OnlineSignInStore.of(root()).account())
        assertNull(OnlineSignInStore.of(null).account())
    }

    @Test
    fun theSwitchesNameTheChosenServer() {
        val server = GameServer(name = "eu1", host = "eu1.zerohour.gg", port = 7000, online = true, pingMillis = 38)

        assertEquals("-online eu1.zerohour.gg:7000 -onlinelogin", OnlineService.switches(server))
        assertEquals("", OnlineService.switches(server.copy(host = "", port = 0)))
    }

    @Test
    fun theSwitchesNameTheLoginWhoseSessionIsRemembered() {
        val server = GameServer(name = "eu1", host = "eu1.zerohour.gg", port = 7000, online = true, pingMillis = 38)

        assertEquals(
            "-online eu1.zerohour.gg:7000 -onlinelogin -onlineuser player@example.com",
            OnlineService.switches(server, "player@example.com"),
        )
        assertEquals(
            "-online eu1.zerohour.gg:7000 -onlinelogin",
            OnlineService.switches(server, "two words"),
        )
    }

    @Test
    fun theSwitchesCarryTheSiteSignInsPasswordOnce() {
        val server = GameServer(name = "eu1", host = "eu1.zerohour.gg", port = 7000, online = true, pingMillis = 38)

        assertEquals(
            "-online eu1.zerohour.gg:7000 -onlinelogin -onlineuser player@example.com -onlinepass s3cret!",
            OnlineService.switches(server, "player@example.com", "s3cret!"),
        )
        assertEquals(
            "-online eu1.zerohour.gg:7000 -onlinelogin -onlineuser player@example.com",
            OnlineService.switches(server, "player@example.com", "two words"),
        )
    }
}

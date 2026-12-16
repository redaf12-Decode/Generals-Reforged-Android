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
    fun theSwitchesNameTheChosenServer() {
        val server = GameServer(name = "eu1", host = "eu1.zerohour.gg", port = 7000, online = true, pingMillis = 38)

        assertEquals("-online eu1.zerohour.gg:7000 -onlinelogin", OnlineService.switches(server))
        assertEquals("", OnlineService.switches(server.copy(host = "", port = 0)))
    }
}

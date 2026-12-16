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

import com.ports.zerohourreforged.NativeApplication
import com.ports.zerohourreforged.OnlineSettings
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.io.File

/**
 * Where a linked account is kept, and what the engine is handed.
 *
 * <p>The token is the one thing in this feature that must never be written as typed, so the sealer
 * is a fake here - what is under test is the store's behaviour around it: that it stores the sealed
 * form and nothing else, that it refuses to keep anything when sealing is impossible, and that the
 * engine's credentials file has the path and shape `OnlineServices_Auth.cpp` reads.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlineAccountStoreTest {

    @get:Rule
    val temporaryFolder = TemporaryFolder()

    private val sealer = FakeSealer()
    private val store: OnlineAccountStore
        get() = OnlineAccountStore(RuntimeEnvironment.getApplication(), sealer)

    private val account = OnlineAccount(userId = 42, displayName = "Player", refreshToken = "refresh-token")

    @Test
    fun anAccountSurvivesAsASealedTokenAndComesBackWhole() {
        assertTrue(store.saveAccount(account, nowMillis = 1_700_000_000_000))

        assertEquals(account, store.account())
        assertEquals(1_700_000_000_000, store.linkedAtMillis())
        // The preference holds the sealed form; the token itself is not in the file.
        val raw = RuntimeEnvironment.getApplication()
            .getSharedPreferences("online", android.content.Context.MODE_PRIVATE)
            .getString("refresh_token", null)
        assertEquals("sealed:refresh-token", raw)
    }

    @Test
    fun aTokenThatCannotBeSealedIsNotStoredAtAll() {
        sealer.available = false

        assertFalse(store.saveAccount(account, nowMillis = 1L))
        assertNull(store.account())
    }

    @Test
    fun unlinkingForgetsTheAccountHere() {
        store.saveAccount(account, nowMillis = 1L)

        store.clearAccount()

        assertNull(store.account())
        assertEquals(0L, store.linkedAtMillis())
    }

    @Test
    fun theAddressesAreNormalisedWhenTheyAreSavedAndBlankClearsThem() {
        store.saveEndpoints("  https://host/contract/3/  ", "https://host/signin/")

        assertEquals("https://host/contract/3", store.apiBase())
        assertEquals("https://host/signin", store.signInPage())

        // A build with no baked-in address falls back to nothing rather than to a stale value.
        store.saveEndpoints("", "")
        assertEquals("", store.apiBase())
        assertEquals("", store.signInPage())
    }

    @Test
    fun theSettingsTheGameProcessReadsAreTheOnesThePageSaved() {
        store.saveEndpoints("https://host/contract/3", "https://host/signin")

        val context = RuntimeEnvironment.getApplication()
        assertEquals("https://host/contract/3", OnlineSettings.apiBase(context))
        assertEquals("https://host/signin", OnlineSettings.signInPage(context))
    }

    @Test
    fun theEngineCredentialsAreThePathAndShapeItsOwnClientReads() {
        val root = temporaryFolder.newFolder("Reforged")

        val written = store.writeGameCredentials(root, "refresh-token")

        val expected = File(File(root, "GeneralsOnlineData"), "credentials.json")
        assertEquals(expected, written)
        assertTrue(expected.isFile)
        assertEquals("refresh-token", JSONObject(expected.readText()).getString("refresh_token"))
        // Nothing half-written is left beside it.
        assertFalse(File(expected.parentFile, "credentials.json.tmp").exists())
    }

    @Test
    fun theCredentialsPathIsKnownBeforeAnythingIsWritten() {
        val root = temporaryFolder.newFolder("Reforged")

        assertEquals(
            File(File(root, "GeneralsOnlineData"), "credentials.json"),
            store.credentialsFile(root),
        )
        assertFalse(store.credentialsFile(root)!!.exists())
        assertNull(store.credentialsFile(null))
    }

    @Test
    fun unlinkingAlsoRemovesTheEnginesCopy() {
        val root = temporaryFolder.newFolder("Reforged")
        store.writeGameCredentials(root, "refresh-token")

        assertTrue(store.removeGameCredentials(root))
        assertFalse(store.credentialsFile(root)!!.exists())
    }

    @Test
    fun aTokenIsNeverWrittenWhenTheRootIsUnknown() {
        assertNull(store.writeGameCredentials(null, "refresh-token"))
    }

    private class FakeSealer(var available: Boolean = true) : SecretSealer {
        override fun seal(plain: String): String? = if (available) "sealed:$plain" else null

        override fun open(sealed: String): String? =
            sealed.removePrefix("sealed:").takeIf { sealed.startsWith("sealed:") }
    }
}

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

package com.ports.zerohourreforged.update

import com.ports.zerohourreforged.NativeApplication
import kotlinx.coroutines.Dispatchers
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * The update check as the launcher drives it: open, tell once, keep offering, ask again later.
 *
 * <p>The check is a lambda and the clock is a value, so each rule is exercised without a network
 * and without waiting: one release is announced when it is newer, "Later" silences that release but
 * not the offer, a second start inside the interval reads nothing, and a check that fails leaves the
 * screen as it was. The dispatcher is immediate, so a start is finished when it returns.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class UpdateControllerTest {

    private val app = RuntimeEnvironment.getApplication()

    private val body = """
        {"versionCode":10566,"versionName":"V1.3","apkUrl":"https://example.org/Generals.apk",
         "notes":"Online lobbies are back.","notesAr":"غرف الأونلاين رجعت."}
    """.trimIndent()

    private val manifest = requireNotNull(UpdateManifestReader.read(body))

    private fun controller(
        installed: Long = 1L,
        now: () -> Long = { NOW },
        check: () -> UpdateCheck,
    ) = UpdateController(
        context = app,
        installedVersionCode = installed,
        check = check,
        now = now,
        dispatcher = Dispatchers.Unconfined,
    )

    @Test
    fun aNewerReleaseIsPublishedAndAnnounced() {
        val controller = controller { UpdateCheck.Available(manifest, body) }

        controller.start()

        assertEquals(manifest, controller.state.value.manifest)
        assertTrue("a release the player has not answered must be announced", controller.state.value.showDialog)
        controller.close()
    }

    @Test
    fun laterSilencesTheAnnouncementButNotTheOffer() {
        val controller = controller { UpdateCheck.Available(manifest, body) }
        controller.start()

        controller.dismiss()

        assertFalse("a dismissed release must not reopen its dialog", controller.state.value.showDialog)
        assertEquals("the release is still offered on the Home page", manifest, controller.state.value.manifest)
        assertEquals(manifest.versionCode, UpdateStore(app).dismissedVersionCode())
        controller.close()
    }

    @Test
    fun aReleaseThePlayerInstalledIsNotOffered() {
        val controller = controller(installed = manifest.versionCode) {
            UpdateCheck.Available(manifest, body)
        }

        controller.start()

        assertNull(controller.state.value.manifest)
        assertFalse(controller.state.value.showDialog)
        controller.close()
    }

    @Test
    fun aSecondStartInsideTheIntervalReadsNothing() {
        var checks = 0
        val first = controller { checks++; UpdateCheck.Available(manifest, body) }
        first.start()
        first.close()

        val second = controller(now = { NOW + ONE_HOUR }) { checks++; UpdateCheck.UpToDate }
        second.start()

        assertEquals("the file must be read once per interval", 1, checks)
        assertEquals("the stored release is drawn without a request", manifest, second.state.value.manifest)
        second.close()
    }

    @Test
    fun aStartAfterTheIntervalReadsTheFileAgain() {
        var checks = 0
        val first = controller { checks++; UpdateCheck.Available(manifest, body) }
        first.start()
        first.close()

        val second = controller(now = { NOW + SEVEN_HOURS }) { checks++; UpdateCheck.UpToDate }
        second.start()

        assertEquals(2, checks)
        second.close()
    }

    @Test
    fun theReleaseThePlayerDismissedIsNotAnnouncedByTheNextStart() {
        val first = controller { UpdateCheck.Available(manifest, body) }
        first.start()
        first.dismiss()
        first.close()

        val second = controller(now = { NOW + SEVEN_HOURS }) { UpdateCheck.Failed("offline") }
        second.start()

        assertEquals(manifest, second.state.value.manifest)
        assertFalse(second.state.value.showDialog)
        second.close()
    }

    @Test
    fun aNewerReleaseIsAnnouncedAfterTheDismissedOne() {
        val nextBody = """{"versionCode":10600,"versionName":"V1.4","apkUrl":"https://example.org/next.apk"}"""
        val next = requireNotNull(UpdateManifestReader.read(nextBody))
        val first = controller { UpdateCheck.Available(manifest, body) }
        first.start()
        first.dismiss()
        first.close()

        val second = controller(now = { NOW + SEVEN_HOURS }) { UpdateCheck.Available(next, nextBody) }
        second.start()

        assertEquals(next, second.state.value.manifest)
        assertTrue("a different release is news again", second.state.value.showDialog)
        second.close()
    }

    @Test
    fun aCheckThatFailsLeavesTheKnownReleaseOnScreen() {
        UpdateStore(app).rememberRelease(body)
        val controller = controller { UpdateCheck.Failed("offline") }

        controller.start()

        assertEquals(manifest, controller.state.value.manifest)
        controller.close()
    }

    @Test
    fun aReleaseThePlayerAlreadyInstalledIsForgotten() {
        UpdateStore(app).rememberRelease(body)
        val controller = controller(installed = manifest.versionCode) { UpdateCheck.Failed("offline") }

        controller.start()

        assertNull(controller.state.value.manifest)
        assertNull("a release the APK already has is not news", UpdateStore(app).releaseBody())
        controller.close()
    }

    @Test
    fun anUpToDateAnswerClearsTheStoredRelease() {
        UpdateStore(app).rememberRelease(body)
        val controller = controller(installed = 1L) { UpdateCheck.UpToDate }

        controller.start()

        assertNull(controller.state.value.manifest)
        assertNull(UpdateStore(app).releaseBody())
        controller.close()
    }

    private companion object {
        const val NOW = 1_700_000_000_000L
        const val ONE_HOUR = 60L * 60L * 1000L
        const val SEVEN_HOURS = 7L * 60L * 60L * 1000L
    }
}

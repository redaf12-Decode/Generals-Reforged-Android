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
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * What the installation remembers about updates.
 *
 * <p>Three values, and each is asserted for what it is for: the release body so a start without a
 * network still shows the update, the check time so opening the launcher is not a request, and the
 * dismissed `versionCode` so "Later" is answered once. A second instance reads the same
 * preferences, which is what makes the values the installation's rather than an object's.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class UpdateStoreTest {

    private val store = UpdateStore(RuntimeEnvironment.getApplication())

    private val body = """{"versionCode":10566,"apkUrl":"https://example.org/app.apk"}"""

    @Test
    fun aFreshInstallationKnowsNothing() {
        assertNull(store.releaseBody())
        assertEquals(0L, store.lastCheckAt())
        assertEquals(0L, store.dismissedVersionCode())
    }

    @Test
    fun theReleaseBodyIsKeptForTheNextStart() {
        store.rememberRelease(body)

        assertEquals(body, UpdateStore(RuntimeEnvironment.getApplication()).releaseBody())
    }

    @Test
    fun aBlankBodyIsNeverARelease() {
        store.rememberRelease("   ")

        assertNull(store.releaseBody())
    }

    @Test
    fun forgettingTheReleaseLeavesTheRestAlone() {
        store.rememberRelease(body)
        store.rememberCheck(1000L)

        store.forgetRelease()

        assertNull(store.releaseBody())
        assertEquals(1000L, store.lastCheckAt())
    }

    @Test
    fun theCheckTimeIsRemembered() {
        store.rememberCheck(1_700_000_000_000L)

        assertEquals(1_700_000_000_000L, UpdateStore(RuntimeEnvironment.getApplication()).lastCheckAt())
    }

    @Test
    fun theReleaseThePlayerDismissedIsRemembered() {
        store.dismiss(10566L)

        assertEquals(10566L, UpdateStore(RuntimeEnvironment.getApplication()).dismissedVersionCode())
    }
}

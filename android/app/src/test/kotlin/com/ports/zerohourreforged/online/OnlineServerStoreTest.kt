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
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * What the launcher remembers about Online: the server the player used last, and nothing else.
 *
 * <p>There is no account and no address to keep, so the whole store is one preference; the test is
 * here to keep it that way, and to pin that a blank value reads as "never picked" rather than as a
 * server called "".
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlineServerStoreTest {

    private val store = OnlineServerStore(RuntimeEnvironment.getApplication())

    @Test
    fun aFreshInstallationHasNoServer() {
        assertNull(store.lastServer())
    }

    @Test
    fun theServerThePlayerPickedIsRemembered() {
        store.rememberServer("eu1")

        assertEquals("eu1", store.lastServer())
        // A second instance reads the same preference: it is the installation's, not an object's.
        assertEquals("eu1", OnlineServerStore(RuntimeEnvironment.getApplication()).lastServer())
    }

    @Test
    fun aBlankNameIsNeverAServer() {
        store.rememberServer("   ")

        assertNull(store.lastServer())
    }
}

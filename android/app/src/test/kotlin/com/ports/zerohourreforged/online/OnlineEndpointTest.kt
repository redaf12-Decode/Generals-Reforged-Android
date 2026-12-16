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
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The address rule: what counts as a service address, and what a request under it looks like.
 *
 * <p>Pure Kotlin, so it runs without a device.  The cases are the ones a player actually types - a
 * pasted address with a trailing slash, a bare host, a typo in the scheme - because a rule that
 * accepts those silently sends requests somewhere unintended.
 */
class OnlineEndpointTest {

    @Test
    fun aPastedAddressIsTrimmedAndLosesItsTrailingSlashes() {
        assertEquals(
            "https://host/contract/3",
            OnlineEndpoint.normalise("  https://host/contract/3/  "),
        )
        assertEquals("https://host", OnlineEndpoint.normalise("https://host//"))
    }

    @Test
    fun anythingThatIsNotAnAbsoluteHttpAddressIsRefused() {
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.normalise(null))
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.normalise(""))
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.normalise("   "))
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.normalise("host/contract/3"))
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.normalise("ftp://host/contract/3"))
        // Cleartext is refused by the app's own network security config, so it is refused here
        // rather than saved and then failing on the first request.
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.normalise("http://host/contract/3"))
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.normalise("https://"))
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.normalise("https://host/a b"))
    }

    @Test
    fun aRequestUrlIsTheAddressWithThePathBelowIt() {
        assertEquals(
            "https://host/contract/3/LoginCode",
            OnlineEndpoint.url("https://host/contract/3/", "/LoginCode"),
        )
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.url("", "LoginCode"))
    }

    @Test
    fun theShownHostKeepsThePortAndDropsThePath() {
        assertEquals("host", OnlineEndpoint.host("https://host/contract/3"))
        assertEquals("host:8443", OnlineEndpoint.host("https://host:8443/contract/3"))
        assertEquals(OnlineEndpoint.NONE, OnlineEndpoint.host(""))
    }

    @Test
    fun theSignInPageIsTheOneGivenOrTheServicesOwnRoot() {
        assertEquals(
            "https://host/",
            OnlineEndpoint.signIn("https://host/contract/3", ""),
        )
        assertEquals(
            "https://host:8443/",
            OnlineEndpoint.signIn("https://host:8443/contract/3", ""),
        )
        assertEquals(
            "https://login.example/signin",
            OnlineEndpoint.signIn("https://host/contract/3", "https://login.example/signin"),
        )
    }

    @Test
    fun theCodeIsAppendedToThePageAsTheEngineDoes() {
        assertEquals(
            "https://login.example/signin?gamecode=ABCD",
            OnlineEndpoint.signInWithCode("https://host/contract/3", "https://login.example/signin", "ABCD"),
        )
        assertEquals(
            "https://login.example/signin?x=1&gamecode=ABCD",
            OnlineEndpoint.signInWithCode("https://host/contract/3", "https://login.example/signin?x=1", "ABCD"),
        )
        assertEquals(
            "https://login.example/signin",
            OnlineEndpoint.signInWithCode("https://host/contract/3", "https://login.example/signin", ""),
        )
    }

    @Test
    fun aBuildWithoutAnAddressIsNotConfigured() {
        assertFalse(OnlineEndpoint.isConfigured(""))
        assertTrue(OnlineEndpoint.isConfigured("https://host/contract/3"))
    }
}

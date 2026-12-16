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
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import com.ports.zerohourreforged.NativeApplication
import java.io.IOException

/**
 * The site's server list, read the way the app reads it.
 *
 * <p>The real client against a stubbed transport, so the parsing, the status handling and the
 * picking are all exercised: only the socket is substituted.  The fixture is the answer zerohour.gg
 * actually gives (`GET /api/online/servers`), field for field, because a test written against an
 * invented shape would keep passing while the page showed nothing.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlineApiTest {

    @Test
    fun theSitesOwnAnswerIsRead() {
        val api = OnlineApi(StubTransport(200, SITE_ANSWER))

        val servers = api.servers()

        assertEquals(1, servers.size)
        val server = servers.single()
        assertEquals("eu1", server.name)
        assertEquals("eu", server.region)
        assertEquals("eu1.zerohour.gg", server.host)
        assertEquals(8095, server.port)
        assertEquals(9, server.players)
        assertEquals(2, server.games)
        assertEquals(0, server.queue)
        assertTrue(server.online)
        assertFalse(server.maintenance)
        // Nothing has measured it yet: the ping is the controller's, not the site's.
        assertEquals(-1, server.pingMillis)
    }

    @Test
    fun aRowThatCouldNotBePlayedOnIsDroppedWhole() {
        val body = """
            [
              {"name":"ok","host":"eu1.zerohour.gg","port":8095,"online":true},
              {"host":"nameless.zerohour.gg","port":8095},
              {"name":"spaced","host":"eu 1.zerohour.gg","port":8095},
              {"name":"scheme","host":"https://eu2.zerohour.gg","port":8095},
              {"name":"noport","host":"eu3.zerohour.gg","port":0},
              {"name":"hugeport","host":"eu4.zerohour.gg","port":70000},
              "not an object",
              {"name":"second","host":"us1.zerohour.gg","port":8095,"online":true}
            ]
        """.trimIndent()

        val servers = OnlineApi.parse(body)

        // The two good rows survive; one bad row hides one server, never the list.
        assertEquals(listOf("ok", "second"), servers.map { it.name })
    }

    @Test
    fun aServerTheSiteCallsDownOrInMaintenanceIsNotOffered() {
        val servers = OnlineApi.parse(
            """
            [
              {"name":"down","host":"a.zerohour.gg","port":8095,"online":false},
              {"name":"work","host":"b.zerohour.gg","port":8095,"online":true,"maintenance":true},
              {"name":"up","host":"c.zerohour.gg","port":8095,"online":true}
            ]
            """.trimIndent(),
        )

        assertEquals(listOf("down", "work", "up"), servers.map { it.name })
        assertFalse(servers[0].listed)
        assertFalse(servers[1].listed)
        assertTrue(servers[2].listed)
        // Nothing that is not accepting players is usable, whatever its ping says.
        assertFalse(servers[0].copy(pingMillis = 20).usable)
        assertFalse(servers[1].copy(pingMillis = 20).usable)
        assertTrue(servers[2].copy(pingMillis = 20).usable)
    }

    @Test
    fun theCountsAreNeverNegative() {
        val servers = OnlineApi.parse("""[{"name":"a","host":"a.zerohour.gg","port":1,"players":-4}]""")

        assertEquals(0, servers.single().players)
        assertEquals(0, servers.single().games)
        assertEquals(0, servers.single().queue)
    }

    @Test
    fun aStatusThatIsNotSuccessIsAnHttpFailure() {
        val api = OnlineApi(StubTransport(503, "down for maintenance"))

        val failure = assertFails(api)
        assertEquals(503, failure.status)
        assertFalse(failure.unreadable)
    }

    @Test
    fun anAnswerThatIsNotAListIsUnreadableRatherThanUnreachable() {
        val api = OnlineApi(StubTransport(200, "<html>captive portal</html>"))

        val failure = assertFails(api)
        assertTrue(failure.unreadable)
        assertEquals(0, failure.status)
    }

    @Test
    fun aSocketThatFailsIsNoStatusAtAll() {
        val api = OnlineApi(object : HttpTransport {
            override fun get(url: String, headers: Map<String, String>): HttpResponse =
                throw IOException("no route to host")

            override fun post(url: String, body: String, headers: Map<String, String>): HttpResponse =
                throw IOException("no route to host")
        })

        val failure = assertFails(api)
        assertEquals(0, failure.status)
        assertFalse(failure.unreadable)
    }

    @Test
    fun theServerThePlayerUsedLastIsKeptEvenWhenAnotherAnswersFaster() {
        val fast = server("eu1", ping = 30)
        val remembered = server("us1", ping = 180)

        assertEquals("us1", OnlineApi.pick(listOf(fast, remembered), "us1")?.name)
    }

    @Test
    fun withoutAUsableRememberedServerTheFastestOneIsPicked() {
        val fast = server("eu1", ping = 30)
        val slow = server("us1", ping = 180)

        assertEquals("eu1", OnlineApi.pick(listOf(slow, fast), null)?.name)
        assertEquals("eu1", OnlineApi.pick(listOf(slow, fast), "gone")?.name)
    }

    @Test
    fun aServerThatDidNotAnswerIsNeverPicked() {
        val silent = server("eu1", ping = -1)
        val down = server("us1", ping = 20, online = false)

        assertNull(OnlineApi.pick(listOf(silent, down), "eu1"))
        assertNull(OnlineApi.pick(emptyList(), "eu1"))
    }

    @Test
    fun theAddressesAreTheSitesOwn() {
        assertEquals("https://zerohour.gg/api/online/servers", OnlineService.SERVERS)
        assertEquals("https://zerohour.gg/register", OnlineService.REGISTER)
        assertEquals("https://zerohour.gg/sign-in", OnlineService.SIGN_IN)
        // The site the reference client reads its servers from; nothing of the old service is left.
        assertTrue(OnlineService.SERVERS.startsWith(OnlineService.SITE))
        assertFalse(OnlineService.SITE.contains("playgenerals"))
    }

    private fun assertFails(api: OnlineApi): OnlineException {
        try {
            api.servers()
        } catch (e: OnlineException) {
            return e
        }
        fail("the call should have failed")
        throw AssertionError("unreachable")
    }

    private fun server(name: String, ping: Int, online: Boolean = true) = GameServer(
        name = name,
        host = "$name.zerohour.gg",
        port = 8095,
        online = online,
        pingMillis = ping,
    )

    private class StubTransport(private val status: Int, private val body: String) : HttpTransport {
        override fun get(url: String, headers: Map<String, String>): HttpResponse =
            HttpResponse(status, body)

        override fun post(url: String, body: String, headers: Map<String, String>): HttpResponse =
            get(url, headers)
    }

    private companion object {
        /** The answer zerohour.gg gives today, byte for byte. */
        const val SITE_ANSWER =
            """[{"name":"eu1","region":"eu","host":"eu1.zerohour.gg","port":8095,"players":9,""" +
                """"games":2,"queue":0,"online":true,"maintenance":false}]"""
    }
}

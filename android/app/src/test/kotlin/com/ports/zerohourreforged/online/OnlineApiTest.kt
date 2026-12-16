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
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.BufferedInputStream
import java.io.IOException
import java.io.InputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket

/**
 * The service contract, against a real HTTP server on the loopback interface.
 *
 * <p>Only the service is substituted, and it is substituted by a real socket: the requests are
 * built and sent by [UrlConnectionTransport], the answers are parsed by [OnlineApi], and what the
 * test reads is what the page would read.  A mocked transport would have proved that the parser
 * accepts strings this test wrote, which is not the same claim.
 *
 * <p>The shapes are the engine's own (`OnlineServices_Auth.cpp`, `OnlineServices_RoomsInterface.h`):
 * `result` as the `EAuthResponseResult` number, `lobbies` and `latencies` as parallel arrays, and
 * the refresh token inside the `RefreshToken` answer.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlineApiTest {

    private lateinit var service: LocalService
    private lateinit var api: OnlineApi

    @Before
    fun setUp() {
        service = LocalService()
        api = OnlineApi(service.base, UrlConnectionTransport())
    }

    @After
    fun tearDown() {
        service.close()
    }

    @Test
    fun aLoginCodeIsTheOneTheServiceIssued() {
        service.reply("LoginCode", """{"success":true,"login_code":"ABC123"}""")

        assertEquals("ABC123", api.requestLoginCode())
        assertEquals("LoginCode", service.seen.single().path)
    }

    @Test
    fun aServiceThatRefusesACodeIsAFailureNotAnEmptyCode() {
        service.reply("LoginCode", """{"success":false,"error":"try later"}""")

        val failure = failureOf { api.requestLoginCode() }
        assertEquals(0, failure.status)
        assertTrue(failure.message!!.contains("try later"))
    }

    @Test
    fun thePollReportsWaitingSuccessAndFailureAsTheEngineNumbersThem() {
        service.reply("CheckLogin", """{"result":0}""")
        assertEquals(LoginResult.WAITING, api.checkLogin("ABC").result)

        service.reply(
            "CheckLogin",
            """{"result":1,"session_token":"session","refresh_token":"refresh","user_id":42,"display_name":"Player"}""",
        )
        val approved = api.checkLogin("ABC")
        assertEquals(LoginResult.SUCCEEDED, approved.result)
        assertEquals(OnlineAccount(42, "Player", "refresh"), approved.account)

        service.reply("CheckLogin", """{"result":2}""")
        assertEquals(LoginResult.FAILED, api.checkLogin("ABC").result)

        // Anything the engine does not name is "no such code yet", which is what keeps the poll
        // going while the player is still on the sign-in page.
        service.reply("CheckLogin", """{"result":-1}""")
        assertEquals(LoginResult.CODE_INVALID, api.checkLogin("ABC").result)
    }

    @Test
    fun thePollSendsTheCodeTheClientIdAndTheBuildCrcsTheEngineSends() {
        service.reply("CheckLogin", """{"result":0}""")

        api.checkLogin("ABC123")

        val request = service.seen.single()
        assertEquals("POST", request.method)
        assertTrue(request.body.contains("\"code\":\"ABC123\""))
        assertTrue(request.body.contains("\"client_id\":\"${OnlineApi.CLIENT_ID}\""))
        assertTrue(request.body.contains("\"exe_crc\":0"))
        assertTrue(request.body.contains("\"ini_crc\":0"))
    }

    @Test
    fun aRefreshSendsTheStoredTokenAsABearerAndKeepsItWhenTheServiceDoesNotRotateIt() {
        service.reply(
            "RefreshToken",
            """{"result":1,"session_token":"session","refresh_token":"","user_id":7,"display_name":"Kept"}""",
        )

        val account = api.refresh("stored-token")

        assertEquals("Bearer stored-token", service.seen.single().authorization)
        assertEquals(OnlineAccount(7, "Kept", "stored-token"), account)
    }

    @Test
    fun aRotatedRefreshTokenReplacesTheOneThatWasSent() {
        service.reply(
            "RefreshToken",
            """{"result":1,"session_token":"session","refresh_token":"rotated","user_id":7,"display_name":"Kept"}""",
        )

        assertEquals("rotated", api.refresh("stored-token").refreshToken)
    }

    @Test
    fun aRefusedTokenIsAnErrorRatherThanAnAnonymousAccount() {
        service.reply("RefreshToken", """{"result":2}""")

        val failure = failureOf { api.refresh("stored-token") }
        assertEquals(0, failure.status)
    }

    @Test
    fun theServiceConfigIsTheThreeFlagsThatChangeASession() {
        service.reply(
            "ServiceConfig",
            """{"relay_all_traffic":true,"enable_host_migration":false,"use_mapped_port":true}""",
        )

        assertEquals(ServiceFlags(true, false, true), api.serviceConfig())
    }

    @Test
    fun theMessageOfTheDayIsKeptWhole() {
        service.reply("MOTD", """{"MOTD":"Maintenance at 20:00 UTC"}""")

        assertEquals("Maintenance at 20:00 UTC", api.motd())
        service.reply("MOTD", """{"MOTD":""}""")
        assertNull(api.motd())
    }

    @Test
    fun theChatRoomsAreTheOnesTheServiceNames() {
        service.reply("Rooms", """{"rooms":[{"id":1,"name":"Lobby"},{"id":2,"name":"Clan"}]}""")

        assertEquals(listOf(ChatRoom(1, "Lobby"), ChatRoom(2, "Clan")), api.rooms())
    }

    @Test
    fun everyLobbyIsReadWithTheLatencyInTheParallelArray() {
        service.reply(
            "Lobbies",
            """
            {
              "lobbies": [
                {"LobbyID": 10, "MatchID": 0, "Name": "Staging", "MapName": "Tournament Desert",
                 "NumCurrentPlayers": 2, "MaxPlayers": 4, "Region": "EU", "IsPassworded": true},
                {"LobbyID": 11, "MatchID": 99, "Name": "Running", "MapName": "Alpine Assault",
                 "NumCurrentPlayers": 3, "MaxPlayers": 4, "Region": "US", "IsPassworded": false}
              ],
              "latencies": [120, 45]
            }
            """.trimIndent(),
        )

        val lobbies = api.lobbies()

        assertEquals(2, lobbies.size)
        assertEquals(
            LobbyRow(
                lobbyId = 10,
                matchId = 0,
                name = "Staging",
                map = "Tournament Desert",
                players = 2,
                maxPlayers = 4,
                region = "EU",
                latencyMillis = 120,
                passworded = true,
            ),
            lobbies[0],
        )
        assertEquals(99L, lobbies[1].matchId)
        assertEquals(45, lobbies[1].latencyMillis)
    }

    @Test
    fun aLobbyWithNoReportedLatencyIsNotGivenAZero() {
        service.reply(
            "Lobbies",
            """{"lobbies":[{"LobbyID":10,"MatchID":0,"Name":"Quiet","MaxPlayers":2}],"latencies":[]}""",
        )

        assertEquals(-1, api.lobbies().single().latencyMillis)
    }

    @Test
    fun anErrorStatusIsCarriedWithTheServicesOwnExplanation() {
        service.reply("Lobbies", """{"error":"maintenance"}""", status = 503)

        val failure = failureOf { api.lobbies() }
        assertEquals(503, failure.status)
        assertTrue(failure.message!!.contains("maintenance"))
    }

    @Test
    fun anAnswerThatIsNotJsonIsAFailureRatherThanAnEmptyList() {
        service.reply("Rooms", "<html>not json</html>")

        val failure = failureOf { api.rooms() }
        assertEquals(0, failure.status)
    }

    @Test
    fun aDeadAddressIsReportedAsUnreachable() {
        val closed = LocalService()
        val base = closed.base
        closed.close()

        val failure = failureOf { OnlineApi(base, UrlConnectionTransport(500, 500)).rooms() }
        assertEquals(0, failure.status)
    }

    private fun failureOf(block: () -> Unit): OnlineException {
        try {
            block()
        } catch (e: OnlineException) {
            return e
        }
        fail("expected an OnlineException")
        throw AssertionError("unreachable")
    }
}

/**
 * A minimal HTTP/1.1 service on the loopback interface, answering from a table of canned replies.
 *
 * <p>A socket rather than a server library: the point is that the client's own transport is
 * exercised over a real connection, and a hundred lines of request parsing is cheaper than a
 * dependency that would be the only one in the test sources.  Every reply closes the connection, so
 * a reused client connection can never read the previous answer.
 */
private class LocalService : AutoCloseable {

    data class Reply(val status: Int, val body: String)

    data class Seen(
        val method: String,
        val path: String,
        val authorization: String?,
        val body: String,
    )

    private val socket = ServerSocket(0, 16, InetAddress.getByName("127.0.0.1"))
    private val replies = HashMap<String, Reply>()

    val seen = ArrayList<Seen>()

    val base: String
        get() = "http://127.0.0.1:${socket.localPort}/contract/3"

    init {
        kotlin.concurrent.thread(isDaemon = true, name = "local-service") { acceptLoop() }
    }

    fun reply(path: String, body: String, status: Int = 200) {
        replies[path] = Reply(status, body)
    }

    override fun close() {
        socket.close()
    }

    private fun acceptLoop() {
        while (!socket.isClosed) {
            val client = try {
                socket.accept()
            } catch (_: IOException) {
                return
            }
            try {
                client.use { serve(it) }
            } catch (_: IOException) {
                // A client that hung up is not a test failure; the next request is what matters.
            }
        }
    }

    private fun serve(client: Socket) {
        val input = BufferedInputStream(client.getInputStream())
        val requestLine = readLine(input) ?: return
        val parts = requestLine.split(' ')
        if (parts.size < 2) return
        val method = parts[0]
        val path = parts[1].substringBefore('?').substringAfterLast('/')

        val headers = HashMap<String, String>()
        while (true) {
            val line = readLine(input) ?: break
            if (line.isEmpty()) break
            val colon = line.indexOf(':')
            if (colon > 0) {
                headers[line.substring(0, colon).trim().lowercase()] = line.substring(colon + 1).trim()
            }
        }
        val length = headers["content-length"]?.toIntOrNull() ?: 0
        val body = if (length > 0) {
            val bytes = ByteArray(length)
            readFully(input, bytes)
            String(bytes, Charsets.UTF_8)
        } else {
            ""
        }
        synchronized(seen) {
            seen.add(Seen(method, path, headers["authorization"], body))
        }

        val reply = replies[path] ?: Reply(404, """{"error":"no such endpoint"}""")
        val payload = reply.body.toByteArray(Charsets.UTF_8)
        val out = client.getOutputStream()
        out.write(
            (
                "HTTP/1.1 ${reply.status} X\r\n" +
                    "Content-Type: application/json\r\n" +
                    "Content-Length: ${payload.size}\r\n" +
                    "Connection: close\r\n\r\n"
                ).toByteArray(Charsets.UTF_8),
        )
        out.write(payload)
        out.flush()
    }

    private fun readLine(input: InputStream): String? {
        val builder = StringBuilder()
        while (true) {
            val byte = input.read()
            if (byte < 0) return if (builder.isEmpty()) null else builder.toString()
            val char = byte.toChar()
            if (char == '\n') return builder.toString()
            if (char != '\r') builder.append(char)
        }
    }

    private fun readFully(input: InputStream, bytes: ByteArray) {
        var read = 0
        while (read < bytes.size) {
            val count = input.read(bytes, read, bytes.size - read)
            if (count < 0) return
            read += count
        }
    }
}

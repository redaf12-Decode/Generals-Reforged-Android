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
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.IOException

/**
 * The service contract: what each request carries and what each answer becomes.
 *
 * <p>The transport is recorded rather than mocked: every call is kept whole, so the assertions can
 * read the method, the URL, the headers and the body the API produced.  The wire itself is
 * [HttpTransportTest]'s subject - it runs the same transport against a real socket - so this class
 * covers only the contract, which is what would drift if the engine's client changed.
 *
 * <p>The shapes are the engine's own (`OnlineServices_Auth.cpp`, `OnlineServices_RoomsInterface.h`):
 * `result` as the `EAuthResponseResult` number, `lobbies` and `latencies` as parallel arrays, and
 * the refresh token inside the `RefreshToken` answer.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlineApiTest {

    private lateinit var transport: RecordingTransport
    private lateinit var api: OnlineApi

    @Before
    fun setUp() {
        transport = RecordingTransport()
        api = OnlineApi(BASE, transport = transport)
    }

    @Test
    fun aLoginCodeIsTheOneTheServiceIssued() {
        transport.reply("LoginCode", """{"success":true,"login_code":"ABC123"}""")

        assertEquals("ABC123", api.requestLoginCode())
        assertEquals("$BASE/LoginCode", transport.calls.single().url)
    }

    @Test
    fun aServiceThatRefusesACodeIsAFailureNotAnEmptyCode() {
        transport.reply("LoginCode", """{"success":false,"error":"try later"}""")

        val failure = failureOf { api.requestLoginCode() }
        assertEquals(200, failure.status)
        assertTrue(failure.message!!.contains("try later"))
    }

    @Test
    fun thePollReportsWaitingSuccessAndFailureAsTheEngineNumbersThem() {
        transport.reply("CheckLogin", """{"result":0}""")
        assertEquals(LoginResult.WAITING, api.checkLogin("ABC").result)

        transport.reply(
            "CheckLogin",
            """{"result":1,"session_token":"session","refresh_token":"refresh","user_id":42,"display_name":"Player"}""",
        )
        val approved = api.checkLogin("ABC")
        assertEquals(LoginResult.SUCCEEDED, approved.result)
        assertEquals(OnlineAccount(42, "Player", "refresh"), approved.account)

        transport.reply("CheckLogin", """{"result":2}""")
        assertEquals(LoginResult.FAILED, api.checkLogin("ABC").result)

        // Anything the engine does not name is "no such code yet", which is what keeps the poll
        // going while the player is still on the sign-in page.
        transport.reply("CheckLogin", """{"result":-1}""")
        assertEquals(LoginResult.CODE_INVALID, api.checkLogin("ABC").result)
    }

    @Test
    fun thePollSendsTheCodeTheClientIdAndTheBuildCrcsTheEngineSends() {
        transport.reply("CheckLogin", """{"result":0}""")

        api.checkLogin("ABC123")

        val request = transport.calls.single()
        assertEquals("POST", request.method)
        assertTrue(request.body.contains("\"code\":\"ABC123\""))
        assertTrue(request.body.contains("\"client_id\":\"${OnlineApi.CLIENT_ID}\""))
        assertTrue(request.body.contains("\"exe_crc\":0"))
        assertTrue(request.body.contains("\"ini_crc\":0"))
    }

    @Test
    fun aRefreshSendsTheStoredTokenAsABearerAndKeepsItWhenTheServiceDoesNotRotateIt() {
        transport.reply(
            "RefreshToken",
            """{"result":1,"session_token":"session","refresh_token":"","user_id":7,"display_name":"Kept"}""",
        )

        val account = api.refresh("stored-token")

        assertEquals("Bearer stored-token", transport.calls.single().headers["Authorization"])
        assertEquals(OnlineAccount(7, "Kept", "stored-token"), account)
    }

    @Test
    fun aRotatedRefreshTokenReplacesTheOneThatWasSent() {
        transport.reply(
            "RefreshToken",
            """{"result":1,"session_token":"session","refresh_token":"rotated","user_id":7,"display_name":"Kept"}""",
        )

        assertEquals("rotated", api.refresh("stored-token").refreshToken)
    }

    @Test
    fun aRefusedTokenIsAnErrorRatherThanAnAnonymousAccount() {
        transport.reply("RefreshToken", """{"result":2}""")

        val failure = failureOf { api.refresh("stored-token") }
        assertTrue(failure.refused)
    }

    /**
     * The reference client's hard-won fact, and the reason a sign-in here ever completes: while the
     * player is still on the service's page, every poll is answered HTTP 403 with `{"result":2}`.
     * That is an answer, not a transport failure - a client that threw on it gave up one second
     * after it opened the browser.
     */
    @Test
    fun aPollForACodeNobodyHasApprovedYetIsAnAnswerNotAFailure() {
        transport.reply("CheckLogin", """{"result":2}""", status = 403)

        val poll = api.checkLogin("ABC123")

        assertEquals(LoginResult.FAILED, poll.result)
        assertEquals(403, poll.httpStatus)
        assertFalse(poll.banned)
        assertNull(poll.account)
    }

    @Test
    fun aBanIsReportedWithTheServicesReason() {
        transport.reply(
            "CheckLogin",
            """{"result":2,"ban_reason":"cheating"}""",
            status = 423,
        )

        val poll = api.checkLogin("ABC123")

        assertTrue(poll.banned)
        assertEquals("cheating", poll.banReason)
        assertEquals(423, poll.httpStatus)
    }

    @Test
    fun theAlternateHostIsTriedWhenThePrimaryGivesNoAnswer() {
        transport.failingHosts += PRIMARY_HOST
        transport.reply("LoginCode", """{"success":true,"login_code":"FROM-ALT"}""", host = ALTERNATE_HOST)
        val api = OnlineApi(BASE, ALTERNATE, transport)

        assertEquals("FROM-ALT", api.requestLoginCode())
        assertEquals(
            listOf("$BASE/LoginCode", "$ALTERNATE/LoginCode"),
            transport.calls.map { it.url },
        )
    }

    @Test
    fun aReadableAnswerStopsTheFallbackEvenWhenItsStatusIsAnError() {
        transport.reply("CheckLogin", """{"result":2}""", status = 403)
        val api = OnlineApi(BASE, ALTERNATE, transport)

        api.checkLogin("ABC123")

        // One request: the 403 with a body is the service's word, so the second host is not asked.
        assertEquals(listOf("$BASE/CheckLogin"), transport.calls.map { it.url })
    }

    @Test
    fun aBanIsNotRetriedOnTheAlternateHost() {
        transport.reply("CheckLogin", """{"result":2,"ban_reason":"x"}""", status = 423)
        val api = OnlineApi(BASE, ALTERNATE, transport)

        assertTrue(api.checkLogin("ABC123").banned)
        assertEquals(1, transport.calls.size)
    }

    @Test
    fun theServiceConfigIsTheThreeFlagsThatChangeASession() {
        transport.reply(
            "ServiceConfig",
            """{"relay_all_traffic":true,"enable_host_migration":false,"use_mapped_port":true}""",
        )

        assertEquals(ServiceFlags(true, false, true), api.serviceConfig())
    }

    @Test
    fun theMessageOfTheDayIsKeptWhole() {
        transport.reply("MOTD", """{"MOTD":"Maintenance at 20:00 UTC"}""")

        assertEquals("Maintenance at 20:00 UTC", api.motd())
        transport.reply("MOTD", """{"MOTD":""}""")
        assertNull(api.motd())
    }

    @Test
    fun theChatRoomsAreTheOnesTheServiceNames() {
        transport.reply("Rooms", """{"rooms":[{"id":1,"name":"Lobby"},{"id":2,"name":"Clan"}]}""")

        assertEquals(listOf(ChatRoom(1, "Lobby"), ChatRoom(2, "Clan")), api.rooms())
    }

    @Test
    fun everyLobbyIsReadWithTheLatencyInTheParallelArray() {
        transport.reply(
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
        transport.reply(
            "Lobbies",
            """{"lobbies":[{"LobbyID":10,"MatchID":0,"Name":"Quiet","MaxPlayers":2}],"latencies":[]}""",
        )

        assertEquals(-1, api.lobbies().single().latencyMillis)
    }

    @Test
    fun anErrorStatusIsCarriedWithTheServicesOwnExplanation() {
        transport.reply("Lobbies", """{"error":"maintenance"}""", status = 503)

        val failure = failureOf { api.lobbies() }
        assertEquals(503, failure.status)
        assertTrue(failure.message!!.contains("maintenance"))
    }

    @Test
    fun anAnswerThatIsNotJsonIsAFailureRatherThanAnEmptyList() {
        transport.reply("Rooms", "<html>not json</html>")

        val failure = failureOf { api.rooms() }
        assertTrue(failure.unreadable)
        assertTrue(failure.message!!.contains("no readable body"))
    }

    @Test
    fun aServiceThatCannotBeReachedIsAFailureRatherThanAnEmptyAnswer() {
        transport.failWith = IOException("connect timed out")

        val failure = failureOf { api.rooms() }
        assertEquals(0, failure.status)
        assertTrue(failure.message!!.contains("connect timed out"))
    }

    @Test
    fun anAddressTheClientCannotUseIsRefusedBeforeARequestIsMade() {
        val failure = failureOf { OnlineApi("not an address", transport = transport).rooms() }
        assertEquals(0, failure.status)
        assertTrue(transport.calls.isEmpty())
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

    /** Keeps every request whole and answers from a table of canned replies. */
    private class RecordingTransport : HttpTransport {

        data class Call(
            val method: String,
            val url: String,
            val headers: Map<String, String>,
            val body: String,
        )

        val calls = ArrayList<Call>()
        var failWith: IOException? = null

        /** Hosts that do not answer at all, which is what the alternate host exists for. */
        val failingHosts = HashSet<String>()

        private val replies = HashMap<String, ArrayDeque<HttpResponse>>()

        fun reply(endpoint: String, body: String, status: Int = 200, host: String = PRIMARY_HOST) {
            replies.getOrPut("$host/$endpoint") { ArrayDeque() }.add(HttpResponse(status, body))
        }

        override fun get(url: String, headers: Map<String, String>): HttpResponse =
            respond("GET", url, headers, "")

        override fun post(url: String, body: String, headers: Map<String, String>): HttpResponse =
            respond("POST", url, headers, body)

        private fun respond(
            method: String,
            url: String,
            headers: Map<String, String>,
            body: String,
        ): HttpResponse {
            calls.add(Call(method, url, headers, body))
            failWith?.let { throw it }
            val host = java.net.URI(url).host
            if (host in failingHosts) throw IOException("$host: unreachable")
            val queue = replies["$host/${url.substringAfterLast('/')}"]
                ?: throw IOException("no reply for $url")
            return queue.removeFirst()
        }
    }

    private companion object {
        const val PRIMARY_HOST = "host"
        const val ALTERNATE_HOST = "alt"
        const val BASE = "https://$PRIMARY_HOST/contract/3"
        const val ALTERNATE = "https://$ALTERNATE_HOST/contract/3"
    }
}

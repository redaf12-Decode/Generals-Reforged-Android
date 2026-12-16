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
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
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
 * The Online page's behaviour, driven end to end without a screen.
 *
 * <p>The transport is a stub - the socket is not what is under test here, [OnlineApiTest] covers
 * that - but everything above it is the real code: the real store, the real API parsing, the real
 * controller.  The coroutine scope and the clock are injected so a whole sign-in runs in
 * milliseconds instead of the three minutes a player has.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlineControllerTest {

    @get:Rule
    val temporaryFolder = TemporaryFolder()

    private val transport = StubTransport()
    private val sealer = PassThroughSealer()
    private lateinit var store: OnlineAccountStore
    private lateinit var root: File
    private lateinit var controller: OnlineController

    private fun start(maxPolls: Int = MAX_POLLS) {
        val context = RuntimeEnvironment.getApplication()
        store = OnlineAccountStore(context, sealer)
        root = temporaryFolder.newFolder("Reforged")
        controller = OnlineController(
            context = context,
            store = store,
            transport = transport,
            userDataRoot = { root },
            clock = { FIXED_NOW },
            scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined),
            ioDispatcher = Dispatchers.Unconfined,
            // The stub stands in for the service; the app's own address is OnlineService's.
            apiBase = { BASE },
            pollIntervalMillis = 1L,
            maxPolls = maxPolls,
        )
    }

    @Test
    fun aRefreshReadsTheServerTheRoomsAndTheLobbiesInOnePass() {
        start()
        transport.reply("ServiceConfig", """{"relay_all_traffic":false,"enable_host_migration":true}""")
        transport.reply("MOTD", """{"MOTD":"Welcome"}""")
        transport.reply("Rooms", """{"rooms":[{"id":1,"name":"Lobby"}]}""")
        transport.reply(
            "Lobbies",
            """
            {"lobbies":[
              {"LobbyID":1,"MatchID":0,"Name":"Staging","MapName":"Tournament Desert",
               "NumCurrentPlayers":1,"MaxPlayers":4,"Region":"EU"},
              {"LobbyID":2,"MatchID":77,"Name":"Running","MapName":"Alpine Assault",
               "NumCurrentPlayers":3,"MaxPlayers":4,"Region":"US"}],
             "latencies":[120,45]}
            """.trimIndent(),
        )

        controller.refresh()

        val state = controller.state.value
        assertFalse(state.refreshing)
        assertNull(state.problem)
        assertTrue(state.server!!.reachable)
        assertEquals("Welcome", state.server!!.motd)
        assertEquals(ServiceFlags(relayAllTraffic = false, hostMigration = true, mappedPort = true), state.server!!.flags)

        val sessions = state.sessions!!
        assertEquals(listOf(ChatRoom(1, "Lobby")), sessions.chatRooms)
        assertEquals(listOf("Staging"), sessions.rooms.map { it.name })
        assertEquals(120, sessions.rooms.single().syncMillis)
        assertEquals(listOf(77L), sessions.matches.map { it.matchId })
        assertEquals(45, sessions.matches.single().syncMillis)
    }

    @Test
    fun theServiceAddressIsBuiltInRatherThanAskedFor() {
        start()

        // The page shows the host it is talking to, and it is the reference client's, not a field.
        assertEquals(BASE, controller.state.value.apiBase)
        assertEquals(
            OnlineService.CONTRACT,
            OnlineAccountStore(RuntimeEnvironment.getApplication()).apiBase(),
        )
    }

    @Test
    fun anUnreachableServiceIsReportedAndTheAccountSurvives() {
        start()
        store.saveAccount(OnlineAccount(7, "Kept", "stored-token"), FIXED_NOW)

        controller.refresh()

        val state = controller.state.value
        assertEquals(OnlineFailure.UNREACHABLE, state.problem?.kind)
        assertFalse(state.server!!.reachable)
        // The service being down is not the player unlinkng: the account stays, and stays sealed.
        assertEquals("Kept", state.account?.displayName)
        assertNotNull(store.account())
    }

    @Test
    fun aRefusedTokenUnlinksTheAccountAndItsGameCredentials() {
        start()
        store.saveAccount(OnlineAccount(7, "Gone", "stored-token"), FIXED_NOW)
        store.writeGameCredentials(root, "stored-token")
        transport.reply("ServiceConfig", "{}")
        transport.reply("MOTD", """{"MOTD":""}""")
        transport.reply("Rooms", """{"rooms":[]}""")
        transport.reply("Lobbies", """{"lobbies":[],"latencies":[]}""")
        transport.reply("RefreshToken", """{"result":2}""", status = 401)

        controller.refresh()

        assertEquals(OnlineFailure.LOGIN_FAILED, controller.state.value.problem?.kind)
        assertNull(controller.state.value.account)
        assertNull(store.account())
        assertFalse(store.credentialsFile(root)!!.exists())
    }

    @Test
    fun linkingStoresTheAccountAndHandsTheSessionToTheEngine() {
        start()
        transport.reply("LoginCode", """{"success":true,"login_code":"ABC123"}""")
        transport.reply("CheckLogin", """{"result":0}""")
        transport.reply(
            "CheckLogin",
            """{"result":1,"session_token":"session","refresh_token":"refresh-token","user_id":42,"display_name":"Player"}""",
            times = 2,
        )
        transport.reply("ServiceConfig", "{}")
        transport.reply("MOTD", """{"MOTD":""}""")
        transport.reply("Rooms", """{"rooms":[]}""")
        transport.reply("Lobbies", """{"lobbies":[],"latencies":[]}""")
        transport.reply(
            "RefreshToken",
            """{"result":1,"session_token":"session","refresh_token":"refresh-token","user_id":42,"display_name":"Player"}""",
        )

        controller.link()

        // The code is shown while the service still says "waiting".
        assertEquals("ABC123", (controller.state.value.link as LinkState.Waiting).code)

        val state = runBlocking {
            withTimeout(LINK_TEST_TIMEOUT) {
                controller.state.first { it.account != null }
            }
        }
        assertEquals(OnlineAccount(42, "Player", "refresh-token"), state.account)
        assertEquals(LinkState.Idle, state.link)
        assertEquals(FIXED_NOW, state.linkedAtMillis)

        val file = File(File(root, "GeneralsOnlineData"), "credentials.json")
        assertTrue("the engine must find the session", file.isFile)
        assertTrue(file.readText().contains("refresh-token"))
    }

    /**
     * The reference client's whole lesson: `{"result":2}` with HTTP 403 is what the service says to
     * every poll before the player finishes in the browser.  A client that treated it as a refusal
     * abandoned the sign-in one second in; this one waits out its window and then says so.
     */
    @Test
    fun aCodeNobodyHasApprovedYetIsWaitedOutRatherThanRefused() {
        start(maxPolls = 3)
        transport.reply("LoginCode", """{"success":true,"login_code":"ABC123"}""")
        transport.reply("CheckLogin", """{"result":2}""", status = 403)

        controller.link()

        runBlocking {
            withTimeout(LINK_TEST_TIMEOUT) {
                controller.state.first { it.problem != null }
            }
        }
        assertEquals(OnlineFailure.TIMED_OUT, controller.state.value.problem?.kind)
        assertEquals(3, transport.seen.count { it == "CheckLogin" })
        assertNull(controller.state.value.account)
        assertNull(store.account())
        assertFalse(File(File(root, "GeneralsOnlineData"), "credentials.json").exists())
    }

    @Test
    fun aBanEndsTheSignInAtOnceWithTheServicesReason() {
        start()
        transport.reply("LoginCode", """{"success":true,"login_code":"ABC123"}""")
        transport.reply("CheckLogin", """{"result":2,"ban_reason":"cheating"}""", status = 423)

        controller.link()

        runBlocking {
            withTimeout(LINK_TEST_TIMEOUT) {
                controller.state.first { it.problem != null }
            }
        }
        assertEquals(OnlineFailure.BANNED, controller.state.value.problem?.kind)
        assertEquals("cheating", controller.state.value.problem?.detail)
        assertEquals(LinkState.Idle, controller.state.value.link)
        // A ban is terminal: the poll stopped rather than spending the rest of the window.
        assertEquals(1, transport.seen.count { it == "CheckLogin" })
    }

    @Test
    fun comingBackFromTheBrowserCapturesTheSignInStraightAway() {
        start()
        transport.reply("LoginCode", """{"success":true,"login_code":"ABC123"}""")
        transport.reply("CheckLogin", """{"result":2}""", status = 403)
        transport.reply(
            "CheckLogin",
            """{"result":1,"session_token":"session","refresh_token":"refresh-token","user_id":42,"display_name":"Player"}""",
        )
        transport.reply("ServiceConfig", "{}")
        transport.reply("MOTD", """{"MOTD":""}""")
        transport.reply("Rooms", """{"rooms":[]}""")
        transport.reply("Lobbies", """{"lobbies":[],"latencies":[]}""")
        transport.reply(
            "RefreshToken",
            """{"result":1,"session_token":"session","refresh_token":"refresh-token","user_id":42,"display_name":"Player"}""",
        )

        controller.link()
        assertEquals(LinkState.Waiting("ABC123"), controller.state.value.link)

        controller.captureNow()

        val state = runBlocking {
            withTimeout(LINK_TEST_TIMEOUT) {
                controller.state.first { it.account != null }
            }
        }
        assertEquals(OnlineAccount(42, "Player", "refresh-token"), state.account)
        assertEquals(LinkState.Idle, state.link)
    }

    @Test
    fun cancellingASignInStopsThePollAndStoresNothing() {
        start()
        transport.reply("LoginCode", """{"success":true,"login_code":"ABC123"}""")
        transport.reply("CheckLogin", """{"result":0}""")

        controller.link()
        assertEquals(LinkState.Waiting("ABC123"), controller.state.value.link)

        controller.cancelLink()

        assertEquals(LinkState.Idle, controller.state.value.link)
        assertNull(controller.state.value.account)
    }

    @Test
    fun unlinkingForgetsTheAccountAndTheEnginesCopy() {
        start()
        store.saveAccount(OnlineAccount(7, "Player", "stored-token"), FIXED_NOW)
        store.writeGameCredentials(root, "stored-token")

        controller.unlink()

        assertNull(controller.state.value.account)
        assertNull(store.account())
        assertFalse(store.credentialsFile(root)!!.exists())
        assertEquals(OnlineFailure.NO_ACCOUNT, controller.state.value.problem?.kind)
    }

    @Test
    fun theSignInUrlIsTheServicesOwnPageWithTheCodeOnIt() {
        start()

        assertEquals(
            "https://www.playgenerals.online/login/?gamecode=ABC123",
            controller.signInUrl("ABC123"),
        )
    }

    /** Replies once per entry, in order; the last one repeats once the list is down to one. */
    private class StubTransport : HttpTransport {
        private val queues = HashMap<String, ArrayDeque<HttpResponse>>()
        val seen = ArrayList<String>()

        fun reply(path: String, body: String, status: Int = 200, times: Int = 1) {
            val queue = queues.getOrPut(path) { ArrayDeque() }
            repeat(times) { queue.add(HttpResponse(status, body)) }
        }

        override fun get(url: String, headers: Map<String, String>): HttpResponse {
            val path = url.substringAfterLast('/')
            seen.add(path)
            // No reply configured is a service that does not answer, not one that says "no".
            val queue = queues[path] ?: throw java.io.IOException("no such endpoint: $path")
            return if (queue.size > 1) queue.removeFirst() else queue.first()
        }

        override fun post(url: String, body: String, headers: Map<String, String>): HttpResponse =
            get(url, headers)
    }

    private class PassThroughSealer : SecretSealer {
        override fun seal(plain: String): String = "sealed:$plain"

        override fun open(sealed: String): String? =
            sealed.removePrefix("sealed:").takeIf { sealed.startsWith("sealed:") }
    }

    private companion object {
        const val BASE = "https://host/contract/3"
        const val FIXED_NOW = 1_700_000_000_000L
        const val LINK_TEST_TIMEOUT = 10_000L
        const val MAX_POLLS = 5
    }
}

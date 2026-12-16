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
import java.io.IOException

/**
 * The Online page's behaviour, driven end to end without a screen.
 *
 * <p>The transport and the pinger are stubs - the socket is not what is under test here,
 * [OnlineApiTest] covers the reading - but everything above them is the real code: the real store,
 * the real parsing, the real controller.  The scope, the dispatcher and the clock are injected so a
 * refresh runs to completion inside the test.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class OnlineControllerTest {

    @get:Rule
    val folder = TemporaryFolder()

    private val transport = StubTransport()
    private val pinger = StubPinger()
    private lateinit var store: OnlineServerStore
    private lateinit var controller: OnlineController

    private fun start() {
        start(OnlineSignInStore.of(null))
    }

    private fun start(signIn: OnlineSignInStore) {
        val context = RuntimeEnvironment.getApplication()
        store = OnlineServerStore(context)
        controller = OnlineController(
            context = context,
            store = store,
            api = OnlineApi(transport, BASE),
            pinger = pinger,
            signIn = signIn,
            clock = { FIXED_NOW },
            scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined),
            ioDispatcher = Dispatchers.Unconfined,
        )
    }

    @Test
    fun aRefreshReadsTheListAndMeasuresEveryServerOnIt() {
        start()
        transport.reply(TWO_SERVERS)
        pinger.reply("eu1.zerohour.gg", 38)
        pinger.reply("us1.zerohour.gg", 142)

        controller.refresh()

        val state = controller.state.value
        assertFalse(state.refreshing)
        assertNull(state.problem)
        assertTrue(state.read)
        assertEquals(listOf("eu1", "us1"), state.servers.map { it.name })
        assertEquals(listOf(38, 142), state.servers.map { it.pingMillis })
        // Nobody has chosen yet: the fastest usable one is offered.
        assertEquals("eu1", state.chosenName)
        assertEquals(9, state.servers.first().players)
        assertEquals(2, state.servers.first().games)
    }

    @Test
    fun aServerTheSiteCallsDownIsShownButNeverMeasuredOrChosen() {
        start()
        transport.reply(
            """[{"name":"down","host":"down.zerohour.gg","port":8095,"online":false},
                {"name":"up","host":"up.zerohour.gg","port":8095,"online":true}]""".trimIndent(),
        )
        pinger.reply("up.zerohour.gg", 60)

        controller.refresh()

        val state = controller.state.value
        assertEquals(listOf("down", "up"), state.servers.map { it.name })
        assertEquals(-1, state.servers.first().pingMillis)
        assertEquals("up", state.chosenName)
        assertEquals(listOf("up.zerohour.gg"), pinger.asked)
    }

    @Test
    fun theServerThePlayerUsedLastIsChosenOverAFasterOne() {
        start()
        store.rememberServer("us1")
        transport.reply(TWO_SERVERS)
        pinger.reply("eu1.zerohour.gg", 20)
        pinger.reply("us1.zerohour.gg", 200)

        controller.refresh()

        assertEquals("us1", controller.state.value.chosenName)
        assertEquals("us1", controller.state.value.chosen?.name)
    }

    @Test
    fun choosingAServerRemembersItForTheNextVisit() {
        start()
        transport.reply(TWO_SERVERS)
        pinger.reply("eu1.zerohour.gg", 20)
        pinger.reply("us1.zerohour.gg", 200)
        controller.refresh()

        controller.choose(controller.state.value.servers.last())

        assertEquals("us1", controller.state.value.chosenName)
        assertEquals("us1", store.lastServer())
    }

    @Test
    fun aSiteThatDoesNotAnswerIsReportedAsUnreachable() {
        start()
        transport.fail()

        controller.refresh()

        val state = controller.state.value
        assertEquals(OnlineFailure.UNREACHABLE, state.problem?.kind)
        assertTrue(state.servers.isEmpty())
        assertNull(state.chosenName)
        assertFalse(state.read)
    }

    @Test
    fun aStatusThatIsNotSuccessIsReportedWithTheStatus() {
        start()
        transport.reply("maintenance", status = 503)

        controller.refresh()

        assertEquals(OnlineFailure.HTTP_STATUS, controller.state.value.problem?.kind)
        assertEquals("HTTP 503", controller.state.value.problem?.detail)
    }

    @Test
    fun anAnswerThatIsNotAListIsUnreadableRatherThanUnreachable() {
        start()
        transport.reply("<html>blocked</html>")

        controller.refresh()

        assertEquals(OnlineFailure.BAD_RESPONSE, controller.state.value.problem?.kind)
    }

    @Test
    fun anEmptyListIsSaidSoRatherThanShownAsAnEmptyPage() {
        start()
        transport.reply("[]")

        controller.refresh()

        assertEquals(OnlineFailure.NO_SERVERS, controller.state.value.problem?.kind)
        assertTrue(controller.state.value.servers.isEmpty())
        assertTrue("the list was read, it was just empty", controller.state.value.read)
    }

    @Test
    fun thePageReadsTheListOnceAndKeepsItWhileThePlayerIsAway() {
        start()
        transport.reply(TWO_SERVERS)
        pinger.reply("eu1.zerohour.gg", 20)
        pinger.reply("us1.zerohour.gg", 40)

        controller.start()
        controller.start()

        // One read for the two starts: the list is the controller's, not the composition's.
        assertEquals(1, transport.seen.size)
    }

    @Test
    fun aSessionSignedInEarlierIsReadWhenThePageIsOpened() {
        val userData = folder.newFolder("user-data")
        writeToken(userData, "player@example.com")
        start(OnlineSignInStore.of(userData))
        transport.reply(TWO_SERVERS)
        pinger.reply("eu1.zerohour.gg", 38)

        controller.start()

        assertEquals("player@example.com", controller.state.value.signedInAs)
    }

    @Test
    fun aSessionSignedInWhileTheGameRanIsReadOnTheWayBack() {
        val userData = folder.newFolder("user-data")
        start(OnlineSignInStore.of(userData))
        transport.reply(TWO_SERVERS)
        controller.start()
        assertNull(controller.state.value.signedInAs)

        // The player signed in inside the game, which wrote the token: the launcher resumes on its
        // return to the foreground, and that is a refresh.
        writeToken(userData, "player@example.com")
        controller.refresh()

        assertEquals("player@example.com", controller.state.value.signedInAs)
    }

    @Test
    fun anInstallationWithNoSessionSaysSo() {
        start(OnlineSignInStore.of(null))
        transport.reply(TWO_SERVERS)

        controller.start()

        assertNull(controller.state.value.signedInAs)
    }

    @Test
    fun theAccountTheGameSignedInWithIsReadWithItsCard() {
        val userData = folder.newFolder("user-data")
        writeToken(userData, "player@example.com")
        writeStatus(userData, "state = signedin\nnick = Raptor\nrating = 1387\nwins = 74\nlosses = 54\n")
        start(OnlineSignInStore.of(userData))
        transport.reply(TWO_SERVERS)
        pinger.reply("eu1.zerohour.gg", 38)

        controller.start()

        val profile = controller.state.value.profile
        assertEquals(OnlineSignInState.SIGNED_IN, profile?.state)
        assertEquals("Raptor", profile?.nick)
        assertEquals(1387, profile?.rating)
        assertEquals("player@example.com", controller.state.value.signedInAs)
    }

    @Test
    fun aSignInThatFailedInsideTheGameIsReadOnTheWayBack() {
        val userData = folder.newFolder("user-data")
        start(OnlineSignInStore.of(userData))
        transport.reply(TWO_SERVERS)
        controller.start()
        assertNull(controller.state.value.profile)

        // The game's own login screen refused the account; the launcher says so rather than
        // promising a lobby the player never reached.
        writeStatus(userData, "state = failed\ncode = badpassword\n")
        controller.refresh()

        assertEquals(OnlineSignInState.FAILED, controller.state.value.profile?.state)
        assertEquals("badpassword", controller.state.value.profile?.code)
    }

    @Test
    fun aSignedOutPhoneShowsNoAccount() {
        val userData = folder.newFolder("user-data")
        writeStatus(userData, "state = signedout\n")
        start(OnlineSignInStore.of(userData))
        transport.reply(TWO_SERVERS)

        controller.start()

        assertEquals(OnlineSignInState.SIGNED_OUT, controller.state.value.profile?.state)
        assertNull(controller.state.value.profile?.nick)
        assertNull(controller.state.value.signedInAs)
    }

    private fun writeStatus(userData: File, text: String) {
        val file = File(File(userData, OnlineSignInStore.TOKEN_DIRECTORY), OnlineSignInStore.STATUS_FILE)
        file.parentFile?.mkdirs()
        file.writeText(text)
    }

    private fun writeToken(userData: File, login: String) {
        val file = File(File(userData, OnlineSignInStore.TOKEN_DIRECTORY), OnlineSignInStore.TOKEN_FILE)
        file.parentFile?.mkdirs()
        file.writeText("$login = 0123456789abcdef\n")
    }

    private class StubTransport : HttpTransport {
        private var answer: HttpResponse? = null
        private var broken = false
        val seen = ArrayList<String>()

        fun reply(body: String, status: Int = 200) {
            answer = HttpResponse(status, body)
        }

        fun fail() {
            broken = true
        }

        override fun get(url: String, headers: Map<String, String>): HttpResponse {
            seen.add(url)
            if (broken) throw IOException("no route to host")
            return answer ?: throw IOException("no answer configured")
        }

        override fun post(url: String, body: String, headers: Map<String, String>): HttpResponse =
            get(url, headers)
    }

    private class StubPinger : ServerPinger {
        private val answers = HashMap<String, Int>()
        val asked = ArrayList<String>()

        fun reply(host: String, millis: Int) {
            answers[host] = millis
        }

        override suspend fun ping(host: String, port: Int): Int {
            asked.add(host)
            return answers[host] ?: -1
        }
    }

    private companion object {
        const val BASE = "https://zerohour.gg/api/online/servers"
        const val FIXED_NOW = 1_700_000_000_000L
        const val TWO_SERVERS =
            """[{"name":"eu1","region":"eu","host":"eu1.zerohour.gg","port":8095,
                "players":9,"games":2,"queue":0,"online":true,"maintenance":false},
                {"name":"us1","region":"us","host":"us1.zerohour.gg","port":8095,
                "players":4,"games":1,"queue":0,"online":true,"maintenance":false}]"""
    }
}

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

import android.content.Context
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.cancel
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * The Online page's behaviour: read the site's servers, measure them, watch the phone's network.
 *
 * <p>Three jobs, and they are the same object because they answer one question - "can this phone
 * play online, and where".  The list is zerohour.gg's ([OnlineService.SERVERS]); the ping is this
 * phone's own; the network reading is the phone's half of the same picture, because a 5G phone on a
 * metered connection and a Wi-Fi phone on a validated one have different answers even when the site
 * is equally healthy.
 *
 * <p>Nothing here manages an account.  The account lives on zerohour.gg, and the page only offers
 * to open the site's own register and sign-in pages.  The host hands the signed-in account - and,
 * once, the password - to the game; this controller stores neither.  What the page shows of the
 * account is read from the files the game itself writes after a sign-in.
 *
 * <p>Every network call runs on [Dispatchers.IO] and every write to [state] happens on the scope's
 * dispatcher, so the page never observes a half-applied refresh.  The class holds no Compose state:
 * [state] is a [StateFlow] the host collects, which is what lets the whole thing be driven from a
 * test without a screen.
 */
internal class OnlineController(
    context: Context,
    private val store: OnlineServerStore = OnlineServerStore(context),
    private val api: OnlineApi = OnlineApi(),
    private val pinger: ServerPinger = TcpServerPinger(),
    /** Where the game's own record of a signed-in session is read; nothing here writes it. */
    private val signIn: OnlineSignInStore = OnlineSignInStore.ofPlatform(),
    private val clock: () -> Long = System::currentTimeMillis,
    private val scope: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate),
    /** Where the calls run.  A test passes its own, so a whole refresh can be driven without waiting. */
    private val ioDispatcher: CoroutineDispatcher = Dispatchers.IO,
) {

    private val _state = MutableStateFlow(OnlineUiState(chosenName = store.lastServer()))
    val state: StateFlow<OnlineUiState> = _state.asStateFlow()

    private val networkMonitor = NetworkMonitor(context) { snapshot ->
        // The callback arrives on a binder thread; the state is written on the scope's dispatcher.
        scope.launch { _state.update { it.copy(network = snapshot) } }
    }

    /** The page is on screen: start watching the radio and read the list once. */
    fun start() {
        networkMonitor.start()
        // A session can be signed in on this screen's own way in, so the answer is taken again every
        // time the page is opened rather than once per process.
        readSession()
        if (!_state.value.read && !_state.value.refreshing) {
            refresh()
        }
    }

    /** The page left the screen: stop watching, keep everything that was read. */
    fun stop() {
        networkMonitor.stop()
    }

    /** Reads the site's list and pings every server on it. */
    fun refresh() {
        if (_state.value.refreshing) return
        _state.update { it.copy(refreshing = true, problem = null) }
        scope.launch {
            val loaded = withContext(ioDispatcher) { load() }
            _state.update { current ->
                current.copy(
                    refreshing = false,
                    servers = loaded.servers,
                    chosenName = loaded.chosenName,
                    fetchedAtMillis = loaded.fetchedAtMillis,
                    fetchMillis = loaded.fetchMillis,
                    problem = loaded.problem,
                )
            }
            // Coming back from the game is a refresh, and a sign-in that just happened in it is the
            // one thing this page has to notice on the way back.
            readSession()
        }
    }

    /** The player picked [server]: remember it, and offer it first from now on. */
    fun choose(server: GameServer) {
        store.rememberServer(server.name)
        _state.update { it.copy(chosenName = server.name) }
    }

    fun close() {
        networkMonitor.stop()
        scope.cancel()
    }

    /**
     * Reads what the game left behind about the account, off the UI thread: three small files on
     * shared storage, and a phone that has to wake its storage is not a phone to block a frame on.
     * The readings come back together, so the page never draws a session, an account and a profile
     * that belong to different sign-ins.
     */
    private fun readSession() {
        scope.launch {
            val (session, account, profile) = withContext(ioDispatcher) {
                Triple(signIn.session(), signIn.account(), signIn.profile())
            }
            _state.update {
                if (it.signedInAs == session && it.account == account && it.profile == profile) {
                    it
                } else {
                    it.copy(signedInAs = session, account = account, profile = profile)
                }
            }
        }
    }

    /**
     * One refresh: the list, then a ping for every server the site says is up.
     *
     * <p>The pings run together rather than one after another - sixteen servers at three seconds
     * each would be a page that looks broken - and a server the site already reports as down or in
     * maintenance is not pinged at all: there is nothing to measure on a server that is not
     * accepting players.
     */
    private suspend fun load(): Loaded {
        val started = clock()
        val servers = try {
            api.servers()
        } catch (e: OnlineException) {
            return Loaded(emptyList(), null, 0L, 0L, problemFor(e))
        }
        val fetchMillis = clock() - started
        val pinged = withContext(ioDispatcher) {
            coroutineScope {
                servers.map { server ->
                    async {
                        if (server.listed) {
                            server.copy(pingMillis = pinger.ping(server.host, server.port))
                        } else {
                            server
                        }
                    }
                }.awaitAll()
            }
        }
        // A player's own pick is kept even when another server answers faster; only when it is gone
        // or silent does the fastest usable one take its place.
        val chosen = OnlineApi.pick(pinged, store.lastServer())
        val problem = if (pinged.isEmpty()) OnlineProblem(OnlineFailure.NO_SERVERS) else null
        return Loaded(pinged, chosen?.name, clock(), fetchMillis, problem)
    }

    private fun problemFor(e: OnlineException): OnlineProblem = when {
        // A site that answered with something unreadable is not a site that was unreachable, and
        // the player can act on the difference: one is a captive portal or a block page.
        e.unreadable -> OnlineProblem(OnlineFailure.BAD_RESPONSE, e.message.orEmpty())
        e.status == 0 -> OnlineProblem(OnlineFailure.UNREACHABLE, e.message.orEmpty())
        else -> OnlineProblem(OnlineFailure.HTTP_STATUS, "HTTP ${e.status}")
    }

    private data class Loaded(
        val servers: List<GameServer>,
        val chosenName: String?,
        val fetchedAtMillis: Long,
        val fetchMillis: Long,
        val problem: OnlineProblem?,
    )
}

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
import com.ports.zerohourreforged.GameBootstrap
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

/**
 * The Online page's behaviour: link an account, read the service, watch the phone's network.
 *
 * <p>Three jobs, and they are deliberately the same object because they answer the same question -
 * "can this phone play online, and as whom".  Linking writes the session to the engine's own
 * credentials file, so the account the launcher shows is the account the game starts with; the
 * service reading is what makes the sessions list and the server state real rather than decorative;
 * the network reading is the phone's half of the same picture, because a 5G phone on a metered
 * connection and a Wi-Fi phone on a validated one have different answers even when the service is
 * equally healthy.
 *
 * <p>The service is [OnlineService]'s: the player never types an address.  A sign-in is the
 * reference client's flow - ask the service for a code, send the player to the service's own page
 * with that code, and poll `CheckLogin` until the service says the code was approved - and the
 * polling is the capture: nothing is read out of the browser, and no password passes through this
 * app.
 *
 * <p>Every network call runs on [Dispatchers.IO] and every write to [state] happens on the scope's
 * dispatcher, so the page never observes a half-applied refresh.  The class holds no Compose state:
 * [state] is a [StateFlow] the host collects, which is what lets the whole thing be driven from a
 * test without a screen.
 */
internal class OnlineController(
    context: Context,
    private val store: OnlineAccountStore = OnlineAccountStore(context),
    private val transport: HttpTransport = UrlConnectionTransport(),
    private val userDataRoot: () -> File? = { GameBootstrap.userDataPath(context)?.let(::File) },
    private val clock: () -> Long = System::currentTimeMillis,
    private val scope: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate),
    /** Where the calls run.  A test passes its own, so a whole flow can be driven without waiting. */
    private val ioDispatcher: CoroutineDispatcher = Dispatchers.IO,
    /** Where the service is.  A test points it at its own stub; the app uses [OnlineAccountStore]. */
    private val apiBase: () -> String = store::apiBase,
    private val pollIntervalMillis: Long = POLL_INTERVAL_MILLIS,
    /** How many polls a sign-in gets before it is called off: three minutes at one a second. */
    private val maxPolls: Int = MAX_POLLS,
) {

    private val _state = MutableStateFlow(OnlineUiState())
    val state: StateFlow<OnlineUiState> = _state.asStateFlow()

    private val networkMonitor = NetworkMonitor(context) { snapshot ->
        // The callback arrives on a binder thread; the state is written on the scope's dispatcher.
        scope.launch { _state.update { it.copy(network = snapshot) } }
    }

    private var linkJob: Job? = null

    init {
        _state.update {
            it.copy(
                apiBase = apiBase(),
                account = store.account(),
                linkedAtMillis = store.linkedAtMillis(),
                credentialsPath = store.credentialsFile(userDataRoot())?.absolutePath,
            )
        }
    }

    /** The page is on screen: start watching the radio and read the service once. */
    fun start() {
        networkMonitor.start()
        if (_state.value.sessions == null && !_state.value.refreshing) {
            refresh()
        }
    }

    /** The page left the screen: stop watching, keep everything that was read. */
    fun stop() {
        networkMonitor.stop()
    }

    /** Reads the service: its state, the account behind the stored token, and the sessions. */
    fun refresh() {
        if (_state.value.refreshing) return
        val api = api()
        _state.update {
            it.copy(
                apiBase = apiBase(),
                refreshing = true,
                problem = null,
            )
        }
        scope.launch {
            val loaded = withContext(ioDispatcher) { load(api) }
            _state.update { current ->
                current.copy(
                    refreshing = false,
                    server = loaded.server,
                    sessions = loaded.sessions,
                    account = loaded.account ?: current.account,
                    linkedAtMillis = store.linkedAtMillis(),
                    credentialsPath = store.credentialsFile(userDataRoot())?.absolutePath,
                    problem = loaded.problem,
                )
            }
        }
    }

    /**
     * Starts the sign-in flow: ask the service for a code, then poll until it is approved.
     *
     * <p>The code goes to the browser, never to the player: the page opens
     * [OnlineService.signInUrl] the moment the code arrives, and the player only picks their
     * identity provider there.  Nothing is typed into this launcher and no credential is stored by
     * it - what is stored afterwards is the refresh token the service issues once it sees the code
     * approved.
     */
    fun link() {
        if (_state.value.link is LinkState.Waiting) return
        val api = api()
        _state.update {
            it.copy(
                apiBase = apiBase(),
                problem = null,
            )
        }
        linkJob?.cancel()
        linkJob = scope.launch {
            val code = try {
                withContext(ioDispatcher) { api.requestLoginCode() }
            } catch (e: OnlineException) {
                _state.update {
                    it.copy(link = LinkState.Idle, problem = OnlineProblem(OnlineFailure.LOGIN_CODE, detail(e)))
                }
                return@launch
            }
            _state.update { it.copy(link = LinkState.Waiting(code)) }
            poll(api, code)
        }
    }

    /**
     * Polls the waiting code once, now.
     *
     * <p>Called when the app comes back to the foreground: the player has just finished on the
     * service's page, so the answer is usually ready and waiting for the next tick would show them
     * a spinner for up to a second after they already know they signed in.
     */
    fun captureNow() {
        val waiting = _state.value.link as? LinkState.Waiting ?: return
        val api = api()
        scope.launch { pollOnce(api, waiting.code) }
    }

    /** Stops polling; nothing is stored and nothing is sent. */
    fun cancelLink() {
        linkJob?.cancel()
        linkJob = null
        _state.update { it.copy(link = LinkState.Idle) }
    }

    /** Forgets the account here and in the engine's credentials file. */
    fun unlink() {
        cancelLink()
        store.clearAccount()
        store.removeGameCredentials(userDataRoot())
        _state.update {
            it.copy(
                account = null,
                linkedAtMillis = 0L,
                credentialsPath = store.credentialsFile(userDataRoot())?.absolutePath,
                problem = OnlineProblem(OnlineFailure.NO_ACCOUNT),
            )
        }
    }

    /** The page a player approves [code] on: the service's own, with the code in the query. */
    fun signInUrl(code: String): String = OnlineService.signInUrl(code)

    fun close() {
        cancelLink()
        networkMonitor.stop()
        scope.cancel()
    }

    /**
     * Polls [code] until the service approves it, the window closes, or the account is banned.
     *
     * <p>Only [LoginResult.SUCCEEDED] and a ban end the flow early.  Everything else - including the
     * `FAILED` and the HTTP 403 the service answers every poll with while the player is still on its
     * page, and a dropped connection - is "not yet", which is what keeps the sign-in alive for the
     * minutes a real one takes.  The window is a poll count rather than a deadline so that it
     * measures the same thing whatever the phone's clock does, exactly as the reference counts its
     * own attempts.
     */
    private suspend fun poll(api: OnlineApi, code: String) {
        repeat(maxPolls) {
            delay(pollIntervalMillis)
            if (pollOnce(api, code)) return
        }
        _state.update {
            it.copy(link = LinkState.Idle, problem = OnlineProblem(OnlineFailure.TIMED_OUT))
        }
    }

    /** One poll.  Returns true when the flow is over, whatever the outcome. */
    private suspend fun pollOnce(api: OnlineApi, code: String): Boolean {
        val answer = try {
            withContext(ioDispatcher) { api.checkLogin(code) }
        } catch (e: OnlineException) {
            // A dropped connection in the middle of a sign-in is not a refusal: the player may still
            // be typing a password.  The window decides when to give up.
            return false
        }
        if (answer.banned) {
            _state.update {
                it.copy(link = LinkState.Idle, problem = OnlineProblem(OnlineFailure.BANNED, answer.banReason))
            }
            return true
        }
        val account = answer.account
        if (answer.result == LoginResult.SUCCEEDED && account != null) {
            finishLink(account)
            return true
        }
        return false
    }

    private fun api(): OnlineApi = OnlineApi(apiBase(), OnlineService.CONTRACT_ALTERNATE, transport)

    private fun finishLink(account: OnlineAccount) {
        // Two polls can answer at once - the loop's and a resume capture - and only one may store.
        if (_state.value.link !is LinkState.Waiting) return
        if (!store.saveAccount(account, clock())) {
            _state.update {
                it.copy(link = LinkState.Idle, problem = OnlineProblem(OnlineFailure.STORAGE))
            }
            return
        }
        val file = store.writeGameCredentials(userDataRoot(), account.refreshToken)
        _state.update {
            it.copy(
                link = LinkState.Idle,
                account = account,
                linkedAtMillis = store.linkedAtMillis(),
                credentialsPath = file?.absolutePath ?: store.credentialsFile(userDataRoot())?.absolutePath,
                problem = null,
            )
        }
        refresh()
    }

    /** One refresh, on the calling (IO) thread; returns what the page should now show. */
    private fun load(api: OnlineApi): Loaded {
        var problem: OnlineProblem? = null

        val serverStarted = clock()
        val server = try {
            val flags = api.serviceConfig()
            val motd = api.motd()
            ServerStatus(true, clock() - serverStarted, motd, flags, clock())
        } catch (e: OnlineException) {
            problem = problemFor(e)
            ServerStatus(false, clock() - serverStarted, null, null, clock())
        }

        val stored = store.account()
        var account: OnlineAccount? = null
        if (stored != null) {
            try {
                val verified = api.refresh(stored.refreshToken)
                account = verified
                if (verified.refreshToken != stored.refreshToken) {
                    // The service rotated the token; the engine's copy has to rotate with it.
                    store.saveAccount(verified, clock())
                    store.writeGameCredentials(userDataRoot(), verified.refreshToken)
                }
            } catch (e: OnlineException) {
                if (e.refused || e.status == HTTP_UNAUTHORIZED || e.status == HTTP_FORBIDDEN) {
                    store.clearAccount()
                    store.removeGameCredentials(userDataRoot())
                    problem = problem ?: OnlineProblem(OnlineFailure.LOGIN_FAILED, detail(e))
                } else {
                    // Unreachable or busy: the local account is still the player's, so it stays.
                    account = stored
                    problem = problem ?: problemFor(e)
                }
            }
        }

        val sessions = try {
            readSessions(api)
        } catch (e: OnlineException) {
            problem = problem ?: problemFor(e)
            null
        }

        return Loaded(server, sessions, problem, account)
    }

    private fun readSessions(api: OnlineApi): SessionSnapshot {
        val chatStarted = clock()
        val chatRooms = api.rooms()
        val chatMillis = clock() - chatStarted

        // Both the staging rooms and the matches come out of one `Lobbies` call, so they share one
        // measured fetch time; what differs per entry is the service's own sync figure.
        val listStarted = clock()
        val lobbies = api.lobbies()
        val listMillis = clock() - listStarted

        return SessionSnapshot(
            chatRooms = chatRooms,
            chatRoomsMillis = chatMillis,
            rooms = lobbies.filter { it.matchId == 0L }.map {
                StagingRoom(
                    name = it.name,
                    map = it.map,
                    players = it.players,
                    maxPlayers = it.maxPlayers,
                    region = it.region,
                    syncMillis = it.latencyMillis,
                    passworded = it.passworded,
                )
            },
            roomsMillis = listMillis,
            matches = lobbies.filter { it.matchId != 0L }.map {
                Match(
                    matchId = it.matchId,
                    name = it.name,
                    map = it.map,
                    players = it.players,
                    maxPlayers = it.maxPlayers,
                    region = it.region,
                    syncMillis = it.latencyMillis,
                )
            },
            matchesMillis = listMillis,
            fetchedAtMillis = clock(),
        )
    }

    private fun problemFor(e: OnlineException): OnlineProblem = when {
        // A host that answered with something unreadable is not a host that was unreachable, and
        // the player can act on the difference: one is a page between them and the service.
        e.unreadable -> OnlineProblem(OnlineFailure.BAD_RESPONSE, e.message.orEmpty())
        e.status == 0 -> OnlineProblem(OnlineFailure.UNREACHABLE, e.message.orEmpty())
        else -> OnlineProblem(OnlineFailure.HTTP_STATUS, detail(e))
    }

    private fun detail(e: OnlineException): String =
        if (e.status > 0) "HTTP ${e.status}" else e.message.orEmpty().take(MAX_DETAIL)

    private data class Loaded(
        val server: ServerStatus?,
        val sessions: SessionSnapshot?,
        val problem: OnlineProblem?,
        val account: OnlineAccount?,
    )

    private companion object {
        /** One poll a second, as the engine and the reference client do. */
        const val POLL_INTERVAL_MILLIS = 1_000L

        /** Three minutes at one poll a second: long enough to open a browser and sign in. */
        const val MAX_POLLS = 180

        const val HTTP_UNAUTHORIZED = 401
        const val HTTP_FORBIDDEN = 403
        const val MAX_DETAIL = 120
    }
}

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
    private val pollIntervalMillis: Long = POLL_INTERVAL_MILLIS,
    private val linkTimeoutMillis: Long = LINK_TIMEOUT_MILLIS,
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
                apiBase = store.apiBase(),
                signInPage = store.signInPage(),
                configured = OnlineEndpoint.isConfigured(store.apiBase()),
                account = store.account(),
                linkedAtMillis = store.linkedAtMillis(),
                credentialsPath = store.credentialsFile(userDataRoot())?.absolutePath,
            )
        }
    }

    /** The page is on screen: start watching the radio and read the service once. */
    fun start() {
        networkMonitor.start()
        if (_state.value.configured && _state.value.sessions == null && !_state.value.refreshing) {
            refresh()
        }
    }

    /** The page left the screen: stop watching, keep everything that was read. */
    fun stop() {
        networkMonitor.stop()
    }

    /** Reads the service: its state, the account behind the stored token, and the sessions. */
    fun refresh() {
        val base = store.apiBase()
        if (!OnlineEndpoint.isConfigured(base)) {
            _state.update {
                it.copy(
                    apiBase = "",
                    signInPage = store.signInPage(),
                    configured = false,
                    refreshing = false,
                    problem = OnlineProblem(OnlineFailure.NOT_CONFIGURED),
                )
            }
            return
        }
        if (_state.value.refreshing) return
        val api = OnlineApi(base, transport)
        _state.update {
            it.copy(
                apiBase = base,
                signInPage = store.signInPage(),
                configured = true,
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
     * Starts the sign-in flow: ask for a code, show it, and poll until it is approved.
     *
     * <p>The code is the engine's own flow (`LoginCode` then `CheckLogin`), so a player approves it
     * on the service's site in whatever browser they like - no password is ever typed into this
     * launcher and none is stored by it.
     */
    fun link() {
        if (_state.value.link is LinkState.Waiting) return
        val base = store.apiBase()
        if (!OnlineEndpoint.isConfigured(base)) {
            _state.update { it.copy(problem = OnlineProblem(OnlineFailure.NOT_CONFIGURED)) }
            return
        }
        val api = OnlineApi(base, transport)
        _state.update {
            it.copy(
                apiBase = base,
                signInPage = store.signInPage(),
                configured = true,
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

            var waitedMillis = 0L
            while (waitedMillis < linkTimeoutMillis) {
                delay(pollIntervalMillis)
                waitedMillis += pollIntervalMillis
                val poll = try {
                    withContext(ioDispatcher) { api.checkLogin(code) }
                } catch (e: OnlineException) {
                    if (e.status in 400..499) {
                        _state.update {
                            it.copy(link = LinkState.Idle, problem = OnlineProblem(OnlineFailure.LOGIN_FAILED, detail(e)))
                        }
                        return@launch
                    }
                    // A timeout or a 5xx is worth another poll: the player is still approving.
                    continue
                }
                when (poll.result) {
                    LoginResult.SUCCEEDED -> {
                        val account = poll.account
                        if (account != null) {
                            finishLink(account)
                            return@launch
                        }
                    }

                    LoginResult.FAILED -> {
                        _state.update {
                            it.copy(link = LinkState.Idle, problem = OnlineProblem(OnlineFailure.LOGIN_FAILED))
                        }
                        return@launch
                    }

                    // CODE_INVALID is the service's "not yet"; WAITING is its "still waiting".
                    LoginResult.CODE_INVALID, LoginResult.WAITING -> Unit
                }
            }
            _state.update {
                it.copy(link = LinkState.Idle, problem = OnlineProblem(OnlineFailure.LOGIN_CODE, "timed out"))
            }
        }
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

    /** Saves the addresses the player typed, then reads the service at the new one. */
    fun saveEndpoints(apiBase: String, signInPage: String) {
        store.saveEndpoints(apiBase, signInPage)
        _state.update {
            it.copy(
                apiBase = store.apiBase(),
                signInPage = store.signInPage(),
                configured = OnlineEndpoint.isConfigured(store.apiBase()),
                problem = null,
            )
        }
        if (_state.value.configured) {
            refresh()
        }
    }

    /** The page a player approves [code] on, or the service's root when no page is set. */
    fun signInUrl(code: String): String =
        OnlineEndpoint.signInWithCode(store.apiBase(), store.signInPage(), code)

    fun close() {
        cancelLink()
        networkMonitor.stop()
        scope.cancel()
    }

    private fun finishLink(account: OnlineAccount) {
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
                if (e.status == HTTP_UNAUTHORIZED || e.status == HTTP_FORBIDDEN) {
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

    private fun problemFor(e: OnlineException): OnlineProblem =
        if (e.status == 0) {
            OnlineProblem(OnlineFailure.UNREACHABLE, e.message.orEmpty())
        } else {
            OnlineProblem(OnlineFailure.HTTP_STATUS, detail(e))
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
        /** One poll a second, as the engine does; the page redraws only when something changes. */
        const val POLL_INTERVAL_MILLIS = 1_000L

        /** Long enough to find a phone, open a browser and sign in; short enough to give up. */
        const val LINK_TIMEOUT_MILLIS = 180_000L

        const val HTTP_UNAUTHORIZED = 401
        const val HTTP_FORBIDDEN = 403
        const val MAX_DETAIL = 120
    }
}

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

/**
 * What the Online page draws, as plain values.
 *
 * <p>Everything here is a snapshot: the controller replaces the whole [OnlineUiState] instead of
 * mutating it, so a frame can never show half of one refresh and half of the next.  No type in this
 * file touches Android, which is what lets the sync figures and the failure kinds be tested on the
 * build host.
 */

/** A signed-in player, as the service describes them. */
internal data class OnlineAccount(
    val userId: Long,
    val displayName: String,
    /** The long-lived token the engine's client stores as `credentials.json`. */
    val refreshToken: String,
)

/**
 * The `result` field of the service's login answer, as the engine numbers it.
 *
 * <p>Only [SUCCEEDED] ends a sign-in.  The service answers a code the site has not claimed yet with
 * [FAILED] (and HTTP 403) and one it has never seen with [CODE_INVALID], so both of those mean
 * "keep polling" until the window closes - a client that stopped on them would abandon every sign-in
 * one second after it opened the browser.
 */
internal enum class LoginResult {
    /** The code is not known to the service; keep polling. */
    CODE_INVALID,

    /** The code is valid and nobody has approved it yet; keep polling. */
    WAITING,

    /** Approved: [LoginPoll.account] is set. */
    SUCCEEDED,

    /** Not approved (yet), which is also the answer to every poll before the player signs in. */
    FAILED,
    ;

    companion object {
        fun of(raw: Int): LoginResult = when (raw) {
            0 -> WAITING
            1 -> SUCCEEDED
            2 -> FAILED
            else -> CODE_INVALID
        }
    }
}

/**
 * One `CheckLogin` answer.
 *
 * <p>[httpStatus] is kept because the status says things the body cannot: 423 is a ban with a
 * reason, while a 403 with [LoginResult.FAILED] is simply "nobody has approved this code yet".
 */
internal data class LoginPoll(
    val result: LoginResult,
    val account: OnlineAccount? = null,
    val httpStatus: Int = 0,
    val banned: Boolean = false,
    val banReason: String = "",
)

/** The parts of the service configuration worth showing a player. */
internal data class ServiceFlags(
    val relayAllTraffic: Boolean = false,
    val hostMigration: Boolean = true,
    val mappedPort: Boolean = true,
)

/** The service's own state, from one round of `ServiceConfig` and `MOTD`. */
internal data class ServerStatus(
    val reachable: Boolean,
    val roundTripMillis: Long,
    val motd: String? = null,
    val flags: ServiceFlags? = null,
    val checkedAtMillis: Long = 0L,
)

/** One chat channel from `Rooms`: the rooms a player sits in between matches. */
internal data class ChatRoom(val id: Int, val name: String)

/**
 * One entry of `Lobbies`, before it is known whether it has started.
 *
 * <p>A lobby with a [matchId] is a game in progress; one without is a staging room.  The split is
 * made by the controller, not here, so this type stays a plain reading of the response.
 */
internal data class LobbyRow(
    val lobbyId: Long,
    val matchId: Long,
    val name: String,
    val map: String,
    val players: Int,
    val maxPlayers: Int,
    val region: String,
    /** The service's latency for this lobby; -1 when it did not report one. */
    val latencyMillis: Int,
    val passworded: Boolean,
)

/**
 * One open staging room - a lobby that has not started - with the service's own sync figure.
 *
 * <p>[syncMillis] is the latency the service reports for that room, the same number the engine
 * shows in its lobby list; it is the room's measured round trip to its players, not this phone's
 * fetch time (that is [SessionSnapshot.roomsMillis]).
 */
internal data class StagingRoom(
    val name: String,
    val map: String,
    val players: Int,
    val maxPlayers: Int,
    val region: String,
    val syncMillis: Int,
    val passworded: Boolean,
)

/** One match in progress, with the service's per-match sync figure. */
internal data class Match(
    val matchId: Long,
    val name: String,
    val map: String,
    val players: Int,
    val maxPlayers: Int,
    val region: String,
    val syncMillis: Int,
)

/**
 * One round of `Rooms` and `Lobbies`, with the time each took.
 *
 * <p>The two durations are this phone's own round trips, measured around the request.  The
 * per-entry figures are the service's, which is the only party that can see every player in a room
 * or a match - so a room says both "the service syncs this room in 120 ms" and "this phone fetched
 * the list in 84 ms".
 */
internal data class SessionSnapshot(
    val chatRooms: List<ChatRoom> = emptyList(),
    val chatRoomsMillis: Long = 0L,
    val rooms: List<StagingRoom> = emptyList(),
    val roomsMillis: Long = 0L,
    val matches: List<Match> = emptyList(),
    val matchesMillis: Long = 0L,
    val fetchedAtMillis: Long = 0L,
)

/** Why something on the page could not be done, as a kind the page turns into its own wording. */
internal enum class OnlineFailure {
    /** Neither host answered: no network, both hosts filtered, TLS refused, timeout. */
    UNREACHABLE,

    /** The service answered, but not with a success status. */
    HTTP_STATUS,

    /** The service answered with something this client cannot read. */
    BAD_RESPONSE,

    /** The service would not issue a login code. */
    LOGIN_CODE,

    /** The login was refused, or the account is gone. */
    LOGIN_FAILED,

    /** The service banned this account and said why; no retry will change that. */
    BANNED,

    /** Nobody approved the code before the window closed. */
    TIMED_OUT,

    /** There is no account to act on. */
    NO_ACCOUNT,

    /** The token could not be kept: the device has no usable keystore. */
    STORAGE,
}

/** A failure plus the one piece of text that is worth showing verbatim (a status, a server reason). */
internal data class OnlineProblem(val kind: OnlineFailure, val detail: String = "")

/** The account-linking flow's state. */
internal sealed interface LinkState {
    data object Idle : LinkState

    /** The service issued [code]; the player approves it in a browser and this page polls. */
    data class Waiting(val code: String) : LinkState
}

/** The transport the phone is on, as far as the Online page cares. */
internal enum class NetworkKind { NONE, WIFI, CELLULAR, ETHERNET, VPN, OTHER }

/**
 * The phone's own connection, read at one instant.
 *
 * <p>The signal fields are nullable because each is only meaningful for one transport and each can
 * be refused by the platform: a Wi-Fi RSSI means nothing on a phone, and the cellular generation
 * needs a permission this launcher does not ask for.
 */
internal data class NetworkSnapshot(
    val kind: NetworkKind = NetworkKind.NONE,
    val validated: Boolean = false,
    val metered: Boolean = false,
    val downstreamKbps: Int = 0,
    val upstreamKbps: Int = 0,
    val wifiRssiDbm: Int? = null,
    val wifiLinkMbps: Int? = null,
    val cellularGeneration: String? = null,
    val cellularDbm: Int? = null,
)

/** Everything the Online page draws. */
internal data class OnlineUiState(
    val apiBase: String = OnlineService.CONTRACT,
    val account: OnlineAccount? = null,
    val linkedAtMillis: Long = 0L,
    val link: LinkState = LinkState.Idle,
    val server: ServerStatus? = null,
    val sessions: SessionSnapshot? = null,
    val network: NetworkSnapshot = NetworkSnapshot(),
    val refreshing: Boolean = false,
    val problem: OnlineProblem? = null,
    /** Where the engine will find the session, once one has been handed over. */
    val credentialsPath: String? = null,
)

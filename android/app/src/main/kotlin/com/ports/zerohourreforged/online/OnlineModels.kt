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
 * file touches Android, which is what lets the parsing, the picking and the failure kinds be tested
 * on the build host.
 */

/**
 * One game server, as the site lists it.
 *
 * <p>The site's own fields are `name`, `region`, `host`, `port`, `players`, `games`, `queue`,
 * `online` and `maintenance`; [pingMillis] is not the site's - it is this phone's own TCP connect
 * to [host]:[port], measured after the list is read, which is the one figure the site cannot know.
 *
 * <p>[pingMillis] is -1 when the server was not asked (it is down, or in maintenance) or did not
 * answer.  A server that answers is the only one worth offering: a listed-but-silent host is a
 * server the site has not noticed has stopped.
 */
internal data class GameServer(
    val name: String,
    val region: String = "",
    val host: String,
    val port: Int,
    val players: Int = 0,
    val games: Int = 0,
    val queue: Int = 0,
    val online: Boolean = false,
    val maintenance: Boolean = false,
    val pingMillis: Int = -1,
) {
    /** True when the site says it is up and this phone reached it. */
    val usable: Boolean get() = online && !maintenance && pingMillis >= 0

    /** True when the site says it is up, whatever this phone managed. */
    val listed: Boolean get() = online && !maintenance
}

/** Why something on the page could not be done, as a kind the page turns into its own wording. */
internal enum class OnlineFailure {
    /** The site did not answer: no network, TLS refused, timeout. */
    UNREACHABLE,

    /** The site answered, but not with a success status. */
    HTTP_STATUS,

    /** The site answered with something this client cannot read. */
    BAD_RESPONSE,

    /** The site answered with an empty list: every server is retired, or the list is being changed. */
    NO_SERVERS,
}

/** A failure plus the one piece of text that is worth showing verbatim (a status, a reason). */
internal data class OnlineProblem(val kind: OnlineFailure, val detail: String = "")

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

/**
 * What the game's own record says about the account: whether it signed in, and the card the server
 * gave it at that moment.
 *
 * <p>The launcher never asks the service anything about an account - the sign-in is the game's - so
 * this is a reading of the file the engine wrote on its way out of a sign-in, not a live session.
 * [updatedMillis] is when it was written, which is what makes "signed in" an honest statement about
 * a moment rather than about now.
 */
internal data class OnlineProfile(
    val state: OnlineSignInState,
    /** The account's nick as the server spells it, null before any sign-in on this phone. */
    val nick: String? = null,
    val accountId: Long? = null,
    /** The ladder rating the server gave the account, its Elo when the server keeps one. */
    val rating: Int? = null,
    val rank: Int? = null,
    val tier: String? = null,
    val games: Int? = null,
    val wins: Int? = null,
    val losses: Int? = null,
    /** The site's badges as the server words them ("s3 h t"). */
    val badges: String? = null,
    /** The address the game dialed, and the service's own name for it and the city it runs in. */
    val server: String? = null,
    val serverName: String? = null,
    val serverCity: String? = null,
    val updatedMillis: Long = 0L,
    /** A failed sign-in's code, and the service's own words when it gave any. */
    val code: String? = null,
    val reason: String? = null,
) {
    /** True when there is a card to draw: a signed-in account with a nick. */
    val hasCard: Boolean get() = state == OnlineSignInState.SIGNED_IN && !nick.isNullOrEmpty()

    /** True when the last sign-in this phone saw was refused. */
    val failed: Boolean get() = state == OnlineSignInState.FAILED
}

/** The three states the engine writes beside the account: it signed in, it failed, or it signed out. */
internal enum class OnlineSignInState { SIGNED_IN, SIGNED_OUT, FAILED }

/**
 * The account the launcher wrote into the game's own login file after the site's sign-in.
 *
 * <p>It is not a session: no token is implied.  The login is what the game's login screen selects
 * and what `-onlineuser` names; the nick is the profile the site showed, which the login screen
 * offers as the player's name.  A session exists only once the game has signed in and left a token.
 */
internal data class OnlineAccount(
    val login: String,
    val nick: String? = null,
)

/** Everything the Online page draws. */
internal data class OnlineUiState(
    /** The servers the site listed, in the site's order, each with this phone's ping. */
    val servers: List<GameServer> = emptyList(),
    /** The name of the server the player last used, or of the one [OnlineController] picked. */
    val chosenName: String? = null,
    /** When the list was read, and how long the read itself took. */
    val fetchedAtMillis: Long = 0L,
    val fetchMillis: Long = 0L,
    val network: NetworkSnapshot = NetworkSnapshot(),
    val refreshing: Boolean = false,
    val problem: OnlineProblem? = null,
    /**
     * The login whose session the game will resume, or null when this phone remembers none.  Read
     * from the game's own files: a sign-in happens on the service's login screen, in the game, and
     * what is left behind is a token.
     */
    val signedInAs: String? = null,
    /**
     * The account the launcher wrote into the game's login file after the site's sign-in.  It is
     * known before any game sign-in, which is what lets the page name the profile the game will
     * offer; a token is not implied and [signedInAs] stays null until the game has one.
     */
    val account: OnlineAccount? = null,
    /**
     * The account the game last signed in with, and the card the server gave it, as the game wrote
     * them down; null until the game has signed in on this phone.
     */
    val profile: OnlineProfile? = null,
) {
    /** The chosen server, when the site still lists it. */
    val chosen: GameServer? get() = servers.firstOrNull { it.name == chosenName }

    /** True once a list has been read, whatever it held. */
    val read: Boolean get() = fetchedAtMillis > 0L
}

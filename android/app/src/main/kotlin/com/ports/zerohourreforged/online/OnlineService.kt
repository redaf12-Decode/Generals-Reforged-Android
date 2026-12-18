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

import com.ports.zerohourreforged.LaunchArguments

/**
 * The site this build talks to, taken from the reference Android client.
 *
 * <p>Nothing here is written by the player and nothing is a contract API: the reference reads the
 * game servers from the site beside the release channel (`Servers.SERVERS_PATH` in
 * `GeneralsMD/Android/.../Servers.java`) and sends the player to the site's own pages for the
 * account.  There is no second service, and no address for a player to type.
 *
 * <p>The server list is the site's own answer, so a server added or retired on zerohour.gg appears
 * or disappears here with no build: [OnlineApi.servers] reads it and [OnlinePing] measures it.
 */
internal object OnlineService {

    /** The site: the launcher's release channel host, and the one that lists the game servers. */
    const val SITE = "https://zerohour.gg"

    /** Where the game servers and their state come from: a JSON array, as the reference reads it. */
    const val SERVERS = "$SITE/api/online/servers"

    /** Where an account is created. */
    const val REGISTER = "$SITE/register"

    /** Where a player signs in to the account they already have. */
    const val SIGN_IN = "$SITE/sign-in"

    /** The site's own list of servers, for a player who wants the page rather than this screen. */
    const val SERVERS_PAGE = "$SITE/servers"

    /**
     * The switches that start the game on [server]: the engine dials it and opens its online login.
     * [login] names the account whose session this phone remembers; [password] is supplied only on
     * the first start after the site sign-in, so the engine can sign in and save its own token.
     * Empty when the server has no address to dial.
     */
    fun switches(server: GameServer, login: String? = null, password: String? = null): String =
        LaunchArguments.onlineSwitches(server.host, server.port, login, password)
}

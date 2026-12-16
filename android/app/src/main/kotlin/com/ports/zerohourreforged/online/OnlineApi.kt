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

import org.json.JSONArray
import org.json.JSONException
import java.io.IOException

/**
 * The site's server list: one `GET`, one array, and the rules the reference applies to it.
 *
 * <p>`GET https://zerohour.gg/api/online/servers` answers an array of rows:
 *
 * ```json
 * [{"name":"eu1","region":"eu","host":"eu1.zerohour.gg","port":8095,
 *   "players":9,"games":2,"queue":0,"online":true,"maintenance":false}]
 * ```
 *
 * <p>The parsing is the reference's (`Servers.parse` in `GeneralsMD/Android/.../Servers.java`),
 * because its rules are what keeps a bad row from becoming a bad session: a row without a name, a
 * plain host or a usable port is dropped whole, so one broken entry hides one server instead of
 * failing the list.  The host is checked against a plain-host pattern because it ends up on the
 * game's command line.
 *
 * <p>There is no second service and no second host to fall back to: the site is one address, and a
 * site that cannot be reached is a problem the page reports as such.
 */
internal class OnlineApi(
    private val transport: HttpTransport = UrlConnectionTransport(),
    private val url: String = OnlineService.SERVERS,
) {

    /**
     * The servers the site lists, in its order.
     *
     * @throws OnlineException when the site did not answer, answered with a status that is not a
     *   success, or answered with something that is not a list of rows.
     */
    fun servers(): List<GameServer> {
        val response = try {
            transport.get(url)
        } catch (e: IOException) {
            throw OnlineException(0, e.message.orEmpty(), e)
        }
        if (response.status !in 200..299) {
            throw OnlineException(response.status, response.body.take(MAX_DETAIL))
        }
        return try {
            parse(response.body)
        } catch (e: JSONException) {
            throw OnlineException(0, "the list is not JSON: ${e.message}", e, unreadable = true)
        }
    }

    companion object {
        /** The most of a body worth keeping in a message. */
        private const val MAX_DETAIL = 160

        /**
         * The host that may be handed to a socket and to a command line: letters, digits, dots and
         * dashes only, so a row cannot smuggle a space or a scheme into either.
         */
        private val PLAIN_HOST = Regex("^[A-Za-z0-9.-]+$")

        /**
         * One array of rows into servers.
         *
         * <p>A row that is not an object, or whose name, host or port is unusable, is skipped: the
         * list is the site's, and one malformed row must not take the others with it.
         */
        fun parse(body: String): List<GameServer> {
            val rows = JSONArray(body)
            val servers = ArrayList<GameServer>(rows.length())
            for (i in 0 until rows.length()) {
                val row = rows.optJSONObject(i) ?: continue
                val name = row.optString("name").trim()
                val host = row.optString("host").trim()
                val port = row.optInt("port", 0)
                if (name.isEmpty() || !PLAIN_HOST.matches(host) || port !in 1..65535) continue
                servers.add(
                    GameServer(
                        name = name,
                        region = row.optString("region").trim(),
                        host = host,
                        port = port,
                        players = row.optInt("players", 0).coerceAtLeast(0),
                        games = row.optInt("games", 0).coerceAtLeast(0),
                        queue = row.optInt("queue", 0).coerceAtLeast(0),
                        online = row.optBoolean("online", false),
                        maintenance = row.optBoolean("maintenance", false),
                    ),
                )
            }
            return servers
        }

        /**
         * The server to start on: the one last played when it is usable, else the usable one with
         * the lowest ping, else null.
         *
         * <p>The reference's rule (`Servers.pick`): a remembered server wins even when another
         * answers faster, because a player who chose a region chose it for the people in it.
         */
        fun pick(servers: List<GameServer>, lastPlayed: String?): GameServer? {
            val usable = servers.filter { it.usable }
            if (lastPlayed != null) {
                usable.firstOrNull { it.name == lastPlayed }?.let { return it }
            }
            return usable.minByOrNull { it.pingMillis }
        }
    }
}

/** A request to the site that produced no usable answer, with the status when there was one. */
internal class OnlineException(
    val status: Int,
    message: String,
    cause: Throwable? = null,
    /** True when the site answered, but not with anything this client could read. */
    val unreadable: Boolean = false,
) : IOException(message, cause)

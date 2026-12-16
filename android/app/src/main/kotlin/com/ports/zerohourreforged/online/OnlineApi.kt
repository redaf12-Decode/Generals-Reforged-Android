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
import org.json.JSONObject
import java.io.IOException

/**
 * The lobby service's REST contract, as this launcher reads it.
 *
 * <p>The same endpoints, bodies and field names the engine's online client uses
 * (`GameNetwork/GeneralsOnline/OnlineServices_*.cpp`): `LoginCode`, `CheckLogin`, `RefreshToken`,
 * `ServiceConfig`, `MOTD`, `Rooms` and `Lobbies`.  Nothing is invented here - a field this client
 * does not need is not read, and a field the engine requires is sent even when this client has no
 * value for it.
 *
 * <p>Every call throws [OnlineException] on failure instead of returning null: a page that has to
 * distinguish "no answer" from "the service said no" needs the status, and the controller turns
 * that into the one line the player reads.
 */
internal class OnlineApi(
    base: String,
    private val transport: HttpTransport = UrlConnectionTransport(),
) {

    private val base: String = OnlineEndpoint.normalise(base)

    /** The service's name for this build's logic rate; see `NextGenMP_defines.h`. */
    private val clientId: String = CLIENT_ID

    /** `GET LoginCode`: the code a player types, or approves by opening the sign-in page. */
    fun requestLoginCode(): String {
        val json = objectFrom(get("LoginCode").body)
        if (!json.optBoolean("success", false)) {
            throw OnlineException(0, json.optString("error", "no login code"))
        }
        val code = json.optString("login_code")
        if (code.isEmpty()) throw OnlineException(0, "empty login code")
        return code
    }

    /**
     * `POST CheckLogin`: one poll of the sign-in flow.
     *
     * <p>`exe_crc` and `ini_crc` identify the game build to the service.  The launcher cannot
     * compute the engine's own CRCs - they are read out of the running executable and the loaded
     * `.ini` - so it sends zero, which the service treats as "unstated" for a client that is only
     * asking about an account.  The engine still sends the real values when it logs in itself.
     */
    fun checkLogin(code: String): LoginPoll {
        val body = JSONObject()
            .put("code", code)
            .put("client_id", clientId)
            .put("exe_crc", 0)
            .put("ini_crc", 0)
            .toString()
        val json = objectFrom(post("CheckLogin", body).body)
        val result = LoginResult.of(json.optInt("result", 2))
        return LoginPoll(result, accountFrom(json, ""))
    }

    /**
     * `POST RefreshToken`: the account behind a stored refresh token.
     *
     * <p>The service may or may not rotate the token; an empty `refresh_token` in the answer means
     * the one that was sent is still the current one, which is why [sent] is kept in that case.
     */
    fun refresh(sent: String): OnlineAccount {
        val response = post("RefreshToken", "", mapOf("Authorization" to "Bearer $sent"))
        val json = objectFrom(response.body)
        if (json.optInt("result", 2) != 1) throw OnlineException(0, "token refused")
        return accountFrom(json, sent) ?: throw OnlineException(0, "no session token")
    }

    /** `GET ServiceConfig`: the flags that decide how a session runs. */
    fun serviceConfig(): ServiceFlags {
        val json = objectFrom(get("ServiceConfig").body)
        return ServiceFlags(
            relayAllTraffic = json.optBoolean("relay_all_traffic", false),
            hostMigration = json.optBoolean("enable_host_migration", true),
            mappedPort = json.optBoolean("use_mapped_port", true),
        )
    }

    /** `GET MOTD`: the message of the day, or null when the service has none. */
    fun motd(): String? {
        val text = objectFrom(get("MOTD").body).optString("MOTD")
        return text.ifBlank { null }
    }

    /** `GET Rooms`: the chat channels. */
    fun rooms(): List<ChatRoom> {
        val json = objectFrom(get("Rooms").body)
        val rooms = json.optJSONArray("rooms") ?: return emptyList()
        val parsed = ArrayList<ChatRoom>(rooms.length())
        for (index in 0 until rooms.length()) {
            val entry = rooms.optJSONObject(index) ?: continue
            val name = entry.optString("name")
            if (name.isEmpty()) continue
            parsed.add(ChatRoom(entry.optInt("id", -1), name))
        }
        return parsed
    }

    /**
     * `GET Lobbies`: every open staging room and every match in progress.
     *
     * <p>`latencies` is a parallel array to `lobbies`, one figure per entry, which is the service's
     * own sync time for that room or match.  An entry with no figure is kept with -1 so the page
     * can say "not reported" instead of showing a zero that reads as instant.
     */
    fun lobbies(): List<LobbyRow> {
        val json = objectFrom(get("Lobbies").body)
        val lobbies = json.optJSONArray("lobbies") ?: return emptyList()
        val latencies = json.optJSONArray("latencies") ?: JSONArray()
        val parsed = ArrayList<LobbyRow>(lobbies.length())
        for (index in 0 until lobbies.length()) {
            val entry = lobbies.optJSONObject(index) ?: continue
            parsed.add(
                LobbyRow(
                    lobbyId = entry.optLong("LobbyID", -1L),
                    matchId = entry.optLong("MatchID", 0L),
                    name = entry.optString("Name"),
                    map = entry.optString("MapName"),
                    players = entry.optInt("NumCurrentPlayers", 0),
                    maxPlayers = entry.optInt("MaxPlayers", 0),
                    region = entry.optString("Region"),
                    latencyMillis = if (index < latencies.length()) {
                        latencies.optInt(index, -1)
                    } else {
                        -1
                    },
                    passworded = entry.optBoolean("IsPassworded", false),
                ),
            )
        }
        return parsed
    }

    private fun accountFrom(json: JSONObject, sent: String): OnlineAccount? {
        if (json.optInt("result", 2) != 1) return null
        val session = json.optString("session_token")
        if (session.isEmpty()) return null
        val userId = json.optLong("user_id", -1L)
        if (userId < 0) return null
        val rotated = json.optString("refresh_token")
        return OnlineAccount(
            userId = userId,
            displayName = json.optString("display_name").ifBlank { "—" },
            refreshToken = rotated.ifEmpty { sent },
        )
    }

    private fun get(path: String, headers: Map<String, String> = emptyMap()): HttpResponse {
        val url = requireUrl(path)
        val response = try {
            transport.get(url, headers)
        } catch (e: IOException) {
            throw OnlineException(0, e.message ?: "unreachable", e)
        }
        requireSuccess(response)
        return response
    }

    private fun post(path: String, body: String, headers: Map<String, String> = emptyMap()): HttpResponse {
        val url = requireUrl(path)
        val response = try {
            transport.post(url, body, headers)
        } catch (e: IOException) {
            throw OnlineException(0, e.message ?: "unreachable", e)
        }
        requireSuccess(response)
        return response
    }

    private fun requireUrl(path: String): String {
        val url = OnlineEndpoint.url(base, path)
        if (url.isEmpty()) throw OnlineException(0, "no address")
        return url
    }

    private fun requireSuccess(response: HttpResponse) {
        if (response.status !in 200..299) {
            throw OnlineException(response.status, response.body.take(MAX_DETAIL))
        }
    }

    private fun objectFrom(body: String): JSONObject = try {
        JSONObject(body)
    } catch (e: JSONException) {
        throw OnlineException(0, "malformed response", e)
    }

    companion object {
        /**
         * `GENERALS_ONLINE_CLIENT_ID` for this port: the engine's logic rate here is 30 Hz, so the
         * service is told `gen_online_30hz` - the same string the engine sends.
         */
        const val CLIENT_ID = "gen_online_30hz"

        /** How much of an error body is kept for the page; the rest is never drawn. */
        private const val MAX_DETAIL = 240
    }
}

/**
 * A failed call: [status] is the HTTP status, or 0 when the request never produced one.
 *
 * <p>An [IOException] so callers that already treat a dead network as an I/O failure - and the
 * coroutine machinery, which reports it as such - need no special case.
 */
internal class OnlineException(
    val status: Int,
    message: String,
    cause: Throwable? = null,
) : IOException(message, cause)

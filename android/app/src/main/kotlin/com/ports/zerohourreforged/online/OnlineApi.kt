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
 * <p><b>The body decides, the status annotates.</b>  This service answers a `CheckLogin` for a code
 * nobody has approved yet with HTTP 403 and a perfectly ordinary body (`{"result":2}`) - that is the
 * answer to every poll between opening the browser and the player finishing on the site.  Treating a
 * non-2xx status as a transport failure therefore aborts a sign-in one second in, which is exactly
 * the bug the reference client documents at length and fixed by parsing the body first and looking
 * at the status only to recognise a ban (423).  [OnlineException] is kept for the one case that is
 * genuinely a transport problem: no readable body from any host.
 *
 * <p><b>Two hosts, one service.</b>  The primary host is filtered on some networks while the
 * sign-in site stays reachable, so a request that produces no readable answer is retried once
 * against [OnlineService.CONTRACT_ALTERNATE] - the same fallback the reference performs.
 */
internal class OnlineApi(
    base: String,
    alternate: String? = null,
    private val transport: HttpTransport = UrlConnectionTransport(),
) {

    private val bases: List<String> = listOf(base, alternate.orEmpty())
        .map(OnlineEndpoint::normalise)
        .filter { it.isNotEmpty() }

    /** The service's name for this build's logic rate; see `NextGenMP_defines.h`. */
    private val clientId: String = CLIENT_ID

    /** `GET LoginCode`: the code the player approves on the service's own page. */
    fun requestLoginCode(): String {
        val answer = ok(exchange("LoginCode"))
        if (!answer.json.optBoolean("success", false)) {
            throw OnlineException(answer.status, answer.json.optString("error", "no login code"))
        }
        val code = answer.json.optString("login_code")
        if (code.isEmpty()) throw OnlineException(answer.status, "empty login code")
        return code
    }

    /**
     * `POST CheckLogin`: one poll of the sign-in flow.
     *
     * <p>Never throws for a refusal, a code the site has not claimed yet, or a ban: those are
     * answers, and the caller has to see them to keep waiting or to say why it stopped.  Only a
     * response with no readable body at all is a failure.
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
        val answer = exchange("CheckLogin", body)
        val banned = answer.status == HTTP_LOCKED
        return LoginPoll(
            result = LoginResult.of(answer.json.optInt("result", 2)),
            account = accountFrom(answer.json, ""),
            httpStatus = answer.status,
            banned = banned,
            banReason = if (banned) answer.json.optString("ban_reason") else "",
        )
    }

    /**
     * `POST RefreshToken`: the account behind a stored refresh token.
     *
     * <p>The service may or may not rotate the token; an empty `refresh_token` in the answer means
     * the one that was sent is still the current one, which is why [sent] is kept in that case.
     */
    fun refresh(sent: String): OnlineAccount {
        val answer = exchange("RefreshToken", "", mapOf("Authorization" to "Bearer $sent"))
        return accountFrom(answer.json, sent)
            ?: throw OnlineException(answer.status, "token refused", refused = true)
    }

    /** `GET ServiceConfig`: the flags that decide how a session runs. */
    fun serviceConfig(): ServiceFlags {
        val answer = ok(exchange("ServiceConfig"))
        return ServiceFlags(
            relayAllTraffic = answer.json.optBoolean("relay_all_traffic", false),
            hostMigration = answer.json.optBoolean("enable_host_migration", true),
            mappedPort = answer.json.optBoolean("use_mapped_port", true),
        )
    }

    /** `GET MOTD`: the message of the day, or null when the service has none. */
    fun motd(): String? {
        val text = ok(exchange("MOTD")).json.optString("MOTD")
        return text.ifBlank { null }
    }

    /** `GET Rooms`: the chat channels. */
    fun rooms(): List<ChatRoom> {
        val json = ok(exchange("Rooms")).json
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
        val json = ok(exchange("Lobbies")).json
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

    /**
     * One request, tried against every host in turn; [body] null means `GET`.
     *
     * <p>A host is given up on only when it produced nothing this client can read - no answer, or an
     * answer that is not JSON.  A readable answer, whatever its status, is the service's word and is
     * returned as it came.
     */
    private fun exchange(
        path: String,
        body: String? = null,
        headers: Map<String, String> = emptyMap(),
    ): Answer {
        val failures = ArrayList<String>(bases.size)
        var answeredUnreadably = false
        for (base in bases) {
            val url = OnlineEndpoint.url(base, path)
            if (url.isEmpty()) {
                failures.add("no address")
                continue
            }
            val response = try {
                if (body == null) transport.get(url, headers) else transport.post(url, body, headers)
            } catch (e: IOException) {
                failures.add(OnlineEndpoint.host(base) + ": " + (e.message ?: "unreachable"))
                continue
            }
            val json = try {
                JSONObject(response.body)
            } catch (e: JSONException) {
                answeredUnreadably = true
                failures.add(OnlineEndpoint.host(base) + ": HTTP " + response.status + ", no readable body")
                continue
            }
            return Answer(response.status, response.body, json)
        }
        throw OnlineException(
            status = 0,
            message = failures.joinToString("; ").ifEmpty { "no address" },
            unreadable = answeredUnreadably,
        )
    }

    /**
     * [answer] when the service said yes, a failure when it did not.
     *
     * <p>Every read below goes through this; `CheckLogin` and `RefreshToken` do not, because there
     * the body is the verdict and the status only adds a ban or a refusal to it.
     */
    private fun ok(answer: Answer): Answer {
        if (answer.status !in 200..299) {
            throw OnlineException(answer.status, answer.body.take(MAX_DETAIL))
        }
        return answer
    }

    private class Answer(val status: Int, val body: String, val json: JSONObject)

    companion object {
        /**
         * `GENERALS_ONLINE_CLIENT_ID` for this port: the engine's logic rate here is 30 Hz, so the
         * service is told `gen_online_30hz` - the same string the engine sends.
         */
        const val CLIENT_ID = "gen_online_30hz"

        /** HTTP 423: the service refuses this account with a reason, and no retry will change it. */
        private const val HTTP_LOCKED = 423

        /** How much of an error body is kept for the page; the rest is never drawn. */
        private const val MAX_DETAIL = 240
    }
}

/**
 * A failed call: [status] is the HTTP status that carried the answer, or 0 when no host produced one.
 *
 * <p>[refused] separates "the service answered no" from "the service did not answer": a token the
 * service rejected has to clear the stored account, while a host that never replied must not.
 *
 * <p>An [IOException] so callers that already treat a dead network as an I/O failure - and the
 * coroutine machinery, which reports it as such - need no special case.
 */
internal class OnlineException(
    val status: Int,
    message: String,
    cause: Throwable? = null,
    val refused: Boolean = false,
    /** True when a host answered, but not with anything this client could read. */
    val unreadable: Boolean = false,
) : IOException(message, cause)

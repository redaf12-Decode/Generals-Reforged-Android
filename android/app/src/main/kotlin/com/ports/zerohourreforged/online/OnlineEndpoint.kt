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

import java.net.URI
import java.net.URISyntaxException
import java.net.URLEncoder

/**
 * The lobby service's address, and the rule for turning it into a request URL.
 *
 * <p>The repository names no service.  The engine's online client takes its address from
 * `ZHR_ONLINE_API` and does nothing at all when that is unset; the launcher has the same contract
 * with one difference - it has a screen, so an unset address is a field the player fills in rather
 * than a silent no-op.  [normalise] is therefore the one place that decides what counts as an
 * address, and every request and every label goes through it.
 *
 * <p>Pure Kotlin (no `android.*`) on purpose: the rule is checked on the build host, not only on a
 * phone.  A base ends at the contract segment the service publishes, for example
 * `https://host/contract/3`; a path is appended below it.
 */
internal object OnlineEndpoint {

    /** What an unusable address normalises to; distinct from a valid address of length zero. */
    const val NONE = ""

    /**
     * [raw] as a usable base, or [NONE].
     *
     * <p>Trimmed and with trailing slashes removed.  Anything that is not an absolute `http` or
     * `https` URL with a host is rejected rather than guessed at: a typo has to be visible on the
     * page, not become a request to somewhere else.
     */
    fun normalise(raw: String?): String {
        val trimmed = raw?.trim().orEmpty()
        if (trimmed.isEmpty()) return NONE
        if (trimmed.any { it.isWhitespace() || it.code < 0x20 || it.code == 0x7f }) return NONE
        val uri = try {
            URI(trimmed)
        } catch (_: URISyntaxException) {
            return NONE
        }
        val scheme = uri.scheme?.lowercase() ?: return NONE
        // https only.  The manifest sets usesCleartextTraffic="false" behind a network security
        // config that permits no cleartext, so an http address would be accepted here and then
        // refused by the platform on the first request - a failure the player could not act on.
        // The engine's own client does not use this rule and is unaffected.
        if (scheme != "https") return NONE
        if (uri.host.isNullOrEmpty()) return NONE
        return trimmed.trimEnd('/')
    }

    fun isConfigured(base: String?): Boolean = normalise(base).isNotEmpty()

    /** [path] below [base], or [NONE] when there is no base to put it under. */
    fun url(base: String, path: String): String {
        val root = normalise(base)
        if (root.isEmpty()) return NONE
        return "$root/${path.trimStart('/')}"
    }

    /** The address as a player reads it: host and port, never the whole path. */
    fun host(base: String): String {
        val root = normalise(base)
        if (root.isEmpty()) return NONE
        val uri = try {
            URI(root)
        } catch (_: URISyntaxException) {
            return root
        }
        val host = uri.host ?: return root
        return if (uri.port > 0) "$host:${uri.port}" else host
    }

    /**
     * The page a player signs in on: [page] when it is a usable address, otherwise the service's own
     * root - the same pair the engine takes from `ZHR_ONLINE_LOGIN` and `ZHR_ONLINE_API`.
     */
    fun signIn(base: String, page: String): String {
        val explicit = normalise(page)
        if (explicit.isNotEmpty()) return explicit
        val root = normalise(base)
        if (root.isEmpty()) return NONE
        val uri = try {
            URI(root)
        } catch (_: URISyntaxException) {
            return NONE
        }
        val port = if (uri.port > 0) ":${uri.port}" else ""
        return "${uri.scheme}://${uri.host}$port/"
    }

    /** [signIn] with the code appended, the form the engine opens in the player's browser. */
    fun signInWithCode(base: String, page: String, code: String): String {
        val pageUrl = signIn(base, page)
        if (pageUrl.isEmpty() || code.isEmpty()) return pageUrl
        val separator = if (pageUrl.contains('?')) '&' else '?'
        return "$pageUrl${separator}gamecode=${URLEncoder.encode(code, "UTF-8")}"
    }
}

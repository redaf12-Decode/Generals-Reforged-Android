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

/**
 * A service address, and the rule for turning it into a request URL.
 *
 * <p>The addresses themselves are [OnlineService]'s, taken from the reference Android client; this
 * object only says what counts as one.  It still earns its place: the primary and the alternate host
 * both go through [normalise] before any request is built, so a malformed constant - or a
 * distributor's build-time override - is refused here instead of becoming a request to somewhere
 * else.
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
     * <p>Trimmed and with trailing slashes removed.  Anything that is not an absolute `https` URL
     * with a host is rejected rather than guessed at: the engine's own client would take an `http`
     * address, but this launcher's manifest sets `usesCleartextTraffic="false"` behind a network
     * security config that permits no cleartext, so such an address would be accepted here and then
     * refused by the platform on the first request - a failure nobody could act on.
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
        if (uri.scheme?.lowercase() != "https") return NONE
        if (uri.host.isNullOrEmpty()) return NONE
        return trimmed.trimEnd('/')
    }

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
}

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

import java.net.URLEncoder

/**
 * The lobby service this build talks to, taken from the reference Android client.
 *
 * <p>The addresses are the reference's own constants, not this fork's invention:
 * `GeneralsOnlineSession.API_BASE` and `API_BASE_ALT` in the GeneralsX Android port
 * (`GeneralsZH-Port`, `app/src/main/java/com/generalsx/zerohour/GeneralsOnlineSession.java`) and
 * `LOGIN_URL_FMT` in its `GeneralsOnlineActivity`.  That client is the one whose sign-in works
 * against the live service, so its addresses are the ones to use; nothing here is typed by the
 * player, and no screen offers a field for it.
 *
 * <p>The engine keeps its own copy of the same pair in `ZHR_ONLINE_API` and `ZHR_ONLINE_LOGIN`,
 * which [OnlineSettings] fills from here - one source, so the launcher and the game cannot end up
 * on two different services.
 */
internal object OnlineService {

    /**
     * The contract base: `API_BASE` in the reference.  The trailing segment is the contract
     * version the service publishes, and every endpoint hangs below it.
     */
    const val CONTRACT = "https://api.playgenerals.online/env/prod/contract/1"

    /**
     * The same service on the alternate host (`API_BASE_ALT` in the reference).
     *
     * <p>It exists because the primary host is filtered on some ISPs and in some regions while the
     * sign-in site stays reachable, so the reference falls back to it whenever the primary gives no
     * readable answer.  [OnlineApi] tries it in that case and only in that case.
     */
    const val CONTRACT_ALTERNATE = "https://api-ru.playgenerals.online/env/prod/contract/1"

    /**
     * The page a player approves a code on (`LOGIN_URL_FMT` in the reference, without the code).
     *
     * <p>A web page, not a screen of this app: the account is the player's own, and the sign-in
     * happens with the identity provider they already trust there.
     */
    const val SIGN_IN_PAGE = "https://www.playgenerals.online/login/"

    /** The hosts, primary first: the order the reference tries them in. */
    val hosts: List<String> = listOf(CONTRACT, CONTRACT_ALTERNATE)

    /**
     * The page for [code], in the exact form the reference opens it: the code travels as the
     * `gamecode` query parameter, which is what the site hands back to the service.
     */
    fun signInUrl(code: String): String {
        if (code.isEmpty()) return SIGN_IN_PAGE
        return "$SIGN_IN_PAGE?gamecode=${URLEncoder.encode(code, "UTF-8")}"
    }
}

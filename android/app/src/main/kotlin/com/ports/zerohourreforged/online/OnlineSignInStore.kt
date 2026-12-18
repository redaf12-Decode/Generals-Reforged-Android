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

import android.os.Environment
import com.ports.zerohourreforged.AppStorage
import java.io.File

/**
 * Whether this phone already holds a signed-in session, read from the files the game writes.
 *
 * <p>The sign-in happens on the game's own login screen, or on the site's page whose account and
 * password the launcher hands to the game once; the password is never stored here.  What the game
 * does keep, at a successful sign-in, is the session token the service handed it -
 * `GeneralsOnline/OnlineTokens.ini`, keyed by
 * the login, beside the login name it remembers in `GameSpyLogin.ini`.  Those two files are the
 * launcher's only evidence, and reading them is what lets the page say "signed in as ..." and start
 * the game straight into the lobby instead of promising a login screen the player has already seen.
 *
 * <p>The reading follows the engine's own `UserPreferences` format: one `key = value` per line,
 * trimmed, empty keys and values skipped.  A token file with no non-empty value is a file with
 * nothing remembered, which is what the engine writes when the player signs out.
 *
 * <p>[profile] reads the other file the engine writes there, `LauncherOnline.ini`: the state of the
 * last sign-in and the card the server handed the account with it.  It is what lets the page show
 * who is signed in and how the account stands, rather than only that a token exists.
 */
internal class OnlineSignInStore(
    private val loginFile: File?,
    private val tokenFile: File?,
    private val statusFile: File?,
) {

    /**
     * The account the game last signed in with, as the engine wrote it down, or null when it never
     * wrote anything on this phone.  A file the engine cannot write (no storage, an older build)
     * answers null rather than an empty profile, so the page can tell "nothing yet" from "signed out".
     */
    fun profile(): OnlineProfile? {
        // the engine's keys are its own spelling (serverName, signedin): the lookup is case-blind
        val keys = values(statusFile).associate { it.first.lowercase() to it.second }
        val state = when (keys["state"]?.lowercase()) {
            "signedin" -> OnlineSignInState.SIGNED_IN
            "signedout" -> OnlineSignInState.SIGNED_OUT
            "failed" -> OnlineSignInState.FAILED
            else -> return null
        }
        return OnlineProfile(
            state = state,
            nick = keys["nick"]?.takeIf { it.isNotEmpty() },
            accountId = keys["id"]?.toLongOrNull(),
            // the server keeps one scale or the other: Elo where it has it, the older rating otherwise
            rating = keys["rating"]?.toIntOrNull() ?: keys["elo"]?.toIntOrNull(),
            rank = keys["rank"]?.toIntOrNull(),
            tier = keys["tier"]?.takeIf { it.isNotEmpty() },
            games = keys["games"]?.toIntOrNull(),
            wins = keys["wins"]?.toIntOrNull(),
            losses = keys["losses"]?.toIntOrNull(),
            badges = keys["badges"]?.takeIf { it.isNotEmpty() },
            server = keys["server"]?.takeIf { it.isNotEmpty() },
            serverName = keys["servername"]?.takeIf { it.isNotEmpty() },
            serverCity = keys["servercity"]?.takeIf { it.isNotEmpty() },
            updatedMillis = keys["updated"]?.toLongOrNull() ?: 0L,
            code = keys["code"]?.takeIf { it.isNotEmpty() },
            reason = keys["reason"]?.takeIf { it.isNotEmpty() },
        )
    }

    /**
     * The account the game's login file names, whether or not it has a token: the login the login
     * screen will select and the profile it will offer.  The launcher writes this file when the
     * player signs in on the site, so the page can name the profile before the game has run.
     */
    fun account(): OnlineAccount? {
        val entries = values(loginFile)
        val login = entries.firstOrNull { it.first.equals(LAST_LOGIN_KEY, ignoreCase = true) }?.second
            ?: return null
        if (login.isBlank()) {
            return null
        }
        val lastName = entries.firstOrNull { it.first.equals(LAST_NAME_KEY, ignoreCase = true) }?.second
        val nicks = entries.firstOrNull { it.first.equals(NICK_PREFIX + login, ignoreCase = true) }?.second
        val nick = lastName?.takeIf { it.isNotEmpty() }
            ?: nicks?.split(',')?.firstOrNull()?.trim()?.takeIf { it.isNotEmpty() }
        return OnlineAccount(login, nick)
    }

    /**
     * The login whose session is remembered, or null when there is none.  The login the engine last
     * used is preferred, so the page names the account that will be resumed; a token for some other
     * login still counts, because the game will resume that one.
     */
    fun session(): String? {
        val tokens = values(tokenFile)
        if (tokens.isEmpty()) {
            return null
        }
        val last = values(loginFile).firstOrNull { it.first.equals(LAST_LOGIN_KEY, ignoreCase = true) }?.second
        if (last != null) {
            tokens.firstOrNull { it.first.equals(last, ignoreCase = true) }?.let { return it.first }
        }
        return tokens.first().first
    }

    private fun values(file: File?): List<Pair<String, String>> {
        if (file == null || !file.isFile) {
            return emptyList()
        }
        val lines = try {
            file.readLines()
        } catch (e: java.io.IOException) {
            return emptyList()
        }
        return lines.mapNotNull { line ->
            val separator = line.indexOf('=')
            if (separator < 0) {
                return@mapNotNull null
            }
            val key = line.substring(0, separator).trim()
            val value = line.substring(separator + 1).trim()
            if (key.isEmpty() || value.isEmpty()) null else key to value
        }
    }

    companion object {
        /** The folder the engine keeps its online session files in. */
        const val TOKEN_DIRECTORY = "GeneralsOnline"

        /** The session tokens, one per login, written at sign-in and erased at sign-out. */
        const val TOKEN_FILE = "OnlineTokens.ini"

        /** The account's own card and the state of the last sign-in, written beside the tokens. */
        const val STATUS_FILE = "LauncherOnline.ini"

        /** The engine's remembered logins; its `lastEmail` names the account it will resume. */
        const val LOGIN_FILE = "GameSpyLogin.ini"

        private const val LAST_LOGIN_KEY = "lastEmail"
        private const val LAST_NAME_KEY = "lastName"
        private const val NICK_PREFIX = "nick_"

        /** The store over the engine's user-data folder, as `AppStorage` lays it out. */
        fun of(userDataRoot: File?): OnlineSignInStore = OnlineSignInStore(
            userDataRoot?.let { File(it, LOGIN_FILE) },
            userDataRoot?.let { File(File(it, TOKEN_DIRECTORY), TOKEN_FILE) },
            userDataRoot?.let { File(File(it, TOKEN_DIRECTORY), STATUS_FILE) },
        )

        /** The store over this phone's own user-data folder; it remembers nothing without storage. */
        fun ofPlatform(): OnlineSignInStore = of(Environment.getExternalStorageDirectory()?.let(AppStorage::userDataRoot))
    }
}

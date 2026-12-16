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

import android.content.Context

/**
 * The one thing the launcher remembers about Online: which server the player used last.
 *
 * <p>Nothing else is kept.  There is no address to store - the site is [OnlineService.SITE] - and
 * no account to store, because the account is the player's on zerohour.gg and the game signs in to
 * it itself.  What is left is the reference's `onlineServer` preference: the name of the server the
 * player picked, so the next visit starts on the same one rather than on whichever answers fastest.
 *
 * <p>A name, not an index: the site's list is ordered by the site, and an index would silently
 * start pointing at a different server the day a row is added above it.
 */
internal class OnlineServerStore(context: Context) {

    private val preferences =
        context.applicationContext.getSharedPreferences(FILE, Context.MODE_PRIVATE)

    /** The server the player used last, or null when they never picked one. */
    fun lastServer(): String? = preferences.getString(KEY_LAST_SERVER, null)?.takeIf { it.isNotBlank() }

    /** Remembers [name] as the server the player used last. */
    fun rememberServer(name: String) {
        preferences.edit().putString(KEY_LAST_SERVER, name).apply()
    }

    private companion object {
        const val FILE = "online"
        const val KEY_LAST_SERVER = "last_server"
    }
}

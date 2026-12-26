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

package com.ports.zerohourreforged.update

import android.content.Context

/**
 * What the launcher remembers about updates: the file it last read, when, and what the player has
 * already been told.
 *
 * <p>Three values, each with one job. The body is kept so a phone that starts without a network
 * still draws the update it already knows about, instead of an empty screen until a request
 * succeeds. The time is kept so opening the launcher ten times does not mean ten requests. The
 * dismissed `versionCode` is kept so "Later" is answered once per release rather than on every
 * start - and a newer release asks again, because it is a different release.
 *
 * <p>Only a release newer than the running APK is ever stored: the body is written when a check
 * answered with a release and dropped when a check said the APK is current.
 */
internal class UpdateStore(context: Context) {

    private val preferences =
        context.applicationContext.getSharedPreferences(FILE, Context.MODE_PRIVATE)

    /** The update file's body as it was last read, or null when it was never read. */
    fun releaseBody(): String? = preferences.getString(KEY_RELEASE, null)?.takeIf { it.isNotBlank() }

    /** Keeps [body], so a later start can draw the release it describes without a request. */
    fun rememberRelease(body: String) {
        preferences.edit().putString(KEY_RELEASE, body).apply()
    }

    /** Forgets the release, for a check that found nothing newer. */
    fun forgetRelease() {
        preferences.edit().remove(KEY_RELEASE).apply()
    }

    /** When the file was last read, or 0 when it never was. */
    fun lastCheckAt(): Long = preferences.getLong(KEY_CHECKED_AT, 0L)

    fun rememberCheck(at: Long) {
        preferences.edit().putLong(KEY_CHECKED_AT, at).apply()
    }

    /** The release the player answered "Later" to, or 0 when they answered nothing yet. */
    fun dismissedVersionCode(): Long = preferences.getLong(KEY_DISMISSED, 0L)

    fun dismiss(versionCode: Long) {
        preferences.edit().putLong(KEY_DISMISSED, versionCode).apply()
    }

    private companion object {
        const val FILE = "update"
        const val KEY_RELEASE = "release"
        const val KEY_CHECKED_AT = "checked_at"
        const val KEY_DISMISSED = "dismissed"
    }
}

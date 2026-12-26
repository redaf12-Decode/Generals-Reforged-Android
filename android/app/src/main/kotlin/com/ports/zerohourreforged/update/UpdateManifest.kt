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

import org.json.JSONException
import org.json.JSONObject
import java.net.URI

/**
 * One published release, as the update file describes it.
 *
 * <p>The file is a single object, written by hand or by the release job, and it is the whole
 * contract between publishing a build and telling the players about it:
 *
 * ```json
 * {"versionCode":10566,"versionName":"V1.3","apkUrl":"https://.../Generals.apk",
 *  "sha256":"ee65...","notes":"What changed.","notesAr":"ما الذي تغيّر."}
 * ```
 *
 * <p>[versionCode] is the only field the decision is made on, because it is the one number that
 * always increases and is already baked into the APK by the build. A name is for reading, and a
 * release that renames itself must not look newer or older than it is. [sha256] is kept for the
 * player and for a future in-app installer; opening the download in a browser leaves the check to
 * Android's own package installer, which refuses an APK whose signature does not match.
 *
 * @param versionCode the release's `versionCode`, greater than the installed one to be offered.
 * @param versionName the release's name as the player should read it.
 * @param apkUrl the address the APK is downloaded from; http or https only.
 * @param sha256 the APK's digest, or empty when the file does not publish one.
 * @param notes what changed, in English.
 * @param notesAr the same in Arabic, or empty when the file has no translation.
 */
internal data class UpdateManifest(
    val versionCode: Long,
    val versionName: String,
    val apkUrl: String,
    val sha256: String,
    val notes: String,
    val notesAr: String,
) {

    /**
     * What changed, in the language the launcher is drawing in.
     *
     * <p>An Arabic screen falls back to the English notes rather than to nothing: a release note
     * the publisher has not translated yet still says more than an empty dialog.
     */
    fun notesFor(arabic: Boolean): String = if (arabic && notesAr.isNotEmpty()) notesAr else notes
}

/**
 * Reads the update file, and refuses anything that is not a complete, usable release.
 *
 * <p>The file is untrusted input that arrives over the network, so every field is checked before it
 * is used: a body that is not JSON, a missing or fractional `versionCode`, and a download address
 * that is not http or https all read as "there is no release to offer". The alternative - offering
 * a half-read release - would put a dialog in front of the player with a button that cannot work.
 */
internal object UpdateManifestReader {

    /**
     * [body] as a release, or null when it is not one.
     *
     * <p>Unknown fields are ignored rather than rejected, so the file can grow - a size, a release
     * date, a minimum Android version - without breaking the launchers already installed.
     */
    fun read(body: String): UpdateManifest? {
        val json = try {
            JSONObject(body)
        } catch (e: JSONException) {
            return null
        }
        val versionCode = readVersionCode(json) ?: return null
        val apkUrl = json.optString("apkUrl").trim()
        if (!isDownloadAddress(apkUrl)) {
            return null
        }
        val versionName = json.optString("versionName").trim().ifEmpty { versionCode.toString() }
        return UpdateManifest(
            versionCode = versionCode,
            versionName = versionName,
            apkUrl = apkUrl,
            sha256 = json.optString("sha256").trim().lowercase(),
            notes = json.optString("notes").trim(),
            notesAr = json.optString("notesAr").trim(),
        )
    }

    /**
     * The release's `versionCode`, or null when the field is missing or is not a whole number.
     *
     * <p>A number and a string of digits are both accepted, because hand-edited JSON quotes its
     * numbers often enough. `1.5` is not a version code: `JSONObject` hands it back as a `Double`,
     * and truncating it to `1` would ship a release the phone already has.
     */
    private fun readVersionCode(json: JSONObject): Long? {
        val value = json.opt("versionCode") ?: return null
        val code = when (value) {
            is Number -> {
                val number = value.toDouble()
                if (!number.isFinite() || number != Math.floor(number) || number > Long.MAX_VALUE) {
                    return null
                }
                value.toLong()
            }

            is String -> value.trim().toLongOrNull()
            else -> null
        } ?: return null
        return code.takeIf { it > 0 }
    }

    /**
     * Whether [url] is somewhere a browser can be sent.
     *
     * <p>The address is handed to the platform's `ACTION_VIEW`, so the scheme is what decides which
     * application opens it: anything but http or https could be a `file:` or an `intent:` the update
     * file has no business naming.
     */
    private fun isDownloadAddress(url: String): Boolean {
        if (url.isEmpty()) {
            return false
        }
        return try {
            val uri = URI(url)
            (uri.scheme == "https" || uri.scheme == "http") && !uri.host.isNullOrEmpty()
        } catch (e: Exception) {
            false
        }
    }
}

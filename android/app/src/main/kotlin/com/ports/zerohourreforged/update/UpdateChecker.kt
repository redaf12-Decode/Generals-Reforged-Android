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

import com.ports.zerohourreforged.BuildConfig
import com.ports.zerohourreforged.online.HttpTransport
import com.ports.zerohourreforged.online.UrlConnectionTransport
import java.io.IOException

/**
 * Where the update file is read from.
 *
 * <p>The address is a build value, so a distributor's own releases are a `ZH_UPDATE_URL` at build
 * time and never a source change. With nothing set, the build points at the releases repository
 * this launcher is published from - `RedaF12/Generals--Reforged--Releases`, where the `Release`
 * release holds the APKs: one small JSON file on `main`, which is what a release rewrites and what
 * every installed phone reads.
 */
internal object UpdateSource {

    /** The file a build without `ZH_UPDATE_URL` reads. */
    const val DEFAULT_URL =
        "https://raw.githubusercontent.com/RedaF12/Generals--Reforged--Releases/main/Update.json"

    /** The file this build reads. */
    fun url(): String = BuildConfig.UPDATE_JSON_URL.trim().ifEmpty { DEFAULT_URL }
}

/** What one check decided. */
internal sealed interface UpdateCheck {

    /**
     * A release newer than the installed APK is published.
     *
     * <p>[body] is the file's own text, kept so the release can be drawn again from storage without
     * a second request - including by the next start of the launcher.
     */
    data class Available(val manifest: UpdateManifest, val body: String) : UpdateCheck

    /** The installed APK is the newest published one, or newer. */
    data object UpToDate : UpdateCheck

    /**
     * The file could not be read or was not a release.
     *
     * <p>Carried as a value rather than thrown: a phone with no network, a repository that is down
     * and a file somebody broke all mean the same thing to the launcher - say nothing and ask
     * again later - and none of them may disturb the screen the player is on.
     */
    data class Failed(val reason: String) : UpdateCheck
}

/**
 * Reads the update file and compares it with the installed APK.
 *
 * <p>The comparison is on `versionCode` alone, and only a strictly greater one counts: an APK
 * reinstalled from an older branch must not be told to "update" to a build it already had, and a
 * file that has not been rewritten yet must not offer the release the player is running.
 *
 * @param transport the client the file is read with; the real one in the application, a stubbed or
 *   local one in the tests.
 * @param url the file's address.
 * @param installedVersionCode the `versionCode` of the APK doing the asking.
 */
internal class UpdateChecker(
    private val transport: HttpTransport = UrlConnectionTransport(
        connectTimeoutMillis = 4_000,
        readTimeoutMillis = 6_000,
    ),
    private val url: String = UpdateSource.url(),
    private val installedVersionCode: Long = BuildConfig.VERSION_CODE.toLong(),
) {

    /** Reads the file once and decides.  Never throws: every failure is an [UpdateCheck.Failed]. */
    fun check(): UpdateCheck {
        val response = try {
            transport.get(url)
        } catch (e: IOException) {
            return UpdateCheck.Failed(e.message.orEmpty())
        }
        if (response.status !in 200..299) {
            return UpdateCheck.Failed("HTTP ${response.status}")
        }
        val manifest = UpdateManifestReader.read(response.body)
            ?: return UpdateCheck.Failed("the answer is not an update file")
        return if (manifest.versionCode > installedVersionCode) {
            UpdateCheck.Available(manifest, response.body)
        } else {
            UpdateCheck.UpToDate
        }
    }
}

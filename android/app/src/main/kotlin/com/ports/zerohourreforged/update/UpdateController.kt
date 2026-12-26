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
import com.ports.zerohourreforged.BuildConfig
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch

/**
 * What the launcher draws about updates: the release that is published, and whether to say so.
 *
 * <p>[showDialog] is separate from [manifest] on purpose. A player who answered "Later" has been
 * told; the release is still there, so the Home page keeps offering it, but the dialog does not
 * reopen until a newer release appears.
 *
 * @param manifest the published release, or null when there is nothing newer than this APK.
 * @param showDialog whether the release should be announced in a dialog the player has not answered.
 */
internal data class UpdateUiState(
    val manifest: UpdateManifest? = null,
    val showDialog: Boolean = false,
)

/**
 * The update check: read the release file, keep the answer, and tell the player once per release.
 *
 * <p>It runs when the launcher opens, never on a timer: the launcher is open for a few seconds at a
 * time, and a release is news within a day rather than within a minute. Two limits keep it cheap
 * and quiet - a request at most every [CHECK_INTERVAL_MILLIS], and a failure that changes nothing
 * on screen, because an update check that cannot reach its file is not something the player has to
 * deal with before playing.
 *
 * <p>The last release read is kept in [UpdateStore], so a phone that starts without a network still
 * draws the update it already knows about, and so an Activity that is recreated - a language change
 * does that - finds the release instead of an empty page.
 *
 * <p>Every network call runs on [dispatcher] and the result is published to [state] from there;
 * nothing here touches Compose state, so the whole thing is drivable from a test without a screen.
 *
 * @param store what the installation remembers between starts.
 * @param installedVersionCode the `versionCode` of the running APK; only a greater release counts.
 * @param check one read of the release file, already reduced to a decision.
 * @param now the clock, so the interval can be tested without waiting.
 * @param dispatcher where the check runs; the launcher passes the default, a test passes an
 *   immediate one.
 */
internal class UpdateController(
    context: Context,
    private val store: UpdateStore = UpdateStore(context),
    private val installedVersionCode: Long = BuildConfig.VERSION_CODE.toLong(),
    private val check: () -> UpdateCheck = UpdateChecker()::check,
    private val now: () -> Long = System::currentTimeMillis,
    dispatcher: CoroutineDispatcher = Dispatchers.IO,
) {

    private val scope = CoroutineScope(SupervisorJob() + dispatcher)

    private val _state = MutableStateFlow(UpdateUiState())
    val state: StateFlow<UpdateUiState> = _state.asStateFlow()

    /** The check in flight, or null.  Read and written on the caller's thread (the UI thread). */
    private var running: Job? = null

    /**
     * Called when the launcher opens: draw what was already read, then read the file if it is time.
     *
     * <p>The stored release is published first and synchronously, so the page shows the update on
     * its first frame rather than after a request that may never finish.
     */
    fun start() {
        store.releaseBody()?.let(UpdateManifestReader::read)?.let(::publish)
        if (running?.isActive == true || !isDue()) {
            return
        }
        running = scope.launch {
            val result = try {
                check()
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                UpdateCheck.Failed(e.message.orEmpty())
            }
            store.rememberCheck(now())
            when (result) {
                is UpdateCheck.Available -> {
                    store.rememberRelease(result.body)
                    publish(result.manifest)
                }

                UpdateCheck.UpToDate -> {
                    store.forgetRelease()
                    _state.value = UpdateUiState()
                }

                // A check that failed leaves the screen as it was: the release already drawn is
                // still the newest one this installation knows about.
                is UpdateCheck.Failed -> Unit
            }
        }
    }

    /** The player answered "Later": do not reopen the dialog for this release. */
    fun dismiss() {
        val manifest = _state.value.manifest ?: return
        store.dismiss(manifest.versionCode)
        _state.value = _state.value.copy(showDialog = false)
    }

    /** The Activity is going away: stop the check in flight. */
    fun close() {
        scope.cancel()
    }

    private fun publish(manifest: UpdateManifest) {
        if (manifest.versionCode <= installedVersionCode) {
            // The player has installed it since it was stored; the file is not news any more.
            store.forgetRelease()
            _state.value = UpdateUiState()
            return
        }
        _state.value = UpdateUiState(
            manifest = manifest,
            showDialog = manifest.versionCode != store.dismissedVersionCode(),
        )
    }

    private fun isDue(): Boolean {
        val last = store.lastCheckAt()
        return last <= 0L || now() - last >= CHECK_INTERVAL_MILLIS
    }

    private companion object {
        /** How long a read of the release file stays good enough. */
        const val CHECK_INTERVAL_MILLIS = 6L * 60L * 60L * 1000L
    }
}

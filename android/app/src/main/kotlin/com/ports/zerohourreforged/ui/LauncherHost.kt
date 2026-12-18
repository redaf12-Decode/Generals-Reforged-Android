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

package com.ports.zerohourreforged.ui

import android.content.Intent
import android.net.Uri
import android.util.Log
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import com.ports.zerohourreforged.AppLanguage
import com.ports.zerohourreforged.DisplayResolution
import com.ports.zerohourreforged.GraphicsBackendValue
import com.ports.zerohourreforged.GraphicsSettings
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.online.GameServer
import com.ports.zerohourreforged.online.OnlineController
import com.ports.zerohourreforged.online.OnlineService
import com.ports.zerohourreforged.ui.screens.launcher.LauncherScreen
import com.ports.zerohourreforged.ui.screens.launcher.LauncherStatus
import com.ports.zerohourreforged.ui.screens.launcher.LauncherUiState
import com.ports.zerohourreforged.ui.theme.AppearanceMode
import com.ports.zerohourreforged.ui.theme.AppearanceStore
import com.ports.zerohourreforged.ui.theme.ThemeStyle
import com.ports.zerohourreforged.ui.theme.ZeroHourTheme
import com.ports.zerohourreforged.ui.theme.enableEdgeToEdgeWindow

/**
 * The bridge between the Java [android.app.Activity] that owns the launcher's logic and the
 * Compose screen that draws it.
 *
 * <p>It exists because `setContent` takes a `@Composable` lambda, which Java cannot construct. The
 * Activity creates one host, calls [install] once in `onCreate`, then calls [render] whenever its
 * own state changes. The Activity keeps every decision; this class only forwards taps and holds
 * the values Compose observes.
 *
 * <p>Appearance is the one piece of state this class owns rather than the Activity. It is read from
 * [AppearanceStore] when the tree is installed and written back when the player changes it; both
 * values are observed, so a change repaints the whole tree without the Activity recreating itself.
 */
class LauncherHost(
    private val activity: ComponentActivity,
    private val callbacks: Callbacks,
) {

    private companion object {
        /** The same tag every startup stage logs under, so one `logcat -s` shows the whole path. */
        const val TAG = "GeneralsAndroid"
    }

    /** What a tap on the launcher means; implemented by the Activity. */
    interface Callbacks {
        fun onSelectFolder()

        /** The base game is installed somewhere else: pick that folder. */
        fun onSelectGeneralsFolder()

        fun onLaunchGame()
        fun onClearFolder()
        fun onShowRequirements()
        fun onShowLogs()

        /**
         * Starts the game online, with [switches] as its arguments (`-online host:port -onlinelogin`,
         * plus `-onlineuser <login>` when this phone remembers a session): the player is in the Online
         * page and the server they picked is the one to dial.
         */
        fun onLaunchGameOnline(switches: String)

        /** The shortcut-button switch was flipped; the Activity persists it and tells the game. */
        fun onTouchButtonsChange(enabled: Boolean)

        /** The floating-toolbox switch was flipped; the Activity persists it for the current game. */
        fun onToolboxChange(enabled: Boolean)

        /** Open the full-screen Touch Controls Editor. */
        fun onOpenTouchEditor()

        /** Throw the touch layout away and return to the default one. Already confirmed. */
        fun onResetTouchLayout()

        /** The diagnostic overlay's switch was flipped; the Activity creates or deletes its marker. */
        fun onTouchDebugChange(enabled: Boolean)

        /** A different graphics backend was chosen; the Activity persists it for the next launch. */
        fun onGraphicsBackendChange(backend: String)

        /** A graphics test was asked for; the Activity runs that backend's probe and returns. */
        fun onTestGraphics(backend: String)
    }

    init {
        Log.i(TAG, "LauncherHost: created")
    }

    private var state by mutableStateOf(LauncherUiState())
    private var appearance by mutableStateOf(AppearanceStore.mode(activity))
    private var dynamicColor by mutableStateOf(AppearanceStore.dynamicColor(activity))
    private var themeStyle by mutableStateOf(AppearanceStore.themeStyle(activity))
    private var battleBackdrop by mutableStateOf(AppearanceStore.battleBackdrop(activity))
    private var language by mutableStateOf(AppLanguage.current(activity))

    /** The two touchscreen switches, read by the Activity from the same stores the game reads. */
    private var touchButtonsEnabled by mutableStateOf(false)
    private var toolboxEnabled by mutableStateOf(false)
    private var touchDebugEnabled by mutableStateOf(false)
    private var touchDebugAvailable by mutableStateOf(false)

    /** The compiled graphics backend and its last test report. */
    private var graphicsBackend by mutableStateOf(GraphicsSettings.backend(activity))

    /** The saved render size: [DisplayResolution.AUTO] or a mode's key. */
    private var graphicsResolution by mutableStateOf(GraphicsSettings.resolution(activity))
    private var graphicsResults by mutableStateOf(readGraphicsResults(activity))

    /** The backend whose test is in flight, or null.  Set here so the row says "testing" at once. */
    private var graphicsTesting by mutableStateOf<String?>(null)

    /**
     * The Online page's controller: the site's servers and the phone's network.
     *
     * <p>Owned here rather than by the page, because the list outlives the page - a player reads it,
     * leaves for the Graphics tab and comes back to the same list and the same chosen server - and
     * because the chosen server belongs to the installation, not to one composition.  The page
     * starts and stops only the network reading, which is the one part that should not run behind
     * another screen.
     */
    private val online = OnlineController(activity.applicationContext)

    /**
     * The server whose start waits for the player to come back from the site's sign-in page.
     *
     * <p>Signed out, "Sign in and start" opens the browser; the launcher then leaves the foreground.
     * The first resume after that is the player coming back, and it is the moment the game starts -
     * before any later resume, so a game that is already running cannot be started twice.
     */
    private var pendingOnlineStart: GameServer? = null

    /**
     * The failure the player has to acknowledge, or null.
     *
     * <p>Held here rather than raised with the platform's `AlertDialog` so the error is drawn by the
     * same design system as the screen behind it, and so it cannot outlive the Activity: it is a
     * Compose state value, not a window the platform owns.
     */
    private var errorMessage by mutableStateOf<String?>(null)

    /**
     * The storage-authorization explanation, or null.  It is shown before the system's "All files
     * access" screen: the player is told why the game needs the folders before Android asks.
     */
    private var rationaleMessage by mutableStateOf<String?>(null)
    private var rationaleContinue by mutableStateOf<(() -> Unit)?>(null)

    fun install() {
        // Before setContent: this re-lays out the window, so doing it after the first frame would
        // make the drawn content jump by the height of the system bars. The game Activity never
        // calls this - SDL owns its surface geometry.
        Log.i(TAG, "LauncherHost.install: enabling edge-to-edge")
        activity.enableEdgeToEdgeWindow()
        // The account is created or signed in on the site, in a browser, so coming back to this app
        // is the moment the server list is worth reading again: a player who just registered is a
        // player about to play.  When the sign-in was asked for by "Sign in and start", the same
        // return is the moment to start the game, which resumes the account this phone remembers.
        activity.lifecycle.addObserver(
            LifecycleEventObserver { _, event ->
                if (event == Lifecycle.Event.ON_RESUME) {
                    online.refresh()
                    if (pendingOnlineStart != null) {
                        // After this resume finishes: the Activity releases its own start gate at the
                        // end of onResume, and a launch from inside the dispatch would arrive first.
                        activity.window?.decorView?.post {
                            if (activity.isFinishing || activity.isDestroyed) {
                                return@post
                            }
                            pendingOnlineStart?.let { server ->
                                pendingOnlineStart = null
                                launchOnline(server)
                            }
                        }
                    }
                }
            },
        )
        Log.i(TAG, "LauncherHost.install: setContent")
        activity.setContent {
            val onlineState by online.state.collectAsState()
            ZeroHourTheme(
                appearance = appearance,
                dynamicColor = dynamicColor,
                themeStyle = themeStyle,
                battleBackdrop = battleBackdrop,
            ) {
                LauncherScreen(
                    state = state,
                    onSelectFolder = callbacks::onSelectFolder,
                    onSelectGeneralsFolder = callbacks::onSelectGeneralsFolder,
                    onLaunchGame = callbacks::onLaunchGame,
                    onClearFolder = callbacks::onClearFolder,
                    onShowRequirements = callbacks::onShowRequirements,
                    onShowLogs = callbacks::onShowLogs,
                    appearance = appearance,
                    dynamicColor = dynamicColor,
                    themeStyle = themeStyle,
                    battleBackdrop = battleBackdrop,
                    onAppearanceChange = ::onAppearanceChange,
                    language = language,
                    onLanguageChange = ::onLanguageChange,
                    touchButtonsEnabled = touchButtonsEnabled,
                    toolboxEnabled = toolboxEnabled,
                    onTouchButtonsChange = callbacks::onTouchButtonsChange,
                    onToolboxChange = callbacks::onToolboxChange,
                    onOpenTouchEditor = callbacks::onOpenTouchEditor,
                    onResetTouchLayout = callbacks::onResetTouchLayout,
                    touchDebugEnabled = touchDebugEnabled,
                    touchDebugAvailable = touchDebugAvailable,
                    onTouchDebugChange = callbacks::onTouchDebugChange,
                    graphicsBackend = graphicsBackend,
                    graphicsResolution = graphicsResolution,
                    graphicsResults = graphicsResults,
                    graphicsTesting = graphicsTesting,
                    online = onlineState,
                    onOnlineRefresh = online::refresh,
                    onOnlineChoose = online::choose,
                    onOnlineOpenSite = { url -> openSitePage(url) },
                    onOnlineStart = ::launchOnline,
                    onOnlineSignInAndStart = ::signInAndStartOnline,
                    onOnlineShown = online::start,
                    onOnlineHidden = online::stop,
                    onGraphicsBackendChange = ::onGraphicsBackendChange,
                    onGraphicsResolutionChange = ::onGraphicsResolutionChange,
                    onTestGraphics = ::onTestGraphics,
                    error = errorMessage,
                    onDismissError = { errorMessage = null },
                    rationale = rationaleMessage,
                    onRationaleContinue = {
                        val next = rationaleContinue
                        rationaleMessage = null
                        rationaleContinue = null
                        next?.invoke()
                    },
                    onRationaleDismiss = {
                        rationaleMessage = null
                        rationaleContinue = null
                    },
                )
            }
        }
        Log.i(TAG, "LauncherHost.install: content set")
    }

    /**
     * Shows a failure to the player. Called from the Activity's UI-thread callbacks only, which is
     * where Compose state may be written.
     */
    fun showError(message: String) {
        errorMessage = message
    }

    /**
     * Shows the storage-authorization explanation.  [onContinue] runs when the player accepts it;
     * the Activity then opens the system's "All files access" screen.  Called on the UI thread only.
     */
    fun showPermissionExplanation(message: String, onContinue: Runnable) {
        rationaleMessage = message
        rationaleContinue = { onContinue.run() }
    }

    /**
     * Starts the game on [server], with the login whose token the engine kept.
     *
     * <p>`-onlineuser` is what makes the engine's login screen press Login by itself: it resumes the
     * token this phone remembers instead of asking for the password again.  Without a remembered
     * login the line is the plain `-online host:port -onlinelogin`, and the game asks once.
     */
    private fun launchOnline(server: GameServer) {
        val login = online.state.value.signedInAs
        callbacks.onLaunchGameOnline(OnlineService.switches(server, login))
    }

    /**
     * The Play section's one button: signed in it starts, signed out it signs in first.
     *
     * <p>The page decides which label to show from the same state, so the check here only covers the
     * moment between the two reads.  The browser is the sign-in: the host arms [pendingOnlineStart]
     * only once the page actually opened, and the first resume after it starts the game.
     */
    private fun signInAndStartOnline(server: GameServer) {
        if (online.state.value.signedInAs != null) {
            launchOnline(server)
            return
        }
        if (openSitePage(OnlineService.SIGN_IN)) {
            pendingOnlineStart = server
        }
    }

    /**
     * Opens one of the site's own pages: register, or sign in.
     *
     * <p>A browser, not an in-app web view: the account is the player's on zerohour.gg, its session
     * belongs to their browser, and this launcher never sees a password typed there.  The address
     * comes from `OnlineService`, so the page cannot be anything but the site's.  Returns whether a
     * browser took the page, so a failed open does not arm a start that would never come back.
     */
    private fun openSitePage(url: String): Boolean {
        return try {
            activity.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
            true
        } catch (e: Exception) {
            Log.w(TAG, "site page not opened: " + url, e)
            showError(activity.getString(R.string.online_site_failed))
            false
        }
    }

    /** The Activity is going away: stop the controller's scope and its network callback. */
    fun close() {
        online.close()
    }

    private fun onGraphicsBackendChange(value: String) {
        val backend = GraphicsBackendValue.normalise(value)
        if (!GraphicsSettings.supportsBackend(backend)) {
            // The page only offers the compiled renderer; reject anything else rather than
            // writing a preference the native library cannot start.
            return
        }
        if (graphicsBackend == backend) {
            return
        }
        if (!GraphicsSettings.setBackend(activity, backend)) {
            return
        }
        graphicsBackend = backend
        callbacks.onGraphicsBackendChange(backend)
    }

    private fun onGraphicsResolutionChange(value: String) {
        val resolution = DisplayResolution.normalise(value)
        if (graphicsResolution == resolution) {
            return
        }
        graphicsResolution = resolution
        GraphicsSettings.setResolution(activity, resolution)
    }

    private fun onTestGraphics(value: String) {
        if (graphicsTesting != null) {
            return
        }
        val backend = GraphicsBackendValue.normalise(value)
        if (!GraphicsSettings.supportsBackend(backend)) {
            graphicsResults = graphicsResults + (backend to
                GraphicsBackendValue.unsupportedReport(
                    GraphicsSettings.compiledBackend(), backend))
            return
        }
        graphicsTesting = backend
        callbacks.onTestGraphics(backend)
    }

    /** The probe's report came back; keep it and clear the "testing" line. */
    fun finishGraphicsTest(backend: String, report: String) {
        GraphicsSettings.setResult(activity, backend, report)
        graphicsResults = readGraphicsResults(activity)
        graphicsTesting = null
    }

    /** Re-reads the stores after the Activity returns from the probe or the game. */
    fun refreshGraphics() {
        graphicsBackend = GraphicsSettings.backend(activity)
        graphicsResolution = GraphicsSettings.resolution(activity)
        graphicsResults = readGraphicsResults(activity)
    }

    private fun readGraphicsResults(context: android.content.Context): Map<String, String> {
        val results = HashMap<String, String>()
        for (backend in listOf(GraphicsSettings.compiledBackend())) {
            val report = GraphicsSettings.result(context, backend)
            if (report.isNotEmpty()) {
                results[backend] = report
            }
        }
        return results
    }

    private fun onAppearanceChange(
        mode: AppearanceMode,
        useDynamicColor: Boolean,
        style: ThemeStyle,
        useBattleBackdrop: Boolean,
    ) {
        appearance = mode
        dynamicColor = useDynamicColor
        themeStyle = style
        battleBackdrop = useBattleBackdrop
        AppearanceStore.save(activity, mode, useDynamicColor, style, useBattleBackdrop)
    }

    private fun onLanguageChange(value: String) {
        if (language == value || state.staging) {
            return
        }
        language = value
        AppLanguage.set(activity, value)
        // Recreate the Activity so every resource lookup and the Compose layout direction use the
        // new locale.  The preference is already persisted, so the new instance reads it back.
        activity.recreate()
    }

    /**
     * Publishes the Activity's state to the Compose tree.
     *
     * <p>Every argument is a value the Activity read from the backend, never a value this class
     * derived: [status] is the branch its own status refresh took, [folderName] the display name it
     * remembered, [enginePath] the real path the engine will be rooted at.
     */
    fun render(
        status: LauncherStatus,
        headline: String,
        detail: String,
        folderName: String?,
        enginePath: String?,
        staging: Boolean,
        progressCopied: Long,
        progressTotal: Long,
        canLaunch: Boolean,
        canClear: Boolean,
        canPickGenerals: Boolean,
        zeroHourLabel: String?,
        zeroHourDetail: String,
        zeroHourOk: Boolean,
        generalsLabel: String?,
        generalsDetail: String,
        generalsOk: Boolean,
        artLabel: String?,
        artDetail: String,
        artOk: Boolean,
        logsAvailable: Boolean,
        testBuild: Boolean,
    ) {
        state = LauncherUiState(
            status = status,
            headline = headline,
            detail = detail,
            folderName = folderName,
            enginePath = enginePath,
            staging = staging,
            progressCopied = progressCopied,
            progressTotal = progressTotal,
            canLaunch = canLaunch,
            canClear = canClear,
            canPickGenerals = canPickGenerals,
            zeroHourLabel = zeroHourLabel,
            zeroHourDetail = zeroHourDetail,
            zeroHourOk = zeroHourOk,
            generalsLabel = generalsLabel,
            generalsDetail = generalsDetail,
            generalsOk = generalsOk,
            artLabel = artLabel,
            artDetail = artDetail,
            artOk = artOk,
            logsAvailable = logsAvailable,
            testBuild = testBuild,
        )
    }

    /**
     * Publishes the two touchscreen switches.
     *
     * <p>Kept apart from [render] because they are not part of the installation state: a touch
     * preference does not change with the folder, and re-rendering the whole launcher for a switch
     * would also re-read the staging progress.  Called by the Activity after it has read the stores,
     * on the UI thread.
     */
    fun renderTouchControls(
        buttonsEnabled: Boolean,
        toolboxEnabled: Boolean,
        debugEnabled: Boolean = false,
        debugAvailable: Boolean = false,
    ) {
        touchButtonsEnabled = buttonsEnabled
        this.toolboxEnabled = toolboxEnabled
        touchDebugEnabled = debugEnabled
        touchDebugAvailable = debugAvailable
    }
}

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

package com.ports.zerohourreforged.ui.screens.launcher

import android.util.Log
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.Saver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.AppLanguage
import com.ports.zerohourreforged.CameraLimits
import com.ports.zerohourreforged.DisplayScaling
import com.ports.zerohourreforged.DisplayResolution
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.online.GameServer
import com.ports.zerohourreforged.online.OnlineUiState
import com.ports.zerohourreforged.ui.components.ApplicationHeader
import com.ports.zerohourreforged.ui.components.ConfirmDialog
import com.ports.zerohourreforged.ui.components.ErrorDialog
import com.ports.zerohourreforged.ui.components.LauncherBottomBar
import com.ports.zerohourreforged.ui.components.PresentationScaffold
import com.ports.zerohourreforged.ui.navigation.LauncherDestination
import com.ports.zerohourreforged.ui.theme.AppearanceMode
import com.ports.zerohourreforged.ui.theme.ThemeStyle
import com.ports.zerohourreforged.ui.theme.spacing
import com.ports.zerohourreforged.update.UpdateUiState
import kotlinx.coroutines.launch

/** The same tag every startup stage logs under, so one `logcat -s` shows the whole path. */
private const val TAG = "GeneralsAndroid"

/**
 * The launcher: start the game, manage the folder it starts from, and read about it.
 *
 * <p>Six destinations behind a persistent bottom bar - Home, Online, Graphics, Settings, Advanced
 * options, Help - replacing the single scrolling page that held all of it. Home is the launch action
 * and the game folder, Online is the account on the site, its servers and the phone's network,
 * Graphics is the renderer and the size it draws at, Settings is the launcher's own
 * preferences, Advanced options is the device's system requirements, and Help is the application's
 * own information plus the log screen.
 *
 * <p>Stateless with respect to the game. [state] says what to draw and the callbacks say what a tap
 * means; the Activity owns the picker, the validator and the game launch, so this
 * composable cannot change any of that behaviour - it can only ask for it. In particular it never
 * derives a verdict: [LauncherUiState.status] is the Activity's own reading of the backend, so a
 * wrong folder can never be drawn as ready.
 *
 * <p>The selected destination is the one piece of state the screen owns, and it is kept with
 * [rememberSaveable]: switching destinations never re-runs the Activity, never re-reads the folder
 * and never re-creates a screen, so a launch that is starting keeps starting while the player reads
 * the Help page. Each page's scroll offset is remembered the same way, and the page's
 * `rememberSaveable` values are kept by [rememberSaveableStateHolder], so coming back to a
 * destination finds it as it was left.
 *
 * <p>The page swap is a short fade-and-rise of the incoming page (see [PAGE_FADE_MILLIS]). It is
 * applied after the state change rather than before it: the destination is already the new one on
 * the frame the animation starts, so the bar's highlight and the page never disagree and the tap
 * never waits for an animation.
 *
 * @param state everything the pages draw; the Activity derives it.
 * @param onSelectFolder opens the system folder picker.
 * @param onSelectGeneralsFolder opens the picker for a base-game installation that is not beside
 *   Zero Hour; only drawn when [LauncherUiState.canPickGenerals].
 * @param onLaunchGame starts the engine with the folder already validated.
 * @param onClearFolder forgets the remembered folder; the screen confirms first.
 * @param onShowRequirements opens the compatibility screen.
 * @param onShowLogs opens the log viewer.
 * @param appearance the scheme to draw, and the current value of the appearance control.
 * @param dynamicColor whether wallpaper colours are in use, and the current value of that switch.
 * @param battleBackdrop whether the battle footage plays behind the launcher, and the current value
 *   of that switch.
 * @param onAppearanceChange called with the new pair when the player changes either control. When
 *   null the appearance section is not shown at all, which is what a host that does not persist a
 *   preference passes.
 * @param language the persisted language choice, one of the [AppLanguage] values.
 * @param onLanguageChange called with the new choice; the host persists it and recreates the
 *   Activity so every resource lookup and the layout direction change together.
 * @param graphicsBackends the renderers this APK contains, in the build's order; the first is the
 *   default.  A single-renderer APK names one, a unified APK names both.
 * @param graphicsBackend the renderer the next launch uses, one of [graphicsBackends].
 * @param graphicsResolution the saved render size, `auto` or a `DisplayResolution` key.
 * @param graphicsScaling how the picture fills the screen, a `DisplayScaling` key.
 * @param graphicsCameraZoomOut how far the player's zoom may reach out, as a percentage of the game's
 *   own range, and @param graphicsCameraZoomIn how close it may get.
 * @param graphicsResults the compiled backend's last test report, keyed by backend.
 * @param graphicsTesting the backend whose test is running, or null.
 * @param onGraphicsBackendChange called with the new backend; the host persists it for the next launch.
 * @param onGraphicsResolutionChange called with the new render size; the host persists it.
 * @param onGraphicsScalingChange called with the new screen fit; the host persists it.
 * @param onCameraZoomOutChange and @param onCameraZoomInChange called with the new percentages; the
 *   host persists them and the engine reads them at the next start.
 * @param onTestGraphics called with the backend whose test button was pressed.
 * @param touchButtonsEnabled the current value of the shortcut-button switch.
 * @param toolboxEnabled the current value of the floating-toolbox switch.
 * @param onTouchButtonsChange called with the new value; the host persists it.
 * @param onToolboxChange called with the new value; the host persists it, per game.
 * @param onOpenTouchEditor opens the full-screen Touch Controls Editor.
 * @param onResetTouchLayout called once the player has confirmed that reset, which this screen asks
 *   for with its own dialog - throwing a layout away is not something a stray tap may do.
 * @param touchDebugEnabled whether the gesture layer's diagnostic overlay is on.
 * @param touchDebugAvailable false when there is no game folder to put its marker file in.
 * @param onTouchDebugChange called with the new value; the host creates or deletes the marker.
 * @param online the Online page's state, owned by the host's controller.
 * @param onOnlineRefresh reads the site's server list again.
 * @param onOnlineChoose remembers the server the player picked.
 * @param onOnlineOpenSite opens the site's register page in the platform browser.
 * @param onOnlineSignIn opens the site's sign-in inside the launcher, so the account it reads can
 *   be written into the game's login file; the host does not start a game from it.
 * @param onOnlineStart starts the game on the server the player picked, online.
 * @param onOnlineSignInAndStart opens the site's sign-in inside the launcher, then starts the game
 *   on the picked server; the host starts it directly when an account is already remembered.
 * @param onOnlineShown the Online page came on screen: start watching the network.
 * @param onOnlineHidden the Online page left the screen: stop watching it.
 * @param update the release the update check found, and whether to announce it.
 * @param onUpdateDownload opens the published release's download address.
 * @param onUpdateDismiss answers the announcement with "Later", which is remembered per release.
 * @param error a failure to report over the screen, or null for none.
 * @param onDismissError acknowledges [error] and clears it.
 */
@Composable
internal fun LauncherScreen(
    state: LauncherUiState,
    onSelectFolder: () -> Unit,
    onSelectGeneralsFolder: () -> Unit = {},
    onLaunchGame: () -> Unit,
    onClearFolder: () -> Unit,
    onShowRequirements: () -> Unit,
    onShowLogs: () -> Unit = {},
    modifier: Modifier = Modifier,
    appearance: AppearanceMode = AppearanceMode.DEFAULT,
    dynamicColor: Boolean = false,
    themeStyle: ThemeStyle = ThemeStyle.DEFAULT,
    battleBackdrop: Boolean = false,
    onAppearanceChange: ((AppearanceMode, Boolean, ThemeStyle, Boolean) -> Unit)? = null,
    language: String = AppLanguage.SYSTEM,
    onLanguageChange: (String) -> Unit = {},
    graphicsBackends: List<String> = listOf(GRAPHICS_BACKEND_VULKAN),
    graphicsBackend: String = GRAPHICS_BACKEND_VULKAN,
    graphicsResolution: String = DisplayResolution.AUTO,
    graphicsScaling: String = DisplayScaling.BARS,
    graphicsCameraZoomOut: Int = CameraLimits.DEFAULT,
    graphicsCameraZoomIn: Int = CameraLimits.DEFAULT,
    graphicsResults: Map<String, String> = emptyMap(),
    graphicsTesting: String? = null,
    onGraphicsBackendChange: (String) -> Unit = {},
    onGraphicsResolutionChange: (String) -> Unit = {},
    onGraphicsScalingChange: (String) -> Unit = {},
    onCameraZoomOutChange: (Int) -> Unit = {},
    onCameraZoomInChange: (Int) -> Unit = {},
    onTestGraphics: (String) -> Unit = {},
    quickStart: Boolean = false,
    skipIntro: Boolean = false,
    onQuickStartChange: (Boolean) -> Unit = {},
    onSkipIntroChange: (Boolean) -> Unit = {},
    touchButtonsEnabled: Boolean = false,
    toolboxEnabled: Boolean = false,
    onTouchButtonsChange: (Boolean) -> Unit = {},
    onToolboxChange: (Boolean) -> Unit = {},
    onOpenTouchEditor: () -> Unit = {},
    onResetTouchLayout: () -> Unit = {},
    touchDebugEnabled: Boolean = false,
    touchDebugAvailable: Boolean = false,
    onTouchDebugChange: (Boolean) -> Unit = {},
    online: OnlineUiState = OnlineUiState(),
    onOnlineRefresh: () -> Unit = {},
    onOnlineChoose: (GameServer) -> Unit = {},
    onOnlineOpenSite: (String) -> Unit = {},
    onOnlineSignIn: () -> Unit = {},
    onOnlineStart: (GameServer) -> Unit = {},
    onOnlineSignInAndStart: (GameServer) -> Unit = {},
    onOnlineShown: () -> Unit = {},
    onOnlineHidden: () -> Unit = {},
    update: UpdateUiState = UpdateUiState(),
    onUpdateDownload: (String) -> Unit = {},
    onUpdateDismiss: () -> Unit = {},
    error: String? = null,
    onDismissError: () -> Unit = {},
    rationale: String? = null,
    onRationaleContinue: () -> Unit = {},
    onRationaleDismiss: () -> Unit = {},
) {
    var destination by rememberSaveable(stateSaver = DestinationSaver) {
        mutableStateOf(LauncherDestination.HOME)
    }

    // The confirmation is screen-local: it is a question about one tap, not part of the
    // installation state, and the Activity never needs to know it was asked.
    var confirmingClear by rememberSaveable { mutableStateOf(false) }
    var confirmingTouchReset by rememberSaveable { mutableStateOf(false) }

    // One scroll for the page area, plus the offset each destination was left at. The offsets live
    // outside the Compose state graph on purpose: they are written while an old page is being
    // disposed and read once when its destination is opened again, and making them observable would
    // recompose the page for a value nothing on it draws.
    val scrollState = rememberScrollState()
    val scrollOffsets = remember { mutableMapOf<LauncherDestination, Int>() }
    val pageStates = rememberSaveableStateHolder()

    // A fresh pair of animations per destination: the new page starts faded and slightly low, so the
    // first frame after a tap is already the first frame of the transition instead of a flash of the
    // finished page.
    val pageRisePx = with(LocalDensity.current) { PAGE_RISE.toPx() }
    val pageAlpha = remember(destination) { Animatable(0f) }
    val pageRise = remember(destination) { Animatable(pageRisePx) }

    DisposableEffect(destination) {
        onDispose { scrollOffsets[destination] = scrollState.value }
    }
    LaunchedEffect(destination) {
        launch { scrollState.scrollTo(scrollOffsets[destination] ?: 0) }
        launch { pageAlpha.animateTo(1f, tween(durationMillis = PAGE_FADE_MILLIS)) }
        pageRise.animateTo(
            targetValue = 0f,
            animationSpec = spring(
                dampingRatio = Spring.DampingRatioNoBouncy,
                stiffness = Spring.StiffnessMediumLow,
            ),
        )
    }

    // The last startup stage: the launcher is composed and its first frame is being laid out.
    LaunchedEffect(Unit) { Log.i(TAG, "LauncherScreen: first composition") }

    if (error != null) {
        ErrorDialog(
            title = stringResource(R.string.setup_problem_title),
            message = error,
            onDismiss = onDismissError,
        )
    }

    if (rationale != null) {
        ConfirmDialog(
            title = stringResource(R.string.setup_permission_title),
            message = rationale,
            dismissText = stringResource(R.string.setup_permission_dismiss),
            confirmText = stringResource(R.string.setup_permission_continue),
            onConfirm = onRationaleContinue,
            onDismiss = onRationaleDismiss,
        )
    }

    if (confirmingClear) {
        ConfirmDialog(
            title = stringResource(R.string.setup_clear_confirm_title),
            message = stringResource(
                R.string.setup_clear_confirm_message,
                state.folderName ?: stringResource(R.string.setup_value_no_folder),
            ),
            dismissText = stringResource(R.string.setup_cancel),
            confirmText = stringResource(R.string.setup_clear_confirm_action),
            onConfirm = {
                confirmingClear = false
                onClearFolder()
            },
            onDismiss = { confirmingClear = false },
        )
    }

    val publishedRelease = update.manifest
    if (publishedRelease != null && update.showDialog) {
        UpdateDialog(
            manifest = publishedRelease,
            onDownload = onUpdateDownload,
            onLater = onUpdateDismiss,
        )
    }

    if (confirmingTouchReset) {
        ConfirmDialog(
            title = stringResource(R.string.touch_reset_confirm_title),
            message = stringResource(R.string.touch_reset_confirm_message),
            dismissText = stringResource(R.string.setup_cancel),
            confirmText = stringResource(R.string.touch_reset_confirm_action),
            onConfirm = {
                confirmingTouchReset = false
                onResetTouchLayout()
            },
            onDismiss = { confirmingTouchReset = false },
        )
    }

    PresentationScaffold(
        contentMaxWidth = CONTENT_MAX_WIDTH,
        modifier = modifier,
        scrollState = scrollState,
        bottomBar = {
            LauncherBottomBar(
                selected = destination,
                onSelect = { chosen -> destination = chosen },
            )
        },
    ) {
        ApplicationHeader(
            title = stringResource(R.string.setup_title),
            subtitle = stringResource(R.string.setup_subtitle),
        )

        Box(
            modifier = Modifier
                .fillMaxWidth()
                .graphicsLayer {
                    alpha = pageAlpha.value
                    translationY = pageRise.value
                },
        ) {
            // Each destination keeps its own rememberSaveable values - the folder-confirmation flag
            // a page might hold, a future expanded row - across the swaps, and drops them when the
            // tree goes away with the Activity.
            pageStates.SaveableStateProvider(destination.name) {
                Column(
                    verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.sectionGap),
                ) {
                    when (destination) {
                        LauncherDestination.HOME -> HomePage(
                            state = state,
                            onSelectFolder = onSelectFolder,
                            onSelectGeneralsFolder = onSelectGeneralsFolder,
                            onLaunchGame = onLaunchGame,
                            onClearFolder = { confirmingClear = true },
                            update = publishedRelease,
                            onUpdateDownload = onUpdateDownload,
                            quickStart = quickStart,
                            skipIntro = skipIntro,
                            onQuickStartChange = onQuickStartChange,
                            onSkipIntroChange = onSkipIntroChange,
                        )

                        LauncherDestination.ONLINE -> OnlinePage(
                            state = online,
                            onRefresh = onOnlineRefresh,
                            onChoose = onOnlineChoose,
                            onOpenSite = onOnlineOpenSite,
                            onSignIn = onOnlineSignIn,
                            onStart = onOnlineStart,
                            onSignInAndStart = onOnlineSignInAndStart,
                            onShown = onOnlineShown,
                            onHidden = onOnlineHidden,
                        )

                        LauncherDestination.GRAPHICS -> GraphicsPage(
                            backends = graphicsBackends,
                            backend = graphicsBackend,
                            onBackendChange = onGraphicsBackendChange,
                            resolution = graphicsResolution,
                            onResolutionChange = onGraphicsResolutionChange,
                            scaling = graphicsScaling,
                            onScalingChange = onGraphicsScalingChange,
                            cameraZoomOut = graphicsCameraZoomOut,
                            onCameraZoomOutChange = onCameraZoomOutChange,
                            cameraZoomIn = graphicsCameraZoomIn,
                            onCameraZoomInChange = onCameraZoomInChange,
                            results = graphicsResults,
                            testing = graphicsTesting,
                            onTestGraphics = onTestGraphics,
                        )

                        LauncherDestination.SETTINGS -> SettingsPage(
                            appearance = appearance,
                            dynamicColor = dynamicColor,
                            themeStyle = themeStyle,
                            battleBackdrop = battleBackdrop,
                            onAppearanceChange = onAppearanceChange,
                            language = language,
                            onLanguageChange = onLanguageChange,
                            languageEnabled = !state.staging,
                            touchButtonsEnabled = touchButtonsEnabled,
                            toolboxEnabled = toolboxEnabled,
                            onTouchButtonsChange = onTouchButtonsChange,
                            onToolboxChange = onToolboxChange,
                            onOpenTouchEditor = onOpenTouchEditor,
                            onResetTouchLayout = { confirmingTouchReset = true },
                            touchDebugEnabled = touchDebugEnabled,
                            touchDebugAvailable = touchDebugAvailable,
                            onTouchDebugChange = onTouchDebugChange,
                        )

                        LauncherDestination.ADVANCED_OPTIONS -> AdvancedOptionsPage(
                            onShowRequirements = onShowRequirements,
                        )

                        LauncherDestination.HELP -> HelpPage(
                            logsAvailable = state.logsAvailable,
                            onShowLogs = onShowLogs,
                        )
                    }
                }
            }
        }
    }
}

/** The widest the launcher's column gets, so a tablet does not stretch a paragraph edge to edge. */
private val CONTENT_MAX_WIDTH = 560.dp

/** How far the incoming page rises while it fades in; small enough to read as a nudge, not a slide. */
private val PAGE_RISE = 12.dp

/** The page's fade-in. Short on purpose: the switch itself is immediate. */
private const val PAGE_FADE_MILLIS = 220

/**
 * Saves the open destination by name.
 *
 * <p>By name rather than by ordinal: the enum's order is the bar's order and may be extended, and a
 * restored ordinal would then open the wrong page. An unknown name - a destination removed between
 * releases - falls back to Home, which is the page that can always be drawn.
 */
private val DestinationSaver = Saver<LauncherDestination, String>(
    save = { destination -> destination.name },
    restore = { name ->
        LauncherDestination.entries.firstOrNull { it.name == name } ?: LauncherDestination.HOME
    },
)

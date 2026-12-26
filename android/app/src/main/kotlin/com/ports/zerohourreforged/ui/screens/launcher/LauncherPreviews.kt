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

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.AppLanguage
import com.ports.zerohourreforged.CameraLimits
import com.ports.zerohourreforged.DisplayScaling
import com.ports.zerohourreforged.GraphicsBackendValue
import com.ports.zerohourreforged.online.GameServer
import com.ports.zerohourreforged.online.NetworkKind
import com.ports.zerohourreforged.online.NetworkSnapshot
import com.ports.zerohourreforged.online.OnlineProfile
import com.ports.zerohourreforged.online.OnlineSignInState
import com.ports.zerohourreforged.online.OnlineUiState
import com.ports.zerohourreforged.ui.components.LauncherBottomBar
import com.ports.zerohourreforged.ui.components.PresentationScaffold
import com.ports.zerohourreforged.ui.navigation.LauncherDestination
import com.ports.zerohourreforged.ui.theme.AppearanceMode
import com.ports.zerohourreforged.ui.theme.ZeroHourTheme
import com.ports.zerohourreforged.ui.theme.spacing
import com.ports.zerohourreforged.update.UpdateManifest
import com.ports.zerohourreforged.update.UpdateUiState

/**
 * Design-time samples of every launcher state.
 *
 * <p>Kept apart from the screen so neither file is mostly sample data. They are compiled with the
 * module - a preview that no longer matches a composable breaks the build - which is what keeps them
 * honest between redesigns.
 *
 * <p>The page previews draw Online, Settings, Graphics, Advanced options and Help directly:
 * [LauncherScreen] always opens on Home, and a preview cannot tap the bar, so each page is composed
 * inside the same scaffold instead.
 */

@Preview(showBackground = true, heightDp = 900)
@Composable
private fun LauncherNoFolderPreview() {
    ZeroHourTheme {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.NO_FOLDER,
                headline = "No game folder chosen yet.",
                detail = "Tap \"Choose game folder\" and pick the folder Zero Hour is installed in.",
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
        )
    }
}

@Preview(showBackground = true, heightDp = 900)
@Composable
private fun LauncherReadyPreview() {
    ZeroHourTheme(appearance = AppearanceMode.DARK) {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.READY,
                headline = "Ready: \"Zero Hour\".",
                detail = "The game reads its data from /storage/emulated/0/Games/ZeroHour",
                folderName = "Zero Hour",
                enginePath = "/storage/emulated/0/Games/ZeroHour",
                canLaunch = true,
                canClear = true,
                logsAvailable = true,
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
        )
    }
}

@Preview(showBackground = true, heightDp = 1000)
@Composable
private fun LauncherUpdateAvailablePreview() {
    ZeroHourTheme {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.READY,
                headline = "Ready: \"Zero Hour\".",
                folderName = "Zero Hour",
                enginePath = "/storage/emulated/0/Games/ZeroHour",
                canLaunch = true,
                canClear = true,
                logsAvailable = true,
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
            update = UpdateUiState(manifest = SampleRelease),
            onUpdateDownload = {},
        )
    }
}

/** A release shaped like the published file, so the preview shows the card a player would see. */
private val SampleRelease = UpdateManifest(
    versionCode = 10566,
    versionName = "V1.3",
    apkUrl = "https://example.org/Generals.apk",
    sha256 = "",
    notes = "Online lobbies are back, lobby chat is fixed, and the launcher offers the download " +
        "for the newest build.",
    notesAr = "غرف الأونلاين رجعت، ودردشة اللوبي تم إصلاحها.",
)

@Preview(showBackground = true, heightDp = 900)
@Composable
private fun LauncherIncompletePreview() {
    ZeroHourTheme {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.INCOMPLETE,
                headline = "\"Zero Hour\" is not a complete Zero Hour folder.",
                detail = "Zero Hour is there, but not the original Command & Conquer Generals it needs.",
                folderName = "Zero Hour",
                canClear = true,
                canPickGenerals = true,
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
        )
    }
}

@Preview(showBackground = true, heightDp = 900)
@Composable
private fun LauncherPermissionLostPreview() {
    ZeroHourTheme {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.PERMISSION_LOST,
                headline = "Access to \"Zero Hour\" was withdrawn.",
                detail = "The system no longer grants access to the folder you picked. Choose it again.",
                folderName = "Zero Hour",
                canClear = true,
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
        )
    }
}

@Preview(showBackground = true, heightDp = 900)
@Composable
private fun LauncherInvalidPreview() {
    ZeroHourTheme {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.INVALID,
                headline = "\"Downloads\" has no Zero Hour installation in it.",
                detail = "It has no INIZH.big. Choose the folder Zero Hour is installed in.",
                folderName = "Downloads",
                canClear = true,
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
        )
    }
}

/**
 * A landscape phone: about 360dp of height after the bars, so the vertical padding is the compact
 * one and the whole screen has to scroll. This is the case the padding rule exists for.
 */
@Preview(name = "Landscape phone", showBackground = true, widthDp = 800, heightDp = 360)
@Composable
private fun LauncherLandscapePreview() {
    ZeroHourTheme {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.READY,
                headline = "Ready: \"Zero Hour\".",
                folderName = "Zero Hour",
                enginePath = "/storage/emulated/0/Games/ZeroHour",
                canLaunch = true,
                canClear = true,
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
        )
    }
}

/**
 * A tablet: the column is capped and centred rather than stretched, which is the other half of the
 * responsive requirement.
 */
@Preview(name = "Tablet", showBackground = true, widthDp = 900, heightDp = 1200)
@Composable
private fun LauncherTabletPreview() {
    ZeroHourTheme {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.READY,
                headline = "Ready: \"Zero Hour\".",
                folderName = "Zero Hour",
                enginePath = "/storage/emulated/0/Games/ZeroHour",
                canLaunch = true,
                canClear = true,
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
        )
    }
}

/** A large font scale on a small phone: the appearance control falls back to its stacked layout. */
@Preview(
    name = "Small phone, large font",
    showBackground = true,
    widthDp = 320,
    heightDp = 640,
    fontScale = 2.0f,
)
@Composable
private fun LauncherLargeFontPreview() {
    ZeroHourTheme {
        LauncherScreen(
            state = LauncherUiState(
                status = LauncherStatus.READY,
                headline = "Ready: \"Zero Hour\".",
                folderName = "Zero Hour",
                canLaunch = true,
                canClear = true,
            ),
            onSelectFolder = {},
            onLaunchGame = {},
            onClearFolder = {},
            onShowRequirements = {},
            onAppearanceChange = { _, _, _, _ -> },
        )
    }
}

@Preview(name = "Settings", showBackground = true, heightDp = 900)
@Composable
private fun LauncherSettingsPreview() {
    ZeroHourTheme(appearance = AppearanceMode.DARK) {
        PresentationScaffold(
            contentMaxWidth = 560.dp,
            bottomBar = {
                LauncherBottomBar(selected = LauncherDestination.SETTINGS, onSelect = {})
            },
        ) {
            Column(
                verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.sectionGap),
            ) {
                SettingsPage(
                    appearance = AppearanceMode.DARK,
                    dynamicColor = true,
                    onAppearanceChange = { _, _, _, _ -> },
                    language = AppLanguage.ARABIC,
                    onLanguageChange = {},
                    languageEnabled = true,
                    touchButtonsEnabled = false,
                    toolboxEnabled = false,
                    onTouchButtonsChange = {},
                    onToolboxChange = {},
                    onOpenTouchEditor = {},
                    onResetTouchLayout = {},
                    touchDebugEnabled = false,
                    touchDebugAvailable = true,
                    onTouchDebugChange = {},
                )
            }
        }
    }
}

@Preview(name = "Graphics", showBackground = true, heightDp = 1200)
@Composable
private fun LauncherGraphicsPreview() {
    ZeroHourTheme(appearance = AppearanceMode.DARK) {
        PresentationScaffold(
            contentMaxWidth = 560.dp,
            bottomBar = {
                LauncherBottomBar(selected = LauncherDestination.GRAPHICS, onSelect = {})
            },
        ) {
            Column(
                verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.sectionGap),
            ) {
                GraphicsPage(
                    backends = listOf(GraphicsBackendValue.VULKAN, GraphicsBackendValue.GLES),
                    backend = GraphicsBackendValue.GLES,
                    onBackendChange = {},
                    resolution = "1280x720",
                    onResolutionChange = {},
                    scaling = DisplayScaling.BARS,
                    onScalingChange = {},
                    cameraZoomOut = 150,
                    onCameraZoomOutChange = {},
                    cameraZoomIn = CameraLimits.DEFAULT,
                    onCameraZoomInChange = {},
                    results = mapOf(
                        GraphicsBackendValue.VULKAN to "PASS\nbackend: vulkan\ndevice: Adreno\n" +
                            "draws recorded: 5\npresent: ok\n",
                        GraphicsBackendValue.GLES to "FAIL\nbackend: gles\n" +
                            "stage: create context\nerror: EGL_BAD_CONFIG\n",
                    ),
                    testing = null,
                    onTestGraphics = {},
                )
            }
        }
    }
}

@Preview(name = "Online", showBackground = true, heightDp = 1500)
@Composable
private fun LauncherOnlinePreview() {
    ZeroHourTheme(appearance = AppearanceMode.DARK) {
        PresentationScaffold(
            contentMaxWidth = 560.dp,
            bottomBar = {
                LauncherBottomBar(selected = LauncherDestination.ONLINE, onSelect = {})
            },
        ) {
            Column(
                verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.sectionGap),
            ) {
                OnlinePage(
                    state = OnlineUiState(
                        servers = listOf(
                            GameServer(
                                name = "eu1",
                                region = "eu",
                                host = "eu1.zerohour.gg",
                                port = 8095,
                                players = 9,
                                games = 2,
                                online = true,
                                pingMillis = 38,
                            ),
                            GameServer(
                                name = "us1",
                                region = "us",
                                host = "us1.zerohour.gg",
                                port = 8095,
                                players = 4,
                                games = 1,
                                queue = 2,
                                online = true,
                                pingMillis = 142,
                            ),
                            GameServer(
                                name = "ap1",
                                region = "ap",
                                host = "ap1.zerohour.gg",
                                port = 8095,
                                online = true,
                                pingMillis = -1,
                            ),
                        ),
                        chosenName = "eu1",
                        fetchedAtMillis = 1_700_000_100_000,
                        fetchMillis = 84,
                        signedInAs = "player@zerohour.gg",
                        profile = OnlineProfile(
                            state = OnlineSignInState.SIGNED_IN,
                            nick = "Raptor",
                            accountId = 4711,
                            rating = 1387,
                            rank = 42,
                            tier = "gold",
                            games = 128,
                            wins = 74,
                            losses = 54,
                            badges = "s3 h",
                            server = "eu1.zerohour.gg:8095",
                            serverName = "Europe 1",
                            updatedMillis = 1_700_000_090_000,
                        ),
                        network = NetworkSnapshot(
                            kind = NetworkKind.WIFI,
                            validated = true,
                            metered = false,
                            downstreamKbps = 42_000,
                            upstreamKbps = 8_000,
                            wifiRssiDbm = -52,
                            wifiLinkMbps = 433,
                        ),
                    ),
                    onRefresh = {},
                    onChoose = {},
                    onOpenSite = {},
                    onSignIn = {},
                    onStart = {},
                    onSignInAndStart = {},
                    onShown = {},
                    onHidden = {},
                )
            }
        }
    }
}

@Preview(name = "Help", showBackground = true, heightDp = 900)
@Composable
private fun LauncherHelpPreview() {
    ZeroHourTheme(appearance = AppearanceMode.DARK) {
        PresentationScaffold(
            contentMaxWidth = 560.dp,
            bottomBar = {
                LauncherBottomBar(selected = LauncherDestination.HELP, onSelect = {})
            },
        ) {
            Column(
                verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.sectionGap),
            ) {
                HelpPage(
                    logsAvailable = true,
                    onShowLogs = {},
                )
            }
        }
    }
}

@Preview(name = "Advanced options", showBackground = true, heightDp = 900)
@Composable
private fun LauncherAdvancedOptionsPreview() {
    ZeroHourTheme(appearance = AppearanceMode.DARK) {
        PresentationScaffold(
            contentMaxWidth = 560.dp,
            bottomBar = {
                LauncherBottomBar(selected = LauncherDestination.ADVANCED_OPTIONS, onSelect = {})
            },
        ) {
            Column(
                verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.sectionGap),
            ) {
                AdvancedOptionsPage(onShowRequirements = {})
            }
        }
    }
}

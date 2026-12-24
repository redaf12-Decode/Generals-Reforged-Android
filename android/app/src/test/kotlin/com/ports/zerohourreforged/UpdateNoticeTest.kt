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

package com.ports.zerohourreforged

import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Column
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import com.ports.zerohourreforged.ui.screens.launcher.UpdateBanner
import com.ports.zerohourreforged.ui.screens.launcher.UpdateDialog
import com.ports.zerohourreforged.ui.theme.ZeroHourTheme
import com.ports.zerohourreforged.update.UpdateManifest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * The release announcement, composed from a release that is an argument.
 *
 * <p>[UpdateBanner] and [UpdateDialog] take the release as a value, so every case below is a real
 * composition of the real controls with a fabricated release - no network, no storage, no
 * controller. What is pinned is the contract the player sees: the version is named, the notes are
 * drawn, the download hands back the address the file published, and "Later" is an answer the
 * launcher can remember.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class UpdateNoticeTest {

    @get:Rule
    val rule = createAndroidComposeRule<SetupActivity>()

    private fun string(id: Int): String = rule.activity.getString(id)

    private val release = UpdateManifest(
        versionCode = 10566,
        versionName = "V1.3",
        apkUrl = "https://example.org/Generals.apk",
        sha256 = "",
        notes = "Online lobbies are back.",
        notesAr = "غرف الأونلاين رجعت.",
    )

    @Test
    fun theBannerNamesTheReleaseAndSaysWhatChanged() {
        var downloaded: String? = null
        rule.activity.setContent {
            ZeroHourTheme {
                Column {
                    UpdateBanner(manifest = release, onDownload = { downloaded = it })
                }
            }
        }

        rule.onNodeWithText(string(R.string.update_available_title)).assertExists()
        rule.onNodeWithText(rule.activity.getString(R.string.update_available_version, "V1.3"))
            .assertExists()
        rule.onNodeWithText(release.notes).assertExists()

        rule.onNodeWithText(string(R.string.update_download)).performClick()

        assertEquals("the published address is what a tap opens", release.apkUrl, downloaded)
    }

    @Test
    fun theDialogNamesTheReleaseAndLaterIsAnAnswer() {
        var answeredLater = false
        rule.activity.setContent {
            ZeroHourTheme {
                UpdateDialog(
                    manifest = release,
                    onDownload = {},
                    onLater = { answeredLater = true },
                )
            }
        }

        rule.onNodeWithText(rule.activity.getString(R.string.update_available_version, "V1.3"))
            .assertExists()
        rule.onNodeWithText(release.notes).assertExists()

        rule.onNodeWithText(string(R.string.update_later)).performClick()

        assertTrue("Later must reach the launcher, which is what remembers it", answeredLater)
    }

    @Test
    fun theDialogDownloadsTheAddressTheFilePublished() {
        var downloaded: String? = null
        rule.activity.setContent {
            ZeroHourTheme {
                UpdateDialog(manifest = release, onDownload = { downloaded = it }, onLater = {})
            }
        }

        rule.onNodeWithText(string(R.string.update_download)).performClick()

        assertEquals(release.apkUrl, downloaded)
    }

    @Test
    @Config(sdk = [34], application = NativeApplication::class, qualifiers = "ar-rSA-ldrtl")
    fun anArabicScreenReadsTheArabicNotes() {
        rule.activity.setContent {
            ZeroHourTheme {
                UpdateDialog(manifest = release, onDownload = {}, onLater = {})
            }
        }

        rule.onNodeWithText(release.notesAr).assertExists()
        rule.onNodeWithText(release.notes).assertDoesNotExist()
    }
}

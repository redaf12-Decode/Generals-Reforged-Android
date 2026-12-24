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

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.components.SecondaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.update.UpdateManifest

/**
 * The published release, on the Home page: what it is called, what changed, and how to get it.
 *
 * <p>It sits under the play action rather than over it. The player came here to start the game, and
 * an update is news rather than a gate: nothing about the installed copy stops working because a
 * newer one exists. The download is one tap away for as long as the release is newer, including
 * after the dialog was answered with "Later" - that answer silences the announcement, not the offer.
 *
 * @param manifest the release that is published.
 * @param onDownload opens a download address; the release's own is the one drawn here.
 */
@Composable
internal fun UpdateBanner(
    manifest: UpdateManifest,
    onDownload: (String) -> Unit,
) {
    SectionContainer(title = stringResource(R.string.update_available_title)) {
        Text(
            text = stringResource(R.string.update_available_version, manifest.versionName),
            style = MaterialTheme.typography.titleSmall,
            color = MaterialTheme.colorScheme.onSurface,
        )
        val notes = manifest.notesInScreenLanguage()
        if (notes.isNotEmpty()) {
            Text(
                text = notes,
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        SecondaryActionButton(
            text = stringResource(R.string.update_download),
            onClick = { onDownload(manifest.apkUrl) },
        )
    }
}

/**
 * The announcement itself, drawn once per release.
 *
 * <p>A dialog rather than only the card on Home: a player who opens the launcher to press Play has
 * no reason to read the page, and the release notes are the part worth reading. "Later" is the
 * dismiss action and is remembered for that release; a newer one asks again.
 *
 * <p>The notes scroll inside a bounded height. A release note is written by whoever published the
 * build and may be long - the last one here is a paragraph - and a dialog taller than the screen
 * would put its own buttons out of reach.
 *
 * @param manifest the release that is published.
 * @param onDownload opens a download address; the release's own is the one drawn here.
 * @param onLater dismisses the announcement until the next release.
 */
@Composable
internal fun UpdateDialog(
    manifest: UpdateManifest,
    onDownload: (String) -> Unit,
    onLater: () -> Unit,
) {
    AlertDialog(
        onDismissRequest = onLater,
        title = {
            Text(
                text = stringResource(R.string.update_available_version, manifest.versionName),
                style = MaterialTheme.typography.headlineSmall,
                color = MaterialTheme.colorScheme.onSurface,
            )
        },
        text = {
            val notes = manifest.notesInScreenLanguage()
            if (notes.isNotEmpty()) {
                Column(
                    modifier = Modifier
                        .heightIn(max = NOTES_MAX_HEIGHT)
                        .verticalScroll(rememberScrollState()),
                ) {
                    Text(
                        text = notes,
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
        },
        dismissButton = {
            TextButton(onClick = onLater) {
                Text(text = stringResource(R.string.update_later), color = MaterialTheme.colorScheme.primary)
            }
        },
        confirmButton = {
            TextButton(onClick = { onDownload(manifest.apkUrl) }) {
                Text(text = stringResource(R.string.update_download), color = MaterialTheme.colorScheme.primary)
            }
        },
        containerColor = MaterialTheme.colorScheme.surfaceContainerHigh,
        titleContentColor = MaterialTheme.colorScheme.onSurface,
        textContentColor = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

/**
 * The release notes in the language the screen is drawn in.
 *
 * <p>Read from the configuration rather than from the stored preference, because the preference is
 * "system" for most players: what the resources resolved to is the only answer that matches the
 * labels around the notes.
 */
@Composable
private fun UpdateManifest.notesInScreenLanguage(): String =
    notesFor(LocalConfiguration.current.locales[0].language == "ar")

/** How tall the notes may grow before they scroll instead of the dialog growing. */
private val NOTES_MAX_HEIGHT = 320.dp

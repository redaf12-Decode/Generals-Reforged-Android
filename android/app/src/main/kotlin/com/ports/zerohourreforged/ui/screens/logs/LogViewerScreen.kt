/*
 * LogViewerScreen for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged.ui.screens.logs

import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.components.ApplicationTopBar
import com.ports.zerohourreforged.ui.components.ConfirmDialog
import com.ports.zerohourreforged.ui.components.PresentationScaffold
import com.ports.zerohourreforged.ui.components.PrimaryActionButton
import com.ports.zerohourreforged.ui.components.SecondaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.ui.components.StatusCard
import com.ports.zerohourreforged.ui.theme.LocalStatusColors
import com.ports.zerohourreforged.ui.theme.spacing

/** The launcher's diagnostic viewer: crash, engine and launcher logs, with share and clear. */
@Composable
internal fun LogViewerScreen(
    state: LogViewerUiState,
    onShare: () -> Unit,
    onCopy: () -> Unit,
    onClear: () -> Unit,
    onRefresh: () -> Unit,
    onBack: () -> Unit,
) {
    var confirmingClear by remember { mutableStateOf(false) }

    if (confirmingClear) {
        ConfirmDialog(
            title = stringResource(R.string.logs_clear_title),
            message = stringResource(R.string.logs_clear_message),
            confirmText = stringResource(R.string.logs_clear_action),
            dismissText = stringResource(R.string.setup_cancel),
            onConfirm = {
                confirmingClear = false
                onClear()
            },
            onDismiss = { confirmingClear = false },
        )
    }

    PresentationScaffold(
        contentMaxWidth = 900.dp,
        topBar = {
            ApplicationTopBar(
                title = stringResource(R.string.logs_title),
                onNavigateBack = onBack,
            )
        },
    ) {
        StatusCard(
            tone = if (state.warning) com.ports.zerohourreforged.ui.components.StatusTone.WARNING
            else com.ports.zerohourreforged.ui.components.StatusTone.NEUTRAL,
            title = stringResource(R.string.logs_status_title),
            detail = state.status,
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small),
        ) {
            PrimaryActionButton(
                text = stringResource(R.string.logs_share),
                onClick = onShare,
                modifier = Modifier.weight(1f),
                enabled = !state.busy,
            )
            SecondaryActionButton(
                text = stringResource(R.string.logs_copy),
                onClick = onCopy,
                modifier = Modifier.weight(1f),
                enabled = !state.busy,
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small),
        ) {
            SecondaryActionButton(
                text = stringResource(R.string.logs_refresh),
                onClick = onRefresh,
                modifier = Modifier.weight(1f),
                enabled = !state.busy,
            )
            SecondaryActionButton(
                text = stringResource(R.string.logs_clear),
                onClick = { confirmingClear = true },
                modifier = Modifier.weight(1f),
                enabled = !state.busy,
            )
        }

        state.sections.forEach { section ->
            SectionContainer(title = section.title) {
                Text(
                    text = section.detail,
                    style = MaterialTheme.typography.bodySmall,
                    color = if (isCrashLog(section.fileName)) {
                        LocalStatusColors.current.success
                    } else {
                        MaterialTheme.colorScheme.onSurfaceVariant
                    },
                )
                if (!section.present) {
                    Text(
                        text = stringResource(R.string.logs_missing),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                } else {
                    SelectionContainer {
                        Text(
                            text = section.text,
                            modifier = Modifier
                                .fillMaxWidth()
                                .horizontalScroll(rememberScrollState()),
                            style = MaterialTheme.typography.bodySmall,
                            fontFamily = FontFamily.Monospace,
                        )
                    }
                }
            }
        }
    }
}

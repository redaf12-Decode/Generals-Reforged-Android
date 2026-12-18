/*
 * LogViewerUiState for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged.ui.screens.logs

import com.ports.zerohourreforged.LogFiles

/** One diagnostic file as the screen draws it. */
data class LogSection(
    val title: String,
    val fileName: String,
    val detail: String,
    val text: String,
    val present: Boolean,
)

/** True for the current and previous crash logs, whose info line is drawn in the status green. */
internal fun isCrashLog(fileName: String): Boolean =
    fileName == LogFiles.CRASH || fileName == LogFiles.CRASH_PREV

/** Everything the log viewer draws. */
internal data class LogViewerUiState(
    val sections: List<LogSection> = emptyList(),
    val status: String = "",
    val warning: Boolean = false,
    val busy: Boolean = false,
)

/*
 * LogViewerUiState for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged.ui.screens.logs

/** One diagnostic file as the screen draws it. */
data class LogSection(
    val title: String,
    val fileName: String,
    val detail: String,
    val text: String,
    val present: Boolean,
)

/** Everything the log viewer draws. */
internal data class LogViewerUiState(
    val sections: List<LogSection> = emptyList(),
    val status: String = "",
    val warning: Boolean = false,
    val busy: Boolean = false,
)

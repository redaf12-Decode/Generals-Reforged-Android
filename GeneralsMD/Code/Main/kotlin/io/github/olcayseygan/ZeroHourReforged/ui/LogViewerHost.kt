/*
 * LogViewerHost for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged.ui

import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import io.github.olcayseygan.ZeroHourReforged.LogFiles
import io.github.olcayseygan.ZeroHourReforged.ui.screens.logs.LogSection
import io.github.olcayseygan.ZeroHourReforged.ui.screens.logs.LogViewerScreen
import io.github.olcayseygan.ZeroHourReforged.ui.screens.logs.LogViewerUiState
import io.github.olcayseygan.ZeroHourReforged.ui.theme.AppearanceMode
import io.github.olcayseygan.ZeroHourReforged.ui.theme.AppearanceStore
import io.github.olcayseygan.ZeroHourReforged.ui.theme.ZeroHourTheme
import io.github.olcayseygan.ZeroHourReforged.ui.theme.enableEdgeToEdgeWindow

/**
 * The bridge between [io.github.olcayseygan.ZeroHourReforged.LogViewerActivity] and the Compose
 * log viewer.  The Activity owns file access, sharing, clearing and the clipboard; this class only
 * publishes the values Compose observes and forwards taps.
 */
class LogViewerHost(
    private val activity: ComponentActivity,
    private val callbacks: Callbacks,
) {
    interface Callbacks {
        fun onShare()
        fun onCopy()
        fun onClear()
        fun onRefresh()
        fun onBack()
    }

    private var state by mutableStateOf(LogViewerUiState())
    private var appearance by mutableStateOf(AppearanceStore.mode(activity))
    private var dynamicColor by mutableStateOf(AppearanceStore.dynamicColor(activity))

    fun install() {
        activity.enableEdgeToEdgeWindow()
        activity.setContent {
            ZeroHourTheme(appearance = appearance, dynamicColor = dynamicColor) {
                LogViewerScreen(
                    state = state,
                    onShare = callbacks::onShare,
                    onCopy = callbacks::onCopy,
                    onClear = callbacks::onClear,
                    onRefresh = callbacks::onRefresh,
                    onBack = callbacks::onBack,
                )
            }
        }
    }

    /** Called on the UI thread with the files' current contents and sizes. */
    fun render(sections: List<LogSection>, status: String, warning: Boolean) {
        state = LogViewerUiState(sections = sections, status = status, warning = warning)
    }

    /** Shows the Activity's in-flight state while a ZIP or a clear runs. */
    fun setBusy(busy: Boolean, status: String) {
        state = state.copy(busy = busy, status = status)
    }
}

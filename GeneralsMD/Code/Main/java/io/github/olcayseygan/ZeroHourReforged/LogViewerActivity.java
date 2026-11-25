/*
 * LogViewerActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.widget.Toast;

import androidx.activity.ComponentActivity;
import androidx.core.content.FileProvider;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

import io.github.olcayseygan.ZeroHourReforged.ui.LogViewerHost;
import io.github.olcayseygan.ZeroHourReforged.ui.screens.logs.LogSection;

/**
 * The launcher's diagnostic viewer.  It reads only the six files {@link LogFiles} owns, never the
 * game installation or the overlay; Share writes a ZIP of those files to the app's cache and hands
 * it to the system's share sheet through a FileProvider.
 */
public final class LogViewerActivity extends ComponentActivity implements LogViewerHost.Callbacks {

    private static final String TAG = "GeneralsAndroid";
    private static final String AUTHORITY_SUFFIX = ".fileprovider";
    private static final String ZIP_NAME = "generals-logs.zip";
    private static final int PREVIEW_CHARS = 12000;

    private LogViewerHost host;
    private List<LogFiles.Source> sources = new ArrayList<>();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i(TAG, "LOGS: viewer opened");
        host = new LogViewerHost(this, this);
        host.install();
        refresh();
    }

    private File externalFiles() {
        return getExternalFilesDir(null);
    }

    private void refresh() {
        sources = LogFiles.sources(getFilesDir(), externalFiles());
        List<LogSection> sections = new ArrayList<>();
        int present = 0;
        for (LogFiles.Source source : sources) {
            String text = LogFiles.readForDisplay(source.file, PREVIEW_CHARS);
            boolean exists = text != null;
            if (exists) {
                ++present;
            }
            sections.add(new LogSection(source.title, source.fileName, LogFiles.describe(source),
                    exists ? text : "", exists));
        }
        String status = present + " of " + sources.size() + " log file(s) available. "
                + "Share exports the complete files, not the truncated preview.";
        host.render(sections, status, present == 0);
    }

    @Override
    public void onShare() {
        host.setBusy(true, "Building the ZIP…");
        new Thread(() -> {
            String message;
            Uri uri = null;
            try {
                File zip = new File(getCacheDir(), ZIP_NAME);
                int count = LogFiles.zipAll(zip, sources);
                if (count == 0) {
                    message = "There are no log files to share.";
                } else {
                    uri = FileProvider.getUriForFile(this, getPackageName() + AUTHORITY_SUFFIX, zip);
                    message = "Sharing " + count + " log file(s) as " + ZIP_NAME + ".";
                }
            } catch (IOException | IllegalArgumentException e) {
                message = "Could not build the log ZIP: " + e.getMessage();
                Log.e(TAG, "LOGS: share failed", e);
            }
            final String result = message;
            final Uri shared = uri;
            runOnUiThread(() -> {
                host.setBusy(false, result);
                if (shared != null) {
                    Intent send = new Intent(Intent.ACTION_SEND);
                    send.setType("application/zip");
                    send.putExtra(Intent.EXTRA_STREAM, shared);
                    send.setClipData(ClipData.newRawUri(ZIP_NAME, shared));
                    send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    startActivity(Intent.createChooser(send, "Share logs"));
                }
            });
        }, "log-share").start();
    }

    @Override
    public void onCopy() {
        StringBuilder all = new StringBuilder();
        for (LogFiles.Source source : sources) {
            String text = LogFiles.readForDisplay(source.file, PREVIEW_CHARS);
            if (text == null) {
                continue;
            }
            all.append("===== ").append(source.fileName).append(" =====\n").append(text).append("\n\n");
        }
        if (all.length() == 0) {
            host.setBusy(false, "There are no log files to copy.");
            return;
        }
        ClipboardManager clipboard = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        if (clipboard != null) {
            clipboard.setPrimaryClip(ClipData.newPlainText("Zero Hour Reforged logs", all.toString()));
            host.setBusy(false, "Copied the visible log previews to the clipboard.");
        } else {
            host.setBusy(false, "The clipboard is unavailable on this device.");
        }
    }

    @Override
    public void onClear() {
        LogFiles.clear(getFilesDir(), externalFiles());
        LogFiles.launcher(externalFiles(), "LOGS: cleared by the player");
        Log.i(TAG, "LOGS: cleared");
        refresh();
        Toast.makeText(this, "Logs cleared", Toast.LENGTH_SHORT).show();
    }

    @Override
    public void onRefresh() {
        LogFiles.launcher(externalFiles(), "LOGS: refreshed");
        refresh();
    }

    @Override
    public void onBack() {
        finish();
    }
}

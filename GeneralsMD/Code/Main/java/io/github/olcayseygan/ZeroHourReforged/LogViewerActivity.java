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
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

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
    protected void attachBaseContext(Context newBase) {
        super.attachBaseContext(AppLanguage.wrap(newBase));
    }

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
            sections.add(new LogSection(title(source.fileName), source.fileName, describe(source),
                    exists ? text : "", exists));
        }
        String status = getString(R.string.logs_status_summary, present, sources.size());
        host.render(sections, status, present == 0);
    }

    @Override
    public void onShare() {
        host.setBusy(true, getString(R.string.logs_building_zip));
        new Thread(() -> {
            String message;
            Uri uri = null;
            try {
                File zip = new File(getCacheDir(), ZIP_NAME);
                int count = LogFiles.zipAll(zip, sources);
                if (count == 0) {
                    message = getString(R.string.logs_no_files_share);
                } else {
                    uri = FileProvider.getUriForFile(this, getPackageName() + AUTHORITY_SUFFIX, zip);
                    message = getString(R.string.logs_sharing_zip, count, ZIP_NAME);
                }
            } catch (IOException | IllegalArgumentException e) {
                message = getString(R.string.logs_zip_failed, e.getMessage());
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
                    startActivity(Intent.createChooser(send,
                            getString(R.string.logs_share_chooser)));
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
            host.setBusy(false, getString(R.string.logs_no_files_copy));
            return;
        }
        ClipboardManager clipboard = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        if (clipboard != null) {
            clipboard.setPrimaryClip(ClipData.newPlainText(
                    getString(R.string.logs_clip_label), all.toString()));
            host.setBusy(false, getString(R.string.logs_copied));
        } else {
            host.setBusy(false, getString(R.string.logs_clipboard_unavailable));
        }
    }

    @Override
    public void onClear() {
        LogFiles.clear(getFilesDir(), externalFiles());
        LogFiles.launcher(externalFiles(), "LOGS: cleared by the player");
        Log.i(TAG, "LOGS: cleared");
        refresh();
        Toast.makeText(this, R.string.logs_cleared, Toast.LENGTH_SHORT).show();
    }

    @Override
    public void onRefresh() {
        LogFiles.launcher(externalFiles(), "LOGS: refreshed");
        refresh();
    }

    /** The localized section title for one of the six known log files. */
    private String title(String fileName) {
        int resource;
        switch (fileName) {
            case LogFiles.CRASH_PREV:
                resource = R.string.logs_title_previous_crash;
                break;
            case LogFiles.ENGINE:
                resource = R.string.logs_title_current_engine;
                break;
            case LogFiles.ENGINE_PREV:
                resource = R.string.logs_title_previous_engine;
                break;
            case LogFiles.LAUNCHER:
                resource = R.string.logs_title_launcher;
                break;
            case LogFiles.LAUNCHER_PREV:
                resource = R.string.logs_title_previous_launcher;
                break;
            case LogFiles.CRASH:
            default:
                resource = R.string.logs_title_current_crash;
                break;
        }
        return getString(resource);
    }

    /** The localized presence, size and modification time for a log section. */
    private String describe(LogFiles.Source source) {
        if (!source.exists()) {
            return getString(R.string.logs_missing_detail, source.file.getAbsolutePath());
        }
        SimpleDateFormat format = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.getDefault());
        return getString(R.string.logs_file_detail, source.size(),
                format.format(new Date(source.lastModified())), source.file.getAbsolutePath());
    }

    @Override
    public void onBack() {
        finish();
    }
}

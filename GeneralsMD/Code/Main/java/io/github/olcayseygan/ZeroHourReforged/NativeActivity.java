/*
 * NativeActivity for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.app.NativeActivity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.util.Log;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Toast;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.core.content.ContextCompat;

public class NativeActivity extends android.app.NativeActivity {

    private static final String TAG = "ZeroHourReforged";

    // SAF folder picker launcher
    private ActivityResultLauncher<Intent> folderPickerLauncher;
    private FolderPickerCallback folderPickerCallback;
    private int folderPickerType; // 0 = Zero Hour, 1 = Generals

    public interface FolderPickerCallback {
        void onFolderChosen(String path);
        void onFolderError(String error);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // Enable immersive fullscreen mode
        hideSystemUI();

        super.onCreate(savedInstanceState);

        // Register this activity with NativeBridge
        NativeBridge.setActivity(this);

        // Register SAF folder picker
        folderPickerLauncher = registerForActivityResult(
            new ActivityResultContracts.StartActivityForResult(),
            result -> {
                if (result.getResultCode() == RESULT_OK && result.getData() != null) {
                    Uri treeUri = result.getData().getData();
                    if (treeUri != null) {
                        // Persist URI permission
                        final int takeFlags = result.getData().getFlags()
                            & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                        try {
                            getContentResolver().takePersistableUriPermission(treeUri, takeFlags);
                        } catch (SecurityException e) {
                            Log.w(TAG, "Could not persist URI permission", e);
                        }

                        // Convert to path via DocumentsContract
                        String path = getPathFromTreeUri(treeUri);
                        if (folderPickerCallback != null) {
                            if (path != null) {
                                folderPickerCallback.onFolderChosen(path);
                            } else {
                                folderPickerCallback.onFolderError("Could not resolve folder path");
                            }
                        }
                    } else {
                        if (folderPickerCallback != null) {
                            folderPickerCallback.onFolderError("No folder selected");
                        }
                    }
                } else {
                    if (folderPickerCallback != null) {
                        folderPickerCallback.onFolderError("Folder selection cancelled");
                    }
                }
                folderPickerCallback = null;
            }
        );
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            hideSystemUI();
        }
    }

    private void hideSystemUI() {
        View decorView = getWindow().getDecorView();
        decorView.setSystemUiVisibility(
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_FULLSCREEN);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        // Handle back button to prevent accidental exit
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && event.getAction() == KeyEvent.ACTION_DOWN) {
            // Let the native code handle it
            return super.dispatchKeyEvent(event);
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        // Ensure touch events reach native code
        return super.dispatchTouchEvent(ev);
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        // Handle permission results if needed
    }

    /**
     * Show SAF folder picker for Zero Hour installation directory
     */
    public void pickZeroHourFolder(FolderPickerCallback callback) {
        this.folderPickerCallback = callback;
        this.folderPickerType = 0;

        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.putExtra(Intent.EXTRA_TITLE, "Choose your Command & Conquer Generals Zero Hour folder");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION |
                        Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);

        try {
            folderPickerLauncher.launch(intent);
        } catch (Exception e) {
            Log.e(TAG, "Failed to launch folder picker", e);
            if (callback != null) {
                callback.onFolderError("Could not open folder picker: " + e.getMessage());
                this.folderPickerCallback = null;
            }
        }
    }

    /**
     * Show SAF folder picker for original Generals installation directory
     */
    public void pickGeneralsFolder(FolderPickerCallback callback) {
        this.folderPickerCallback = callback;
        this.folderPickerType = 1;

        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.putExtra(Intent.EXTRA_TITLE, "Choose your Command & Conquer Generals folder (the original game)");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION |
                        Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);

        try {
            folderPickerLauncher.launch(intent);
        } catch (Exception e) {
            Log.e(TAG, "Failed to launch Generals folder picker", e);
            if (callback != null) {
                callback.onFolderError("Could not open folder picker: " + e.getMessage());
                this.folderPickerCallback = null;
            }
        }
    }

    /**
     * Convert a tree URI to a filesystem path (best effort)
     * Note: On Android 10+, direct filesystem access is restricted.
     * The native code should use the URI via ContentResolver if possible.
     */
    private String getPathFromTreeUri(Uri treeUri) {
        // For SAF tree URIs, we can't get a direct filesystem path.
        // The native code should use the URI via JNI and ContentResolver.
        // But for compatibility with existing code expecting a path,
        // we return the URI string which the native code can use with
        // AContentResolver_openFileDescriptor etc.
        return treeUri.toString();
    }

    /**
     * Vibrate the device (for haptic feedback)
     */
    public void vibrate(long durationMs) {
        if (ContextCompat.checkSelfPermission(this, android.Manifest.permission.VIBRATE)
                == PackageManager.PERMISSION_GRANTED) {
            android.os.Vibrator vibrator = (android.os.Vibrator) getSystemService(VIBRATOR_SERVICE);
            if (vibrator != null && vibrator.hasVibrator()) {
                if (android.os.Build.VERSION.SDK_INT >= 26) {
                    vibrator.vibrate(android.os.VibrationEffect.createOneShot(durationMs,
                        android.os.VibrationEffect.DEFAULT_AMPLITUDE));
                } else {
                    vibrator.vibrate(durationMs);
                }
            }
        }
    }

    /**
     * Open a URL in the system browser
     */
    public void openUrl(String url) {
        Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            startActivity(intent);
        } catch (Exception e) {
            Log.e(TAG, "Failed to open URL: " + url, e);
        }
    }

    /**
     * Show a toast message
     */
    public void showToast(String message) {
        runOnUiThread(() -> Toast.makeText(this, message, Toast.LENGTH_LONG).show());
    }
}
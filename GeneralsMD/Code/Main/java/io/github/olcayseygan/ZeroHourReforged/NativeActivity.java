/*
 * NativeActivity for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.util.Log;
import android.view.View;
import android.widget.Toast;

import org.libsdl.app.SDLActivity;

import java.io.File;

/**
 * The game's activity: SDL3's SDLActivity, which loads the game's own shared library and calls its
 * SDL_main on a thread of its own, plus what the port adds on top.
 *
 * <p>SDL3 no longer supports android.app.NativeActivity: SDLActivity is the Java half of SDL on
 * Android (audio, input, HID and the surface all come through it).  Subclassing it, as SDL's own
 * README-android.md says, keeps all of that and lets this class own the folder picker.
 *
 * <p>The game reads its data with ordinary file calls, so a Storage Access Framework tree URI is
 * not enough: the picked tree is turned into a real path under shared storage, which needs
 * MANAGE_EXTERNAL_STORAGE ("All files access") on Android 11 and later.  Without it the picker says
 * so and sends the player to the settings screen rather than failing silently.
 */
public class NativeActivity extends SDLActivity {

    private static final String TAG = "ZeroHourReforged";
    private static final int REQUEST_PICK_FOLDER = 0x5a01;

    private static NativeActivity sInstance;
    private static boolean sPickingGenerals;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        sInstance = this;
        NativeBridge.setActivity(this);
        hideSystemUI();
    }

    @Override
    protected void onDestroy() {
        if (sInstance == this) {
            sInstance = null;
        }
        super.onDestroy();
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

    // --- SDL entry point -------------------------------------------------------------------

    /** SDL3 is linked into the game's own library, so that is the only one to load. */
    @Override
    protected String[] getLibraries() {
        return new String[] { "generals" };
    }

    @Override
    protected String getMainSharedObject() {
        return getApplicationInfo().nativeLibraryDir + "/libgenerals.so";
    }

    @Override
    protected String getMainFunction() {
        return "SDL_main";
    }

    /** Arguments come from the launch intent: adb shell am start ... --es args "-headless". */
    @Override
    protected String[] getArguments() {
        Intent intent = getIntent();
        String args = intent != null ? intent.getStringExtra("args") : null;
        if (args == null || args.trim().isEmpty()) {
            return new String[0];
        }
        return args.trim().split("\\s+");
    }

    // --- The folder picker ----------------------------------------------------------------

    /** Called from native code (through JNI) to ask for the game's folder. */
    public void requestFolderPick(final String title, final boolean generals) {
        runOnUiThread(() -> startFolderPicker(title, generals));
    }

    private void startFolderPicker(String title, boolean generals) {
        sPickingGenerals = generals;

        if (!Environment.isExternalStorageManager()) {
            requestAllFilesAccess();
            NativeBridge.nativeOnFolderError(
                "Zero Hour Reforged needs \"All files access\" to read the game's data.\n\n"
                + "Allow it in the settings screen that just opened, then choose the folder again.");
            return;
        }

        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.putExtra(Intent.EXTRA_TITLE, title);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
            | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
            | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION
            | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQUEST_PICK_FOLDER);
        } catch (Exception e) {
            Log.e(TAG, "could not open the folder picker", e);
            NativeBridge.nativeOnFolderError("Could not open the folder picker: " + e.getMessage());
        }
    }

    private void requestAllFilesAccess() {
        try {
            Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                Uri.parse("package:" + getPackageName()));
            startActivity(intent);
            Toast.makeText(this, "Allow \"All files access\" for Zero Hour Reforged", Toast.LENGTH_LONG).show();
        } catch (Exception e) {
            Log.e(TAG, "could not open the all-files settings", e);
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_PICK_FOLDER) {
            return;
        }

        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            NativeBridge.nativeOnFolderError("No folder was chosen.");
            return;
        }

        Uri treeUri = data.getData();
        final int takeFlags = data.getFlags()
            & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        try {
            getContentResolver().takePersistableUriPermission(treeUri, takeFlags);
        } catch (SecurityException e) {
            Log.w(TAG, "could not keep the folder permission", e);
        }

        String path = treeUriToPath(treeUri);
        if (path == null) {
            NativeBridge.nativeOnFolderError(
                "That folder is not on shared storage, so the game cannot read it with file calls.\n\n"
                + "Move the game to internal storage (for example /sdcard/Games/ZeroHour) and choose it again.");
            return;
        }

        if (sPickingGenerals) {
            NativeBridge.nativeOnGeneralsFolderChosen(path);
        } else {
            NativeBridge.nativeOnFolderChosen(path);
        }
    }

    /**
     * A DocumentsProvider tree id names a volume and a path inside it ("primary:Games/ZeroHour").
     * The game needs a path it can fopen(), so this maps the two shared-storage volumes onto the
     * directories they are mounted at.  NULL for anything else (a cloud provider, a USB volume).
     */
    private String treeUriToPath(Uri treeUri) {
        final String documentId;
        try {
            documentId = DocumentsContract.getTreeDocumentId(treeUri);
        } catch (Exception e) {
            Log.e(TAG, "not a document tree: " + treeUri, e);
            return null;
        }
        if (documentId == null) {
            return null;
        }

        final int colon = documentId.indexOf(':');
        final String volume = colon < 0 ? documentId : documentId.substring(0, colon);
        final String relative = colon < 0 ? "" : documentId.substring(colon + 1);

        final File root;
        if ("primary".equalsIgnoreCase(volume) || "home".equalsIgnoreCase(volume)) {
            root = Environment.getExternalStorageDirectory();
        } else {
            root = new File("/storage/" + volume);
        }

        final File folder = relative.isEmpty() ? root : new File(root, relative);
        if (!folder.isDirectory() || !folder.canRead()) {
            Log.w(TAG, "cannot read " + folder.getAbsolutePath());
            return null;
        }
        return folder.getAbsolutePath();
    }
}

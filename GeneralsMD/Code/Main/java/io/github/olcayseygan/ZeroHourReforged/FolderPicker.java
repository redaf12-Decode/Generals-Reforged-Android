/*
 * FolderPicker for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.ContentResolver;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.util.Log;

import java.io.File;

/**
 * The system folder picker and the one thing it cannot give the game: a real path.
 *
 * <p>The picker ({@code ACTION_OPEN_DOCUMENT_TREE}) is the only way to read an arbitrary folder
 * without asking for the restricted "all files access" permission, and it answers with a
 * {@code content://} tree URI. The engine's file layer is POSIX {@code open}/{@code opendir}/
 * {@code stat}/{@code chdir}, so a URI is useless to it: the tree's document id names a volume and a
 * path inside it ({@code primary:Games/ZeroHour}), and that has to be mapped onto the directory the
 * volume is mounted at. Reading the result by path is what "all files access" buys, which is why the
 * launcher asks for it before opening the picker.
 *
 * <p>Every provider call is wrapped: a revoked grant or an exotic provider must produce a message,
 * never an exception on the UI thread.
 */
final class FolderPicker {

    private static final String TAG = "ZeroHourReforged";

    private FolderPicker() {
    }

    /** The picker intent, with the read grant the launcher persists when the player chooses. */
    static Intent createIntent(String title) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        if (title != null && !title.isEmpty()) {
            intent.putExtra(Intent.EXTRA_TITLE, title);
        }
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION
                | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
        return intent;
    }

    /**
     * The real directory a picked tree is mounted at, or null when it is not on shared storage (a
     * cloud provider, a USB volume the app cannot open by path).
     */
    static String realPath(Uri treeUri) {
        final String documentId;
        try {
            documentId = DocumentsContract.getTreeDocumentId(treeUri);
        } catch (RuntimeException e) {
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

    /**
     * The picked folder's display name, for the launcher. The provider is asked through the tree's
     * <em>root document</em> URI, because a bare tree URI is not a document URI and a provider
     * rejects it; the last path segment is the fallback when the provider will not answer.
     */
    static String displayName(ContentResolver resolver, Uri treeUri) {
        Uri root = rootDocumentUri(treeUri);
        if (root != null && resolver != null) {
            try (Cursor cursor = resolver.query(root,
                    new String[] { DocumentsContract.Document.COLUMN_DISPLAY_NAME },
                    null, null, null)) {
                if (cursor != null && cursor.moveToFirst()) {
                    String name = cursor.getString(0);
                    if (name != null && !name.isEmpty()) {
                        return name;
                    }
                }
            } catch (RuntimeException e) {
                Log.w(TAG, "the provider would not name the picked folder", e);
            }
        }
        String segment = treeUri.getLastPathSegment();
        return segment != null ? segment : "";
    }

    /** The document URI of a tree's root ({@code .../tree/<treeId>/document/<treeId>}). */
    static Uri rootDocumentUri(Uri treeUri) {
        try {
            Uri.Builder builder = new Uri.Builder()
                    .scheme(treeUri.getScheme())
                    .authority(treeUri.getAuthority());
            for (String segment : SafTreeUri.rootDocumentSegments(treeUri.getPathSegments())) {
                builder.appendPath(segment);
            }
            return builder.build();
        } catch (IllegalArgumentException e) {
            Log.e(TAG, "not a tree URI: " + treeUri, e);
            return null;
        }
    }
}

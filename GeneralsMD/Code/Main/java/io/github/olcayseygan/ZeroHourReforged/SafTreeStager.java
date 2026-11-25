/*
 * SafTreeStager for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Ported from the Android port's storage implementation (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/SafTreeStager.java).
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

/**
 * Reads a folder the player granted through the system folder picker ({@code content://} tree) and
 * stages it into a real filesystem directory the engine can open.
 *
 * <p>The Storage Access Framework is the only way to read an arbitrary folder without the
 * restricted "all files access" permission, and it returns {@code content://} URIs. The engine
 * cannot open those - its file layer is POSIX {@code open}/{@code opendir}/{@code stat}/{@code chdir}
 * - so the files are copied, once, into the app's own internal files directory
 * ({@code getFilesDir()/gamedata}, {@link InternalStorageLayout#gameDataRoot}), which is a real path
 * the app may always write with no permission.
 * The copy is incremental (see {@link GameDataStaging}), so it happens once and later launches
 * copy nothing unless the picked folder changed.
 *
 * <p>The tree walk and the copy use the platform's own {@link DocumentsContract} and
 * {@link ContentResolver} - no third-party dependency - so the app still declares no storage
 * permission and adds no library.
 */
public final class SafTreeStager {

    private static final String TAG = "ZH.SafTreeStager";

    private SafTreeStager() {
    }

    /** Raised when the picked tree cannot be read or staged; the message is shown to the player. */
    public static final class StagingException extends IOException {
        private static final long serialVersionUID = 1L;

        public StagingException(String message, Throwable cause) {
            super(message, cause);
        }

        public StagingException(String message) {
            super(message);
        }
    }

    /** A file's state while it is being staged, and the plan {@link GameDataStaging} works out. */
    public static final class Scan {
        public final List<GameDataStaging.FileState> files;
        /** Document URIs, in the same order as {@code files}. */
        public final List<Uri> uris;

        Scan(List<GameDataStaging.FileState> files, List<Uri> uris) {
            this.files = files;
            this.uris = uris;
        }
    }

    /**
     * The files below a tree URI, recursively. A directory the provider refuses to list is skipped
     * (the engine treats a missing directory as missing data, not a crash); a file the provider
     * cannot stat is left out, so staging copies it again rather than trusting a size of zero.
     */
    public static Scan scan(ContentResolver resolver, Uri treeUri) throws IOException {
        List<GameDataStaging.FileState> files = new ArrayList<>();
        List<Uri> uris = new ArrayList<>();
        // The picked URI is a tree, not a document: resolve its root document before walking. Walking
        // the bare tree URI threw IllegalArgumentException in getDocumentId, which the walker swallowed
        // as an unreadable directory, so staging copied nothing.
        walk(resolver, rootDocumentUri(treeUri), "", files, uris);
        Log.i(TAG, "scanned the tree: " + files.size() + " file(s)");
        return new Scan(files, uris);
    }

    private static void walk(ContentResolver resolver, Uri directory, String prefix,
            List<GameDataStaging.FileState> files, List<Uri> uris) throws IOException {
        List<Document> children = listChildren(resolver, directory);
        for (Document child : children) {
            String path = prefix + child.name;
            if (child.isDirectory) {
                walk(resolver, child.uri, path + "/", files, uris);
            } else {
                // A size of -1 means the provider did not report one (common for cloud-backed
                // documents).  The file is still a file: it goes into the plan and is copied with
                // streams, and only a real read failure can stop it.
                files.add(new GameDataStaging.FileState(path, child.size, child.lastModified));
                uris.add(child.uri);
            }
        }
    }

    private static final class Document {
        final Uri uri;
        final String name;
        final boolean isDirectory;
        final long size;
        final long lastModified;

        Document(Uri uri, String name, boolean isDirectory, long size, long lastModified) {
            this.uri = uri;
            this.name = name;
            this.isDirectory = isDirectory;
            this.size = size;
            this.lastModified = lastModified;
        }
    }

    /**
     * The document URI of a tree's root. A tree URI the picker returns
     * ({@code content://.../tree/<treeId>}) is not itself a document URI: neither
     * {@link DocumentsContract#getDocumentId(Uri)} nor a provider's {@code query} accepts it. A
     * provider resolves the root through {@code .../tree/<treeId>/document/<treeId>} - the document
     * id of a tree's root is the tree id itself, which is exactly what {@code DocumentFile}'s
     * {@code fromTreeUri} builds - so this turns the picked URI into one the provider answers.
     *
     * <p>The shape is computed by {@link SafTreeUri} (pure, unit-tested), the same rule a provider's
     * URI matcher enforces, and assembled the way {@code DocumentsContract} does.
     */
    public static Uri rootDocumentUri(Uri treeUri) {
        Uri.Builder builder = new Uri.Builder()
                .scheme(treeUri.getScheme())
                .authority(treeUri.getAuthority());
        for (String segment : SafTreeUri.rootDocumentSegments(treeUri.getPathSegments())) {
            builder.appendPath(segment);
        }
        return builder.build();
    }

    private static List<Document> listChildren(ContentResolver resolver, Uri directory) throws IOException {
        final Uri children;
        try {
            children = DocumentsContract.buildChildDocumentsUriUsingTree(
                    directory, DocumentsContract.getDocumentId(directory));
        } catch (RuntimeException e) {
            throw new StagingException("Could not address the folder " + directory + ": " + e, e);
        }
        String[] columns = {
            DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE,
            DocumentsContract.Document.COLUMN_SIZE,
            DocumentsContract.Document.COLUMN_LAST_MODIFIED,
        };
        List<Document> documents = new ArrayList<>();
        try (Cursor cursor = resolver.query(children, columns, null, null, null)) {
            if (cursor == null) {
                // A null cursor is a provider that did not answer, not a folder with no files.
                // Treating it as empty is how a revoked grant or a moved folder became "staging
                // succeeded, with nothing copied"; staging stops here instead.
                throw new StagingException("The folder " + directory
                        + " could not be read: the provider returned no answer. Nothing was staged.");
            }
            // A provider is free to omit a column; the required ones (id, name, mime) are looked up
            // by index and a row without them is skipped, and the optional size/time are absent for
            // some providers (size -1 means "unknown", so the file is copied rather than trusted).
            int idAt = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DOCUMENT_ID);
            int nameAt = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DISPLAY_NAME);
            int mimeAt = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_MIME_TYPE);
            int sizeAt = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_SIZE);
            int modifiedAt = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_LAST_MODIFIED);
            while (cursor.moveToNext()) {
                String id = idAt >= 0 ? cursor.getString(idAt) : null;
                String name = nameAt >= 0 ? cursor.getString(nameAt) : null;
                String mime = mimeAt >= 0 ? cursor.getString(mimeAt) : null;
                if (id == null || name == null) {
                    continue;
                }
                boolean isDirectory = DocumentsContract.Document.MIME_TYPE_DIR.equals(mime);
                long size = sizeAt < 0 || cursor.isNull(sizeAt) ? -1 : cursor.getLong(sizeAt);
                long modified = modifiedAt < 0 || cursor.isNull(modifiedAt)
                        ? 0 : cursor.getLong(modifiedAt);
                documents.add(new Document(
                        DocumentsContract.buildDocumentUriUsingTree(directory, id),
                        name, isDirectory, size, modified));
            }
        } catch (RuntimeException e) {
            // The provider refused this directory (a permission revoked mid-walk, an exotic provider,
            // or one that does not answer this URI).  Skipping it would make an unreadable folder
            // look empty and let a partial copy pass as complete, so staging fails with the exact
            // URI and reason.
            Log.e(TAG, "the provider refused a directory during the walk: " + directory, e);
            throw new StagingException("The folder " + directory + " could not be listed: " + e
                    + ". Nothing was staged.", e);
        }
        return documents;
    }

    /**
     * Brings {@code stagingRoot} up to date with the tree at {@code treeUri}: copies what changed,
     * deletes what the source no longer has, and records the result in a manifest beside it.
     * {@code onProgress} is called with the number of bytes copied so far, from the copying thread.
     */
    public static void stage(ContentResolver resolver, Uri treeUri, File stagingRoot,
            GameDataStaging.ProgressListener onProgress) throws IOException {
        stage(resolver, scan(resolver, treeUri), stagingRoot, onProgress);
    }

    /**
     * The files in a scan, '/'-separated, for {@link GameFolderValidator}: the launcher checks what
     * the tree holds before it copies gigabytes of it, and refuses a folder that cannot be played.
     */
    public static List<String> relativePaths(Scan scan) {
        List<String> paths = new ArrayList<>();
        for (GameDataStaging.FileState file : scan.files) {
            paths.add(file.relativePath);
        }
        return paths;
    }

    /**
     * Brings {@code stagingRoot} up to date with an already scanned tree. Split from
     * {@link #stage(ContentResolver, Uri, File, GameDataStaging.ProgressListener)} so the launcher
     * can validate the scan first and not copy a folder that is not a game installation.
     */
    public static void stage(ContentResolver resolver, Scan scan, File stagingRoot,
            GameDataStaging.ProgressListener onProgress) throws IOException {
        // A tree that answered nothing, where a copy is already staged, is almost always a grant
        // that was revoked (or a provider that refuses the URI now) rather than a folder the player
        // emptied. Deleting the staged copy in that case would destroy data the player cannot see
        // is gone, so it is refused instead.
        if (scan.files.isEmpty() && hasStagedFiles(stagingRoot)) {
            throw new StagingException("The folder returned no files at all. Its access may have "
                    + "been revoked, or the folder moved: choose it again.");
        }
        // A copy interrupted before its rename leaves a ".part" beside the real file; it is not in
        // the manifest, so it is not the engine's and is cleared before this run plans anything.
        deleteInterruptedCopies(stagingRoot);
        // The recorded state is trusted only for files that are still there at the recorded size: a
        // file the engine deleted from the root (it removes Data/INI/INIZH.big at start-up, as on
        // desktop) or a copy a crash truncated is re-copied rather than assumed present.
        List<GameDataStaging.FileState> recorded = new ArrayList<>();
        for (GameDataStaging.FileState file : GameDataStaging.parse(readManifest(stagingRoot))) {
            File staged = new File(stagingRoot, file.relativePath);
            if (staged.isFile() && staged.length() == file.size) {
                recorded.add(file);
            }
        }
        GameDataStaging.Plan plan = GameDataStaging.plan(scan.files, recorded);

        if (!stagingRoot.isDirectory() && !stagingRoot.mkdirs()) {
            throw new StagingException("Could not make the game data folder " + stagingRoot);
        }

        // The copy is gigabytes on the first run. Refuse clearly rather than filling the volume.
        long needed = plan.bytesToCopy();
        long available = stagingRoot.getUsableSpace();
        if (needed > available) {
            throw new StagingException("Not enough space: the game data needs "
                    + (needed / (1024 * 1024)) + " MB but only " + (available / (1024 * 1024))
                    + " MB is free.");
        }

        // Deletions first, so a rename does not need room for both copies at once.
        for (String relative : plan.toDelete) {
            File stale = new File(stagingRoot, relative);
            if (stale.exists() && !stale.delete()) {
                throw new StagingException("Could not remove the old file " + relative);
            }
        }

        long copied = 0;
        List<GameDataStaging.FileState> done = new ArrayList<>();
        for (int i = 0; i < scan.files.size(); i++) {
            GameDataStaging.FileState file = scan.files.get(i);
            File target = new File(stagingRoot, file.relativePath);
            boolean copy = plan.copies(file);
            if (copy) {
                File parent = target.getParentFile();
                if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                    throw new StagingException("Could not make the folder for " + file.relativePath);
                }
                copied += copyFile(resolver, scan.uris.get(i), target, file.size);
                if (onProgress != null) {
                    onProgress.onProgress(copied, plan.bytesToCopy());
                }
            }
            // Re-stat the file we actually wrote: its size is what the next launch compares against.
            done.add(new GameDataStaging.FileState(file.relativePath, target.length(),
                    file.lastModified));
        }

        // A folder the source no longer has leaves its files deleted and its directories empty.
        // Removing them keeps the staged tree the shape of the source, so a later validation does
        // not walk through directories that hold nothing.
        pruneEmptyDirectories(stagingRoot);

        writeManifest(stagingRoot, GameDataStaging.serialize(done));
    }

    private static void pruneEmptyDirectories(File directory) {
        File[] children = directory.listFiles();
        if (children == null) {
            return;
        }
        for (File child : children) {
            if (child.isDirectory()) {
                pruneEmptyDirectories(child);
                File[] left = child.listFiles();
                if (left != null && left.length == 0) {
                    child.delete();
                }
            }
        }
    }

    private static boolean hasStagedFiles(File stagingRoot) {
        File[] children = stagingRoot.isDirectory() ? stagingRoot.listFiles() : null;
        return children != null && children.length > 0;
    }

    /**
     * Copies one document into {@code target} and returns the bytes written.  The provider's
     * reported size is a hint, not a requirement: a size of {@code -1} copies normally, and a
     * known size is checked against what the stream actually delivered.  The bytes are flushed to
     * the file descriptor and the file is renamed into place, so a copy the player interrupts or
     * the OS kills never leaves a half file the engine would open as if it were whole.
     */
    private static long copyFile(ContentResolver resolver, Uri source, File target, long expectedSize)
            throws IOException {
        File temporary = new File(target.getPath() + ".part");
        long written = 0;
        try {
            try (InputStream in = resolver.openInputStream(source)) {
                if (in == null) {
                    throw new StagingException("Could not read " + source);
                }
                try (FileOutputStream out = new FileOutputStream(temporary)) {
                    byte[] buffer = new byte[1 << 16];
                    int read;
                    while ((read = in.read(buffer)) > 0) {
                        out.write(buffer, 0, read);
                        written += read;
                    }
                    out.getFD().sync();
                }
            }
            if (expectedSize >= 0 && written != expectedSize) {
                throw new StagingException("The copy of " + target.getName() + " stopped at "
                        + written + " of " + expectedSize + " bytes.");
            }
            if (!temporary.renameTo(target)) {
                throw new StagingException("Could not finish writing " + target.getName());
            }
            if (target.length() != written) {
                long actual = target.length();
                target.delete();
                throw new StagingException("The copy of " + target.getName() + " is "
                        + actual + " bytes, not the " + written + " that were read.");
            }
            return written;
        } catch (SecurityException e) {
            throw new StagingException("Access to the game folder was refused; pick it again.", e);
        } catch (IOException e) {
            throw e;
        } finally {
            if (temporary.exists() && !temporary.equals(target)) {
                temporary.delete();
            }
        }
    }

    private static String readManifest(File stagingRoot) {
        File manifest = manifestFile(stagingRoot);
        if (!manifest.isFile()) {
            return "";
        }
        try {
            byte[] bytes = new byte[(int) manifest.length()];
            try (InputStream in = new java.io.FileInputStream(manifest)) {
                int read = in.read(bytes);
                return read > 0 ? new String(bytes, 0, read, java.nio.charset.StandardCharsets.UTF_8) : "";
            }
        } catch (IOException e) {
            return "";
        }
    }

    private static void writeManifest(File stagingRoot, String text) throws IOException {
        try (OutputStream out = new FileOutputStream(manifestFile(stagingRoot))) {
            out.write(text.getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
    }

    private static File manifestFile(File stagingRoot) {
        return new File(stagingRoot, ".staged-manifest");
    }

    private static void deleteInterruptedCopies(File directory) {
        File[] children = directory.listFiles();
        if (children == null) {
            return;
        }
        for (File child : children) {
            if (child.isDirectory()) {
                deleteInterruptedCopies(child);
            } else if (child.getName().endsWith(".part")) {
                child.delete();
            }
        }
    }

    /**
     * The app's staging directory: a real path under the app's own internal files directory,
     * {@code <internal files>/gamedata}.
     *
     * <p>Internal storage, not the external files directory: it is the one place the app may always
     * read and write with no permission and no scoped-storage rules, it is not unmounted when the
     * device is, and it is where the engine's user data already lives (its HOME,
     * {@code SDL_GetAndroidInternalStoragePath}). Keeping the installation and the user data under
     * one directory is what makes the engine's working directory, {@code -root}, {@code HOME} and the
     * save paths agree without a second convention. The engine opens it with plain POSIX calls, which
     * need a real path - not the {@code content://} URI the picker returns.
     */
    public static File stagingRoot(Context context) {
        return InternalStorageLayout.gameDataRoot(context.getFilesDir());
    }

    /**
     * Removes the staged copy: every file and directory under {@code stagingRoot}, the root itself
     * included. Used when the player forgets the folder, so the space comes back.
     *
     * <p>FALSE when something could not be removed. Partial removal is not an error in itself - the
     * next staging run re-copies what is missing and deletes what the source does not have - but the
     * player is told, because a copy left behind is space they may want.
     */
    public static boolean deleteStaged(File stagingRoot) {
        if (stagingRoot == null || !stagingRoot.exists()) {
            return true;
        }
        File[] children = stagingRoot.listFiles();
        boolean removed = true;
        if (children != null) {
            for (File child : children) {
                removed &= deleteTree(child);
            }
        }
        return stagingRoot.delete() && removed;
    }

    private static boolean deleteTree(File file) {
        File[] children = file.isDirectory() ? file.listFiles() : null;
        boolean removed = true;
        if (children != null) {
            for (File child : children) {
                removed &= deleteTree(child);
            }
        }
        return file.delete() && removed;
    }

    /** The picked tree's display name, for the setup screen; null when the provider does not say. */
    public static String displayName(ContentResolver resolver, Uri treeUri) {
        String[] columns = { DocumentsContract.Document.COLUMN_DISPLAY_NAME };
        // Query the tree's ROOT DOCUMENT, not the tree URI itself. A provider's query() rejects a bare
        // tree URI with UnsupportedOperationException ("Unsupported Uri"), which previously escaped
        // here and killed the app on the UI thread the instant the player pressed "Use this folder".
        try (Cursor cursor = resolver.query(rootDocumentUri(treeUri), columns, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int at = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DISPLAY_NAME);
                if (at >= 0) {
                    String name = cursor.getString(at);
                    if (name != null && !name.isEmpty()) {
                        return name;
                    }
                }
            }
        } catch (RuntimeException e) {
            // A provider that cannot answer (revoked mid-flight, an exotic provider, or an old one
            // that rejects the root-document URI): fall back to the URI's own last segment. Never let
            // this reach the Activity: a name is cosmetic and must not abort the pick.
            Log.w(TAG, "could not read the tree's display name; using the URI's last segment", e);
        }
        return treeUri.getLastPathSegment();
    }
}

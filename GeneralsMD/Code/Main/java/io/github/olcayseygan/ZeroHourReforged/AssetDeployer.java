/*
 * AssetDeployer for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Ported from the Android port's storage implementation (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/AssetDeployer.java).
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
import android.content.res.AssetManager;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Copies the APK's packaged defaults ({@code assets/gamedata/**}) into the game root, preserving
 * their relative paths.
 *
 * <p>These are files the port itself supplies, not game data: the player's {@code .big} archives are
 * never packaged. This APK ships {@code assets/gamedata/DefaultOptions.ini} (the first-run detail
 * settings), {@code assets/gamedata/gamecontrollerdb.txt} (the pad mappings SDL reads from the
 * working directory) and {@code assets/gamedata/dxvk.conf}; the engine opens them from its working
 * directory, which is the game root, so they have to exist there.
 *
 * <p>The destination is the copy of the player's own game folder, so a file already there may be
 * theirs. The policy is therefore not "overwrite" and not "copy-if-missing" but
 * {@link InternalStorageLayout#decide}: copy what is absent, replace a file this app deployed and
 * that nobody has edited since, and leave everything else alone. That needs a record of what was
 * written and with which content, kept in the app's own storage ({@code <files>/deployed-assets.txt})
 * rather than in the player's game folder. It is what makes a fix the port ships reach an install
 * that already has the old copy, without ever overwriting game data.
 *
 * <p>Files are written to {@code .part} and renamed, so an interrupted copy never leaves a half file
 * the engine would open.
 */
public final class AssetDeployer {

    private static final String TAG = "ZH.AssetDeployer";

    /** Where the record of what was deployed lives: the app's own storage, never the game folder. */
    public static final String MANIFEST_NAME = "deployed-assets.txt";

    private AssetDeployer() {
    }

    /** What the deployment did, and why it stopped. */
    public static final class Result {
        public final boolean ok;
        /** The packaged asset path and the reason, when {@code ok} is false. */
        public final String failure;
        public final int copied;
        public final int updated;
        public final int skipped;

        Result(boolean ok, String failure, int copied, int updated, int skipped) {
            this.ok = ok;
            this.failure = failure;
            this.copied = copied;
            this.updated = updated;
            this.skipped = skipped;
        }
    }

    /**
     * Brings {@code gameRoot} up to date with the packaged defaults. A no-op when the APK carries no
     * {@code assets/gamedata} tree, and when every packaged file is already in place.
     */
    public static Result deploy(Context context, File gameRoot) {
        if (gameRoot == null) {
            return new Result(false, "No game folder is staged.", 0, 0, 0);
        }
        if (!gameRoot.isDirectory() && !gameRoot.mkdirs()) {
            return new Result(false, "Could not create the game folder " + gameRoot.getAbsolutePath(), 0, 0, 0);
        }

        AssetManager assets = context.getAssets();
        Map<String, String> packaged = new LinkedHashMap<>();
        String failure = collect(assets, InternalStorageLayout.PACKAGED_GAME_DATA, "", packaged);
        if (failure != null) {
            return new Result(false, failure, 0, 0, 0);
        }

        Map<String, String> present = new HashMap<>();
        for (String relative : packaged.keySet()) {
            File file = new File(gameRoot, relative);
            if (file.isFile()) {
                present.put(relative, hashOf(file));
            }
        }

        File manifest = new File(context.getFilesDir(), MANIFEST_NAME);
        Map<String, String> deployed = InternalStorageLayout.parseManifest(readText(manifest));
        List<InternalStorageLayout.DeploymentStep> plan =
                InternalStorageLayout.deploymentPlan(packaged, present, deployed);

        int copied = 0;
        int updated = 0;
        for (InternalStorageLayout.DeploymentStep step : plan) {
            File target = new File(gameRoot, step.path);
            File parent = target.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                return new Result(false, "Could not create " + parent.getAbsolutePath(), copied, updated, 0);
            }
            try {
                copy(assets, InternalStorageLayout.PACKAGED_GAME_DATA + "/" + step.path, target);
            } catch (IOException e) {
                return new Result(false, "Could not deploy " + step.path + ": " + e.getMessage(), copied, updated, 0);
            }
            deployed.put(step.path, packaged.get(step.path));
            if (step.action == InternalStorageLayout.Action.UPDATE) {
                ++updated;
            } else {
                ++copied;
            }
        }

        int skipped = packaged.size() - plan.size();
        if (!plan.isEmpty()) {
            writeText(manifest, InternalStorageLayout.formatManifest(deployed));
            Log.i(TAG, "deployed " + copied + " new and " + updated + " updated packaged file(s) into "
                    + gameRoot.getAbsolutePath() + "; " + skipped + " left as they were");
        }
        return new Result(true, null, copied, updated, skipped);
    }

    /** Every file below {@code assets/<assetPath>} with its SHA-256; null on success. */
    private static String collect(AssetManager assets, String assetPath, String prefix, Map<String, String> files) {
        String[] children;
        try {
            children = assets.list(assetPath);
        } catch (IOException e) {
            // The APK's own assets: a directory that is absent simply carries nothing.
            Log.w(TAG, "could not list " + assetPath, e);
            return null;
        }
        if (children == null || children.length == 0) {
            // AssetManager.list answers an empty array for a file as well as for an empty directory.
            if (prefix.isEmpty()) {
                return null;
            }
            try (InputStream in = assets.open(assetPath)) {
                files.put(prefix, hashOf(in));
            } catch (IOException e) {
                return "Could not read the packaged asset " + prefix + ": " + e.getMessage();
            }
            return null;
        }
        for (String child : children) {
            String path = prefix.isEmpty() ? child : prefix + "/" + child;
            String failure = collect(assets, assetPath + "/" + child, path, files);
            if (failure != null) {
                return failure;
            }
        }
        return null;
    }

    private static void copy(AssetManager assets, String assetPath, File target) throws IOException {
        File temporary = new File(target.getPath() + ".part");
        try {
            try (InputStream in = assets.open(assetPath);
                    OutputStream out = new FileOutputStream(temporary)) {
                byte[] buffer = new byte[1 << 16];
                int read;
                while ((read = in.read(buffer)) > 0) {
                    out.write(buffer, 0, read);
                }
            }
        } catch (IOException e) {
            temporary.delete();
            throw e;
        }
        if (!temporary.renameTo(target)) {
            temporary.delete();
            throw new IOException("could not finish writing " + target.getName());
        }
    }

    private static String hashOf(File file) {
        try (InputStream in = new java.io.FileInputStream(file)) {
            return hashOf(in);
        } catch (IOException e) {
            // An unreadable destination is not ours to replace: no hash means the file is kept.
            Log.w(TAG, "could not read " + file.getAbsolutePath(), e);
            return "";
        }
    }

    private static String hashOf(InputStream in) throws IOException {
        MessageDigest digest;
        try {
            digest = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new IOException("SHA-256 is unavailable", e);
        }
        byte[] buffer = new byte[1 << 16];
        int read;
        while ((read = in.read(buffer)) > 0) {
            digest.update(buffer, 0, read);
        }
        StringBuilder hex = new StringBuilder(64);
        for (byte b : digest.digest()) {
            hex.append(Character.forDigit((b >> 4) & 0xf, 16)).append(Character.forDigit(b & 0xf, 16));
        }
        return hex.toString();
    }

    private static String readText(File file) {
        if (!file.isFile()) {
            return "";
        }
        try {
            byte[] bytes = new byte[(int) file.length()];
            try (InputStream in = new java.io.FileInputStream(file)) {
                int read = in.read(bytes);
                return read > 0 ? new String(bytes, 0, read, StandardCharsets.UTF_8) : "";
            }
        } catch (IOException e) {
            Log.w(TAG, "could not read " + file.getAbsolutePath(), e);
            return "";
        }
    }

    private static void writeText(File file, String text) {
        try (OutputStream out = new FileOutputStream(file)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            // The files are in place; a lost record only means the next launch treats them as the
            // player's and leaves them alone, which is the safe direction.
            Log.w(TAG, "could not write " + file.getAbsolutePath(), e);
        }
    }
}

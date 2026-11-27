/*
 * ReforgedArt for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The optional Reforged art archives in {@code USER_DATA_STORAGE/ReforgedArt}.
 *
 * <p>These are the fork's upscaled textures, terrain and rebuilt models, not the original game.
 * {@code vendor.ps1}'s pattern is {@code Reforged(?!Normals).*\.big$}; {@code ReforgedNormals.big}
 * is deliberately excluded because the engine stopped reading it.  Missing art is not a launch
 * failure: the engine falls back to the retail textures.
 *
 * <p>When {@code art.json} is present its {@code name}/{@code sha256} pairs are the trusted
 * manifest; a file that is missing or does not match is reported as partial.  Without a manifest
 * the files are reported as installed but unverified - never as a verified release.
 */
public final class ReforgedArt {

    public enum State {
        /** No Reforged archives: the original textures will be used. */
        NOT_INSTALLED,
        /** At least one archive is present and no trusted manifest is available. */
        INSTALLED,
        /** A trusted manifest is present and at least one entry is missing or has the wrong hash. */
        PARTIAL,
        /** A trusted manifest is present and every entry verifies. */
        VERIFIED
    }

    public static final class Report {
        public final State state;
        public final int archives;
        public final int expected;
        public final List<String> missing;
        public final String detail;

        Report(State state, int archives, int expected, List<String> missing, String detail) {
            this.state = state;
            this.archives = archives;
            this.expected = expected;
            this.missing = missing;
            this.detail = detail;
        }

        public boolean installed() {
            return state == State.INSTALLED || state == State.VERIFIED;
        }

        public boolean verified() {
            return state == State.VERIFIED;
        }
    }

    /** {@code Reforged(?!Normals).*\.big$}, case-insensitive, as vendor.ps1. */
    private static final Pattern ARCHIVE = Pattern.compile("(?i)^Reforged(?!Normals).*\\.big$");

    private static final Pattern OBJECT = Pattern.compile("\\{[^{}]*\\}");
    private static final Pattern NAME = Pattern.compile("\"name\"\\s*:\\s*\"([^\"]+)\"");
    private static final Pattern HASH = Pattern.compile("\"sha256\"\\s*:\\s*\"([0-9a-fA-F]{64})\"");

    private ReforgedArt() {
    }

    public static Report scan(File artDirectory) {
        return scan(artDirectory, null);
    }

    /**
     * The same report, with the result cached in {@code cacheFile} while nothing about the folder
     * has changed.
     *
     * <p>Verifying the manifest means reading every archive - they are the fork's upscaled art, so
     * gigabytes - and the launcher used to do that on its UI thread every time it refreshed.  The
     * cache key is what the folder looks like: each archive's name, size and modification time,
     * the manifest's own, and the hashes the manifest asks for.  A file that has been replaced or
     * rewritten changes its size or its modification time, so the key changes with it and the
     * hashes are computed again.  A cache that does not parse is ignored.
     */
    public static Report scan(File artDirectory, File cacheFile) {
        List<File> archives = new ArrayList<>();
        if (artDirectory != null && artDirectory.isDirectory()) {
            File[] files = artDirectory.listFiles();
            if (files != null) {
                for (File file : files) {
                    if (file.isFile() && ARCHIVE.matcher(file.getName()).matches()) {
                        archives.add(file);
                    }
                }
            }
        }
        if (archives.isEmpty()) {
            return new Report(State.NOT_INSTALLED, 0, 0, new ArrayList<>(),
                    "Not installed - the original game textures will be used.");
        }

        File manifest = new File(artDirectory, "art.json");
        List<Entry> expected = readManifest(manifest);
        final String key = cacheKey(archives, manifest, expected);
        if (cacheFile != null && key != null) {
            Report cached = readCache(cacheFile, key);
            if (cached != null) {
                return cached;
            }
        }

        Report report = verify(artDirectory, archives, manifest, expected);
        if (cacheFile != null && key != null) {
            writeCache(cacheFile, key, report);
        }
        return report;
    }

    /**
     * Whether the archives are there, without reading them: what a launch needs to know.
     *
     * <p>The engine mounts the archives and falls back to the retail textures when one is missing,
     * so a launch does not need their hashes; the launcher's status view is where a damaged
     * archive is reported, and it uses {@link #scan(File, File)} with its cache.
     */
    public static Report presence(File artDirectory) {
        int archives = 0;
        if (artDirectory != null && artDirectory.isDirectory()) {
            File[] files = artDirectory.listFiles();
            if (files != null) {
                for (File file : files) {
                    if (file.isFile() && file.length() > 0 && ARCHIVE.matcher(file.getName()).matches()) {
                        ++archives;
                    }
                }
            }
        }
        if (archives == 0) {
            return new Report(State.NOT_INSTALLED, 0, 0, new ArrayList<>(),
                    "Not installed - the original game textures will be used.");
        }
        return new Report(State.INSTALLED, archives, 0, new ArrayList<>(),
                "Installed (" + archives + " archive" + (archives == 1 ? "" : "s")
                        + "); the launcher's status view verifies them against art.json.");
    }

    private static Report verify(File artDirectory, List<File> archives, File manifest, List<Entry> expected) {
        if (expected.isEmpty()) {
            return new Report(State.INSTALLED, archives.size(), 0, new ArrayList<>(),
                    "Installed (" + archives.size() + " archive" + (archives.size() == 1 ? "" : "s")
                            + "); no verified manifest is present.");
        }

        List<String> missing = new ArrayList<>();
        for (Entry entry : expected) {
            File file = new File(artDirectory, entry.name);
            if (!file.isFile() || file.length() == 0) {
                missing.add(entry.name);
            } else if (!entry.sha256.isEmpty() && !entry.sha256.equalsIgnoreCase(sha256(file))) {
                missing.add(entry.name);
            }
        }
        if (!missing.isEmpty()) {
            return new Report(State.PARTIAL, archives.size(), expected.size(), missing,
                    "Partially installed: " + missing.size() + " of " + expected.size()
                            + " verified archive(s) missing or damaged.");
        }
        return new Report(State.VERIFIED, archives.size(), expected.size(), new ArrayList<>(),
                "Installed and verified against art.json (" + expected.size() + " archive"
                        + (expected.size() == 1 ? "" : "s") + ").");
    }

    /**
     * What the folder looks like, as one hash: each archive's name, size and modification time, the
     * manifest's own, and the hashes the manifest asks for.  Null when it cannot be computed.
     */
    private static String cacheKey(List<File> archives, File manifest, List<Entry> expected) {
        List<String> parts = new ArrayList<>();
        for (File archive : archives) {
            parts.add(archive.getName() + ":" + archive.length() + ":" + archive.lastModified());
        }
        java.util.Collections.sort(parts);
        if (manifest != null && manifest.isFile()) {
            parts.add("art.json:" + manifest.length() + ":" + manifest.lastModified());
        }
        for (Entry entry : expected) {
            parts.add("expect:" + entry.name + "=" + entry.sha256);
        }
        StringBuilder text = new StringBuilder();
        for (String part : parts) {
            text.append(part).append('\n');
        }
        return sha256(text.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
    }

    private static String sha256(byte[] data) {
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            StringBuilder hex = new StringBuilder();
            for (byte value : digest.digest(data)) {
                hex.append(String.format(Locale.ROOT, "%02x", value & 0xff));
            }
            return hex.toString();
        } catch (NoSuchAlgorithmException e) {
            return null;
        }
    }

    private static final String CACHE_HEADER = "#reforged-art v1";

    private static Report readCache(File cacheFile, String key) {
        if (cacheFile == null || !cacheFile.isFile()) {
            return null;
        }
        String text;
        try {
            text = readText(cacheFile);
        } catch (IOException e) {
            return null;
        }
        String[] lines = text.split("\n", -1);
        if (lines.length < 5 || !CACHE_HEADER.equals(lines[0].trim()) || !lines[1].equals("key=" + key)) {
            return null;
        }
        State state;
        int archives;
        int expectedCount;
        try {
            state = State.valueOf(value(lines[2], "state="));
            archives = Integer.parseInt(value(lines[3], "archives="));
            expectedCount = Integer.parseInt(value(lines[4], "expected="));
        } catch (RuntimeException e) {
            return null;
        }
        String detail = "";
        List<String> missing = new ArrayList<>();
        for (int i = 5; i < lines.length; ++i) {
            if (lines[i].startsWith("detail=")) {
                detail = lines[i].substring("detail=".length());
            } else if (lines[i].startsWith("missing=") && !lines[i].equals("missing=")) {
                for (String name : lines[i].substring("missing=".length()).split("\\|")) {
                    if (!name.isEmpty()) {
                        missing.add(name);
                    }
                }
            }
        }
        return new Report(state, archives, expectedCount, missing, detail);
    }

    private static String value(String line, String prefix) {
        if (!line.startsWith(prefix)) {
            throw new IllegalArgumentException("expected " + prefix);
        }
        return line.substring(prefix.length()).trim();
    }

    private static void writeCache(File cacheFile, String key, Report report) {
        StringBuilder text = new StringBuilder();
        text.append(CACHE_HEADER).append('\n');
        text.append("key=").append(key).append('\n');
        text.append("state=").append(report.state.name()).append('\n');
        text.append("archives=").append(report.archives).append('\n');
        text.append("expected=").append(report.expected).append('\n');
        text.append("detail=").append(report.detail.replace('\n', ' ')).append('\n');
        StringBuilder missing = new StringBuilder("missing=");
        for (int i = 0; i < report.missing.size(); ++i) {
            if (i > 0) {
                missing.append('|');
            }
            missing.append(report.missing.get(i));
        }
        text.append(missing).append('\n');
        File temporary = new File(cacheFile.getAbsolutePath() + ".tmp");
        try {
            java.io.FileOutputStream out = new java.io.FileOutputStream(temporary);
            try {
                out.write(text.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
                out.flush();
            } finally {
                out.close();
            }
            if (!temporary.renameTo(cacheFile)) {
                cacheFile.delete();
                temporary.renameTo(cacheFile);
            }
        } catch (IOException e) {
            temporary.delete();
        }
    }

    private static final class Entry {
        final String name;
        final String sha256;

        Entry(String name, String sha256) {
            this.name = name;
            this.sha256 = sha256;
        }
    }

    /** The manifest's Reforged archives; an empty list when there is no readable manifest. */
    private static List<Entry> readManifest(File manifest) {
        List<Entry> entries = new ArrayList<>();
        if (manifest == null || !manifest.isFile() || !manifest.canRead()) {
            return entries;
        }
        String text;
        try {
            text = readText(manifest);
        } catch (IOException e) {
            return entries;
        }
        Matcher objects = OBJECT.matcher(text);
        while (objects.find()) {
            String object = objects.group();
            Matcher name = NAME.matcher(object);
            if (!name.find()) {
                continue;
            }
            String file = name.group(1);
            if (!ARCHIVE.matcher(file).matches()) {
                continue;
            }
            Matcher hash = HASH.matcher(object);
            entries.add(new Entry(file, hash.find() ? hash.group(1) : ""));
        }
        return entries;
    }

    private static String readText(File file) throws IOException {
        StringBuilder text = new StringBuilder();
        try (FileInputStream in = new FileInputStream(file)) {
            byte[] buffer = new byte[8192];
            int read;
            while ((read = in.read(buffer)) > 0) {
                text.append(new String(buffer, 0, read, java.nio.charset.StandardCharsets.UTF_8));
            }
        }
        return text.toString();
    }

    static String sha256(File file) {
        try (FileInputStream in = new FileInputStream(file)) {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            byte[] buffer = new byte[65536];
            int read;
            while ((read = in.read(buffer)) > 0) {
                digest.update(buffer, 0, read);
            }
            StringBuilder hex = new StringBuilder();
            for (byte value : digest.digest()) {
                hex.append(String.format(Locale.ROOT, "%02x", value & 0xff));
            }
            return hex.toString();
        } catch (IOException | NoSuchAlgorithmException e) {
            return "";
        }
    }
}

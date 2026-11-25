/*
 * BigArchive for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/**
 * Reads the index of a Command &amp; Conquer BIGF archive, enough to prove that the archive the
 * engine will mount really contains a required entry.
 *
 * <p>A file named {@code INIZH.big} can be a directory, a zero-length download, a truncated copy or
 * a different archive entirely.  The engine fails later, with a message about its data folder, so
 * the launcher checks the same two things the engine checks first: the archive header and the entry
 * it needs.  Only the index is read; the archive's payload is never copied or loaded.
 *
 * <p>Pure Java and host-tested against synthetic BIGF archives.
 */
public final class BigArchive {

    /** The four bytes every BIG archive begins with. */
    public static final byte[] IDENTIFIER = { 'B', 'I', 'G', 'F' };

    /** A sane upper bound; a corrupt count must not make the launcher loop for minutes. */
    private static final long MAX_ENTRIES = 4_000_000L;

    /** Longest entry name accepted; the retail archives use well under 256 bytes. */
    private static final int MAX_NAME = 4096;

    private BigArchive() {
    }

    /** Why an archive could not be read, or null when it was. */
    public static String problem(File archive) {
        if (archive == null) {
            return "no archive";
        }
        if (!archive.isFile()) {
            return "not a regular file";
        }
        if (!archive.canRead()) {
            return "not readable";
        }
        if (archive.length() <= 0) {
            return "empty";
        }
        try (RandomAccessFile file = new RandomAccessFile(archive, "r")) {
            if (file.length() < 16) {
                return "too short to hold a BIGF header";
            }
            byte[] identifier = new byte[4];
            file.readFully(identifier);
            for (int i = 0; i < IDENTIFIER.length; ++i) {
                if (identifier[i] != IDENTIFIER[i]) {
                    return "not a BIGF archive";
                }
            }
            long declared = readUInt32(file);
            long count = readUInt32(file);
            if (count <= 0 || count > MAX_ENTRIES) {
                return "implausible entry count " + count;
            }
            if (declared == 0) {
                return "implausible archive size 0";
            }
            if (declared > file.length()) {
                return "truncated (header says " + declared + " bytes, file has " + file.length() + ")";
            }
            return null;
        } catch (IOException e) {
            return e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
        }
    }

    /**
     * Whether the archive is a readable BIGF archive containing {@code entry}, matched without
     * regard to case and with either slash spelling (the engine's paths use backslashes).
     */
    public static boolean contains(File archive, String entry) {
        if (entry == null || problem(archive) != null) {
            return false;
        }
        final String wanted = normalize(entry);
        try (RandomAccessFile file = new RandomAccessFile(archive, "r")) {
            file.seek(4);
            readUInt32(file);                         // archive size
            long count = readUInt32(file);
            for (long i = 0; i < count; ++i) {
                readUInt32(file);                     // offset
                readUInt32(file);                     // size
                String name = readName(file);
                if (name == null) {
                    return false;
                }
                if (normalize(name).equals(wanted)) {
                    return true;
                }
            }
        } catch (IOException e) {
            return false;
        }
        return false;
    }

    /** The archive's entry names, lower-cased and '/'-separated; empty when it cannot be read. */
    public static java.util.Set<String> entries(File archive) {
        java.util.Set<String> names = new java.util.HashSet<>();
        if (problem(archive) != null) {
            return names;
        }
        try (RandomAccessFile file = new RandomAccessFile(archive, "r")) {
            file.seek(4);
            readUInt32(file);
            long count = readUInt32(file);
            for (long i = 0; i < count; ++i) {
                readUInt32(file);
                readUInt32(file);
                String name = readName(file);
                if (name == null) {
                    break;
                }
                names.add(normalize(name));
            }
        } catch (IOException e) {
            names.clear();
        }
        return names;
    }

    private static String normalize(String path) {
        return path.replace('\\', '/').toLowerCase(Locale.ROOT);
    }

    private static long readUInt32(RandomAccessFile file) throws IOException {
        long b0 = file.readUnsignedByte();
        long b1 = file.readUnsignedByte();
        long b2 = file.readUnsignedByte();
        long b3 = file.readUnsignedByte();
        return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
    }

    private static String readName(RandomAccessFile file) throws IOException {
        java.io.ByteArrayOutputStream name = new java.io.ByteArrayOutputStream();
        for (int i = 0; i < MAX_NAME; ++i) {
            int value = file.read();
            if (value < 0) {
                return null;
            }
            if (value == 0) {
                return new String(name.toByteArray(), StandardCharsets.ISO_8859_1);
            }
            name.write(value);
        }
        return null;
    }
}

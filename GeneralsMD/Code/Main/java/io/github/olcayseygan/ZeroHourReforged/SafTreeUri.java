/*
 * SafTreeUri for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Ported from the Android port's storage implementation (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/SafTreeUri.java).
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.util.Arrays;
import java.util.List;

/**
 * The Storage Access Framework's URI shapes, as pure functions over a URI's path segments.
 *
 * <p>They are pure (no Android types) so the rule that a picked tree must be addressed through its
 * <em>root document</em> is unit-tested on the host. That rule is what the "Use this folder" crash
 * turned on: {@code ACTION_OPEN_DOCUMENT_TREE} hands back a tree URI
 * ({@code content://<authority>/tree/<treeId>}), and a document provider answers only document URIs -
 * {@code .../tree/<treeId>/document/<documentId>} (or {@code .../document/<documentId>}). A bare tree
 * URI matches none of a provider's registered patterns, so its {@code query} throws
 * {@code UnsupportedOperationException("Unsupported Uri")} and
 * {@code DocumentsContract.getDocumentId(treeUri)} throws {@code IllegalArgumentException}.
 *
 * <p>The shapes mirror AOSP {@code DocumentsContract} ({@code getTreeDocumentId},
 * {@code getDocumentId}, {@code buildDocumentUriUsingTree}) exactly, and are what
 * {@link SafTreeStager} builds the root document URI with.
 */
final class SafTreeUri {

    private SafTreeUri() {
    }

    /**
     * The path segments of the root document URI of the tree whose path segments are given:
     * {@code tree/<treeId>/document/<treeId>}. A tree's root document id is the tree id itself, which
     * is what {@code DocumentFile.fromTreeUri} builds and what a provider resolves as its root.
     */
    static List<String> rootDocumentSegments(List<String> treeSegments) {
        String treeId = treeId(treeSegments);
        return Arrays.asList("tree", treeId, "document", treeId);
    }

    /** The tree id of a tree URI's path segments (AOSP {@code DocumentsContract.getTreeDocumentId}). */
    static String treeId(List<String> segments) {
        if (segments.size() >= 2 && "tree".equals(segments.get(0))) {
            return segments.get(1);
        }
        throw new IllegalArgumentException("Not a tree URI: " + segments);
    }

    /** The document id of a document URI's path segments (AOSP {@code DocumentsContract.getDocumentId}). */
    static String documentId(List<String> segments) {
        if (segments.size() >= 2 && "document".equals(segments.get(0))) {
            return segments.get(1);
        }
        if (segments.size() >= 4 && "tree".equals(segments.get(0)) && "document".equals(segments.get(2))) {
            return segments.get(3);
        }
        throw new IllegalArgumentException("Not a document URI: " + segments);
    }
}

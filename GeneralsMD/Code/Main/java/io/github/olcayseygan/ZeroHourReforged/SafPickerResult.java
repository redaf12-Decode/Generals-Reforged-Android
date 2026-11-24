/*
 * SafPickerResult for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Ported from the Android port's storage implementation (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/SafPickerResult.java).
 */
package io.github.olcayseygan.ZeroHourReforged;

/**
 * What a folder-picker result means, as a pure decision (no Android types) so it is unit-tested on
 * the host.
 *
 * <p>The rule is small but easy to get wrong: a result for a different request is ignored, a cancel
 * or a result with no URI is treated as "keep what was there", and only {@code RESULT_OK} with a URI
 * proceeds to staging. Getting the null/URI case wrong is what makes a cancelled pick crash or wipe a
 * previous choice, so the Activity uses this decision rather than repeating it inline.
 */
final class SafPickerResult {

    /** {@code android.app.Activity.RESULT_OK}; repeated here so this class has no Android dependency. */
    static final int RESULT_OK = -1;

    enum Outcome {
        /** A result for another request: nothing to do. */
        IGNORE,
        /** A cancel, or a result with no URI: keep the previous selection. */
        CANCELLED,
        /** A usable tree URI: record it and stage it. */
        STAGE
    }

    private SafPickerResult() {
    }

    static Outcome classify(int expectedRequestCode, int requestCode, int resultCode, boolean hasUri) {
        if (requestCode != expectedRequestCode) {
            return Outcome.IGNORE;
        }
        if (resultCode != RESULT_OK || !hasUri) {
            return Outcome.CANCELLED;
        }
        return Outcome.STAGE;
    }
}

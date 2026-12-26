/*
 * StartupHandoff for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

/**
 * Decides when the start-up skeleton stops standing in for the engine's picture.
 *
 * <p>The launcher covers the black screen the game shows while it initialises with a skeleton
 * ({@code StartupSkeletonView}).  The skeleton must go away when the engine paints the load bar it
 * was standing in for, not when the engine merely starts iterating: the first frames can be a black
 * clear, and {@code FIRST_FRAME_PRESENTED} can name one of those.  The engine's load screen reports
 * {@link GameRunJournal#LOADING_SCREEN} only after its first picture is on the display, so that is
 * the hand-off.
 *
 * <p>A session with no load screen at all (the shell map switched off, or {@code -noshellmap})
 * never reports it.  {@link GameRunJournal#RUNNING} is then the fallback: the engine is iterating
 * and a picture has been presented, so the skeleton must not stay up.  It is given a short grace so
 * a load screen that is only a frame or two behind the first pass still wins.
 *
 * <p>Pure Java on purpose: the rule is asserted on the host JVM with no Android class loading.
 */
final class StartupHandoff {

    /** How long the skeleton keeps covering the screen after the engine first iterates. */
    static final long RUNNING_GRACE_MS = 4000L;

    private StartupHandoff() {
    }

    /**
     * The skeleton ends immediately: the load bar is on the display, or the run has ended (failed
     * or exited) and the player must see what took its place.
     */
    static boolean endsNow(String state) {
        return GameRunJournal.LOADING_SCREEN.equals(state)
                || GameRunJournal.FAILED.equals(state)
                || GameRunJournal.EXITED.equals(state);
    }

    /**
     * The engine is iterating but has not shown a load screen yet: start the grace after which the
     * skeleton ends anyway, so a session without a load screen is never left covered.
     */
    static boolean schedulesFallback(String state) {
        return GameRunJournal.RUNNING.equals(state);
    }
}

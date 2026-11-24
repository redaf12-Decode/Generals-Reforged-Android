/*
 * LaunchArguments for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * The arguments SDL3 hands to the game's native entry point, built here so the rule can be tested
 * without a device.
 *
 * <p>SDL3's Android startup is a chain of its own: {@code SDLActivity.main()} calls
 * {@code getArguments()}, passes the array to {@code nativeRunMain()} (JNI), and
 * {@code nativeRunMain} copies each Java string into a separate {@code argv} entry - no splitting, no
 * joining - before {@code SDL_RunApp} calls the library's {@code SDL_main}. That is the mechanism this
 * class feeds: the strings returned here are the engine's {@code argv[1..]}, one argument each.
 *
 * <p>Two things are added, in this order: a developer's {@code args} extra (for example
 * {@code -headless}, read from the launch Intent) and, when the launcher has a validated, staged game
 * folder, that folder as {@code -root} followed by the path. The folder is a second argument rather
 * than part of {@code -root}'s text, and it is never split, so a path with spaces reaches the engine
 * whole. A {@code -root} given in {@code args} wins: the stored folder is not appended after it, which
 * keeps one option with one value in front of the native parser.
 *
 * <p>Pure Java on purpose (no {@code android.*}): {@code Tests/android-storage} runs this on the host.
 */
public final class LaunchArguments {

    /** The option the native start-up reads its install root from ({@code PosixInstallRoot.cpp}). */
    public static final String ROOT_OPTION = "-root";

    private LaunchArguments() {
    }

    /**
     * The arguments for the native entry point: the developer's extras first, then
     * {@code -root <folder>} when a staged folder path is given.
     *
     * @param extraArguments the {@code args} extra of the launch Intent, or null
     * @param installRootPath the absolute path of the validated staged folder, or null/empty
     * @return the arguments, never null; one entry per argument, the path whole
     */
    public static String[] forEngine(String extraArguments, String installRootPath) {
        List<String> arguments = new ArrayList<>();
        if (extraArguments != null) {
            String trimmed = extraArguments.trim();
            if (!trimmed.isEmpty()) {
                arguments.addAll(Arrays.asList(trimmed.split("\\s+")));
            }
        }
        if (installRootPath != null && !installRootPath.isEmpty() && !containsRootOption(arguments)) {
            arguments.add(ROOT_OPTION);
            arguments.add(installRootPath);
        }
        return arguments.toArray(new String[0]);
    }

    /** Whether any of these arguments is {@code -root}, in any case (the native parser ignores case). */
    public static boolean containsRootOption(List<String> arguments) {
        for (String argument : arguments) {
            if (ROOT_OPTION.equalsIgnoreCase(argument)) {
                return true;
            }
        }
        return false;
    }

    /** The same question for an array, for the caller's diagnostics. */
    public static boolean hasRootOption(String[] arguments) {
        return arguments != null && containsRootOption(Arrays.asList(arguments));
    }
}

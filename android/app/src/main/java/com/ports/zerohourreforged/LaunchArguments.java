/*
 * LaunchArguments for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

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
 * <p>These are added, in this order: a developer's {@code args} extra (for example
 * {@code -headless}, read from the launch Intent), then the selected Zero Hour folder as
 * {@code -root <folder>} and a separately chosen base game as {@code -generals <folder>}.  The paths
 * are separate arguments rather than part of the option's text, and they are never split, so a path
 * with spaces reaches the engine whole.  A {@code -root} given in {@code args} wins: the stored
 * folder is not appended after it, which keeps one option with one value in front of the native
 * parser.  Last come the launcher's render size as {@code -xres <width> -yres <height>} (or
 * {@code -xres auto -yres auto} for the panel's own size), the camera's zoom caps, and the Home
 * page's {@code -quickstart}/{@code -nologo} switches when their checkboxes are on.
 *
 * <p>Pure Java on purpose (no {@code android.*}): {@code Tests/android-storage} runs this on the host.
 */
public final class LaunchArguments {

    /**
     * The Intent extra these arguments travel in: the launcher writes it, and
     * {@code NativeActivity.getArguments()} reads it into SDL's argv.
     */
    public static final String EXTRA_ARGS = "args";

    /** The option the native start-up reads its install root from ({@code PosixInstallRoot.cpp}). */
    public static final String ROOT_OPTION = "-root";

    /** The option naming a base game installed somewhere other than beside Zero Hour. */
    public static final String GENERALS_OPTION = "-generals";

    /** The back buffer's width and height, as the engine's own -xres/-yres. */
    public static final String XRES_OPTION = "-xres";
    public static final String YRES_OPTION = "-yres";

    /**
     * How far the player's own zoom may reach, as percentages of the game's own limits
     * ({@code CommandLine.cpp}'s {@code -cameraZoomOut}/{@code -cameraZoomIn}).  Only the launcher's
     * camera rows set them, and 100% - the game's own - is passed as no switch at all.
     */
    public static final String CAMERA_ZOOM_OUT_OPTION = "-cameraZoomOut";
    public static final String CAMERA_ZOOM_IN_OPTION = "-cameraZoomIn";

    /** The service the online client dials, as {@code -online host:port} (CommandLine.cpp). */
    public static final String ONLINE_OPTION = "-online";

    /** Lands the game on its online login screen instead of the main menu ({@code -onlinelogin}). */
    public static final String ONLINE_LOGIN_OPTION = "-onlinelogin";

    /**
     * The account the engine's login screen signs in by itself ({@code -onlineuser}), when this phone
     * remembers the token that account's session was saved under.
     */
    public static final String ONLINE_USER_OPTION = "-onlineuser";

    /**
     * The password the engine's login screen signs in with once ({@code -onlinepass}), so the first
     * start after the site sign-in can save the engine's own session token.
     */
    public static final String ONLINE_PASS_OPTION = "-onlinepass";

    /**
     * The Home page's switches: {@code -quickstart} skips the shell map and window animation, and
     * {@code -nologo} skips the logo and the opening video ({@code CommandLine.cpp}).  A player's
     * choice, so each is added only when its checkbox is on.
     */
    public static final String QUICK_START_OPTION = "-quickstart";
    public static final String NO_LOGO_OPTION = "-nologo";

    private LaunchArguments() {
    }

    /**
     * The arguments for the native entry point: the developer's extras, then the selected folders,
     * then the chosen render size, then the camera's zoom caps.
     */
    public static String[] forEngine(String extraArguments, String installRootPath, String generalsPath,
            String resolution) {
        return forEngine(extraArguments, installRootPath, generalsPath, resolution,
                CameraLimits.DEFAULT, CameraLimits.DEFAULT);
    }

    /**
     * {@link #forEngine(String, String, String, String)} with the launcher's camera rows and no
     * Home-page switches.
     */
    public static String[] forEngine(String extraArguments, String installRootPath, String generalsPath,
            String resolution, int cameraZoomOut, int cameraZoomIn) {
        return forEngine(extraArguments, installRootPath, generalsPath, resolution, cameraZoomOut,
                cameraZoomIn, false, false);
    }

    /**
     * {@link #forEngine(String, String, String, String)} with the launcher's camera rows and the Home
     * page's two switches.
     *
     * <p>{@code -cameraZoomOut <percent> -cameraZoomIn <percent>} scale the game's own zoom limits;
     * 100% is those limits and is left out, so a player who never opens the rows starts exactly the
     * command line they started before these existed.  {@code -quickstart} and {@code -nologo} follow
     * the camera as bare switches, each only when its checkbox is on.  A developer's {@code args} extra
     * that already names any of these switches wins, as it does for {@code -root}.
     */
    public static String[] forEngine(String extraArguments, String installRootPath, String generalsPath,
            String resolution, int cameraZoomOut, int cameraZoomIn, boolean quickStart, boolean skipIntro) {
        List<String> arguments = new ArrayList<>();
        if (extraArguments != null) {
            String trimmed = extraArguments.trim();
            if (!trimmed.isEmpty()) {
                arguments.addAll(Arrays.asList(trimmed.split("\\s+")));
            }
        }
        if (installRootPath != null && !installRootPath.isEmpty() && !containsOption(arguments, ROOT_OPTION)) {
            arguments.add(ROOT_OPTION);
            arguments.add(installRootPath);
        }
        if (generalsPath != null && !generalsPath.isEmpty() && !containsOption(arguments, GENERALS_OPTION)) {
            arguments.add(GENERALS_OPTION);
            arguments.add(generalsPath);
        }
        // The engine parses -xres/-yres after it loads its own defaults, so these win over Options.ini's
        // Resolution: the game draws at this size and the presenter scales it to the panel. "Automatic"
        // is passed on as "auto" rather than left out - left out, the engine kept the Resolution a
        // previous run had written there, and on a phone that had never written one, its 800x600
        // default. The engine answers "auto" from the platform's display size, where that is
        // authoritative; a size measured here would be the window's, before immersive fullscreen
        // settles, and not the panel's.
        if (!containsOption(arguments, XRES_OPTION) && !containsOption(arguments, YRES_OPTION)) {
            final int width = DisplayResolution.width(resolution);
            final int height = DisplayResolution.height(resolution);
            final boolean automatic = width <= 0 || height <= 0;
            arguments.add(XRES_OPTION);
            arguments.add(automatic ? DisplayResolution.AUTO : Integer.toString(width));
            arguments.add(YRES_OPTION);
            arguments.add(automatic ? DisplayResolution.AUTO : Integer.toString(height));
        }
        // The camera's reach follows the size: both are read by the engine before it creates its view,
        // and both are view settings a running session cannot change.  Left out at 100%, which is the
        // game's own range, so the default command line is unchanged.
        final int zoomOut = CameraLimits.normaliseZoomOut(cameraZoomOut);
        if (!CameraLimits.isDefault(zoomOut) && !containsOption(arguments, CAMERA_ZOOM_OUT_OPTION)) {
            arguments.add(CAMERA_ZOOM_OUT_OPTION);
            arguments.add(Integer.toString(zoomOut));
        }
        final int zoomIn = CameraLimits.normaliseZoomIn(cameraZoomIn);
        if (!CameraLimits.isDefault(zoomIn) && !containsOption(arguments, CAMERA_ZOOM_IN_OPTION)) {
            arguments.add(CAMERA_ZOOM_IN_OPTION);
            arguments.add(Integer.toString(zoomIn));
        }
        // The Home page's checkboxes are bare switches read at start-up.  Left out when off, so the
        // default command line is unchanged; a developer's extra that already names one wins.
        if (quickStart && !containsOption(arguments, QUICK_START_OPTION)) {
            arguments.add(QUICK_START_OPTION);
        }
        if (skipIntro && !containsOption(arguments, NO_LOGO_OPTION)) {
            arguments.add(NO_LOGO_OPTION);
        }
        return arguments.toArray(new String[0]);
    }

    /** {@link #forEngine(String, String, String, String)} at the display's own resolution. */
    public static String[] forEngine(String extraArguments, String installRootPath, String generalsPath) {
        return forEngine(extraArguments, installRootPath, generalsPath, DisplayResolution.AUTO);
    }

    /** {@link #forEngine(String, String, String, String)} without a separately chosen base game. */
    public static String[] forEngine(String extraArguments, String installRootPath) {
        return forEngine(extraArguments, installRootPath, null, DisplayResolution.AUTO);
    }

    /** Whether any of these arguments is {@code option}, in any case (the native parser ignores case). */
    public static boolean containsOption(List<String> arguments, String option) {
        for (String argument : arguments) {
            if (option.equalsIgnoreCase(argument)) {
                return true;
            }
        }
        return false;
    }

    /** Whether any of these arguments is {@code -root}. */
    public static boolean containsRootOption(List<String> arguments) {
        return containsOption(arguments, ROOT_OPTION);
    }

    /** The same question for an array, for the caller's diagnostics. */
    public static boolean hasRootOption(String[] arguments) {
        return arguments != null && containsRootOption(Arrays.asList(arguments));
    }

    /** Whether any of these arguments is {@code -generals}. */
    public static boolean hasGeneralsOption(String[] arguments) {
        return arguments != null && containsOption(Arrays.asList(arguments), GENERALS_OPTION);
    }

    /**
     * The switches that start the game on one online server: {@code -online host:port} is the address
     * the engine's online client dials, and {@code -onlinelogin} opens its login screen, which signs
     * in with the session this phone remembers or asks for the password once.  Empty when there is no
     * server to dial, so a caller without one passes nothing rather than a half-built line.
     */
    public static String onlineSwitches(String host, int port) {
        return onlineSwitches(host, port, null);
    }

    /**
     * {@link #onlineSwitches(String, int)} with the account whose session the engine resumes.
     *
     * <p>{@code -onlineuser <login>} makes the engine's login screen press Login with the token it
     * saved for that account, so a remembered session needs no password and no tap.  A login that is
     * blank, starts with {@code -} (the parser would read it as another option) or contains
     * whitespace (the line is split into argv on spaces) is left out; the game then asks once.
     */
    public static String onlineSwitches(String host, int port, String login) {
        return onlineSwitches(host, port, login, null);
    }

    /**
     * {@link #onlineSwitches(String, int, String)} with the password the site sign-in captured.
     *
     * <p>{@code -onlinepass <password>} lets the engine's login screen sign in on the first start
     * after the site sign-in and save its own session token; later starts pass only the login.  The
     * password is left out when it is empty, starts with {@code -} or contains whitespace (the line
     * is split into argv on spaces).  Logs and the run journal must use
     * {@link #redactOnlinePassword(String)}.
     */
    public static String onlineSwitches(String host, int port, String login, String password) {
        if (host == null || host.trim().isEmpty() || port <= 0) {
            return "";
        }
        String switches = ONLINE_OPTION + " " + host.trim() + ":" + port + " " + ONLINE_LOGIN_OPTION;
        if (isPlainLogin(login)) {
            switches += " " + ONLINE_USER_OPTION + " " + login.trim();
            if (isPlainPassword(password)) {
                switches += " " + ONLINE_PASS_OPTION + " " + password;
            }
        }
        return switches;
    }

    private static boolean isPlainLogin(String login) {
        if (login == null) {
            return false;
        }
        String trimmed = login.trim();
        return !trimmed.isEmpty() && !trimmed.startsWith("-") && !trimmed.contains(" ");
    }

    private static boolean isPlainPassword(String password) {
        if (password == null || password.isEmpty() || password.startsWith("-")) {
            return false;
        }
        for (int i = 0; i < password.length(); ++i) {
            if (Character.isWhitespace(password.charAt(i))) {
                return false;
            }
        }
        return true;
    }

    /**
     * The online line with the {@code -onlinepass} value replaced by {@code ***}, for the log and the
     * run journal.  The password itself must never be written to either.
     */
    public static String redactOnlinePassword(String switches) {
        if (switches == null || switches.isEmpty()) {
            return switches;
        }
        String[] parts = switches.trim().split("\\s+");
        StringBuilder redacted = new StringBuilder();
        for (int i = 0; i < parts.length; ++i) {
            if (i > 0) {
                redacted.append(' ');
            }
            if (ONLINE_PASS_OPTION.equalsIgnoreCase(parts[i]) && i + 1 < parts.length) {
                redacted.append(parts[i]).append(" ***");
                ++i;
            } else {
                redacted.append(parts[i]);
            }
        }
        return redacted.toString();
    }

    /** Whether any of these arguments is {@code -online}. */
    public static boolean hasOnlineOption(String[] arguments) {
        return arguments != null && containsOption(Arrays.asList(arguments), ONLINE_OPTION);
    }
}

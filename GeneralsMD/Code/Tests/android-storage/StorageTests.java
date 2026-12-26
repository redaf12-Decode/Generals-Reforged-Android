/*
 * StorageTests for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * Host tests for the Android storage rules: the three storage roots, the install-folder validator
 * over real directories, the shared layout contract with the C++ engine, the arguments the launcher
 * hands SDL's native entry point, and the directory probe.
 *
 * <p>No JUnit and no Android types: these are the classes that decide what the engine is rooted at
 * and where user files go, they are pure Java on purpose, and a rule that can only be checked on a
 * device is a rule that is not checked.  Run with
 * {@code GeneralsMD/Code/Tests/run_android_storage_tests.sh}.
 */
public final class StorageTests {

    private static int passed;
    private static int failed;

    private StorageTests() {
    }

    public static void main(String[] args) {
        appStorage();
        folderValidator();
        gameFolderPaths();
        sharedInstallLayouts();
        launchArguments();
        cameraLimits();
        onlineAccountFile();
        displayResolution();
        displayScaling();
        storagePreflight();
        bigArchive();
        gameDataRequirements();
        userDataMigration();
        reforgedArt();
        reforgedArtLaunchAndCache();
        logFiles();
        gameRunJournal();
        gameRunSession();

        System.out.println();
        System.out.println(passed + " passed, " + failed + " failed");
        if (failed != 0) {
            System.exit(1);
        }
    }

    // --- The three storage roots ----------------------------------------------------------

    private static void appStorage() {
        section("AppStorage: application, selected-game and user-data roots");

        File files = new File("/storage/emulated/0/Android/data/pkg/files");
        check("the overlay is application storage", AppStorage.overlayDir(files).getPath()
                .equals(files.getPath() + "/Assets"), AppStorage.overlayDir(files));
        check("logs are application storage", AppStorage.logsDir(files).getName().equals("logs"),
                AppStorage.logsDir(files));
        check("config is application storage", AppStorage.configDir(files).getName().equals("config"),
                AppStorage.configDir(files));
        check("the app directories include the root and its three owners",
                AppStorage.appDirectories(files).size() == 4, AppStorage.appDirectories(files));

        File shared = new File("/storage/emulated/0");
        File userData = AppStorage.userDataRoot(shared);
        check("user data is 0/Documents/Generals/Reforged", userData.getPath()
                .equals("/storage/emulated/0/Documents/Generals/Reforged"), userData);
        check("the user-data root is below Documents",
                userData.getParentFile().getParentFile().getName().equals("Documents"), userData);
        check("the user-data root's grandparent is the shared storage root",
                userData.getParentFile().getParentFile().getParentFile().equals(shared), userData);
        List<File> userDirs = AppStorage.userDataDirectories(shared);
        check("the user-data layout has the root, four engine folders and art",
                userDirs.size() == 6, userDirs);
        for (String name : AppStorage.USER_DATA_SUBDIRECTORIES) {
            check("user data holds " + name,
                    new File(userData, name).isDirectory() || userDirs.contains(new File(userData, name)),
                    name);
        }

        check("a child is under its parent",
                AppStorage.isUnder(new File("/a/b/c"), new File("/a/b")), "");
        check("a sibling with the same prefix is not under it",
                !AppStorage.isUnder(new File("/a/bc"), new File("/a/b")), "");

        check("a safe asset path is accepted", AppStorage.isSafeRelativeAssetPath("Data/INI/a.ini"), "");
        check("an absolute asset path is refused", !AppStorage.isSafeRelativeAssetPath("/etc/passwd"), "");
        check("a .. segment is refused", !AppStorage.isSafeRelativeAssetPath("Data/../x"), "");
        check("a backslash is refused", !AppStorage.isSafeRelativeAssetPath("Data\\x"), "");
    }

    // --- The install-folder validator over real directories -------------------------------

    private static void folderValidator() {
        section("GameFolderValidator: real installation folders");

        File base = tempDirectory("zh-validator");
        File zh = new File(base, "Zero Hour");
        make(zh, "INIZH.big", "Textures.big", "Terrain.big");
        check("Zero Hour with the base game is OK",
                GameFolderValidator.validate(zh).result == GameFolderValidator.Result.OK, "");

        File zhGenerals = new File(base, "ZH_Generals");
        make(zhGenerals, "INIZH.big", "ZH_Generals/Textures.big", "ZH_Generals/Terrain.big");
        check("the base game in ZH_Generals is OK",
                GameFolderValidator.validate(zhGenerals).result == GameFolderValidator.Result.OK, "");

        File siblingParent = new File(base, "sibling");
        make(new File(siblingParent, "Command & Conquer Generals"), "Textures.big", "Terrain.big");
        make(new File(siblingParent, "Zero Hour"), "INIZH.big");
        check("a sibling Command & Conquer Generals is OK",
                GameFolderValidator.validate(new File(siblingParent, "Zero Hour")).result
                        == GameFolderValidator.Result.OK, "");

        File firstDecade = new File(base, "first-decade");
        make(firstDecade, "INIZH.big", "Command & Conquer(tm) Generals/Textures.big",
                "Command & Conquer(tm) Generals/Terrain.big");
        check("a First Decade subfolder is OK",
                GameFolderValidator.validate(firstDecade).result == GameFolderValidator.Result.OK, "");

        File zhOnly = new File(base, "zh-only");
        make(zhOnly, "INIZH.big");

        File badArchive = new File(base, "bad-archive");
        make(badArchive, "INIZH.big", "Terrain.big");
        write(new File(badArchive, "Textures.big"), "not a BIGF archive");
        check("a Textures.big that is not a BIGF archive is still detected",
                GameFolderValidator.validate(badArchive).result == GameFolderValidator.Result.OK, "");

        File missingWater = new File(base, "missing-water");
        make(missingWater, "INIZH.big", "Terrain.big");
        writeBig(new File(missingWater, "Textures.big"), "Art/Textures/Other.dds");
        check("a Textures.big without TWWater01.dds is still detected",
                GameFolderValidator.validate(missingWater).result == GameFolderValidator.Result.OK, "");

        File missingTerrain = new File(base, "missing-terrain");
        make(missingTerrain, "INIZH.big", "Textures.big");
        new File(missingTerrain, "Terrain.big").delete();
        GameFolderValidator.Verdict noTerrainVerdict = GameFolderValidator.validate(missingTerrain);
        check("a base game without Terrain.big is an optional warning",
                noTerrainVerdict.result == GameFolderValidator.Result.NO_BASE_GAME,
                noTerrainVerdict.result);
        check("a missing optional Terrain.big does not block Zero Hour launch",
                noTerrainVerdict.isLaunchable(), "");

        // Zero Hour detection is presence-only.  A parsable INIZH.big that lacks GameData.ini,
        // an unparseable file and the reported 2264924160-entry header are all accepted.
        File badIni = new File(base, "bad-ini");
        make(badIni, "Textures.big", "Terrain.big");
        writeBig(new File(badIni, "INIZH.big"), "Data/INI/Other.ini");
        check("Zero Hour is detected without GameData.ini",
                GameDataRequirements.zeroHour(badIni).ok(),
                GameDataRequirements.zeroHour(badIni).detail);
        check("a Zero Hour core without GameData.ini still has a valid base game",
                GameFolderValidator.validate(badIni).result == GameFolderValidator.Result.OK, "");

        File unparseable = new File(base, "unparseable-inizh");
        make(unparseable, "Textures.big", "Terrain.big");
        write(new File(unparseable, "INIZH.big"), "not a BIGF archive");
        check("an unparseable INIZH.big is still a detected Zero Hour core",
                GameFolderValidator.validate(unparseable).result == GameFolderValidator.Result.OK, "");

        File unusualCount = new File(base, "unusual-count-inizh");
        make(unusualCount, "Textures.big", "Terrain.big");
        writeBigHeader(new File(unusualCount, "INIZH.big"), 12L, 2264924160L);
        check("an implausible INIZH.big entry count is not rejected",
                GameFolderValidator.validate(unusualCount).result == GameFolderValidator.Result.OK, "");

        GameFolderValidator.Verdict zhOnlyVerdict = GameFolderValidator.validate(zhOnly);
        check("Zero Hour without the base game is an optional warning",
                zhOnlyVerdict.result == GameFolderValidator.Result.NO_BASE_GAME,
                zhOnlyVerdict.result);
        check("the optional warning is still launchable", zhOnlyVerdict.isLaunchable(), "");
        check("a complete installation has no warning",
                GameFolderValidator.validate(zh).isComplete(), "");

        File empty = new File(base, "empty");
        empty.mkdirs();
        check("an empty folder is NO_ZERO_HOUR",
                GameFolderValidator.validate(empty).result
                        == GameFolderValidator.Result.NO_ZERO_HOUR, "");

        check("a missing folder is NOT_A_FOLDER",
                GameFolderValidator.validate(new File(base, "missing")).result
                        == GameFolderValidator.Result.NOT_A_FOLDER, "");

        File generals = new File(base, "generals");
        make(generals, "Textures.big", "Terrain.big");
        check("a separately chosen Generals folder completes Zero Hour",
                GameFolderValidator.validate(zhOnly, generals).result
                        == GameFolderValidator.Result.OK, "");
        check("a separately chosen folder is a Generals folder",
                GameFolderValidator.isGeneralsFolder(generals), "");

        File lower = new File(base, "lower");
        make(lower, "inizh.big", "textures.big", "terrain.big");
        check("names are matched without regard to case",
                GameFolderValidator.validate(lower).result == GameFolderValidator.Result.OK, "");
    }

    private static void gameFolderPaths() {
        section("GameFolderPath: the selected folder is canonical");

        File root = tempDirectory("zh-paths");
        File game = new File(root, "Generals");
        game.mkdirs();
        check("a selected path is canonicalized",
                GameFolderPath.resolve(game.getAbsolutePath(), root).equals(GameFolderPath.canonical(game)), "");
        check("a SAF URI is not converted to a path",
                GameFolderPath.resolve("content://com.android.externalstorage.documents/tree/primary%3AGenerals", root) == null,
                "");
        check("a SAF URI is detected", GameFolderPath.isSafUri("content://provider/tree/primary%3AGenerals"), "");

        File duplicate = new File(root, "storage/Generals");
        duplicate.mkdirs();
        check("a duplicated storage prefix is repaired",
                GameFolderPath.resolve(duplicate.getAbsolutePath(), root).equals(GameFolderPath.canonical(game)),
                GameFolderPath.resolve(duplicate.getAbsolutePath(), root));
    }

    private static void sharedInstallLayouts() {
        section("GameFolderValidator: the layouts PosixInstallRoot.cpp also checks");

        String path = System.getenv("ZH_INSTALL_CASES_FILE");
        if (path == null || path.isEmpty()) {
            check("ZH_INSTALL_CASES_FILE names the shared cases", false, path);
            return;
        }
        int cases = 0;
        try (BufferedReader reader = new BufferedReader(new FileReader(path))) {
            String line;
            int lineNumber = 0;
            while ((line = reader.readLine()) != null) {
                lineNumber++;
                if (line.trim().isEmpty() || line.startsWith("#")) {
                    continue;
                }
                String[] columns = line.split("\t", -1);
                if (columns.length != 3) {
                    check("case " + lineNumber + " has three columns", false, line);
                    continue;
                }
                GameFolderValidator.Result expected = GameFolderValidator.Result.valueOf(columns[0]);
                String root = columns[1];
                File base = tempDirectory("zh-case-" + lineNumber);
                boolean listedTerrain = columns[2].toLowerCase(java.util.Locale.ROOT).contains("terrain.big");
                for (String file : columns[2].split(";")) {
                    if (!file.isEmpty()) {
                        make(base, file);
                        if (!listedTerrain && file.toLowerCase(java.util.Locale.ROOT).endsWith("textures.big")) {
                            File terrain = new File(base, file.substring(0,
                                    file.length() - "Textures.big".length()) + "Terrain.big");
                            terrain.delete();
                        }
                    }
                }
                File rootDir = "-".equals(root) ? base : new File(base, root);
                GameFolderValidator.Verdict verdict = GameFolderValidator.validate(rootDir);
                check("case " + lineNumber + ": " + columns[2] + " -> " + expected,
                        verdict.result == expected, verdict.result);
                cases++;
            }
        } catch (IOException e) {
            check("the shared cases file reads", false, e);
            return;
        }
        check("the shared cases file holds the whole contract", cases == 18, cases);
    }

    // --- The camera rows' ladders ---------------------------------------------------------

    private static void cameraLimits() {
        section("CameraLimits: the two ladders the camera rows offer");

        check("a missing value is the game's own range",
                CameraLimits.normaliseZoomOut(0) == CameraLimits.DEFAULT
                        && CameraLimits.normaliseZoomOut(CameraLimits.DEFAULT) == CameraLimits.DEFAULT,
                Integer.toString(CameraLimits.normaliseZoomOut(0)));
        check("a value below the game's own range cannot shrink a map's framing",
                CameraLimits.normaliseZoomOut(10) == CameraLimits.ZOOM_OUT_MIN,
                Integer.toString(CameraLimits.normaliseZoomOut(10)));
        check("a value above the ladder stops at its top",
                CameraLimits.normaliseZoomOut(900) == CameraLimits.ZOOM_OUT_MAX
                        && CameraLimits.normaliseZoomIn(900) == CameraLimits.ZOOM_IN_MAX, "");
        check("values snap to the 25% steps",
                CameraLimits.normaliseZoomOut(137) == 125 && CameraLimits.normaliseZoomOut(288) == 300, "");
        check("the zoom-in ladder reaches closer than the game's own range",
                CameraLimits.ZOOM_IN_MIN < CameraLimits.DEFAULT
                        && CameraLimits.normaliseZoomIn(200) == 200, "");
        check("a row's steps count fits its range",
                CameraLimits.steps(CameraLimits.ZOOM_OUT_MIN, CameraLimits.ZOOM_OUT_MAX) == 8
                        && CameraLimits.steps(CameraLimits.ZOOM_IN_MIN, CameraLimits.ZOOM_IN_MAX) == 10, "");
        check("100% is recognised as the game's own, so no switch is passed",
                CameraLimits.isDefault(CameraLimits.DEFAULT)
                        && !CameraLimits.isDefault(CameraLimits.ZOOM_OUT_MAX), "");
    }

    // --- The arguments the launcher hands the engine --------------------------------------

    private static void launchArguments() {
        section("LaunchArguments: -root and -generals");

        String[] both = LaunchArguments.forEngine(null, "/games/Zero Hour", "/games/Generals");
        check("the Zero Hour folder and the base game are four arguments before the render size",
                both.length == 8, Arrays.toString(both));
        check("the Zero Hour folder follows -root", both[0].equals("-root")
                && both[1].equals("/games/Zero Hour"), Arrays.toString(both));
        check("the base game follows -generals", both[2].equals("-generals")
                && both[3].equals("/games/Generals"), Arrays.toString(both));
        check("the automatic render size follows the folders",
                both[4].equals("-xres") && both[5].equals("auto")
                        && both[6].equals("-yres") && both[7].equals("auto"),
                Arrays.toString(both));
        check("a path with spaces stays one argument", both[1].contains(" "), both[1]);
        check("the arguments are recognised", LaunchArguments.hasRootOption(both)
                && LaunchArguments.hasGeneralsOption(both), "");

        String[] extra = LaunchArguments.forEngine("-headless", "/games/Zero Hour");
        check("a developer argument comes first", extra[0].equals("-headless")
                && extra[1].equals("-root") && extra[2].equals("/games/Zero Hour"),
                Arrays.toString(extra));

        String[] explicit = LaunchArguments.forEngine("-root /explicit", "/games/Zero Hour");
        check("an explicit -root in the extras wins",
                Arrays.toString(explicit).equals("[-root, /explicit, -xres, auto, -yres, auto]"),
                Arrays.toString(explicit));
        check("an explicit -root is not duplicated by the stored folder",
                Collections.frequency(Arrays.asList(explicit), "-root") == 1,
                Arrays.toString(explicit));

        String[] sized = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "1280x720");
        check("a render size follows the folder as -xres <w> -yres <h>",
                Arrays.toString(sized).equals("[-root, /games/Zero Hour, -xres, 1280, -yres, 720]"),
                Arrays.toString(sized));

        String[] automatic = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "auto");
        check("Automatic is passed on as -xres auto -yres auto",
                Arrays.toString(automatic).equals("[-root, /games/Zero Hour, -xres, auto, -yres, auto]"),
                Arrays.toString(automatic));
        check("Automatic is not translated into a fixed size here",
                !Arrays.asList(automatic).contains("800") && !Arrays.asList(automatic).contains("600"),
                Arrays.toString(automatic));

        String[] unset = LaunchArguments.forEngine(null, "/games/Zero Hour", null, null);
        check("an unset resolution is Automatic", Arrays.toString(unset).equals(Arrays.toString(automatic)),
                Arrays.toString(unset));

        String[] unknown = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "1234x567");
        check("a size the launcher does not offer is Automatic",
                Arrays.toString(unknown).equals(Arrays.toString(automatic)), Arrays.toString(unknown));

        String[] pair = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "1920x1080");
        check("a manual size keeps both numbers, as one pair",
                Arrays.toString(pair).equals("[-root, /games/Zero Hour, -xres, 1920, -yres, 1080]"),
                Arrays.toString(pair));

        String[] overridden = LaunchArguments.forEngine("-xres 800", "/games/Zero Hour", null, "1920x1080");
        check("a developer's own -xres wins over the launcher's",
                Arrays.toString(overridden).equals("[-xres, 800, -root, /games/Zero Hour]"),
                Arrays.toString(overridden));

        String[] overriddenAuto = LaunchArguments.forEngine("-yres 600", "/games/Zero Hour", null, "auto");
        check("a developer's own -yres wins over Automatic too",
                Arrays.toString(overriddenAuto).equals("[-yres, 600, -root, /games/Zero Hour]"),
                Arrays.toString(overriddenAuto));

        // The camera rows: percentages of the game's own range.  100% is the game's own range and is
        // passed as no switch at all, which is why the exact-equality checks above - written before
        // these rows existed - still hold for a player who never opens them.
        String[] cameraDefault = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "auto",
                CameraLimits.DEFAULT, CameraLimits.DEFAULT);
        check("camera rows at 100% add no switch",
                Arrays.toString(cameraDefault).equals(Arrays.toString(automatic)),
                Arrays.toString(cameraDefault));

        String[] camera = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "auto", 150, 200);
        check("the camera rows follow the render size as -cameraZoomOut/-cameraZoomIn",
                Arrays.toString(camera).equals("[-root, /games/Zero Hour, -xres, auto, -yres, auto, "
                        + "-cameraZoomOut, 150, -cameraZoomIn, 200]"),
                Arrays.toString(camera));

        String[] cameraOneRow = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "auto", 300, 100);
        check("a row left at 100% is left out on its own",
                Arrays.toString(cameraOneRow).equals("[-root, /games/Zero Hour, -xres, auto, "
                        + "-yres, auto, -cameraZoomOut, 300]"),
                Arrays.toString(cameraOneRow));

        String[] cameraDeveloper = LaunchArguments.forEngine("-cameraZoomOut 200", "/games/Zero Hour",
                null, "auto", 150, 100);
        check("a developer's own -cameraZoomOut wins over the row",
                Collections.frequency(Arrays.asList(cameraDeveloper), "-cameraZoomOut") == 1
                        && Arrays.asList(cameraDeveloper).get(1).equals("200"),
                Arrays.toString(cameraDeveloper));

        String[] cameraClamped = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "auto", 900, 1);
        check("a percentage outside the ladder is clamped into it",
                Arrays.toString(cameraClamped).equals("[-root, /games/Zero Hour, -xres, auto, "
                        + "-yres, auto, -cameraZoomOut, 300, -cameraZoomIn, 50]"),
                Arrays.toString(cameraClamped));

        // The Home page's two checkboxes: bare switches that follow the camera, each only when on.
        String[] switches = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "auto",
                CameraLimits.DEFAULT, CameraLimits.DEFAULT, true, true);
        check("the Home page switches follow the camera as -quickstart -nologo",
                Arrays.toString(switches).equals("[-root, /games/Zero Hour, -xres, auto, -yres, auto, "
                        + "-quickstart, -nologo]"),
                Arrays.toString(switches));

        String[] quickOnly = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "auto",
                CameraLimits.DEFAULT, CameraLimits.DEFAULT, true, false);
        check("Quick start alone adds only -quickstart",
                Arrays.toString(quickOnly).equals("[-root, /games/Zero Hour, -xres, auto, -yres, auto, "
                        + "-quickstart]"),
                Arrays.toString(quickOnly));

        String[] bothOff = LaunchArguments.forEngine(null, "/games/Zero Hour", null, "auto",
                CameraLimits.DEFAULT, CameraLimits.DEFAULT, false, false);
        check("both checkboxes off leave the command line unchanged",
                Arrays.toString(bothOff).equals("[-root, /games/Zero Hour, -xres, auto, -yres, auto]"),
                Arrays.toString(bothOff));

        String[] developerSwitch = LaunchArguments.forEngine("-quickstart", "/games/Zero Hour", null,
                "auto", CameraLimits.DEFAULT, CameraLimits.DEFAULT, true, false);
        check("a developer's own -quickstart wins over the checkbox",
                Collections.frequency(Arrays.asList(developerSwitch), "-quickstart") == 1,
                Arrays.toString(developerSwitch));

        // The Online page's start: the engine dials this address and opens its own login screen, so
        // the two switches are what make the online screens reach a service at all.
        String online = LaunchArguments.onlineSwitches("eu1.zerohour.gg", 7000);
        check("a server is -online host:port and -onlinelogin",
                online.equals("-online eu1.zerohour.gg:7000 -onlinelogin"), online);
        String[] onlineArguments = LaunchArguments.forEngine(online, "/games/Zero Hour");
        check("the online line is read as separate arguments, the address one of them",
                Arrays.asList(onlineArguments).containsAll(Arrays.asList("-online", "eu1.zerohour.gg:7000", "-onlinelogin")),
                Arrays.toString(onlineArguments));
        check("the online switches are recognised", LaunchArguments.hasOnlineOption(onlineArguments), "");
        check("an offline start carries no online switch",
                !LaunchArguments.hasOnlineOption(LaunchArguments.forEngine(null, "/games/Zero Hour")), "");
        check("no server is no online line", LaunchArguments.onlineSwitches(null, 7000).isEmpty()
                && LaunchArguments.onlineSwitches("", 7000).isEmpty()
                && LaunchArguments.onlineSwitches("eu1.zerohour.gg", 0).isEmpty(), "");

        // The launcher reads the login whose token the game kept and hands it over, so the engine's
        // login screen presses Login by itself instead of waiting for the player to type it again.
        String remembered = LaunchArguments.onlineSwitches("eu1.zerohour.gg", 7000, "player@example.com");
        check("a remembered login rides on the line as -onlineuser",
                remembered.equals("-online eu1.zerohour.gg:7000 -onlinelogin -onlineuser player@example.com"),
                remembered);
        String[] rememberedArguments = LaunchArguments.forEngine(remembered, "/games/Zero Hour");
        check("the login is one argument of its own",
                Arrays.asList(rememberedArguments).containsAll(
                        Arrays.asList("-onlineuser", "player@example.com")),
                Arrays.toString(rememberedArguments));
        check("a login that would split into two arguments is left out",
                LaunchArguments.onlineSwitches("eu1.zerohour.gg", 7000, "two words")
                        .equals("-online eu1.zerohour.gg:7000 -onlinelogin")
                        && LaunchArguments.onlineSwitches("eu1.zerohour.gg", 7000, "-onlinelogin")
                        .equals("-online eu1.zerohour.gg:7000 -onlinelogin")
                        && LaunchArguments.onlineSwitches("eu1.zerohour.gg", 7000, " ")
                        .equals("-online eu1.zerohour.gg:7000 -onlinelogin"), "");

        // The site sign-in's password rides on the same line once, so the engine can sign in and
        // save its own token; the log and the journal must see only the redacted form.
        String fresh = LaunchArguments.onlineSwitches("eu1.zerohour.gg", 7000, "player@example.com", "s3cret!");
        check("a fresh sign-in carries the password once",
                fresh.equals("-online eu1.zerohour.gg:7000 -onlinelogin -onlineuser player@example.com -onlinepass s3cret!"),
                fresh);
        String[] freshArguments = LaunchArguments.forEngine(fresh, "/games/Zero Hour");
        check("the password is one argument of its own",
                Arrays.asList(freshArguments).containsAll(Arrays.asList("-onlinepass", "s3cret!")),
                Arrays.toString(freshArguments));
        check("a password that would split into two arguments is left out",
                LaunchArguments.onlineSwitches("eu1.zerohour.gg", 7000, "player@example.com", "two words")
                        .equals("-online eu1.zerohour.gg:7000 -onlinelogin -onlineuser player@example.com"), "");
        check("the password is redacted from logs and the journal",
                LaunchArguments.redactOnlinePassword(fresh)
                        .equals("-online eu1.zerohour.gg:7000 -onlinelogin -onlineuser player@example.com -onlinepass ***"),
                LaunchArguments.redactOnlinePassword(fresh));
    }

    private static void onlineAccountFile() {
        section("OnlineAccountFile: the account the launcher hands the engine");

        File root = tempDirectory("zh-account");
        File file = OnlineAccountFile.of(root);
        check("the file is GameSpyLogin.ini in the user-data root",
                file != null && file.getName().equals("GameSpyLogin.ini")
                        && file.getParentFile().equals(root), file);

        check("a fresh file writes the account and the profile",
                OnlineAccountFile.writeAccount(file, "player@example.com", "Raptor"), "");
        String text = read(file);
        check("lastEmail is the account", text.contains("lastEmail = player@example.com\n"), text);
        check("lastName is the profile", text.contains("lastName = Raptor\n"), text);
        check("the account is listed with an empty password",
                text.contains("pass_player@example.com = \n"), text);
        check("the profile is listed for the account",
                text.contains("nick_player@example.com = Raptor\n"), text);
        check("the engine offers the remembered profiles", text.contains("useProfiles = yes\n"), text);

        OnlineAccountFile.Account account = OnlineAccountFile.read(file);
        check("the account reads back", account != null
                && account.login.equals("player@example.com") && "Raptor".equals(account.nick), account);

        // A password the game already saved is the game's: the launcher must not replace it.
        write(file, "lastEmail = old@example.com\n"
                + "pass_player@example.com = saved-secret\n"
                + "date_player@example.com = 2020-01-01\n");
        check("a saved password survives the write",
                OnlineAccountFile.writeAccount(file, "player@example.com", "Raptor"), "");
        text = read(file);
        check("the saved password is unchanged", text.contains("pass_player@example.com = saved-secret\n"), text);
        check("the saved password is not duplicated",
                Collections.frequency(Arrays.asList(text.split("\n")), "pass_player@example.com = saved-secret") == 1,
                text);
        check("the account's date survives too", text.contains("date_player@example.com = 2020-01-01\n"), text);

        // The login screen keeps every profile name the player has used for one account.
        write(file, "nick_player@example.com = Raptor,Hawk\n");
        check("another profile name is merged",
                OnlineAccountFile.writeAccount(file, "player@example.com", "Falcon"), "");
        text = read(file);
        check("the old profile names are kept and the new one follows",
                text.contains("nick_player@example.com = Raptor,Hawk,Falcon\n"), text);

        // A nick with spaces is a real account: the file can carry it, but -onlineuser cannot, so
        // the launcher leaves the switch off and the login screen presses Login itself.
        File spaced = OnlineAccountFile.of(tempDirectory("zh-account-spaced"));
        check("a login with a space is written", OnlineAccountFile.writeAccount(spaced, "two words", "Raptor"), "");
        check("the spaced login reads back", OnlineAccountFile.read(spaced) != null
                && "two words".equals(OnlineAccountFile.read(spaced).login), OnlineAccountFile.read(spaced));
        check("the spaced login is not a command-line switch", !OnlineAccountFile.isPlainLogin("two words"), "");

        File option = OnlineAccountFile.of(tempDirectory("zh-account-option"));
        check("an option-like login is written", OnlineAccountFile.writeAccount(option, "-onlinelogin", "Raptor"), "");
        check("an option-like login is not a command-line switch",
                !OnlineAccountFile.isPlainLogin("-onlinelogin"), "");

        // A login the engine's key = value lines cannot carry is refused, not written broken.
        File bad = OnlineAccountFile.of(tempDirectory("zh-account-bad"));
        check("a login with an equals sign is refused", !OnlineAccountFile.writeAccount(bad, "a=b", "Raptor"), "");
        check("an empty login is refused", !OnlineAccountFile.writeAccount(bad, " ", "Raptor"), "");
        check("a refused login writes no file", bad == null || !bad.isFile(), bad);

        // A profile the site did not give is still an account: the game asks for the name as before.
        File nameless = OnlineAccountFile.of(tempDirectory("zh-account-nameless"));
        check("an account without a profile is written",
                OnlineAccountFile.writeAccount(nameless, "player@example.com", null), "");
        OnlineAccountFile.Account namelessAccount = OnlineAccountFile.read(nameless);
        check("the account reads back without a profile", namelessAccount != null
                && namelessAccount.login.equals("player@example.com") && namelessAccount.nick == null,
                namelessAccount);

        // The nick_ line is the fallback when lastName is absent.
        write(file, "lastEmail = player@example.com\nnick_player@example.com = Raptor,Hawk\n");
        OnlineAccountFile.Account fromNicks = OnlineAccountFile.read(file);
        check("the first remembered profile names the account",
                fromNicks != null && "Raptor".equals(fromNicks.nick), fromNicks);
    }

    private static void displayResolution() {
        section("DisplayResolution: the offered render sizes");

        check("Automatic is the stored default", DisplayResolution.AUTO.equals("auto"), "");
        check("an unset value is Automatic", DisplayResolution.isAuto(null), "");
        check("an unknown size is Automatic", DisplayResolution.isAuto("1234x567"), "");
        check("the offered sizes number sixteen", DisplayResolution.modes().size() == 16,
                DisplayResolution.modes().size());
        // 800x600 is the size the game's layouts were drawn at, and the engine keeps a font at its
        // designed size under it, so nothing smaller is offered - and the engine's own list
        // (RenderSizes.h, compared by run_render_sizes_test.sh) holds the same sixteen.
        boolean atOrAboveTheFloor = true;
        for (DisplayResolution.Mode mode : DisplayResolution.modes()) {
            atOrAboveTheFloor &= mode.width >= 800 && mode.height >= 600;
        }
        check("no size is under the game's 800x600 floor", atOrAboveTheFloor, "");
        check("640x480 is no longer offered", DisplayResolution.parse("640x480") == null, "");
        // The ladder runs by long side, and by area within one long side: 1280x720 then 1280x800
        // then 1280x960, 1366x768 after them, and so on down to 3840x2160.
        boolean ascending = true;
        for (int i = 1; i < DisplayResolution.modes().size(); i++) {
            DisplayResolution.Mode previous = DisplayResolution.modes().get(i - 1);
            DisplayResolution.Mode current = DisplayResolution.modes().get(i);
            final int previousSide = Math.max(previous.width, previous.height);
            final int currentSide = Math.max(current.width, current.height);
            ascending &= previousSide < currentSide
                    || (previousSide == currentSide
                        && previous.width * previous.height <= current.width * current.height);
        }
        check("the sizes are listed smallest first", ascending, "");
        check("1280x720 is offered", DisplayResolution.parse("1280x720") != null, "");
        check("a spacing and a multiplication sign are accepted",
                DisplayResolution.parse(" 1280 x 720 ") != null
                        && DisplayResolution.parse("1920×1080") != null, "");
        check("3840x2160 is offered", DisplayResolution.width("3840x2160") == 3840
                && DisplayResolution.height("3840x2160") == 2160, "");
        check("every mode round-trips through normalise", everyModeRoundTrips(), "");
    }

    // --- The screen fit ------------------------------------------------------------------
    //
    // The engine reads the same choice from Options.ini's FullscreenScaling, so the numbers here
    // are the ones the renderer must receive - a swap would give the player the opposite picture.

    private static void displayScaling() {
        section("DisplayScaling: how the picture fills the screen");

        check("black bars is the stored default", DisplayScaling.BARS.equals("bars"), "");
        check("an unset choice is black bars", DisplayScaling.normalise(null).equals(DisplayScaling.BARS),
                "");
        check("an unknown choice is black bars",
                DisplayScaling.normalise("fillEverything").equals(DisplayScaling.BARS), "");
        check("the stretch choice survives normalise",
                DisplayScaling.normalise(DisplayScaling.STRETCH).equals(DisplayScaling.STRETCH), "");
        check("a spacing and the case are accepted",
                DisplayScaling.normalise("  Stretch ").equals(DisplayScaling.STRETCH), "");
        check("the engine's own 0 reads as stretch", DisplayScaling.normalise("0").equals(DisplayScaling.STRETCH),
                "");
        check("the engine's own 1 reads as black bars", DisplayScaling.normalise("1").equals(DisplayScaling.BARS),
                "");
        check("black bars asks the engine for 1", DisplayScaling.engineValue(DisplayScaling.BARS).equals("1"), "");
        check("stretch asks the engine for 0", DisplayScaling.engineValue(DisplayScaling.STRETCH).equals("0"), "");
        check("an unset choice asks the engine for 1", DisplayScaling.engineValue(null).equals("1"), "");
        check("only the stretch choice stretches",
                !DisplayScaling.isStretch(DisplayScaling.BARS) && DisplayScaling.isStretch(DisplayScaling.STRETCH),
                "");
        check("every choice round-trips through normalise", everyScalingRoundTrips(), "");
    }

    private static boolean everyScalingRoundTrips() {
        for (String choice : new String[] {DisplayScaling.BARS, DisplayScaling.STRETCH}) {
            final String stored = DisplayScaling.normalise(choice);
            if (!stored.equals(choice)) {
                return false;
            }
            if (DisplayScaling.isStretch(stored) != choice.equals(DisplayScaling.STRETCH)) {
                return false;
            }
            if (!DisplayScaling.normalise(DisplayScaling.engineValue(stored)).equals(choice)) {
                return false;
            }
        }
        return true;
    }

    private static boolean everyModeRoundTrips() {
        for (DisplayResolution.Mode mode : DisplayResolution.modes()) {
            if (!DisplayResolution.normalise(mode.key()).equals(mode.key())) {
                return false;
            }
            if (DisplayResolution.width(mode.key()) != mode.width
                    || DisplayResolution.height(mode.key()) != mode.height) {
                return false;
            }
            if (DisplayResolution.modeWithId(mode.id) != mode) {
                return false;
            }
        }
        return true;
    }

    // --- The directory probe --------------------------------------------------------------

    private static void storagePreflight() {
        section("StoragePreflight: create and prove the directories");

        File root = tempDirectory("zh-preflight");
        File save = new File(root, "Save");
        File existing = new File(save, "keep.sav");
        save.mkdirs();
        write(existing, "save");

        StoragePreflight.Result result = StoragePreflight.prepare(Arrays.asList(root, save));
        check("the directories are prepared", result.ok, result.failure);
        check("an existing file is left alone", existing.isFile(), "");
        String[] leftovers = save.list((dir, name) -> name.startsWith(StoragePreflight.PROBE_PREFIX));
        check("the probe is removed", leftovers != null && leftovers.length == 0,
                leftovers == null ? "unreadable" : Arrays.toString(leftovers));

        StoragePreflight.Result none = StoragePreflight.prepare(new ArrayList<File>());
        check("an empty list is a failure", !none.ok, none.failure);
    }

    // --- The BIGF index -------------------------------------------------------------------

    private static void bigArchive() {
        section("BigArchive: the engine's first content check");

        File base = tempDirectory("zh-big");
        File archive = new File(base, "INIZH.big");
        writeBig(archive, "Data/INI/Default/GameData.ini", "Data/INI/Default/Weapon.ini");
        check("a valid BIGF archive has no problem", BigArchive.problem(archive) == null,
                BigArchive.problem(archive));
        check("an entry is found with its own spelling",
                BigArchive.contains(archive, "Data\\INI\\Default\\GameData.ini"), "");
        check("an entry is found without regard to case",
                BigArchive.contains(archive, "data/ini/default/gamedata.INI"), "");
        check("a missing entry is not found",
                !BigArchive.contains(archive, "Data/INI/Default/Missing.ini"), "");

        File text = new File(base, "Textures.big");
        write(text, "not a BIGF archive");
        check("a text file is not a BIGF archive",
                BigArchive.problem(text) != null && !BigArchive.contains(text, "Art/Textures/TWWater01.dds"), "");

        File empty = new File(base, "Terrain.big");
        write(empty, "");
        check("an empty file is not a BIGF archive", BigArchive.problem(empty) != null, "");
    }

    private static void gameDataRequirements() {
        section("GameDataRequirements: the exact first files");

        File base = tempDirectory("zh-requirements");
        File zh = new File(base, "Zero Hour");
        make(zh, "INIZH.big", "Textures.big", "Terrain.big");
        check("Zero Hour core is OK", GameDataRequirements.zeroHour(zh).ok(), "");
        check("the base game is OK", GameDataRequirements.baseGame(zh).ok(), "");

        File noTerrain = new File(base, "no-terrain");
        make(noTerrain, "INIZH.big", "Textures.big");
        new File(noTerrain, "Terrain.big").delete();
        check("the base game needs Terrain.big", !GameDataRequirements.baseGame(noTerrain).ok(),
                GameDataRequirements.baseGame(noTerrain).detail);

        File directoryNamedBig = new File(base, "directory-big");
        directoryNamedBig.mkdirs();
        new File(directoryNamedBig, "INIZH.big").mkdirs();
        check("a directory named INIZH.big is not an installation",
                !GameDataRequirements.zeroHour(directoryNamedBig).ok(), "");

        File noInizh = new File(base, "no-inizh");
        make(noInizh, "Textures.big", "Terrain.big");
        check("Zero Hour without INIZH.big is missing, not merely invalid",
                GameDataRequirements.zeroHour(noInizh).state == GameDataRequirements.State.MISSING,
                GameDataRequirements.zeroHour(noInizh).state);

        File unparseable = new File(base, "unparseable");
        make(unparseable, "Textures.big", "Terrain.big");
        write(new File(unparseable, "INIZH.big"), "not a BIGF archive");
        check("an unparseable INIZH.big is accepted by the core check",
                GameDataRequirements.zeroHour(unparseable).ok(),
                GameDataRequirements.zeroHour(unparseable).detail);
        check("the base game check is independent of INIZH.big",
                GameDataRequirements.baseGame(unparseable).ok(),
                GameDataRequirements.baseGame(unparseable).detail);

        File unparseableTextures = new File(base, "unparseable-textures");
        make(unparseableTextures, "INIZH.big", "Terrain.big");
        write(new File(unparseableTextures, "Textures.big"), "not a BIGF archive");
        check("an unparseable Textures.big is accepted by presence",
                GameDataRequirements.baseGame(unparseableTextures).ok(),
                GameDataRequirements.baseGame(unparseableTextures).detail);

        File unusualTextures = new File(base, "unusual-textures");
        make(unusualTextures, "INIZH.big", "Terrain.big");
        writeBigHeader(new File(unusualTextures, "Textures.big"), 12L, 2264924160L);
        check("an unusual Textures.big entry count is accepted by presence",
                GameDataRequirements.baseGame(unusualTextures).ok(),
                GameDataRequirements.baseGame(unusualTextures).detail);
    }

    // --- User-data migration ---------------------------------------------------------------

    private static void userDataMigration() {
        section("UserDataMigration: both old folders keep the player's files");

        // 1. The lower-case folder this port wrote until now: renamed into place, whole.
        File shared = tempDirectory("zh-userdata");
        File legacy = new File(shared, "zerohourreforged");
        File canonical = AppStorage.userDataRoot(shared);
        make(legacy, "Options.ini", "Save/one.sav", "Replays/two.rep");
        write(new File(legacy, "Options.ini"), "UseShadowVolumes = yes\n");

        UserDataMigration.Result moved = UserDataMigration.migrate(shared);
        check("the old folder is migrated", moved.ok && moved.changed(), moved.failure);
        check("it was renamed, not copied file by file", moved.moved, moved.status);
        check("the new directory is the one AppStorage names", canonical.isDirectory(), canonical);
        check("Options.ini survived", new File(canonical, "Options.ini").isFile(), "");
        check("a nested save survived", new File(canonical, "Save/one.sav").isFile(), "");
        check("the status names what moved", moved.status.contains("moved"), moved.status);

        // 2. The camel-case spelling, and a destination that already holds newer data: merged, and
        //    the new files are never replaced by the old ones.
        File second = tempDirectory("zh-userdata-merge");
        File old = new File(second, "zerohourReforged");
        File now = AppStorage.userDataRoot(second);
        make(old, "Options.ini", "Save/legacy.sav");
        make(now, "Options.ini", "Save/new.sav");
        write(new File(old, "Options.ini"), "old\n");
        write(new File(now, "Options.ini"), "new\n");
        UserDataMigration.Result merged = UserDataMigration.migrate(second);
        check("a merge does not overwrite the new Options.ini", merged.ok
                && "new\n".equals(read(new File(now, "Options.ini"))), merged.failure);
        check("a merge copies the file only the old folder had",
                new File(now, "Save/legacy.sav").isFile(), "");
        check("the old folder is preserved after a merge", old.isDirectory(), "");
        check("the status names the merge", merged.status.contains("merged"), merged.status);
        check("no partial copy is left behind",
                !new File(now, "Options.ini" + UserDataMigration.PARTIAL_SUFFIX).exists(), "");

        // 3. Idempotence: a second run finds nothing left to do and copies nothing.
        UserDataMigration.Result again = UserDataMigration.migrate(second);
        check("a second migration copies nothing", again.ok && again.copied == 0, again.status);

        // 4. Nothing to migrate at all is a success, not an error.
        UserDataMigration.Result nothing = UserDataMigration.migrate(tempDirectory("zh-userdata-empty"));
        check("a fresh install migrates nothing", nothing.ok && !nothing.changed(), nothing.status);

        // 5. Both spellings present (a case-sensitive filesystem): both are taken, and a file that
        //    exists in both keeps the destination's copy.
        File third = tempDirectory("zh-userdata-both");
        make(new File(third, "zerohourreforged"), "Options.ini", "Save/a.sav");
        make(new File(third, "zerohourReforged"), "Registry.ini", "Save/b.sav");
        File destination = AppStorage.userDataRoot(third);
        make(destination, "Options.ini");
        write(new File(destination, "Options.ini"), "current\n");
        write(new File(third, "zerohourreforged/Options.ini"), "stale\n");
        UserDataMigration.Result both = UserDataMigration.migrate(third);
        check("both old spellings are read", both.ok, both.failure);
        check("the destination's Options.ini wins over both", "current\n".equals(
                read(new File(destination, "Options.ini"))), "");
        check("a save from each old folder arrived",
                new File(destination, "Save/a.sav").isFile() && new File(destination, "Save/b.sav").isFile(),
                "");
        check("the camel-case folder's own file arrived",
                new File(destination, "Registry.ini").isFile(), "");

        // 6. An interrupted copy: the destination holds a whole file and the source still has its
        //    own, so the next run completes without the truncated file being trusted.
        File fourth = tempDirectory("zh-userdata-partial");
        File partialSource = new File(fourth, "zerohourreforged");
        make(partialSource, "Save/half.sav");
        write(new File(partialSource, "Save/half.sav"), "complete contents\n");
        File partialTarget = AppStorage.userDataRoot(fourth);
        make(partialTarget, "Save/keep.txt");
        write(new File(partialTarget, "Save/half.sav" + UserDataMigration.PARTIAL_SUFFIX), "trunca");
        UserDataMigration.migrate(fourth);
        check("a leftover partial does not count as the file",
                "complete contents\n".equals(read(new File(partialTarget, "Save/half.sav"))), "");
        check("the leftover partial is cleaned up",
                !new File(partialTarget, "Save/half.sav" + UserDataMigration.PARTIAL_SUFFIX).exists(), "");
    }

    // --- Reforged art ---------------------------------------------------------------------

    private static void reforgedArt() {
        section("ReforgedArt: optional, verified only with a manifest");

        File art = tempDirectory("zh-art");
        check("no archives is not installed", ReforgedArt.scan(art).state
                == ReforgedArt.State.NOT_INSTALLED, "");

        File usa = new File(art, "ReforgedUSA.big");
        writeBig(usa, "Art/Textures/USA.dds");
        writeBig(new File(art, "ReforgedNormals.big"), "Art/Textures/Normal.dds");
        ReforgedArt.Report unverified = ReforgedArt.scan(art);
        check("an archive without a manifest is installed but unverified",
                unverified.state == ReforgedArt.State.INSTALLED && !unverified.verified(), unverified.detail);
        check("ReforgedNormals.big is excluded", unverified.archives == 1, unverified.archives);

        String hash = ReforgedArt.sha256(usa);
        write(new File(art, "art.json"), "{\"files\":[{\"name\":\"ReforgedUSA.big\",\"sha256\":\""
                + hash + "\"}]}\n");
        check("a matching manifest verifies the archive",
                ReforgedArt.scan(art).state == ReforgedArt.State.VERIFIED, "");

        write(new File(art, "art.json"), "{\"files\":[{\"name\":\"ReforgedUSA.big\",\"sha256\":\""
                + "0".repeat(64) + "\"}]}\n");
        ReforgedArt.Report partial = ReforgedArt.scan(art);
        check("a hash mismatch is partial", partial.state == ReforgedArt.State.PARTIAL,
                partial.detail);
        check("the mismatched file is named", partial.missing.size() == 1, partial.missing);
    }

    // --- Reforged art on the launch path, and its verification cache -----------------------

    private static void reforgedArtLaunchAndCache() {
        section("ReforgedArt: a launch counts the art, the status view verifies it once");

        File art = tempDirectory("zh-art-launch");
        File usa = new File(art, "ReforgedUSA.big");
        writeBig(usa, "Art/Textures/USA.dds");
        // A manifest that cannot match: only a verifier reads it, a launch must not.
        write(new File(art, "art.json"), "{\"files\":[{\"name\":\"ReforgedUSA.big\",\"sha256\":\""
                + "0".repeat(64) + "\"}]}\n");

        ReforgedArt.Report launch = ReforgedArt.presence(art);
        check("presence counts the archives without reading them",
                launch.state == ReforgedArt.State.INSTALLED && launch.archives == 1, launch.detail);
        check("presence never claims a verification it did not do", !launch.verified(), "");
        check("presence names no missing file", launch.missing.isEmpty(), launch.missing);
        check("presence of an empty folder is not installed",
                ReforgedArt.presence(tempDirectory("zh-art-empty")).state
                        == ReforgedArt.State.NOT_INSTALLED, "");

        // A real scan still reports the damage, and now leaves an answer behind.
        File cache = new File(tempDirectory("zh-art-cache"), "config/reforged-art.txt");
        cache.getParentFile().mkdirs();
        ReforgedArt.Report first = ReforgedArt.scan(art, cache);
        check("the first scan verifies and reports the mismatch",
                first.state == ReforgedArt.State.PARTIAL, first.detail);
        check("the scan leaves its answer in the cache", cache.isFile(), cache);
        check("the cache names its version",
                read(cache).startsWith("#reforged-art v1"), read(cache));

        // A good manifest verifies, and the cache records it.
        String hash = ReforgedArt.sha256(usa);
        write(new File(art, "art.json"), "{\"files\":[{\"name\":\"ReforgedUSA.big\",\"sha256\":\""
                + hash + "\"}]}\n");
        check("a matching manifest verifies through the cache path",
                ReforgedArt.scan(art, cache).state == ReforgedArt.State.VERIFIED, "");

        // Change one byte of the archive and put its modification time back, so the folder still
        // looks exactly as it did when the cache was written.  The cached answer is then returned
        // without reading the file - which is the whole point - and a scan without a cache proves
        // the byte really did change.
        long modified = usa.lastModified();
        long length = usa.length();
        try (java.io.RandomAccessFile file = new java.io.RandomAccessFile(usa, "rw")) {
            file.seek(length - 1);
            file.write(0x7f);
        } catch (java.io.IOException e) {
            check("the test can flip a byte in the archive", false, e);
        }
        check("the flipped byte did not change the size", usa.length() == length, usa.length());
        check("the test can restore the modification time", usa.setLastModified(modified), modified);
        check("an unchanged folder is answered from the cache",
                ReforgedArt.scan(art, cache).state == ReforgedArt.State.VERIFIED, "");
        check("a scan without a cache reads the file and finds the change",
                ReforgedArt.scan(art).state == ReforgedArt.State.PARTIAL, "");

        // A rewritten archive changes its size and modification time, so the cache is not trusted.
        writeBig(usa, "Art/Textures/USA.dds", "Art/Textures/Extra.dds");
        check("a rewritten archive is scanned again, not answered from the cache",
                ReforgedArt.scan(art, cache).state == ReforgedArt.State.PARTIAL, "");
        writeBig(usa, "Art/Textures/USA.dds");
        check("the restored archive verifies again",
                ReforgedArt.scan(art, cache).state == ReforgedArt.State.VERIFIED, "");

        // A cache from another folder (another key) is ignored.
        File other = tempDirectory("zh-art-other");
        writeBig(new File(other, "ReforgedUSA.big"), "Art/Textures/USA.dds");
        check("another folder is not answered by this cache",
                ReforgedArt.scan(other, cache).state == ReforgedArt.State.INSTALLED, "");

        // A corrupt cache file is ignored rather than trusted.
        write(cache, "not a cache\n");
        check("a corrupt cache is ignored",
                ReforgedArt.scan(art, cache).state == ReforgedArt.State.VERIFIED, "");
    }

    // --- Diagnostic logs ------------------------------------------------------------------

    private static void logFiles() {
        section("LogFiles: six diagnostic files, never the game data");

        File internal = tempDirectory("zh-logs-internal");
        File external = tempDirectory("zh-logs-external");
        File engine = LogFiles.engineFile(external);
        engine.getParentFile().mkdirs();
        write(LogFiles.crashFile(internal), "crash\n");
        write(engine, "engine\n");
        write(LogFiles.launcherFile(external), "launcher\n");
        write(new File(external, "Options.ini"), "keep\n");

        List<LogFiles.Source> sources = LogFiles.sources(internal, external);
        check("the viewer has six sources", sources.size() == 6, sources.size());
        check("the crash log is read", "crash\n".equals(LogFiles.readForDisplay(
                LogFiles.crashFile(internal), 100)), "");
        check("a missing log reads as null", LogFiles.readForDisplay(
                LogFiles.crashPreviousFile(internal), 100) == null, "");

        File zip = new File(external, "logs.zip");
        int count = 0;
        try {
            count = LogFiles.zipAll(zip, sources);
        } catch (IOException e) {
            check("the log ZIP is written", false, e);
        }
        check("the ZIP holds the existing logs", count == 3 && zip.isFile(), count);

        LogFiles.clear(internal, external);
        check("clearing removes crash.log", !LogFiles.crashFile(internal).exists(), "");
        check("clearing removes the engine log", !engine.exists(), "");
        check("clearing removes the launcher log", !LogFiles.launcherFile(external).exists(), "");
        check("clearing leaves Options.ini alone", new File(external, "Options.ini").isFile(), "");

        check("credentials are redacted", LogFiles.redact("token=abc123 password: hunter2")
                .equals("token=<redacted> password=<redacted>"), LogFiles.redact("token=abc123 password: hunter2"));
    }


    // --- The cross-process game-run journal ----------------------------------------------

    private static void gameRunJournal() {
        section("GameRunJournal: the game process's last stage survives the process");

        File external = tempDirectory("zh-run-journal");
        check("no journal is null", GameRunJournal.last(external) == null, "");

        GameRunJournal.record(external, GameRunJournal.PROCESS_START, 4242,
                "process=pkg:game commit=abc");
        GameRunJournal.Run started = GameRunJournal.last(external);
        check("the process start is the first record",
                started != null && GameRunJournal.PROCESS_START.equals(started.state), started);
        check("the pid survives", started != null && started.pid == 4242, started);
        check("a process start is an incomplete startup",
                started != null && started.isIncompleteStartup(), started);

        GameRunJournal.record(external, GameRunJournal.FAILED, 4242,
                "native: The game folder cannot be opened: /games/Zero Hour");
        GameRunJournal.Run failed = GameRunJournal.last(external);
        check("a failure is the last record",
                failed != null && failed.isStartupFailure(), failed);
        check("the failure reason is kept",
                failed != null && failed.detail.contains("/games/Zero Hour"), failed);

        GameRunJournal.record(external, GameRunJournal.DESTROYED, 4242, "finishing=true");
        GameRunJournal.Run destroyed = GameRunJournal.last(external);
        check("a normal end is not a startup failure",
                destroyed != null && destroyed.isDestroyed() && !destroyed.isStartupFailure(), destroyed);

        LogFiles.launcher(external, "ordinary line without a journal record");
        check("ordinary launcher lines do not become journal records",
                GameRunJournal.last(external) != null
                        && GameRunJournal.DESTROYED.equals(GameRunJournal.last(external).state), "");

        GameRunJournal.Run parsed = GameRunJournal.parse(
                "[t] GAME_RUN state=FAILED t=123 pid=9 native: reason with spaces");
        check("a journal record parses its state",
                parsed != null && GameRunJournal.FAILED.equals(parsed.state), parsed);
        check("a journal record parses its pid", parsed != null && parsed.pid == 9, parsed);
        check("spaces after the fields stay in the detail",
                parsed != null && "native: reason with spaces".equals(parsed.detail), parsed);

        GameRunJournal.Run withRun = GameRunJournal.parse(
                "[t] GAME_RUN state=RUNNING t=5 pid=7 run=abc-1 the loop");
        check("a journal record parses its run id",
                withRun != null && "abc-1".equals(withRun.run), withRun);
        check("a record without a run id reads as empty",
                parsed != null && parsed.run.isEmpty(), parsed);

        GameRunJournal.record(external, GameRunJournal.SDL_ARGUMENTS_READY, 4242, "run-7",
                "SDL arguments built");
        GameRunJournal.Run arguments = GameRunJournal.last(external);
        check("SDL arguments are their own stage, not RUNNING",
                arguments != null && GameRunJournal.SDL_ARGUMENTS_READY.equals(arguments.state)
                        && !arguments.isRunning(), arguments);
        check("SDL arguments are still an incomplete startup",
                arguments != null && arguments.isIncompleteStartup(), arguments);
        check("the run id is written with the record",
                arguments != null && "run-7".equals(arguments.run), arguments);

        // Rotation must not lose the newest record: the append that pushes the log over the cap is
        // written to the new file, after the old one has been moved aside.
        File rotating = tempDirectory("zh-run-rotation");
        File logs = new File(rotating, AppStorage.LOGS_DIR);
        logs.mkdirs();
        StringBuilder bulk = new StringBuilder();
        while (bulk.length() < 1024 * 1024 + 4096) {
            bulk.append("filler line for the rotation test\n");
        }
        write(LogFiles.launcherFile(rotating), bulk.toString());
        GameRunJournal.record(rotating, GameRunJournal.RUNNING, 4242, "run-8", "first frame");
        check("the newest record survives a rotation",
                GameRunJournal.last(rotating) != null
                        && GameRunJournal.RUNNING.equals(GameRunJournal.last(rotating).state),
                GameRunJournal.last(rotating));
        check("the rotated log is kept", LogFiles.launcherPreviousFile(rotating).isFile(), "");
    }

    // --- A launch attempt, judged as a whole ----------------------------------------------

    private static void gameRunSession() {
        section("GameRunJournal.Session: a launch attempt, not just its last line");

        final int launcherPid = 900;
        final int gamePid = 901;
        final String run = "run-a";

        // Nothing at all.
        File empty = tempDirectory("zh-session-empty");
        check("an empty journal has no session", GameRunJournal.session(empty) == null, "");

        // A start that died before the native entry point.
        File early = tempDirectory("zh-session-early");
        GameRunJournal.record(early, GameRunJournal.LAUNCH_REQUESTED, launcherPid, run, "root=/games");
        GameRunJournal.record(early, GameRunJournal.PROCESS_START, gamePid, "process=pkg:game");
        GameRunJournal.record(early, GameRunJournal.ACTIVITY_CREATE, gamePid, run, "activity");
        GameRunJournal.record(early, GameRunJournal.SDL_ARGUMENTS_READY, gamePid, run, "args");
        GameRunJournal.Session earlySession = GameRunJournal.session(early);
        check("the session names its run", earlySession != null && run.equals(earlySession.runId),
                earlySession != null ? earlySession.runId : null);
        check("the session names the game process",
                earlySession != null && earlySession.gamePid == gamePid, earlySession);
        check("SDL arguments do not make a session running",
                earlySession != null && !earlySession.reachedRunning, "");
        check("a dead start that never entered native code ended before the engine",
                earlySession != null && earlySession.outcome(false)
                        == GameRunJournal.Outcome.ENDED_BEFORE_ENGINE, earlySession);
        check("the same start is still starting while its process lives",
                earlySession != null && earlySession.outcome(true)
                        == GameRunJournal.Outcome.STILL_STARTING, earlySession);

        // A start that entered native code and died during initialization.
        File init = tempDirectory("zh-session-init");
        GameRunJournal.record(init, GameRunJournal.LAUNCH_REQUESTED, launcherPid, run, "root=/games");
        GameRunJournal.record(init, GameRunJournal.NATIVE_MAIN_ENTERED, gamePid, run, "SDL_main");
        GameRunJournal.record(init, GameRunJournal.ENGINE_INIT, gamePid, run, "begin");
        GameRunJournal.Session initSession = GameRunJournal.session(init);
        check("a dead start inside engine initialization ended before the loop",
                initSession != null && initSession.outcome(false)
                        == GameRunJournal.Outcome.ENDED_BEFORE_LOOP, initSession);

        // A session that ran and ended normally.
        File played = tempDirectory("zh-session-played");
        GameRunJournal.record(played, GameRunJournal.LAUNCH_REQUESTED, launcherPid, run, "root=/games");
        GameRunJournal.record(played, GameRunJournal.NATIVE_MAIN_ENTERED, gamePid, run, "SDL_main");
        GameRunJournal.record(played, GameRunJournal.ENGINE_INIT, gamePid, run, "begin");
        GameRunJournal.record(played, GameRunJournal.ENGINE_READY, gamePid, run, "ready");
        GameRunJournal.record(played, GameRunJournal.FIRST_FRAME_PRESENTED, gamePid, run, "presented");
        GameRunJournal.record(played, GameRunJournal.RUNNING, gamePid, run, "loop");
        GameRunJournal.record(played, GameRunJournal.EXITED, gamePid, run, "normal");
        GameRunJournal.Session playedSession = GameRunJournal.session(played);
        check("a normal end is a success",
                playedSession != null && playedSession.outcome(false)
                        == GameRunJournal.Outcome.SUCCEEDED, playedSession);
        check("the engine is known to have run",
                playedSession != null && playedSession.reachedRunning
                        && playedSession.reachedFirstFrame, playedSession);

        // The same session, force-stopped: the terminal record never arrives.
        File killed = tempDirectory("zh-session-killed");
        GameRunJournal.record(killed, GameRunJournal.LAUNCH_REQUESTED, launcherPid, run, "root=/games");
        GameRunJournal.record(killed, GameRunJournal.ENGINE_READY, gamePid, run, "ready");
        GameRunJournal.record(killed, GameRunJournal.RUNNING, gamePid, run, "loop");
        GameRunJournal.Session killedSession = GameRunJournal.session(killed);
        check("a killed session that ran is not a failed start",
                killedSession != null && !killedSession.outcome(false).isStartupFailure(),
                killedSession);
        check("a killed session that ran is unknown, not a success it cannot prove",
                killedSession != null && killedSession.outcome(false)
                        == GameRunJournal.Outcome.UNKNOWN, killedSession);
        check("a session still alive and running is running",
                killedSession != null && killedSession.outcome(true)
                        == GameRunJournal.Outcome.RUNNING, killedSession);

        // A loop that iterates without presenting a frame is not a frame: the journal must not
        // claim one, because the launcher would then report a picture nobody saw.
        File loopOnly = tempDirectory("zh-session-loop-only");
        GameRunJournal.record(loopOnly, GameRunJournal.LAUNCH_REQUESTED, launcherPid, run, "root=/games");
        GameRunJournal.record(loopOnly, GameRunJournal.NATIVE_MAIN_ENTERED, gamePid, run, "SDL_main");
        GameRunJournal.record(loopOnly, GameRunJournal.ENGINE_READY, gamePid, run, "ready");
        GameRunJournal.record(loopOnly, GameRunJournal.RUNNING, gamePid, run,
                "the engine's main loop is iterating; 0 frame(s) presented");
        GameRunJournal.Session loopSession = GameRunJournal.session(loopOnly);
        check("a loop that presented nothing has not reached a first frame",
                loopSession != null && loopSession.reachedRunning && !loopSession.reachedFirstFrame,
                loopSession);
        check("a loop that presented nothing is still not a failed start",
                loopSession != null && !loopSession.outcome(false).isStartupFailure(), loopSession);

        // A genuine failure keeps its reason, even with DESTROYED written after it.
        File failed = tempDirectory("zh-session-failed");
        GameRunJournal.record(failed, GameRunJournal.LAUNCH_REQUESTED, launcherPid, run, "root=/games");
        GameRunJournal.record(failed, GameRunJournal.NATIVE_MAIN_ENTERED, gamePid, run, "SDL_main");
        GameRunJournal.record(failed, GameRunJournal.FAILED, gamePid, run,
                "native: The game folder cannot be opened: /games/Zero Hour");
        GameRunJournal.record(failed, GameRunJournal.DESTROYED, gamePid, run, "onDestroy");
        GameRunJournal.Session failedSession = GameRunJournal.session(failed);
        check("a failure is a failure even when DESTROYED follows it",
                failedSession != null && failedSession.outcome(false)
                        == GameRunJournal.Outcome.FAILED, failedSession);
        check("the failure reason is preserved",
                failedSession != null && failedSession.failure != null
                        && failedSession.failure.detail.contains("/games/Zero Hour"), failedSession);

        // A previous session must not decide the next one: the old RUNNING and the old FAILED are
        // outside the new attempt.
        File reuse = tempDirectory("zh-session-reuse");
        GameRunJournal.record(reuse, GameRunJournal.LAUNCH_REQUESTED, launcherPid, "run-old", "root=/games");
        GameRunJournal.record(reuse, GameRunJournal.FAILED, gamePid, "run-old", "native: old failure");
        GameRunJournal.record(reuse, GameRunJournal.LAUNCH_REQUESTED, launcherPid, "run-new", "root=/games");
        GameRunJournal.record(reuse, GameRunJournal.PROCESS_START, gamePid + 1, "process=pkg:game");
        GameRunJournal.record(reuse, GameRunJournal.ACTIVITY_CREATE, gamePid + 1, "run-new", "activity");
        GameRunJournal.Session reuseSession = GameRunJournal.session(reuse);
        check("a new attempt ignores the previous attempt's records",
                reuseSession != null && "run-new".equals(reuseSession.runId), reuseSession);
        check("a previous failure is not this attempt's failure",
                reuseSession != null && reuseSession.failure == null
                        && reuseSession.outcome(false) == GameRunJournal.Outcome.ENDED_BEFORE_ENGINE,
                reuseSession);

        // A previous RUNNING must not make a new attempt look finished.
        GameRunJournal.record(reuse, GameRunJournal.RUNNING, gamePid, "run-old", "old loop");
        GameRunJournal.Session reuseAgain = GameRunJournal.session(reuse);
        check("an older RUNNING is not read as this attempt's",
                reuseAgain != null && !reuseAgain.reachedRunning
                        && reuseAgain.outcome(false) == GameRunJournal.Outcome.ENDED_BEFORE_ENGINE,
                reuseAgain);

        // A graphics test after a game that ran: the :probe process's PROCESS_START (no run id)
        // must not join the last attempt and turn it into "ended before the engine".
        File probe = tempDirectory("zh-session-probe");
        GameRunJournal.record(probe, GameRunJournal.LAUNCH_REQUESTED, launcherPid, "run-p", "root=/games");
        GameRunJournal.record(probe, GameRunJournal.RUNNING, gamePid, "run-p", "loop");
        GameRunJournal.record(probe, GameRunJournal.EXITED, gamePid, "run-p", "quit");
        GameRunJournal.record(probe, GameRunJournal.PROCESS_START, gamePid + 7,
                "process=com.ports.zerohourreforged:probe commit=x abi=arm64-v8a");
        GameRunJournal.Session probeSession = GameRunJournal.session(probe);
        check("a graphics test process is not a failed game start",
                probeSession != null && !probeSession.outcome(false).isStartupFailure()
                        && probeSession.gamePid == gamePid, probeSession);
        check("the :probe process is recognised",
                GameRunJournal.isProbeProcess("com.ports.zerohourreforged:probe")
                        && !GameRunJournal.isProbeProcess("com.ports.zerohourreforged:game"), "");

        // A duplicate launch: the launcher asked, the running activity ignored it.
        File duplicate = tempDirectory("zh-session-duplicate");
        GameRunJournal.record(duplicate, GameRunJournal.LAUNCH_REQUESTED, launcherPid, "run-dup", "root=/games");
        GameRunJournal.record(duplicate, GameRunJournal.DUPLICATE, gamePid, "run-first", "already running");
        GameRunJournal.Session duplicateSession = GameRunJournal.session(duplicate);
        check("a duplicate launch is never a failed start",
                duplicateSession != null
                        && !duplicateSession.outcome(false).isStartupFailure(), duplicateSession);
    }

    // --- Helpers --------------------------------------------------------------------------

    private static File tempDirectory(String name) {
        try {
            File directory = File.createTempFile(name, "");
            if (!directory.delete() || !directory.mkdirs()) {
                throw new IOException("could not make " + directory);
            }
            directory.deleteOnExit();
            return directory;
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    private static void make(File root, String... relativePaths) {
        for (String relativePath : relativePaths) {
            File file = new File(root, relativePath);
            File parent = file.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                throw new RuntimeException("could not make " + parent);
            }
            String name = file.getName().toLowerCase(java.util.Locale.ROOT);
            if (name.equals("inizh.big")) {
                writeBig(file, "Data/INI/Default/GameData.ini");
            } else if (name.equals("textures.big")) {
                writeBig(file, "Art/Textures/TWWater01.dds");
            } else if (name.equals("terrain.big")) {
                writeBig(file, "Art/Terrain/test.tga");
            } else {
                write(file, "");
            }
        }
    }

    /** A minimal but valid BIGF archive with the given entry names and no payload. */
    private static void writeBig(File file, String... entries) {
        try (java.io.DataOutputStream out = new java.io.DataOutputStream(
                new java.io.BufferedOutputStream(new java.io.FileOutputStream(file)))) {
            java.io.ByteArrayOutputStream index = new java.io.ByteArrayOutputStream();
            java.io.DataOutputStream indexOut = new java.io.DataOutputStream(index);
            for (String entry : entries) {
                indexOut.writeInt(0);                 // offset
                indexOut.writeInt(0);                 // size
                indexOut.write(entry.replace('/', '\\').getBytes(java.nio.charset.StandardCharsets.ISO_8859_1));
                indexOut.write(0);
            }
            indexOut.flush();
            int total = 12 + index.size();
            out.writeBytes("BIGF");
            writeLittleInt(out, total);
            writeLittleInt(out, entries.length);
            out.write(index.toByteArray());
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    /** A BIGF header with the given 32-bit size and entry count, and no index. */
    private static void writeBigHeader(File file, long declared, long count) {
        try (java.io.DataOutputStream out = new java.io.DataOutputStream(
                new java.io.BufferedOutputStream(new java.io.FileOutputStream(file)))) {
            out.writeBytes("BIGF");
            writeLittleInt(out, declared);
            writeLittleInt(out, count);
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    private static void writeLittleInt(java.io.DataOutputStream out, long value) throws IOException {
        out.write((int) (value) & 0xff);
        out.write((int) (value >>> 8) & 0xff);
        out.write((int) (value >>> 16) & 0xff);
        out.write((int) (value >>> 24) & 0xff);
    }

    private static String read(File file) {
        try (BufferedReader reader = new BufferedReader(new FileReader(file))) {
            StringBuilder text = new StringBuilder();
            String line;
            while ((line = reader.readLine()) != null) {
                text.append(line).append('\n');
            }
            return text.toString();
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    private static void write(File file, String text) {
        try (FileWriter writer = new FileWriter(file)) {
            writer.write(text);
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    private static void section(String name) {
        System.out.println();
        System.out.println("== " + name);
    }

    private static void check(String what, boolean ok, Object detail) {
        if (ok) {
            passed++;
            System.out.println("  ok   " + what);
        } else {
            failed++;
            System.out.println("  FAIL " + what + "  [" + detail + "]");
        }
    }
}

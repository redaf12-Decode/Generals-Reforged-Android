/*
 * StorageTests for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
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
        storagePreflight();
        bigArchive();
        gameDataRequirements();
        userDataMigration();
        reforgedArt();
        logFiles();
        gameRunJournal();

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
                .equals(files.getPath() + "/overlay"), AppStorage.overlayDir(files));
        check("logs are application storage", AppStorage.logsDir(files).getName().equals("logs"),
                AppStorage.logsDir(files));
        check("config is application storage", AppStorage.configDir(files).getName().equals("config"),
                AppStorage.configDir(files));
        check("the app directories include the root and its three owners",
                AppStorage.appDirectories(files).size() == 4, AppStorage.appDirectories(files));

        File shared = new File("/storage/emulated/0");
        File userData = AppStorage.userDataRoot(shared);
        check("user data is 0/zerohourreforged", userData.getPath()
                .equals("/storage/emulated/0/zerohourreforged"), userData);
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

    // --- The arguments the launcher hands the engine --------------------------------------

    private static void launchArguments() {
        section("LaunchArguments: -root and -generals");

        String[] both = LaunchArguments.forEngine(null, "/games/Zero Hour", "/games/Generals");
        check("the Zero Hour folder and the base game are four arguments",
                both.length == 4, Arrays.toString(both));
        check("the Zero Hour folder follows -root", both[0].equals("-root")
                && both[1].equals("/games/Zero Hour"), Arrays.toString(both));
        check("the base game follows -generals", both[2].equals("-generals")
                && both[3].equals("/games/Generals"), Arrays.toString(both));
        check("a path with spaces stays one argument", both[1].contains(" "), both[1]);
        check("the arguments are recognised", LaunchArguments.hasRootOption(both)
                && LaunchArguments.hasGeneralsOption(both), "");

        String[] extra = LaunchArguments.forEngine("-headless", "/games/Zero Hour");
        check("a developer argument comes first", extra[0].equals("-headless")
                && extra[1].equals("-root") && extra[2].equals("/games/Zero Hour"),
                Arrays.toString(extra));

        String[] explicit = LaunchArguments.forEngine("-root /explicit", "/games/Zero Hour");
        check("an explicit -root in the extras wins",
                Arrays.toString(explicit).equals("[-root, /explicit]"), Arrays.toString(explicit));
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
        section("UserDataMigration: the old spelling keeps the player's files");

        File shared = tempDirectory("zh-userdata");
        File legacy = AppStorage.legacyUserDataRoot(shared);
        File canonical = AppStorage.userDataRoot(shared);
        make(legacy, "Options.ini", "Save/one.sav", "Replays/two.rep");
        write(new File(legacy, "Options.ini"), "UseShadowVolumes = yes\n");

        UserDataMigration.Result moved = UserDataMigration.migrate(shared);
        check("the old folder is migrated", moved.ok && moved.changed(), moved.failure);
        check("the canonical spelling is now the folder", canonical.isDirectory(), canonical);
        check("Options.ini survived", new File(canonical, "Options.ini").isFile(), "");
        check("a nested save survived", new File(canonical, "Save/one.sav").isFile(), "");

        File second = tempDirectory("zh-userdata-merge");
        File old = AppStorage.legacyUserDataRoot(second);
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

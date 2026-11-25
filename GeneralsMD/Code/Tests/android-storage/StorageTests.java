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
        sharedInstallLayouts();
        launchArguments();
        storagePreflight();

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
        check("the app directories include the root and four children",
                AppStorage.appDirectories(files).size() == 5, AppStorage.appDirectories(files));

        File shared = new File("/storage/emulated/0");
        File userData = AppStorage.userDataRoot(shared);
        check("user data is 0/zerohourReforged", userData.getPath()
                .equals("/storage/emulated/0/zerohourReforged"), userData);
        List<File> userDirs = AppStorage.userDataDirectories(shared);
        check("the user-data layout has five directories", userDirs.size() == 5, userDirs);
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
        make(zh, "INIZH.big", "Textures.big");
        check("Zero Hour with the base game is OK",
                GameFolderValidator.validate(zh).result == GameFolderValidator.Result.OK, "");

        File zhGenerals = new File(base, "ZH_Generals");
        make(zhGenerals, "INIZH.big", "ZH_Generals/Textures.big");
        check("the base game in ZH_Generals is OK",
                GameFolderValidator.validate(zhGenerals).result == GameFolderValidator.Result.OK, "");

        File siblingParent = new File(base, "sibling");
        make(new File(siblingParent, "Command & Conquer Generals"), "Textures.big");
        make(new File(siblingParent, "Zero Hour"), "INIZH.big");
        check("a sibling Command & Conquer Generals is OK",
                GameFolderValidator.validate(new File(siblingParent, "Zero Hour")).result
                        == GameFolderValidator.Result.OK, "");

        File firstDecade = new File(base, "first-decade");
        make(firstDecade, "INIZH.big", "Command & Conquer(tm) Generals/Textures.big");
        check("a First Decade subfolder is OK",
                GameFolderValidator.validate(firstDecade).result == GameFolderValidator.Result.OK, "");

        File zhOnly = new File(base, "zh-only");
        make(zhOnly, "INIZH.big");
        check("Zero Hour without the base game is NO_BASE_GAME",
                GameFolderValidator.validate(zhOnly).result
                        == GameFolderValidator.Result.NO_BASE_GAME, "");

        File empty = new File(base, "empty");
        empty.mkdirs();
        check("an empty folder is NO_ZERO_HOUR",
                GameFolderValidator.validate(empty).result
                        == GameFolderValidator.Result.NO_ZERO_HOUR, "");

        check("a missing folder is NOT_A_FOLDER",
                GameFolderValidator.validate(new File(base, "missing")).result
                        == GameFolderValidator.Result.NOT_A_FOLDER, "");

        File generals = new File(base, "generals");
        make(generals, "Textures.big");
        check("a separately chosen Generals folder completes Zero Hour",
                GameFolderValidator.validate(zhOnly, generals).result
                        == GameFolderValidator.Result.OK, "");
        check("a separately chosen folder is a Generals folder",
                GameFolderValidator.isGeneralsFolder(generals), "");

        File lower = new File(base, "lower");
        make(lower, "inizh.big", "textures.big");
        check("names are matched without regard to case",
                GameFolderValidator.validate(lower).result == GameFolderValidator.Result.OK, "");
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
                for (String file : columns[2].split(";")) {
                    if (!file.isEmpty()) {
                        make(base, file);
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
        check("the shared cases file holds the whole contract", cases == 13, cases);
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
        check("the probe is removed", !new File(save, StoragePreflight.PROBE_NAME).exists(), "");

        StoragePreflight.Result none = StoragePreflight.prepare(new ArrayList<File>());
        check("an empty list is a failure", !none.ok, none.failure);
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
            write(file, "");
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

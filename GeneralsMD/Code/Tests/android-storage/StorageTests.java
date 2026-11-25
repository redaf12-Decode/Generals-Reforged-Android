/*
 * StorageTests for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.IOException;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Host tests for the Android storage rules: the incremental staging plan, the directory layout, the
 * packaged-default deployment policy, the install-folder validator, the Storage Access Framework
 * URI shapes, the folder-picker decision, and the arguments the launcher hands SDL's native entry
 * point.
 *
 * <p>No JUnit and no Android types: these are the classes that decide what gets copied and what the
 * engine is rooted at, they are pure Java on purpose, and a rule that can only be checked on a
 * device is a rule that is not checked. Run with
 * {@code GeneralsMD/Code/Tests/run_android_storage_tests.sh}.
 */
public final class StorageTests {

    private static int passed;
    private static int failed;

    private StorageTests() {
    }

    public static void main(String[] args) {
        stagingPlan();
        unknownSizeFiles();
        stagingManifest();
        layout();
        deploymentPolicy();
        folderValidator();
        sharedInstallLayouts();
        generalsFolderValidator();
        treeUriShapes();
        pickerResult();
        storagePreflight();
        launchArguments();

        System.out.println();
        System.out.println(passed + " passed, " + failed + " failed");
        if (failed != 0) {
            System.exit(1);
        }
    }

    // --- The staging plan -----------------------------------------------------------------

    private static void stagingPlan() {
        section("GameDataStaging: the incremental copy plan");

        List<GameDataStaging.FileState> source = Arrays.asList(
                file("INIZH.big", 100, 1), file("ZH_Generals/Textures.big", 200, 2));
        GameDataStaging.Plan first = GameDataStaging.plan(source, Collections.emptyList());
        check("a first staging copies every file", first.toCopy.size() == 2, first.toCopy.size());
        check("and counts the bytes to copy", first.bytesToCopy() == 300, first.bytesToCopy());
        check("with nothing to delete", first.toDelete.isEmpty(), first.toDelete);
        check("and it is not a no-op", !first.isNoOp(), "");

        GameDataStaging.Plan repeat = GameDataStaging.plan(source, source);
        check("an unchanged tree copies nothing", repeat.isNoOp(), repeat.toCopy);
        check("and needs no bytes", repeat.bytesToCopy() == 0, repeat.bytesToCopy());

        List<GameDataStaging.FileState> changed = Arrays.asList(
                file("INIZH.big", 100, 1), file("Generals.big", 300, 9));
        GameDataStaging.Plan one = GameDataStaging.plan(changed,
                Arrays.asList(file("INIZH.big", 100, 1), file("Generals.big", 200, 9)));
        check("a file whose size changed is copied", one.toCopy.size() == 1, one.toCopy.size());
        check("and it is the right one",
                "Generals.big".equals(one.toCopy.get(0).relativePath), one.toCopy.get(0).relativePath);

        GameDataStaging.Plan restamped = GameDataStaging.plan(
                Collections.singletonList(file("INIZH.big", 100, 5)),
                Collections.singletonList(file("INIZH.big", 100, 4)));
        check("a re-stamped file is copied", restamped.toCopy.size() == 1, restamped.toCopy.size());

        GameDataStaging.Plan unknownTime = GameDataStaging.plan(
                Collections.singletonList(file("INIZH.big", 100, 0)),
                Collections.singletonList(file("INIZH.big", 100, 7)));
        check("an unknown modification time falls back to the size", unknownTime.isNoOp(),
                unknownTime.toCopy);

        GameDataStaging.Plan stale = GameDataStaging.plan(
                Collections.singletonList(file("INIZH.big", 100, 1)),
                Arrays.asList(file("INIZH.big", 100, 1), file("Old.big", 50, 1)));
        check("a file the source lost is deleted",
                Collections.singletonList("Old.big").equals(stale.toDelete), stale.toDelete);

        List<GameDataStaging.FileState> two = Arrays.asList(
                file("A.big", 1, 1), file("B.big", 2, 1));
        GameDataStaging.Plan partial = GameDataStaging.plan(two,
                Collections.singletonList(file("A.big", 1, 1)));
        check("the plan knows which exact files it copies",
                !partial.copies(two.get(0)) && partial.copies(two.get(1)), partial.toCopy);
    }

    private static void unknownSizeFiles() {
        section("GameDataStaging: files whose size the provider does not report");

        GameDataStaging.Plan first = GameDataStaging.plan(
                Arrays.asList(file("INIZH.big", -1, 0)), Collections.emptyList());
        check("an unknown-size file is still planned", first.toCopy.size() == 1, first.toCopy);
        check("and claims no bytes it cannot know", first.bytesToCopy() == 0, first.bytesToCopy());

        GameDataStaging.Plan timestamped = GameDataStaging.plan(
                Arrays.asList(file("INIZH.big", -1, 7)), Arrays.asList(file("INIZH.big", 42, 7)));
        check("a timestamp proves an unknown-size copy current", timestamped.isNoOp(), timestamped.toCopy);

        GameDataStaging.Plan untimed = GameDataStaging.plan(
                Arrays.asList(file("INIZH.big", -1, 0)), Arrays.asList(file("INIZH.big", 42, 0)));
        check("without one the file is copied again", untimed.toCopy.size() == 1, untimed.toCopy);

        GameDataStaging.Plan known = GameDataStaging.plan(
                Arrays.asList(file("INIZH.big", 100, 0)), Arrays.asList(file("INIZH.big", 99, 0)));
        check("a known size that differs is still a change", known.toCopy.size() == 1, known.toCopy);
    }

    private static void stagingManifest() {
        section("GameDataStaging: the staged manifest");

        List<GameDataStaging.FileState> files = Arrays.asList(
                file("INIZH.big", 100, 1234), file("ZH_Generals/Textures.big", 200, 5678));
        List<GameDataStaging.FileState> read = GameDataStaging.parse(GameDataStaging.serialize(files));
        check("a state survives a round trip", read.size() == 2, read.size());
        check("with its path", "INIZH.big".equals(read.get(0).relativePath), read.get(0).relativePath);
        check("its size", read.get(0).size == 100, read.get(0).size);
        check("its time", read.get(0).lastModified == 1234, read.get(0).lastModified);
        check("and a round trip plans nothing", GameDataStaging.plan(files, read).isNoOp(), "");

        List<GameDataStaging.FileState> corrupt = GameDataStaging.parse(
                "not-a-number\t1\tA.big\n100\t200\tB.big\nmalformed\n");
        check("a corrupt manifest line is dropped, not trusted",
                corrupt.size() == 1 && "B.big".equals(corrupt.get(0).relativePath), corrupt.size());

        check("a path the format cannot carry is not written",
                GameDataStaging.serialize(
                        Collections.singletonList(file("bad\tname.big", 1, 1))).isEmpty(), "");
    }

    // --- The layout -----------------------------------------------------------------------

    private static void layout() {
        section("InternalStorageLayout: where things live");

        File files = new File("/data/user/0/io.github.olcayseygan.ZeroHourReforged/files");
        check("the staged game data is under gamedata",
                InternalStorageLayout.gameDataRoot(files)
                        .equals(new File(files, "gamedata")),
                InternalStorageLayout.gameDataRoot(files));
        check("the user data leaf is the engine's own",
                InternalStorageLayout.userDataRoot(files).getName()
                        .equals("Command and Conquer Generals Zero Hour Data"),
                InternalStorageLayout.userDataRoot(files));
        List<File> directories = InternalStorageLayout.userDataDirectories(files);
        check("with the four subdirectories the engine writes into",
                directories.size() == 5
                        && directories.get(1).getName().equals("Save")
                        && directories.get(2).getName().equals("Replays")
                        && directories.get(3).getName().equals("ArchivedReplays")
                        && directories.get(4).getName().equals("Logs"),
                directories);
        check("and the packaged defaults are the gamedata asset tree",
                "gamedata".equals(InternalStorageLayout.PACKAGED_GAME_DATA),
                InternalStorageLayout.PACKAGED_GAME_DATA);

        check("a plain relative path is safe", InternalStorageLayout.isSafeRelativeAssetPath("Window/x.wnd"), "");
        check("an absolute path is not", !InternalStorageLayout.isSafeRelativeAssetPath("/etc/passwd"), "");
        check("a parent segment is not", !InternalStorageLayout.isSafeRelativeAssetPath("a/../../b"), "");
        check("an empty segment is not", !InternalStorageLayout.isSafeRelativeAssetPath("a//b"), "");
        check("a backslash is not", !InternalStorageLayout.isSafeRelativeAssetPath("a\\b"), "");
        check("an empty path is not", !InternalStorageLayout.isSafeRelativeAssetPath(""), "");
    }

    private static void deploymentPolicy() {
        section("InternalStorageLayout: what the packaged defaults may overwrite");

        check("an absent file is copied",
                InternalStorageLayout.decide(false, "aa", null, null)
                        == InternalStorageLayout.Action.COPY, "");
        check("our own unchanged file is updated when the packaged copy differs",
                InternalStorageLayout.decide(true, "bb", "aa", "aa")
                        == InternalStorageLayout.Action.UPDATE, "");
        check("our own unchanged file is kept when the packaged copy is the same",
                InternalStorageLayout.decide(true, "aa", "aa", "aa")
                        == InternalStorageLayout.Action.KEEP, "");
        check("a file we never deployed is kept",
                InternalStorageLayout.decide(true, "bb", "aa", null)
                        == InternalStorageLayout.Action.KEEP, "");
        check("a file of ours the player edited is kept",
                InternalStorageLayout.decide(true, "bb", "cc", "aa")
                        == InternalStorageLayout.Action.KEEP, "");

        Map<String, String> packaged = new HashMap<>();
        packaged.put("DefaultOptions.ini", "aa");
        packaged.put("gamecontrollerdb.txt", "bb");
        packaged.put("../escape.ini", "cc");
        Map<String, String> present = new HashMap<>();
        present.put("DefaultOptions.ini", "aa");
        Map<String, String> deployed = new HashMap<>();
        deployed.put("DefaultOptions.ini", "aa");
        List<InternalStorageLayout.DeploymentStep> plan =
                InternalStorageLayout.deploymentPlan(packaged, present, deployed);
        check("the plan copies only what is absent and skips unsafe paths",
                plan.size() == 1 && "gamecontrollerdb.txt".equals(plan.get(0).path)
                        && plan.get(0).action == InternalStorageLayout.Action.COPY,
                plan.size());

        String sha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
        Map<String, String> wrote = new HashMap<>();
        wrote.put("DefaultOptions.ini", sha);
        String text = InternalStorageLayout.formatManifest(wrote);
        Map<String, String> read = InternalStorageLayout.parseManifest(text);
        check("the deployment record round-trips", sha.equals(read.get("DefaultOptions.ini")), read);
        check("a damaged record line is skipped, not trusted",
                InternalStorageLayout.parseManifest("nothex path\n# comment\naa ok.ini\n").size() == 0,
                InternalStorageLayout.parseManifest("nothex path\naa ok.ini\n"));
    }

    // --- The install folder ---------------------------------------------------------------

    private static void folderValidator() {
        section("GameFolderValidator: is this a Zero Hour installation?");

        GameFolderValidator.Verdict atRoot = GameFolderValidator.validate(Arrays.asList(
                "INIZH.big", "Textures.big", "Generals.big"));
        check("Zero Hour and Generals in one folder is OK",
                atRoot.isOk() && "".equals(atRoot.rootPrefix), atRoot.result);

        GameFolderValidator.Verdict inSubfolder = GameFolderValidator.validate(Arrays.asList(
                "Command & Conquer Generals Zero Hour/INIZH.big",
                "Command & Conquer Generals/Textures.big"));
        check("a parent holding both games is OK",
                inSubfolder.isOk(), inSubfolder.result);
        check("and the engine is rooted at the Zero Hour folder",
                "Command & Conquer Generals Zero Hour/".equals(inSubfolder.rootPrefix),
                inSubfolder.rootPrefix);

        GameFolderValidator.Verdict zhGenerals = GameFolderValidator.validate(Arrays.asList(
                "INIZH.big", "ZH_Generals/Textures.big"));
        check("a ZH_Generals folder inside is OK", zhGenerals.isOk(), zhGenerals.result);

        GameFolderValidator.Verdict firstDecade = GameFolderValidator.validate(Arrays.asList(
                "INIZH.big", "Command & Conquer(TM) Generals/Textures.big"));
        check("the First Decade layout is OK", firstDecade.isOk(), firstDecade.result);

        GameFolderValidator.Verdict caseInsensitive = GameFolderValidator.validate(Arrays.asList(
                "inizh.BIG", "textures.big"));
        check("the archives are found without regard to case",
                caseInsensitive.isOk(), caseInsensitive.result);

        GameFolderValidator.Verdict noZeroHour = GameFolderValidator.validate(Arrays.asList(
                "Textures.big", "readme.txt"));
        check("a folder with no INIZH.big is refused",
                noZeroHour.result == GameFolderValidator.Result.NO_ZERO_HOUR, noZeroHour.result);

        GameFolderValidator.Verdict noBaseGame = GameFolderValidator.validate(
                Collections.singletonList("INIZH.big"));
        check("Zero Hour without the base game says so",
                noBaseGame.result == GameFolderValidator.Result.NO_BASE_GAME
                        && "".equals(noBaseGame.rootPrefix), noBaseGame.result);

        check("an empty folder is refused",
                GameFolderValidator.validate(Collections.emptyList()).result
                        == GameFolderValidator.Result.NO_ZERO_HOUR, "");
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
                List<String> files = new ArrayList<>();
                for (String file : columns[2].split(";")) {
                    if (!file.isEmpty()) {
                        files.add(file);
                    }
                }
                GameFolderValidator.Verdict verdict = GameFolderValidator.validate(files);
                check("case " + lineNumber + ": " + columns[2] + " -> " + expected,
                        verdict.result == expected, verdict.result);
                String expectedRoot;
                if (expected == GameFolderValidator.Result.NO_ZERO_HOUR) {
                    expectedRoot = null;
                } else {
                    expectedRoot = "-".equals(root) ? "" : root + "/";
                }
                check("case " + lineNumber + ": rooted at " + root,
                        expectedRoot == null ? verdict.rootPrefix == null
                                : expectedRoot.equals(verdict.rootPrefix),
                        verdict.rootPrefix);
                cases++;
            }
        } catch (IOException e) {
            check("the shared cases file reads", false, e);
            return;
        }
        check("the shared cases file holds the whole contract", cases == 13, cases);
    }

    private static void generalsFolderValidator() {
        section("GameFolderValidator: is this the original Generals folder?");

        check("Textures.big at the top level is a Generals folder",
                GameFolderValidator.isGeneralsFolder(Arrays.asList("Textures.big", "Generals.big")), "");
        check("Textures.big in a First Decade subfolder is one too",
                GameFolderValidator.isGeneralsFolder(
                        Collections.singletonList("Command & Conquer(TM) Generals/Textures.big")), "");
        check("case does not matter",
                GameFolderValidator.isGeneralsFolder(Collections.singletonList("TEXTURES.BIG")), "");
        check("a folder without Textures.big is not",
                !GameFolderValidator.isGeneralsFolder(Arrays.asList("INIZH.big", "readme.txt")), "");
        check("and neither is an empty one",
                !GameFolderValidator.isGeneralsFolder(Collections.emptyList()), "");
    }

    // --- The Storage Access Framework ------------------------------------------------------

    private static void treeUriShapes() {
        section("SafTreeUri: a tree URI is not a document URI");

        List<String> tree = Arrays.asList("tree", "primary%3AGames", "document", "primary%3AGames");
        check("a tree's root document is tree/<id>/document/<id>",
                SafTreeUri.rootDocumentSegments(Arrays.asList("tree", "primary%3AGames"))
                        .equals(tree),
                SafTreeUri.rootDocumentSegments(Arrays.asList("tree", "primary%3AGames")));
        check("the tree id is the segment after tree",
                "primary%3AGames".equals(SafTreeUri.treeId(Arrays.asList("tree", "primary%3AGames"))), "");
        check("a document URI's id is read",
                "abc".equals(SafTreeUri.documentId(Arrays.asList("document", "abc"))), "");
        check("and a tree document's id is read too",
                "abc".equals(SafTreeUri.documentId(Arrays.asList("tree", "t", "document", "abc"))), "");
        check("a bare tree URI has no document id",
                throwsIllegalArgument(Arrays.asList("tree", "t")), "");
    }

    private static void pickerResult() {
        section("SafPickerResult: what a picker answer means");

        check("a result for another request is ignored",
                SafPickerResult.classify(1, 2, SafPickerResult.RESULT_OK, true)
                        == SafPickerResult.Outcome.IGNORE, "");
        check("a cancel keeps the previous folder",
                SafPickerResult.classify(1, 1, 0, false) == SafPickerResult.Outcome.CANCELLED, "");
        check("a result with no URI is treated as a cancel",
                SafPickerResult.classify(1, 1, SafPickerResult.RESULT_OK, false)
                        == SafPickerResult.Outcome.CANCELLED, "");
        check("a usable tree is staged",
                SafPickerResult.classify(1, 1, SafPickerResult.RESULT_OK, true)
                        == SafPickerResult.Outcome.STAGE, "");
    }

    // --- The storage preflight ------------------------------------------------------------

    private static void storagePreflight() {
        section("StoragePreflight: the directories the engine writes into");

        File root = temporaryDirectory();
        try {
            StoragePreflight.Result prepared = StoragePreflight.prepare(root);
            check("the user data directory and its subdirectories are made",
                    prepared.ok, prepared.failure);
            boolean allThere = true;
            for (File directory : InternalStorageLayout.userDataDirectories(root)) {
                allThere &= directory.isDirectory();
            }
            check("all five exist afterwards", allThere, "");
            StoragePreflight.Result again = StoragePreflight.prepare(root);
            check("a second run creates nothing", again.ok && again.created.isEmpty(), again.created);

            File gameRoot = new File(root, "gamedata");
            check("an absent game folder is refused",
                    !StoragePreflight.verifyGameData(gameRoot).ok, "");
            check("so is one with no INIZH.big",
                    write(gameRoot, "readme.txt") && !StoragePreflight.verifyGameData(gameRoot).ok, "");
            check("a folder with INIZH.big is accepted",
                    write(gameRoot, "INIZH.big") && StoragePreflight.verifyGameData(gameRoot).ok, "");
            check("and the archive test ignores case",
                    write(gameRoot, "inizh.big"), "");

            // A path below a regular file cannot be made on any filesystem.
            File blocker = new File(root, "blocker");
            check("a blocking file is written", write(root, "blocker") && blocker.isFile(), "");
            StoragePreflight.Result missing = StoragePreflight.prepare(new File(blocker, "child"));
            check("a directory that cannot be made is reported with its path",
                    !missing.ok && missing.failure != null && missing.failure.contains("blocker"),
                    missing.failure);
        } finally {
            delete(root);
        }
    }

    // --- The arguments SDL hands the engine ------------------------------------------------

    private static void launchArguments() {
        section("LaunchArguments: what SDL's native entry point receives");

        String spaced = "/data/user/0/io.github.olcayseygan.ZeroHourReforged/files/game/"
                + "Command and Conquer Generals Zero Hour";
        List<String> staged = list(LaunchArguments.forEngine(null, spaced));
        check("-root and the staged folder are two arguments", staged.size() == 2, staged);
        check("the option is -root", LaunchArguments.ROOT_OPTION.equals(staged.get(0)), staged);
        check("the folder follows it whole, spaces and all", spaced.equals(staged.get(1)), staged);
        check("and the array says so too", LaunchArguments.hasRootOption(
                LaunchArguments.forEngine(null, spaced)), "");

        List<String> extraThenRoot = list(LaunchArguments.forEngine("  -headless   -faststats ", "/s"));
        check("a developer's extras come first", "-headless".equals(extraThenRoot.get(0)),
                extraThenRoot);
        check("each extra is its own argument", "-faststats".equals(extraThenRoot.get(1)),
                extraThenRoot);
        check("then -root and the folder",
                "-root".equals(extraThenRoot.get(2)) && "/s".equals(extraThenRoot.get(3)),
                extraThenRoot);

        List<String> noDouble = list(LaunchArguments.forEngine("-root /typed", "/staged"));
        check("a -root typed into args is not followed by a second one",
                noDouble.size() == 2, noDouble);
        List<String> otherCase = list(LaunchArguments.forEngine("-ROOT /typed", "/staged"));
        check("and the check ignores case, as the native parser does",
                otherCase.size() == 2, otherCase);

        check("no staged folder means no -root",
                LaunchArguments.forEngine(null, null).length == 0, "");
        check("an empty staged folder means no -root",
                LaunchArguments.forEngine(null, "").length == 0, "");
        check("extras alone still reach the engine",
                LaunchArguments.forEngine("-headless", null).length == 1, "");

        check("an argument list without -root says so",
                !LaunchArguments.containsRootOption(list("-headless")), "");
        check("and one with it says so", LaunchArguments.containsRootOption(list("-ROOT")), "");
        check("null is not an argument list", !LaunchArguments.hasRootOption(null), "");
    }

    // --- Helpers --------------------------------------------------------------------------

    private static GameDataStaging.FileState file(String path, long size, long modified) {
        return new GameDataStaging.FileState(path, size, modified);
    }

    private static boolean throwsIllegalArgument(List<String> segments) {
        try {
            SafTreeUri.documentId(segments);
            return false;
        } catch (IllegalArgumentException expected) {
            return true;
        }
    }

    private static File temporaryDirectory() {
        try {
            File directory = File.createTempFile("zh-storage-test", "");
            if (!directory.delete() || !directory.mkdirs()) {
                throw new IOException("could not make " + directory);
            }
            return directory;
        } catch (IOException e) {
            throw new IllegalStateException("no temporary directory for the tests", e);
        }
    }

    private static boolean write(File directory, String name) {
        if (!directory.isDirectory() && !directory.mkdirs()) {
            return false;
        }
        try (OutputStream out = new FileOutputStream(new File(directory, name))) {
            out.write(1);
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    private static void delete(File file) {
        File[] children = file.isDirectory() ? file.listFiles() : null;
        if (children != null) {
            for (File child : children) {
                delete(child);
            }
        }
        file.delete();
    }

    private static void section(String name) {
        System.out.println();
        System.out.println("== " + name);
    }

    private static void check(String what, boolean ok, Object detail) {
        if (ok) {
            ++passed;
            System.out.println("  ok   " + what);
        } else {
            ++failed;
            System.out.println("  FAIL " + what + "  (" + detail + ")");
        }
    }

    @SuppressWarnings("unused")
    private static List<String> list(String... values) {
        return new ArrayList<>(Arrays.asList(values));
    }
}

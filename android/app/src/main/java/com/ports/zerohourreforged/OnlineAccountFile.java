/*
 * OnlineAccountFile for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * The engine's {@code GameSpyLogin.ini}, as the launcher needs it.
 *
 * <p>The game remembers an account there before the server is asked anything: {@code lastEmail} is
 * the account its login screen selects, {@code lastName} and {@code nick_<login>} are the profile
 * names it offers, and a {@code pass_<login>} entry is what makes the account appear in the login
 * list at all.  The launcher writes the account the player signed in with on the site into those
 * keys, so the game opens its sign-in screen with the same account and profile already filled in.
 *
 * <p>The file is the engine's, so every line the launcher does not own is left exactly as it was.
 * A password the game already saved for that login is never replaced: the launcher only adds an
 * empty {@code pass_} entry when the login is new, which lists the account without inventing a
 * password.  Pure Java (no {@code android.*}) on purpose, so {@code StorageTests} can run it on the
 * host.
 */
public final class OnlineAccountFile {

    /** The file's name below the engine's user-data root. */
    public static final String FILE_NAME = "GameSpyLogin.ini";

    /** The account the engine's login screen selects. */
    public static final String LAST_EMAIL = "lastEmail";

    /** The profile name the engine shows for that account. */
    public static final String LAST_NAME = "lastName";

    /** Whether the login screen offers the remembered profiles. */
    public static final String USE_PROFILES = "useProfiles";

    private static final String PASS_PREFIX = "pass_";
    private static final String NICK_PREFIX = "nick_";

    private OnlineAccountFile() {
    }

    /** One account as the file spells it; {@code nick} is null when the file names none. */
    public static final class Account {
        public final String login;
        public final String nick;

        Account(String login, String nick) {
            this.login = login;
            this.nick = nick;
        }

        @Override
        public boolean equals(Object other) {
            if (!(other instanceof Account)) {
                return false;
            }
            Account that = (Account) other;
            return login.equals(that.login) && (nick == null ? that.nick == null : nick.equals(that.nick));
        }

        @Override
        public int hashCode() {
            return login.hashCode() * 31 + (nick == null ? 0 : nick.hashCode());
        }

        @Override
        public String toString() {
            return "Account{" + login + ", " + nick + "}";
        }
    }

    /** The file below {@code userDataRoot}, or null when there is no root. */
    public static File of(File userDataRoot) {
        return userDataRoot == null ? null : new File(userDataRoot, FILE_NAME);
    }

    /**
     * The account the engine will offer, or null when the file names none.
     *
     * <p>{@code lastEmail} is the engine's own choice; a file with profile names but no last email
     * is not an account the login screen can select, so it reads as nothing.
     */
    public static Account read(File file) {
        Map<String, String> values = values(file);
        String login = values.get(LAST_EMAIL);
        if (!isWritableLogin(login)) {
            return null;
        }
        String nick = values.get(LAST_NAME);
        if (!isPlainNick(nick)) {
            String nicks = values.get(NICK_PREFIX + login);
            nick = firstNick(nicks);
        }
        return new Account(login, isPlainNick(nick) ? nick : null);
    }

    /**
     * Writes {@code login} and {@code nick} into the engine's account file, preserving everything
     * else, and returns whether the file was written.
     *
     * <p>A login the engine's line format cannot carry - an {@code =} or a newline - is refused
     * rather than written broken.  Spaces are allowed: the login screen can show a nick with spaces,
     * and the launcher simply leaves {@code -onlineuser} off for it, because that switch is split on
     * spaces.  A null or unusable nick still writes the account; the game then asks for the profile
     * name as it did before.
     */
    public static boolean writeAccount(File file, String login, String nick) {
        if (file == null || !isWritableLogin(login)) {
            return false;
        }
        String account = login.trim();
        String profile = isPlainNick(nick) ? nick.trim() : null;
        List<String> lines = lines(file);
        List<String> kept = new ArrayList<>();
        String existingNickLine = null;
        String existingPasswordLine = null;
        for (String line : lines) {
            String key = keyOf(line);
            if (LAST_EMAIL.equals(key) || LAST_NAME.equals(key) || USE_PROFILES.equals(key)) {
                continue;
            }
            if ((NICK_PREFIX + account).equals(key)) {
                existingNickLine = line;
                continue;
            }
            if ((PASS_PREFIX + account).equals(key)) {
                existingPasswordLine = line;
                continue;
            }
            kept.add(line);
        }

        List<String> written = new ArrayList<>();
        written.add(LAST_EMAIL + " = " + account);
        if (profile != null) {
            written.add(LAST_NAME + " = " + profile);
        }
        written.add(USE_PROFILES + " = yes");
        written.addAll(kept);
        // A saved password is the game's, not the launcher's: keep its line when there is one, and
        // add an empty entry only when the login is new so the engine lists the account.
        written.add(existingPasswordLine != null ? existingPasswordLine : PASS_PREFIX + account + " = ");
        String nicks = mergeNicks(existingNickLine == null ? null : valueOf(existingNickLine), profile);
        if (nicks != null) {
            written.add(NICK_PREFIX + account + " = " + nicks);
        }
        return write(file, written);
    }

    /** Whether the engine's {@code key = value} lines can carry this login at all. */
    public static boolean isWritableLogin(String login) {
        if (login == null) {
            return false;
        }
        String trimmed = login.trim();
        if (trimmed.isEmpty() || trimmed.indexOf('=') >= 0) {
            return false;
        }
        for (int i = 0; i < trimmed.length(); ++i) {
            char c = trimmed.charAt(i);
            if (c == '\r' || c == '\n') {
                return false;
            }
        }
        return true;
    }

    /**
     * Whether the launcher can also carry this login as one word on its command line, as
     * {@code -onlineuser <login>}.  A nick with spaces is a valid account but not a valid switch,
     * so the launcher leaves the switch off and lets the login screen press Login itself.
     */
    public static boolean isPlainLogin(String login) {
        if (!isWritableLogin(login)) {
            return false;
        }
        String trimmed = login.trim();
        if (trimmed.charAt(0) == '-') {
            return false;
        }
        for (int i = 0; i < trimmed.length(); ++i) {
            if (Character.isWhitespace(trimmed.charAt(i))) {
                return false;
            }
        }
        return true;
    }

    private static boolean isPlainNick(String nick) {
        if (nick == null) {
            return false;
        }
        String trimmed = nick.trim();
        if (trimmed.isEmpty() || trimmed.indexOf('=') >= 0) {
            return false;
        }
        for (int i = 0; i < trimmed.length(); ++i) {
            char c = trimmed.charAt(i);
            if (c == '\r' || c == '\n') {
                return false;
            }
        }
        return true;
    }

    private static String firstNick(String nicks) {
        if (nicks == null) {
            return null;
        }
        for (String nick : nicks.split(",")) {
            String trimmed = nick.trim();
            if (!trimmed.isEmpty()) {
                return trimmed;
            }
        }
        return null;
    }

    private static String mergeNicks(String existing, String nick) {
        List<String> nicks = new ArrayList<>();
        if (existing != null) {
            for (String part : existing.split(",")) {
                String trimmed = part.trim();
                if (!trimmed.isEmpty() && !nicks.contains(trimmed)) {
                    nicks.add(trimmed);
                }
            }
        }
        if (nick != null && !nicks.contains(nick)) {
            nicks.add(nick);
        }
        return nicks.isEmpty() ? null : join(nicks);
    }

    private static String join(List<String> values) {
        StringBuilder text = new StringBuilder();
        for (String value : values) {
            if (text.length() > 0) {
                text.append(',');
            }
            text.append(value);
        }
        return text.toString();
    }

    private static Map<String, String> values(File file) {
        Map<String, String> values = new LinkedHashMap<>();
        for (String line : lines(file)) {
            String key = keyOf(line);
            if (key.isEmpty()) {
                continue;
            }
            values.put(key, valueOf(line));
        }
        return values;
    }

    private static String keyOf(String line) {
        if (line == null) {
            return "";
        }
        int separator = line.indexOf('=');
        return separator < 0 ? "" : line.substring(0, separator).trim();
    }

    private static String valueOf(String line) {
        if (line == null) {
            return "";
        }
        int separator = line.indexOf('=');
        return separator < 0 ? "" : line.substring(separator + 1).trim();
    }

    private static List<String> lines(File file) {
        List<String> lines = new ArrayList<>();
        if (file == null || !file.isFile()) {
            return lines;
        }
        try (BufferedReader reader = new BufferedReader(
                new InputStreamReader(new FileInputStream(file), StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) {
                lines.add(line);
            }
        } catch (IOException ignored) {
            // An unreadable file is an empty one: the write below starts it again.
        }
        return lines;
    }

    private static boolean write(File file, List<String> lines) {
        File parent = file.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
            return false;
        }
        File temporary = new File(file.getPath() + ".tmp");
        try (OutputStreamWriter writer = new OutputStreamWriter(
                new FileOutputStream(temporary), StandardCharsets.UTF_8)) {
            for (String line : lines) {
                writer.write(line);
                writer.write('\n');
            }
        } catch (IOException e) {
            temporary.delete();
            return false;
        }
        try {
            java.nio.file.Files.move(
                    temporary.toPath(),
                    file.toPath(),
                    java.nio.file.StandardCopyOption.REPLACE_EXISTING,
                    java.nio.file.StandardCopyOption.ATOMIC_MOVE);
            return true;
        } catch (IOException | UnsupportedOperationException atomicFailed) {
            try {
                java.nio.file.Files.move(
                        temporary.toPath(),
                        file.toPath(),
                        java.nio.file.StandardCopyOption.REPLACE_EXISTING);
                return true;
            } catch (IOException e) {
                temporary.delete();
                return false;
            }
        }
    }
}

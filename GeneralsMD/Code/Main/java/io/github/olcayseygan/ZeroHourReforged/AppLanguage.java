/*
 * AppLanguage for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.Configuration;

import java.util.Locale;

/**
 * The launcher's language preference.
 *
 * <p>English is the default and the fallback.  {@link #SYSTEM} follows the device, so an existing
 * English installation is never forced into Arabic.  The explicit choices are {@link #ENGLISH} and
 * {@link #ARABIC}; the value is persisted in the launcher's own preferences and applied by wrapping
 * each Activity's base context, which makes the standard {@code values-ar} resources and Compose's
 * automatic RTL layout take effect without changing the game process.
 */
public final class AppLanguage {

    public static final String SYSTEM = "system";
    public static final String ENGLISH = "en";
    public static final String ARABIC = "ar";

    private static final String PREFERENCES = "launcher_language";
    private static final String KEY_LANGUAGE = "language";

    private AppLanguage() {
    }

    /** The stored choice, or {@link #SYSTEM} when none was made. */
    public static String current(Context context) {
        if (context == null) {
            return SYSTEM;
        }
        String value = preferences(context).getString(KEY_LANGUAGE, SYSTEM);
        if (ARABIC.equals(value) || ENGLISH.equals(value) || SYSTEM.equals(value)) {
            return value;
        }
        return SYSTEM;
    }

    /** Stores an explicit choice or {@link #SYSTEM}. */
    public static void set(Context context, String language) {
        if (context == null) {
            return;
        }
        String value = ARABIC.equals(language) || ENGLISH.equals(language) ? language : SYSTEM;
        preferences(context).edit().putString(KEY_LANGUAGE, value).apply();
    }

    /**
     * The context an Activity should attach: the same context for {@link #SYSTEM}, otherwise one
     * configured with the chosen locale and layout direction.
     */
    public static Context wrap(Context context) {
        String language = current(context);
        if (context == null || SYSTEM.equals(language)) {
            return context;
        }
        Locale locale = new Locale(language);
        Configuration configuration = new Configuration(context.getResources().getConfiguration());
        configuration.setLocale(locale);
        configuration.setLayoutDirection(locale);
        return context.createConfigurationContext(configuration);
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }
}

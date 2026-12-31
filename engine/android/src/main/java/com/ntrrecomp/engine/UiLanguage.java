package com.ntrrecomp.engine;

import java.util.Locale;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import org.json.JSONException;
import org.json.JSONObject;

/** Launcher and port UI only. The DS firmware language is stored separately. */
public final class UiLanguage {
    static final String KEY = "ui_language";
    static final String[] LABELS = {"System", "English", "Korean"};
    private static volatile int choice;

    static void select(int index) {
        choice = index >= 0 && index < LABELS.length ? index : 0;
    }

    static int selected() { return choice; }

    static boolean korean() {
        return choice == 2 || (choice == 0 && "ko".equals(Locale.getDefault().getLanguage()));
    }

    private static final class Catalog {
        static final JSONObject words = load();

        private static JSONObject load() {
            try (InputStream input = UiLanguage.class.getResourceAsStream("/ko.json")) {
                if (input != null) {
                    BufferedReader reader = new BufferedReader(new InputStreamReader(input, StandardCharsets.UTF_8));
                    StringBuilder data = new StringBuilder();
                    for (String line; (line = reader.readLine()) != null;) data.append(line);
                    return new JSONObject(data.toString());
                }
            } catch (IOException | JSONException ignored) {
                // The English source remains usable if a package omits or damages the catalog.
            }
            return new JSONObject();
        }
    }

    public static String tr(String original) {
        if (original == null || !korean()) return original;
        return Catalog.words.optString(original, original);
    }

    static void syncNative(String gameLanguage) {
        boolean es = choice == 0 && ("es".equals(gameLanguage) ||
                ("auto".equals(gameLanguage) && "es".equals(Locale.getDefault().getLanguage())));
        NativeInput.nativeSetUiLanguage(korean(), es);
    }

    private UiLanguage() {}
}

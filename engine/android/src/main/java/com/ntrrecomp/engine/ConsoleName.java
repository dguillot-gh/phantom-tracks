package com.ntrrecomp.engine;

/** The virtual DS's own name, which a new game starts with: what the launcher keeps of the text typed (frontend/src/console_name.hpp). */
final class ConsoleName {
    static final String PREF = "console_name", DEFAULT = "Link";
    static final int MAX = 8;  // (the games' name fields)

    static String clean(String text) {
        final StringBuilder out = new StringBuilder();
        for (int i = 0; text != null && i < text.length() && out.length() < MAX; i++) {
            final char c = text.charAt(i);
            if (Character.isSurrogate(c) || Character.isISOControl(c) || c >= 0xFFFE) continue;
            if (space(c) && out.length() == 0) continue;
            out.append(c);
        }
        while (out.length() > 0 && space(out.charAt(out.length() - 1))) out.setLength(out.length() - 1);
        return out.length() == 0 ? DEFAULT : out.toString();
    }

    private static boolean space(char c) { return c == ' ' || c == '\u00A0' || c == '\u3000'; }

    private ConsoleName() {}
}

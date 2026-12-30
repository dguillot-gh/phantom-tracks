package com.ntrrecomp.engine;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Locale;

/** Paths for the cartridge family that opts into regional saves in this process.
 * Other titles retain their own configured paths and flat state layout. */
final class RegionalFiles {
    private static volatile RegionalFiles policy = new RegionalFiles("", "", "", "", "");

    final String rom, legacy, owner, alternate, primary, europe, korea;
    final List<String> bundleDirs;

    private RegionalFiles(String rom, String legacy, String primary, String europe, String korea) {
        this.rom = rom;
        this.legacy = legacy;
        this.primary = primary;
        this.europe = europe;
        this.korea = korea;
        owner = legacy.replace(".sav", ".owner");
        alternate = legacy.replace(".sav", "-us.sav");
        List<String> dirs = new ArrayList<>(Arrays.asList("saves", "states"));
        if (!legacy.isEmpty())
            for (String code : new String[]{korea, primary, europe})
                dirs.add("states/" + code.toLowerCase(Locale.ROOT));
        bundleDirs = Collections.unmodifiableList(dirs);
    }

    static synchronized void configure(String rom, String legacy, String primary, String europe, String korea) {
        if (!policy.legacy.isEmpty() && (!policy.legacy.equals(legacy) || !policy.rom.equals(rom)
                || !policy.primary.equals(primary) || !policy.europe.equals(europe) || !policy.korea.equals(korea)))
            throw new IllegalStateException("Conflicting regional file configuration");
        policy = new RegionalFiles(rom, legacy, primary, europe, korea);
    }

    static RegionalFiles get() { return policy; }

    boolean known(String code) {
        return !legacy.isEmpty() && (primary.equals(code) || europe.equals(code) || korea.equals(code));
    }

    String save(String code) { return "saves/" + code.toLowerCase(Locale.ROOT) + ".sav"; }
}

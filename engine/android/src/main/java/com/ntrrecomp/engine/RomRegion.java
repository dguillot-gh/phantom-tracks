package com.ntrrecomp.engine;

import java.io.File;

/** Identify the installed release from its header, independently of the persisted ROM filename. */
enum RomRegion {
    KOREA, EUROPE, OTHER;

    static RomRegion read(File rom, String europeCode) {
        String code = Migrate.gameCode(rom);
        if (!RegionalFiles.get().korea.isEmpty() && RegionalFiles.get().korea.equals(code)) return KOREA;
        if (!code.isEmpty() && code.equals(europeCode)) return EUROPE;
        return OTHER;
    }

    static String label(String code) {
        if (!RegionalFiles.get().korea.isEmpty() && RegionalFiles.get().korea.equals(code)) return "Korea";
        return code.endsWith("E") ? "USA" : code.endsWith("P") ? "Europe" : code.endsWith("J") ? "Japan" : "?";
    }
}

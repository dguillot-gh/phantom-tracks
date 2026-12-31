package com.ntrrecomp.engine;

import static org.junit.Assert.*;
import org.junit.Test;
import java.util.Locale;

public class UiLanguageTest {
    @Test public void languageSelectionAndFallback() {
        Locale old = Locale.getDefault();
        int choice = UiLanguage.selected();
        try {
            Locale.setDefault(Locale.KOREA);
            UiLanguage.select(0);
            assertEquals("설정", UiLanguage.tr("Settings"));
            assertEquals("몽환의 모래시계", UiLanguage.tr("PHANTOM HOURGLASS"));
            assertEquals("대지의 기적", UiLanguage.tr("SPIRIT TRACKS"));
            assertEquals("시점 전환 방식", UiLanguage.tr(MenuRows.get("graphics.smooth_cuts").label));
            assertEquals("즉시", UiLanguage.tr("Cut"));
            assertEquals("부드럽게", UiLanguage.tr("Smooth"));
            for (MenuRows.Row row : MenuRows.all()) {
                if (!row.help.isEmpty()) assertNotEquals(row.key, row.help, UiLanguage.tr(row.help));
            }
            assertEquals("example.nds", UiLanguage.tr("example.nds"));
            assertNull(UiLanguage.tr(null));
            UiLanguage.select(1);
            assertEquals("Resume", UiLanguage.tr("Resume"));
            Locale.setDefault(Locale.US);
            UiLanguage.select(2);
            assertEquals("이어하기", UiLanguage.tr("Resume"));
            for (String label : MenuRows.TABS) assertNotEquals(label, UiLanguage.tr(label));
            UiLanguage.select(99);
            assertFalse(UiLanguage.korean());
        } finally {
            Locale.setDefault(old);
            UiLanguage.select(choice);
        }
    }
}

package com.ntrrecomp.engine;

import org.junit.Test;

import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

/** First-time setup on the phone; the rules in full are tested in engine/tests/test_onboarding.cpp. */
public class OnboardingTest {
    private static Map<String, Object> map(Object... kv) {
        final Map<String, Object> m = new HashMap<>();
        for (int i = 0; i < kv.length; i += 2) m.put((String) kv[i], kv[i + 1]);
        return m;
    }

    private static OnboardingModel begin(boolean again, Map<String, ?> shared, Map<String, ?> boat, Map<String, ?> train) {
        final OnboardingModel m = new OnboardingModel();
        m.begin(ScopedPrefs.setupSpelling(shared), Arrays.asList(
                new OnboardingModel.Game("boat", "A", ScopedPrefs.setupSpelling(boat)),
                new OnboardingModel.Game("train", "B", ScopedPrefs.setupSpelling(train))), again);
        return m;
    }

    private static String value(List<OnboardingModel.Write> w, String key) {
        for (OnboardingModel.Write x : w) if (x.key.equals(key)) return x.value;
        return "";
    }

    @Test
    public void neverSurprisesAPlayer() {
        assertTrue(OnboardingModel.opensByItself(false, false, false));
        assertFalse(OnboardingModel.opensByItself(true, false, false));
        assertFalse(OnboardingModel.opensByItself(false, true, false));
        assertFalse(OnboardingModel.opensByItself(false, false, true));
        assertFalse(OnboardingModel.hasPlayerSettings(map("update_last", 1L, "update_code", 2, "update_tag", "x")));
        assertTrue(OnboardingModel.hasPlayerSettings(map("update_last", 1L, "scale", 4)));
        assertTrue(OnboardingModel.hasPlayerSettings(map("something_new", true)));
    }

    @Test
    public void clickedThroughWritesNothing() {
        final OnboardingModel m = begin(true, map("gpu", false, "scale", 8, "textures", 3, "interpolate", true),
                map("screen", 2, "pad_mode", 1, "subtitles", true), map("frame_rate", 5, "odd", 1.5f));
        while (m.next()) { }
        assertEquals(OnboardingModel.STEP_OVERVIEW, m.step());
        assertTrue(m.picks().isEmpty());
        assertTrue(m.changes().isEmpty());
        assertTrue(begin(false, map(), map(), map()).picks().isEmpty());
    }

    @Test
    public void enhancedIsLightAndLowersNothing() {
        final OnboardingModel m = begin(true, map("scale", 4, "tex_filter", 4), map(), map());
        m.pickLook(OnboardingModel.ENHANCED);
        final List<OnboardingModel.Write> w = m.picks();
        assertEquals("single", value(w, "layout"));
        assertEquals("1", value(w, "wide"));
        for (String k : new String[] {"scale", "tex_filter", "frame_rate", "renderer"}) assertEquals(k, "", value(w, k));
    }

    @Test
    public void oldSpellings() {
        final Map<String, String> m = ScopedPrefs.setupSpelling(map("screen", 3, "gpu", true, "textures", 2, "interpolate", true));
        assertEquals("single", m.get("layout"));
        assertEquals("opengl", m.get("renderer"));
        assertEquals("1", m.get("tex_filter"));
        assertEquals("1", m.get("frame_rate"));
    }

    @Test
    public void showsWhatAGameHasNow() {
        final OnboardingModel m = begin(true, map(), map("fishing_assist", true), map());
        for (OnboardingModel.Helper h : m.helpers()) if (h.key.equals("fishing_assist")) assertTrue(h.on);
        m.toggle("fishing_assist");
        assertEquals(1, m.picks().size());
        assertEquals("0", value(m.picks(), "fishing_assist"));
    }
}

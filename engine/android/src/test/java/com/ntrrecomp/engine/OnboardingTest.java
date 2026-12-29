package com.ntrrecomp.engine;

import org.junit.Test;

import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

public class OnboardingTest {

    @Test
    public void fourShortScreensAndNoPlaceholders() {
        assertEquals(4, OnboardingModel.STEP_COUNT);
        assertFalse(OnboardingModel.registry().isEmpty());
        for (OnboardingModel.FeatureDescriptor fd : OnboardingModel.registry()) {
            assertFalse("Feature id must not be empty", fd.id.isEmpty());
            assertFalse("Setting key must not be empty", fd.settingKey.isEmpty());
            assertFalse("No Coming Soon placeholders", fd.label.toLowerCase().contains("coming soon"));
            assertTrue("Must have at least two choices", fd.choices.length >= 2);
        }
    }

    @Test
    public void classicMatchesMainDefaults() {
        final OnboardingModel.Settings s = new OnboardingModel.Settings();
        OnboardingModel.applyEnhancedPresetMobile(s);
        OnboardingModel.applyClassicPreset(s);

        final OnboardingModel.Settings mainDefaults = new OnboardingModel.Settings();
        assertEquals(mainDefaults.layout, s.layout);
        assertEquals(mainDefaults.renderer, s.renderer);
        assertEquals(mainDefaults.scale, s.scale);
        assertEquals(mainDefaults.wide, s.wide);
        assertEquals(mainDefaults.texFilter, s.texFilter);
        assertEquals(mainDefaults.frameRate, s.frameRate);
        assertEquals(mainDefaults.autoPuzzles, s.autoPuzzles);
        assertEquals(mainDefaults.autoHourglass, s.autoHourglass);
        assertEquals(mainDefaults.autoDuet, s.autoDuet);
        assertEquals(mainDefaults.fishingAssist, s.fishingAssist);
        assertEquals(mainDefaults.subtitles, s.subtitles);
        assertEquals(mainDefaults.rtLight, s.rtLight);
        assertEquals(mainDefaults.contactShadows, s.contactShadows);
        assertEquals(mainDefaults.glow, s.glow);
    }

    @Test
    public void neverSurpriseExistingPlayers() {
        assertTrue(OnboardingModel.shouldAutoShowWizard(false, false, false, false, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(true, false, false, false, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(false, true, false, false, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(false, false, true, false, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(false, false, false, true, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(false, false, false, false, true));
    }

    @Test
    public void skipLeavesAllSettingsUntouched() {
        final OnboardingModel.Settings cur = new OnboardingModel.Settings();
        cur.layout = "both";
        cur.scale = 4;
        cur.subtitles = true;

        final OnboardingModel.WizardSession wiz = new OnboardingModel.WizardSession();
        wiz.begin(cur, true);
        wiz.selectLook(OnboardingModel.PRESET_ENHANCED);
        wiz.adjustFeature("help.auto_puzzles", 1);
        wiz.skip();

        assertFalse(wiz.isActive());
        assertTrue(wiz.wasSkipped());
        assertEquals("both", wiz.finalSettings().layout);
        assertEquals(4, wiz.finalSettings().scale);
        assertTrue(wiz.finalSettings().subtitles);
        assertFalse(wiz.finalSettings().autoPuzzles);
    }

    @Test
    public void summaryShowsWhatWillChangeAndAllowsEditing() {
        final OnboardingModel.Settings cur = new OnboardingModel.Settings();
        final OnboardingModel.WizardSession wiz = new OnboardingModel.WizardSession();
        wiz.begin(cur, false);
        wiz.selectInput(OnboardingModel.INPUT_CONTROLLER);
        wiz.nextStep();
        wiz.selectLook(OnboardingModel.PRESET_ENHANCED);
        wiz.nextStep();
        wiz.adjustFeature("help.subtitles", 1);
        wiz.nextStep();

        assertEquals(OnboardingModel.STEP_SUMMARY, wiz.currentStep());
        final OnboardingModel.SetupSummary sum = wiz.summary();
        assertEquals("Controller", sum.inputName);
        assertEquals("Enhanced for this phone", sum.lookName);
        assertEquals("Dialogue subtitles", sum.helpSummary);
        assertFalse(sum.changes.isEmpty());

        wiz.changeSomething();
        assertEquals(OnboardingModel.STEP_HOW_YOU_PLAY, wiz.currentStep());
        wiz.goToStep(OnboardingModel.STEP_SUMMARY);
        wiz.commitAndFinish();
        assertTrue(wiz.isCompleted());
        assertTrue(wiz.finalSettings().setupWizardCompleted);
        assertTrue(wiz.finalSettings().wide);
        assertEquals(2, wiz.finalSettings().scale);
    }

    @Test
    public void housekeepingPrefsDoNotCountAsExistingPlayerData() {
        assertFalse(ScopedPrefs.hasPlayerSettings(Collections.emptyMap()));
        final Map<String, Object> onlyUpdate = new HashMap<>();
        onlyUpdate.put("update_last", 1700000000L);
        onlyUpdate.put("update_code", 10L);
        onlyUpdate.put("update_tag", "suite-v0.2.0");
        onlyUpdate.put("update_url", "https://example.invalid");
        onlyUpdate.put("update_last_check", "1700000000");
        assertFalse(ScopedPrefs.hasPlayerSettings(onlyUpdate));

        onlyUpdate.put("scale", 4);
        assertTrue(ScopedPrefs.hasPlayerSettings(onlyUpdate));
    }
}

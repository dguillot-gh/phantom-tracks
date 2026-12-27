package com.ntrrecomp.engine;

import org.junit.Test;

import java.util.HashSet;
import java.util.List;
import java.util.Set;

import static org.junit.Assert.*;

/**
 * Unit tests for Android OnboardingModel (1:1 parity with C++ engine/remaster/onboarding/):
 * registry integrity, Classic 0-overhead parity, Mobile Enhanced tuning, PendingIntegration safety,
 * RetroAchievements Hardcore eligibility, and 5-step WizardSession flows.
 */
public class OnboardingTest {
    @Test
    public void registryHasNoDuplicateIdsOrWiredKeys() {
        final List<OnboardingModel.FeatureDescriptor> all = OnboardingModel.allFeatures();
        assertTrue(all.size() >= 25);
        assertTrue(OnboardingModel.countByAvailability(OnboardingModel.Availability.WIRED) > 10);
        assertTrue(OnboardingModel.countByAvailability(OnboardingModel.Availability.PENDING_INTEGRATION) > 5);

        final Set<String> ids = new HashSet<>();
        final Set<String> keys = new HashSet<>();
        for (OnboardingModel.FeatureDescriptor f : all) {
            assertFalse(f.id.isEmpty());
            assertFalse(f.label.isEmpty());
            assertTrue("duplicate id: " + f.id, ids.add(f.id));
            assertSame(f, OnboardingModel.findFeature(f.id));
            if (f.isWired()) {
                assertFalse("wired missing settingKey: " + f.id, f.settingKey.isEmpty());
                assertTrue("duplicate wired key: " + f.settingKey, keys.add(f.settingKey));
            } else {
                assertTrue(f.settingKey.isEmpty());
                assertFalse("pending missing todo: " + f.id, f.pendingTodo.isEmpty());
            }
        }
    }

    @Test
    public void classicPresetIsZeroOverheadAndRaHardcoreEligible() {
        final OnboardingModel.Settings s = new OnboardingModel.Settings();
        OnboardingModel.applyEnhancedPresetMobile(s);
        assertFalse(OnboardingModel.evaluateRaStatus(s).hardcoreEligible);

        OnboardingModel.applyClassicPreset(s);
        assertEquals(OnboardingModel.PRESET_CLASSIC, s.playstylePreset);
        assertEquals(2, s.screen);
        assertFalse(s.gpu);
        assertFalse(s.wide);
        assertEquals(0, s.texFilter);
        assertEquals(0, s.frameRate);
        assertFalse(s.hdText);
        assertFalse(s.autoPuzzles);
        assertFalse(s.autoHourglass);
        assertFalse(s.autoDuet);
        assertFalse(s.fishingAssist);
        assertFalse(s.freeSailing);
        assertEquals(0, s.sailSpeed);
        assertFalse(s.goronDirect);
        assertEquals(0, s.zeldaMove);

        final OnboardingModel.RaStatus ra = OnboardingModel.evaluateRaStatus(s);
        assertTrue(ra.hardcoreEligible);
        assertTrue(ra.blockingToggles.isEmpty());
    }

    @Test
    public void enhancedMobilePresetUsesSafeGpuFloor() {
        final OnboardingModel.Settings s = new OnboardingModel.Settings();
        OnboardingModel.applyEnhancedPresetMobile(s);
        assertEquals(OnboardingModel.PRESET_ENHANCED, s.playstylePreset);
        assertEquals(3, s.screen);     // Pure Single-Screen
        assertTrue(s.gpu);
        assertEquals(2, s.scale);      // 2x mobile performance floor
        assertEquals(1, s.texFilter);  // Smooth filter on mobile
        assertEquals(0, s.cinemaDof);  // DOF off on mobile
        assertTrue(s.wide);
        assertEquals(1, s.wideMode);
        assertEquals(1, s.frameRate);
        assertTrue(s.hdText);
        assertTrue(s.autoPuzzles);
        assertTrue(s.adventureMenu);
    }

    @Test
    public void pendingIntegrationItemsCannotMutateSettings() {
        final OnboardingModel.WizardSession wiz = new OnboardingModel.WizardSession();
        final OnboardingModel.Settings init = new OnboardingModel.Settings();
        OnboardingModel.applyClassicPreset(init);
        wiz.begin(init, false);
        wiz.customizeDetails();

        for (OnboardingModel.FeatureDescriptor f : OnboardingModel.allFeatures()) {
            if (!f.isPending()) continue;
            assertEquals(-1, OnboardingModel.readChoiceIndex(f, wiz.draftSettings()));
            assertFalse(OnboardingModel.applyChoiceIndex(f, 1, wiz.draftSettings()));
            assertFalse(wiz.adjustFeature(f.id, 1));
            final OnboardingModel.ItemView iv = OnboardingModel.buildItemView(f, wiz.draftSettings());
            assertFalse(iv.interactive);
            assertEquals("Coming Soon", iv.badge);
        }
    }

    @Test
    public void wizardQuickStartCancelAndCustomWalkthrough() {
        assertTrue(OnboardingModel.shouldAutoShowWizard(false, false, false, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(true, false, false, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(false, true, false, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(false, false, true, false));
        assertFalse(OnboardingModel.shouldAutoShowWizard(false, false, false, true));

        // First-run cancel defaults cleanly to Classic
        final OnboardingModel.WizardSession cancelWiz = new OnboardingModel.WizardSession();
        cancelWiz.begin(new OnboardingModel.Settings(), false);
        cancelWiz.cancel();
        assertTrue(cancelWiz.wasCancelled());
        assertTrue(cancelWiz.finalSettings().setupWizardCompleted);
        assertEquals(OnboardingModel.CURRENT_WIZARD_VERSION, cancelWiz.finalSettings().setupWizardVersion);
        assertEquals(OnboardingModel.PRESET_CLASSIC, cancelWiz.finalSettings().playstylePreset);
        assertTrue(OnboardingModel.evaluateRaStatus(cancelWiz.finalSettings()).hardcoreEligible);

        // Full Custom walkthrough
        final OnboardingModel.WizardSession custom = new OnboardingModel.WizardSession();
        custom.begin(new OnboardingModel.Settings(), false);
        custom.selectPreset(OnboardingModel.PRESET_CUSTOM);
        assertFalse(custom.quickStartFinish());
        custom.customizeDetails();
        assertEquals(OnboardingModel.STEP_VISUALS, custom.currentStep());
        assertTrue(custom.adjustFeature("visuals.resolution", 1));
        assertEquals(4, custom.draftSettings().scale);

        assertTrue(custom.nextStep());
        assertEquals(OnboardingModel.STEP_CONTROLS_ACCESSIBILITY, custom.currentStep());
        assertTrue(custom.adjustFeature("accessibility.item_hold", 1));
        assertEquals(1, custom.draftSettings().itemHold);

        assertTrue(custom.nextStep());
        assertEquals(OnboardingModel.STEP_AUDIO_QOL, custom.currentStep());
        assertTrue(custom.nextStep());
        assertEquals(OnboardingModel.STEP_REVIEW, custom.currentStep());
        final OnboardingModel.ReviewSummary sum = custom.reviewSummary();
        assertEquals("Custom", sum.playstyleName);
        assertTrue(sum.visualsSummary.contains("OpenGL 4x"));
        assertTrue(sum.accessibilitySummary.contains("Toggle"));

        assertTrue(custom.nextStep());
        assertTrue(custom.isCompleted());
        assertTrue(custom.finalSettings().setupWizardCompleted);
    }
}

package com.ntrrecomp.engine;

/**
 * Shared state and defaults for the Android Archipelago connection panel,
 * live status pill, HUD toast feed, and multiworld log/chat overlay.
 * Mirrors engine/remaster/archipelago/ap_ui_state.hpp on PC.
 */
public final class ArchipelagoPanel {
    public static final String DEFAULT_SERVER = "archipelago.gg:38281";
    public static final boolean DEFAULT_ENABLED = false;

    public boolean enabled = DEFAULT_ENABLED;
    public String serverAddress = DEFAULT_SERVER;
    public String slotName = "";
    public String password = "";
    public boolean deathLink = false;
    public boolean logOverlayOpen = false;
    public boolean raHardcoreBlocked = false;
    public String statusPill = "Disconnected";
    public String chatInput = "";

    public boolean isConnectEnabled() {
        return serverAddress != null && !serverAddress.trim().isEmpty()
                && slotName != null && !slotName.trim().isEmpty();
    }

    public String formattedStatusPill() {
        if (raHardcoreBlocked) {
            return statusPill + " (RA Hardcore Off)";
        }
        return statusPill;
    }

    public void resetDefaults() {
        enabled = DEFAULT_ENABLED;
        serverAddress = DEFAULT_SERVER;
        slotName = "";
        password = "";
        deathLink = false;
        logOverlayOpen = false;
        raHardcoreBlocked = false;
        statusPill = "Disconnected";
        chatInput = "";
    }
}

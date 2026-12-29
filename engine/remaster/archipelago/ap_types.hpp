// Archipelago Multiworld protocol types (v0.5+ JSON over WebSocket/TLS).
// Portable C++20 header with no emulator or platform dependencies.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ntr::ap {

// Standard Archipelago client connection states.
enum class APState : uint8_t {
    Disconnected = 0,
    Connecting,
    WaitingForRoomInfo,
    Handshaking,
    Connected,
    Reconnecting,
    Error,
};

// Standard Archipelago ClientStatus values (StatusUpdate packet).
enum class APClientStatus : int32_t {
    Unknown = 0,
    Connected = 5,
    Ready = 10,
    Playing = 20,
    Goal = 30,  // CLIENT_GOAL
};

// Standard Archipelago items_handling bitmask (0b111 = remote + own + starting).
constexpr int kItemsHandlingAll = 0b111;

struct APVersion {
    int major = 0;
    int minor = 5;
    int build = 1;
};

struct APConfig {
    std::string server_address = "archipelago.gg:38281";
    std::string game_name;      // e.g. "The Legend of Zelda: Phantom Hourglass" or "tloz_st"
    std::string slot_name;
    std::string password;
    std::string client_uuid;    // Persistent per-installation UUID
    std::string ca_bundle_path; // Optional explicit PEM CA bundle (Android arm64 TLS)
    bool use_tls = true;
    bool death_link = false;
    int items_handling = kItemsHandlingAll;
    std::vector<std::string> tags{"AP"};
    int max_reconnect_delay_ms = 30000;
    int initial_reconnect_delay_ms = 1000;
};

struct APRoomInfo {
    APVersion version;
    APVersion generator_version;
    std::vector<std::string> tags;
    bool password_required = false;
    std::string seed_name;
    std::unordered_map<std::string, std::string> datapackage_checksums;
    double time = 0.0;
};

struct APNetworkItem {
    int64_t item_id = 0;
    int64_t location_id = 0;
    int32_t player_id = 0;
    uint32_t flags = 0;  // 0b001 advancement, 0b010 never_exclude, 0b100 trap
};

struct APReceivedItem {
    int32_t index = 0;
    APNetworkItem item;
    std::string sender_name;
    std::string item_name;
    std::string location_name;
};

struct APNetworkPlayer {
    int32_t team = 0;
    int32_t slot = 0;
    std::string alias;
    std::string name;
};

struct APPrintMessage {
    std::string type;       // e.g. "ItemSend", "Chat", "CommandResult", "Goal", "Hint"
    std::string text;       // Flattened human-readable text
    int32_t receiving_slot = -1;
    int64_t item_id = 0;
    int64_t location_id = 0;
    double timestamp = 0.0;
};

struct APDeathLink {
    std::string source;
    std::string cause;
    double time = 0.0;
};

struct APSlotData {
    int32_t team = 0;
    int32_t slot = 0;
    std::string slot_name;
    std::string game_name;
    std::string seed_name;
    bool death_link = false;
    bool keysanity = false;
    int32_t goal_requirement = 0;
    std::unordered_map<std::string, std::string> raw_options;
};

struct APDataStorageUpdate {
    std::string key;
    std::string json_value;
};

enum class APEventKind : uint8_t {
    StateChanged,
    RoomInfoReceived,
    Connected,
    ConnectionRefused,
    ReceivedItems,
    PrintMessage,
    DeathLinkReceived,
    DataPackageReceived,
    DataStorageRetrieved,
    Error,
};

struct APClientEvent {
    APEventKind kind = APEventKind::StateChanged;
    APState state = APState::Disconnected;
    std::string message;
    APRoomInfo room_info;
    APSlotData slot_data;
    std::vector<APReceivedItem> received_items;
    int32_t received_index = 0;
    APPrintMessage print_message;
    APDeathLink death_link;
    std::string datapackage_json;
    std::string storage_key;
    std::string storage_json_value;
    std::vector<std::string> refuse_reasons;
};

inline const char* ap_state_label(APState s) {
    switch (s) {
        case APState::Disconnected:       return "Disconnected";
        case APState::Connecting:         return "Connecting";
        case APState::WaitingForRoomInfo: return "Waiting for room";
        case APState::Handshaking:        return "Handshaking";
        case APState::Connected:          return "Connected";
        case APState::Reconnecting:       return "Reconnecting";
        case APState::Error:              return "Error";
    }
    return "Unknown";
}

}  // namespace ntr::ap

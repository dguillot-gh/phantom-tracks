#pragma once

#include "ap_item_queue_safe.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace ntr::ap {

// Snapshot of Archipelago progression state that MUST live inside the game's
// save file and save states (never in a separate global sidecar file).
struct ApSaveStateBlob {
    uint64_t seed_hash = 0;  // FNV-1a 64-bit of seed_name + '\0' + slot_name
    uint32_t received_index = 0;
    std::vector<int64_t> checked_locations;
    std::vector<PendingApItem> pending_items;
    std::vector<PendingApItem> deferred_unknown_items;
};

uint64_t compute_ap_seed_hash(std::string_view seed_name,
                              std::string_view slot_name);

// Serializes ApSaveStateBlob into a versioned, little-endian, CRC32-checked byte
// blob suitable for embedding directly inside a save slot or save state.
std::vector<uint8_t> serialize_ap_save_state(const ApSaveStateBlob& state);

// Deserializes and validates magic, version, bounds, and CRC32.
// Returns false without modifying `out` if the buffer is invalid or corrupted.
bool deserialize_ap_save_state(std::span<const uint8_t> bytes, ApSaveStateBlob& out);

// Session-side state holder showing exact `export_save_state`,
// `import_save_state`, `reset_for_new_save`, and `on_server_received_items`
// semantics so loading an older save, loading a save state, or starting a new
// file never loses or duplicates items.
class ApSaveBoundProgress {
public:
    void bind_seed(std::string_view seed_name, std::string_view slot_name);

    // Export current state to be written inside the game save or save state.
    std::vector<uint8_t> export_save_state() const;

    // Import state from a loaded game save or save state.
    // If `bytes` is empty (e.g., new save file with no AP chunk), resets to 0.
    // Returns false only if `bytes` is non-empty and malformed/corrupted.
    bool import_save_state(std::span<const uint8_t> bytes,
                           const ApItemQueue::IsMappedFn& is_mapped_fn = nullptr);

    // Explicit reset when starting a brand-new save file.
    void reset_for_new_save();

    // Processes an Archipelago `ReceivedItems` packet `{index, items}`.
    // Only items at server positions >= `received_index_` are enqueued, and
    // `received_index_` advances to `index + items.size()`.
    // If the server sends a full list starting at `index == 0` after loading an
    // older save or save state, items from the save's `received_index_` onward
    // are automatically queued without duplicating already-applied items.
    size_t on_server_received_items(uint32_t packet_index,
                                    const std::vector<PendingApItem>& items);

    void mark_location_checked(int64_t location_id);
    bool is_location_checked(int64_t location_id) const;

    uint32_t received_index() const { return received_index_; }
    uint64_t seed_hash() const { return seed_hash_; }
    ApItemQueue& queue() { return queue_; }
    const ApItemQueue& queue() const { return queue_; }

private:
    uint64_t seed_hash_ = 0;
    uint32_t received_index_ = 0;
    std::unordered_set<int64_t> checked_locations_;
    ApItemQueue queue_;
};

}  // namespace ntr::ap

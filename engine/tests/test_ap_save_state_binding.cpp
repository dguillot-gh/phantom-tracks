// Unit test for Item 5:
// Verifies received_index stays bound to the save across:
//  1. Loading an older save (missing items are re-delivered, not lost),
//  2. Loading a save state (no lost or duplicated items),
//  3. Starting a new file (resets to index 0 cleanly),
//  4. Corrupted blob rejection (CRC32 mismatch).

#ifdef NDEBUG
#undef NDEBUG
#endif

#include "ap_save_binding.hpp"

#include <cassert>
#include <iostream>
#include <vector>

using namespace ntr::ap;

static std::vector<int64_t> drain_all(ApSaveBoundProgress& p) {
    std::vector<int64_t> out;
    while (p.queue().deliver_one_pending_item(
        [&](const PendingApItem& item) {
            out.push_back(item.item_id);
            return ItemDeliverResult::Delivered;
        },
        nullptr)) {
    }
    return out;
}

int main() {
    const std::vector<PendingApItem> server_history = {
        {101, 1, 1, 0, 0},
        {102, 2, 1, 0, 1},
        {103, 3, 1, 0, 2},
        {104, 4, 1, 0, 3},
        {105, 5, 1, 0, 4},
    };

    ApSaveBoundProgress session;
    session.bind_seed("seed-abc", "Link");

    // Player receives first 2 items and saves ("older_save").
    assert(session.on_server_received_items(0, {server_history[0], server_history[1]}) == 2);
    assert(drain_all(session) == (std::vector<int64_t>{101, 102}));
    assert(session.received_index() == 2);
    const auto older_save = session.export_save_state();

    // Player receives item 3, takes a save state ("mid_savestate") while item 3 is pending.
    assert(session.on_server_received_items(2, {server_history[2]}) == 1);
    const auto mid_savestate = session.export_save_state();

    // Player continues, receives items 4 & 5, delivers everything.
    assert(session.on_server_received_items(3, {server_history[3], server_history[4]}) == 2);
    assert(drain_all(session) == (std::vector<int64_t>{103, 104, 105}));
    assert(session.received_index() == 5);

    // --- Scenario 1: Load older save ---
    assert(session.import_save_state(older_save));
    assert(session.received_index() == 2);
    // Server resends full history from index 0: items 0..1 skipped, 2..4 queued.
    assert(session.on_server_received_items(0, server_history) == 3);
    assert(drain_all(session) == (std::vector<int64_t>{103, 104, 105}));
    assert(session.received_index() == 5);

    // --- Scenario 2: Load save state (had index=3 with item 103 still pending) ---
    assert(session.import_save_state(mid_savestate));
    assert(session.received_index() == 3);
    // Server resends full history: 0..2 skipped (103 already in pending queue!), 3..4 queued.
    assert(session.on_server_received_items(0, server_history) == 2);
    assert(drain_all(session) == (std::vector<int64_t>{103, 104, 105}));
    assert(session.received_index() == 5);

    // --- Scenario 3: Start a new file (empty AP blob) ---
    assert(session.import_save_state({}));
    assert(session.received_index() == 0);
    assert(session.on_server_received_items(0, server_history) == 5);
    assert(drain_all(session) == (std::vector<int64_t>{101, 102, 103, 104, 105}));

    // --- Scenario 4: Corrupted blob rejected without clobbering state ---
    auto bad_blob = older_save;
    bad_blob.back() ^= 0xFFu;
    assert(!session.import_save_state(bad_blob));
    assert(session.received_index() == 5);

    std::cout << "PASS: test_ap_save_state_binding\n";
    return 0;
}

// Unit test for Item 4:
// Verifies that an unmapped item_id:
//  1. Does not block subsequent known items,
//  2. Is logged only once per unique item_id,
//  3. Is persisted in export_save_state() and delivered when a future version
//     adds the mapping.

#ifdef NDEBUG
#undef NDEBUG
#endif

#include "ap_save_binding.hpp"

#include <cassert>
#include <iostream>
#include <string>
#include <unordered_set>
#include <vector>

using namespace ntr::ap;

int main() {
    ApSaveBoundProgress progress;
    progress.bind_seed("seed-123", "Player1");

    std::unordered_set<int64_t> known_ids = {1001, 1002};
    std::vector<int64_t> delivered;
    std::vector<std::string> logs;

    auto deliver_fn = [&](const PendingApItem& item) -> ItemDeliverResult {
        if (known_ids.count(item.item_id) == 0) {
            return ItemDeliverResult::Unmapped;
        }
        delivered.push_back(item.item_id);
        return ItemDeliverResult::Delivered;
    };
    auto log_fn = [&](const std::string& msg) {
        logs.push_back(msg);
    };

    // Enqueue: unknown(999999), unknown(999999), known(1001), unknown(888888), known(1002)
    progress.on_server_received_items(0, {
        {999999, 1, 1, 0, 0},
        {999999, 2, 1, 0, 1},
        {1001,   3, 1, 0, 2},
        {888888, 4, 1, 0, 3},
        {1002,   5, 1, 0, 4},
    });

    // First call skips both 999999s and delivers 1001 immediately.
    assert(progress.queue().deliver_one_pending_item(deliver_fn, log_fn));
    // Second call skips 888888 and delivers 1002 immediately.
    assert(progress.queue().deliver_one_pending_item(deliver_fn, log_fn));
    // Third call finds queue empty.
    assert(!progress.queue().deliver_one_pending_item(deliver_fn, log_fn));

    assert(delivered.size() == 2);
    assert(delivered[0] == 1001);
    assert(delivered[1] == 1002);

    // Log-once check: 999999 appeared twice, 888888 once => exactly 2 log entries.
    assert(logs.size() == 2);
    assert(progress.queue().deferred_unknowns().size() == 3);

    // Save state preserves deferred unknowns across versions.
    const auto saved_blob = progress.export_save_state();

    // Simulate a future version that adds mapping for 999999 (but not 888888).
    known_ids.insert(999999);
    ApSaveBoundProgress upgraded;
    assert(upgraded.import_save_state(
        saved_blob, [&](int64_t id) { return known_ids.count(id) > 0; }));

    delivered.clear();
    while (upgraded.queue().deliver_one_pending_item(deliver_fn, log_fn)) {}

    assert(delivered.size() == 2);
    assert(delivered[0] == 999999);
    assert(delivered[1] == 999999);
    assert(upgraded.queue().deferred_unknowns().size() == 1);
    assert(upgraded.queue().deferred_unknowns()[0].item_id == 888888);

    std::cout << "PASS: test_ap_unknown_item_nonblocking\n";
    return 0;
}

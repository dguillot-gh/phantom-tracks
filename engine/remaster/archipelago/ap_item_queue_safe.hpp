#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

namespace ntr::ap {

struct PendingApItem {
    int64_t item_id = 0;
    int64_t location_id = 0;
    int32_t sender_player = 0;
    int32_t flags = 0;
    uint32_t receive_index = 0;
};

enum class ItemDeliverResult {
    Delivered,
    Unmapped,
    DeferredRetryLater,  // Known item, but game state temporarily cannot accept it
};

// Manages incoming Archipelago items so an unmapped item_id NEVER blocks
// subsequent known items:
//  - Unmapped items are moved out of `pending_` into `deferred_unknown_`.
//  - Each unique unmapped item_id is logged at most once per session.
//  - `deferred_unknown_` is persisted in the save state so a later version
//    that adds the mapping can re-promote and deliver those items.
class ApItemQueue {
public:
    using LookupAndDeliverFn = std::function<ItemDeliverResult(const PendingApItem&)>;
    using IsMappedFn = std::function<bool(int64_t item_id)>;
    using LogFn = std::function<void(const std::string&)>;

    void enqueue(const PendingApItem& item);

    // Advances past any unmapped items at the front of `pending_`, putting them
    // aside in `deferred_unknown_` and logging each unique unknown item_id once,
    // until either one known item is delivered, a known item requests retry later,
    // or `pending_` is empty.
    // Returns true if a known item was delivered on this call.
    bool deliver_one_pending_item(const LookupAndDeliverFn& deliver_fn,
                                  const LogFn& log_fn);

    // Called after loading a save (e.g., on a newer version). Any previously
    // deferred unknown item whose item_id is now recognized by `is_mapped_fn`
    // is moved back into `pending_` (preserving original order).
    size_t recheck_deferred_unknowns(const IsMappedFn& is_mapped_fn);

    const std::deque<PendingApItem>& pending() const { return pending_; }
    const std::vector<PendingApItem>& deferred_unknowns() const { return deferred_unknown_; }

    void replace_queues(std::deque<PendingApItem> pending,
                        std::vector<PendingApItem> deferred_unknown);
    void clear();

private:
    std::deque<PendingApItem> pending_;
    std::vector<PendingApItem> deferred_unknown_;
    std::unordered_set<int64_t> logged_unknown_ids_;
};

}  // namespace ntr::ap

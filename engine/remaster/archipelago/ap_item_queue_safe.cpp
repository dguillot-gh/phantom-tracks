#include "ap_item_queue_safe.hpp"

#include <utility>

namespace ntr::ap {

void ApItemQueue::enqueue(const PendingApItem& item) {
    pending_.push_back(item);
}

bool ApItemQueue::deliver_one_pending_item(const LookupAndDeliverFn& deliver_fn,
                                           const LogFn& log_fn) {
    while (!pending_.empty()) {
        const PendingApItem front = pending_.front();
        const ItemDeliverResult res = deliver_fn(front);

        if (res == ItemDeliverResult::Delivered) {
            pending_.pop_front();
            return true;
        }

        if (res == ItemDeliverResult::Unmapped) {
            pending_.pop_front();
            deferred_unknown_.push_back(front);
            if (logged_unknown_ids_.insert(front.item_id).second && log_fn) {
                log_fn("Archipelago: unknown item id " +
                       std::to_string(front.item_id) +
                       " set aside for a later version");
            }
            // Do NOT stop here: continue immediately to the next pending item.
            continue;
        }

        // Known item that temporarily cannot be applied (e.g. cutscene/menu).
        // Keep it at the front and retry on the next tick.
        return false;
    }
    return false;
}

size_t ApItemQueue::recheck_deferred_unknowns(const IsMappedFn& is_mapped_fn) {
    if (!is_mapped_fn || deferred_unknown_.empty()) {
        return 0;
    }
    std::vector<PendingApItem> still_unknown;
    still_unknown.reserve(deferred_unknown_.size());
    size_t promoted = 0;

    for (const auto& item : deferred_unknown_) {
        if (is_mapped_fn(item.item_id)) {
            pending_.push_back(item);
            ++promoted;
        } else {
            still_unknown.push_back(item);
        }
    }
    deferred_unknown_ = std::move(still_unknown);
    return promoted;
}

void ApItemQueue::replace_queues(std::deque<PendingApItem> pending,
                                 std::vector<PendingApItem> deferred_unknown) {
    pending_ = std::move(pending);
    deferred_unknown_ = std::move(deferred_unknown);
}

void ApItemQueue::clear() {
    pending_.clear();
    deferred_unknown_.clear();
    logged_unknown_ids_.clear();
}

}  // namespace ntr::ap

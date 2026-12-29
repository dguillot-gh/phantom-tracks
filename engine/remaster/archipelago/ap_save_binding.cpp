#include "ap_save_binding.hpp"

#include <algorithm>
#include <cstring>

namespace ntr::ap {

namespace {

constexpr uint32_t kApSaveMagic = 0x56535041u;  // "APSV" in little-endian
constexpr uint16_t kApSaveVersion = 1u;
constexpr uint32_t kMaxEntries = 65536u;

uint32_t compute_crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

void append_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void append_u32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
    }
}

void append_u64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
    }
}

void append_item(std::vector<uint8_t>& out, const PendingApItem& item) {
    append_u64(out, static_cast<uint64_t>(item.item_id));
    append_u64(out, static_cast<uint64_t>(item.location_id));
    append_u32(out, static_cast<uint32_t>(item.sender_player));
    append_u32(out, static_cast<uint32_t>(item.flags));
    append_u32(out, item.receive_index);
}

struct Reader {
    std::span<const uint8_t> buf;
    size_t pos = 0;

    bool read_u16(uint16_t& out) {
        if (pos + 2 > buf.size()) return false;
        out = static_cast<uint16_t>(buf[pos]) |
              (static_cast<uint16_t>(buf[pos + 1]) << 8);
        pos += 2;
        return true;
    }

    bool read_u32(uint32_t& out) {
        if (pos + 4 > buf.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            out |= static_cast<uint32_t>(buf[pos + i]) << (i * 8);
        }
        pos += 4;
        return true;
    }

    bool read_u64(uint64_t& out) {
        if (pos + 8 > buf.size()) return false;
        out = 0;
        for (int i = 0; i < 8; ++i) {
            out |= static_cast<uint64_t>(buf[pos + i]) << (i * 8);
        }
        pos += 8;
        return true;
    }

    bool read_item(PendingApItem& item) {
        uint64_t id = 0, loc = 0;
        uint32_t sender = 0, flags = 0, idx = 0;
        if (!read_u64(id) || !read_u64(loc) || !read_u32(sender) ||
            !read_u32(flags) || !read_u32(idx)) {
            return false;
        }
        item.item_id = static_cast<int64_t>(id);
        item.location_id = static_cast<int64_t>(loc);
        item.sender_player = static_cast<int32_t>(sender);
        item.flags = static_cast<int32_t>(flags);
        item.receive_index = idx;
        return true;
    }
};

}  // namespace

uint64_t compute_ap_seed_hash(std::string_view seed_name,
                              std::string_view slot_name) {
    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint8_t b) {
        h ^= b;
        h *= 1099511628211ULL;
    };
    for (char c : seed_name) mix(static_cast<uint8_t>(c));
    mix(0u);
    for (char c : slot_name) mix(static_cast<uint8_t>(c));
    return h;
}

std::vector<uint8_t> serialize_ap_save_state(const ApSaveStateBlob& state) {
    std::vector<uint8_t> out;
    out.reserve(64 + state.checked_locations.size() * 8 +
                (state.pending_items.size() + state.deferred_unknown_items.size()) * 28);

    append_u32(out, kApSaveMagic);
    append_u16(out, kApSaveVersion);
    append_u16(out, 0u);  // flags
    append_u64(out, state.seed_hash);
    append_u32(out, state.received_index);

    append_u32(out, static_cast<uint32_t>(state.checked_locations.size()));
    for (int64_t loc : state.checked_locations) {
        append_u64(out, static_cast<uint64_t>(loc));
    }

    append_u32(out, static_cast<uint32_t>(state.pending_items.size()));
    for (const auto& item : state.pending_items) {
        append_item(out, item);
    }

    append_u32(out, static_cast<uint32_t>(state.deferred_unknown_items.size()));
    for (const auto& item : state.deferred_unknown_items) {
        append_item(out, item);
    }

    const uint32_t crc = compute_crc32(out.data(), out.size());
    append_u32(out, crc);
    return out;
}

bool deserialize_ap_save_state(std::span<const uint8_t> bytes, ApSaveStateBlob& out) {
    // Minimum size: magic(4)+ver(2)+flags(2)+seed(8)+idx(4)+3*count(12)+crc(4) = 36 bytes
    if (bytes.size() < 36) {
        return false;
    }

    const size_t payload_len = bytes.size() - 4;
    Reader crc_reader{bytes.subspan(payload_len, 4), 0};
    uint32_t stored_crc = 0;
    if (!crc_reader.read_u32(stored_crc)) return false;
    if (stored_crc != compute_crc32(bytes.data(), payload_len)) {
        return false;
    }

    Reader r{bytes.subspan(0, payload_len), 0};
    uint32_t magic = 0;
    uint16_t version = 0;
    uint16_t flags = 0;
    if (!r.read_u32(magic) || magic != kApSaveMagic) return false;
    if (!r.read_u16(version) || version != kApSaveVersion) return false;
    if (!r.read_u16(flags)) return false;

    ApSaveStateBlob parsed{};
    if (!r.read_u64(parsed.seed_hash)) return false;
    if (!r.read_u32(parsed.received_index)) return false;

    uint32_t loc_count = 0;
    if (!r.read_u32(loc_count) || loc_count > kMaxEntries) return false;
    parsed.checked_locations.reserve(loc_count);
    for (uint32_t i = 0; i < loc_count; ++i) {
        uint64_t loc = 0;
        if (!r.read_u64(loc)) return false;
        parsed.checked_locations.push_back(static_cast<int64_t>(loc));
    }

    uint32_t pending_count = 0;
    if (!r.read_u32(pending_count) || pending_count > kMaxEntries) return false;
    parsed.pending_items.reserve(pending_count);
    for (uint32_t i = 0; i < pending_count; ++i) {
        PendingApItem item{};
        if (!r.read_item(item)) return false;
        parsed.pending_items.push_back(item);
    }

    uint32_t unknown_count = 0;
    if (!r.read_u32(unknown_count) || unknown_count > kMaxEntries) return false;
    parsed.deferred_unknown_items.reserve(unknown_count);
    for (uint32_t i = 0; i < unknown_count; ++i) {
        PendingApItem item{};
        if (!r.read_item(item)) return false;
        parsed.deferred_unknown_items.push_back(item);
    }

    if (r.pos != payload_len) {
        return false;
    }

    out = std::move(parsed);
    return true;
}

void ApSaveBoundProgress::bind_seed(std::string_view seed_name,
                                    std::string_view slot_name) {
    seed_hash_ = compute_ap_seed_hash(seed_name, slot_name);
}

std::vector<uint8_t> ApSaveBoundProgress::export_save_state() const {
    ApSaveStateBlob s{};
    s.seed_hash = seed_hash_;
    s.received_index = received_index_;
    s.checked_locations.assign(checked_locations_.begin(), checked_locations_.end());
    std::sort(s.checked_locations.begin(), s.checked_locations.end());
    s.pending_items.assign(queue_.pending().begin(), queue_.pending().end());
    s.deferred_unknown_items = queue_.deferred_unknowns();
    return serialize_ap_save_state(s);
}

bool ApSaveBoundProgress::import_save_state(
    std::span<const uint8_t> bytes,
    const ApItemQueue::IsMappedFn& is_mapped_fn) {
    if (bytes.empty()) {
        reset_for_new_save();
        return true;
    }

    ApSaveStateBlob s{};
    if (!deserialize_ap_save_state(bytes, s)) {
        return false;
    }

    seed_hash_ = s.seed_hash;
    received_index_ = s.received_index;
    checked_locations_.clear();
    for (int64_t loc : s.checked_locations) {
        checked_locations_.insert(loc);
    }

    std::deque<PendingApItem> pending(s.pending_items.begin(), s.pending_items.end());
    queue_.replace_queues(std::move(pending), std::move(s.deferred_unknown_items));
    if (is_mapped_fn) {
        queue_.recheck_deferred_unknowns(is_mapped_fn);
    }
    return true;
}

void ApSaveBoundProgress::reset_for_new_save() {
    received_index_ = 0;
    checked_locations_.clear();
    queue_.clear();
}

size_t ApSaveBoundProgress::on_server_received_items(
    uint32_t packet_index,
    const std::vector<PendingApItem>& items) {
    size_t added = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        const uint32_t global_idx = packet_index + static_cast<uint32_t>(i);
        if (global_idx < received_index_) {
            continue;  // Already applied to this save!
        }
        PendingApItem entry = items[i];
        entry.receive_index = global_idx;
        queue_.enqueue(entry);
        received_index_ = global_idx + 1;
        ++added;
    }
    return added;
}

void ApSaveBoundProgress::mark_location_checked(int64_t location_id) {
    checked_locations_.insert(location_id);
}

bool ApSaveBoundProgress::is_location_checked(int64_t location_id) const {
    return checked_locations_.find(location_id) != checked_locations_.end();
}

}  // namespace ntr::ap

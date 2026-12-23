// Texture packs (ntr/texture_pack.hpp).
#include "ntr/texture_pack.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace ntr {
namespace {

constexpr uint32_t kMaxRead = 8192;       // a side longer than this is not read
constexpr size_t kMaxDumpsWaiting = 256;  // written in the background: past this many, a texture waits for its next use

uint64_t mix(uint64_t h) {
    h ^= h >> 33, h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33, h *= 0xC4CEB9FE1A85EC53ull;
    return h ^ (h >> 33);
}

std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

}  // namespace

// Part of the packs' files: must never change.
uint64_t texture_id(const uint8_t* px, uint32_t width, uint32_t height) {
    uint64_t h = 0x9E3779B97F4A7C15ull ^ (uint64_t(width) << 32 | height);
    for (size_t i = 0, n = size_t(width) * height; i < n; i++, px += 4) {
        // (what a clear texel's colour is does not show, and varies with the palette)
        const uint64_t t = px[3] ? uint64_t(px[0]) | uint64_t(px[1]) << 8 | uint64_t(px[2]) << 16 | uint64_t(px[3]) << 24 : 0;
        h = (h ^ t) * 0x9FB21C651E98DF25ull;
        h ^= h >> 29;
    }
    h = mix(h);
    return h ? h : 1;
}

std::string texture_file_name(uint64_t id, uint32_t width, uint32_t height) {
    char name[64];
    std::snprintf(name, sizeof name, "%ux%u_%016llx.png", unsigned(width), unsigned(height), static_cast<unsigned long long>(id));
    return name;
}

uint64_t texture_id_of(const std::string& file) {
    std::string name = file.substr(file.find_last_of("/\\") + 1);
    if (name.size() < 20 || lower(name.substr(name.size() - 4)) != ".png" || name.rfind("._", 0) == 0) return 0;  // (._: macOS's own)
    const std::string stem = name.substr(0, name.size() - 4);
    if (stem.size() > 16 && stem[stem.size() - 17] != '_') return 0;
    uint64_t id = 0;
    for (char c : stem.substr(stem.size() - 16)) {
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return 0;
        id = id << 4 | uint64_t(d);
    }
    return id;
}

TextureAlpha texture_alpha(const uint8_t* px, uint32_t width, uint32_t height) {
    bool clear = false;
    for (size_t i = 0, n = size_t(width) * height; i < n; i++) {
        const uint8_t a = px[i * 4 + 3];
        if (a != 0 && a != 31) return TextureAlpha::Soft;
        clear |= a == 0;
    }
    return clear ? TextureAlpha::CutOut : TextureAlpha::Solid;
}

TexturePicture make_texture_picture(std::vector<uint8_t> px, uint32_t w, uint32_t h, TextureAlpha alpha, uint32_t max_side) {
    TexturePicture out;
    if (!w || !h || px.size() != size_t(w) * h * 4) return out;
    if (alpha == TextureAlpha::Solid)
        for (size_t i = 3; i < px.size(); i += 4) px[i] = 255;
    const auto halve = [&] {
        const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
        std::vector<uint8_t> half(size_t(nw) * nh * 4);
        for (uint32_t y = 0; y < nh; y++)
            for (uint32_t x = 0; x < nw; x++) {
                // (an odd side: the last one takes three)
                const uint32_t x0 = w > 1 ? x * 2 : 0, x1 = w > 1 ? (x + 1 == nw ? w : x0 + 2) : 1;
                const uint32_t y0 = h > 1 ? y * 2 : 0, y1 = h > 1 ? (y + 1 == nh ? h : y0 + 2) : 1;
                uint32_t sum[3] = {}, plain[3] = {}, a = 0, n = 0;
                for (uint32_t v = y0; v < y1; v++)
                    for (uint32_t u = x0; u < x1; u++, n++) {
                        const uint8_t* p = &px[(size_t(v) * w + u) * 4];
                        for (int c = 0; c < 3; c++) sum[c] += uint32_t(p[c]) * p[3], plain[c] += p[c];
                        a += p[3];
                    }
                uint8_t* q = &half[(size_t(y) * nw + x) * 4];
                for (int c = 0; c < 3; c++) q[c] = uint8_t(a ? (sum[c] + a / 2) / a : plain[c] / n);
                q[3] = uint8_t((a + n / 2) / n);
            }
        px = std::move(half), w = nw, h = nh;
    };
    max_side = std::max(max_side, 1u);
    while (std::max(w, h) > max_side) halve();
    out.width = w, out.height = h;
    for (;;) {
        std::vector<uint8_t> level(px.size());
        for (size_t i = 0; i < px.size(); i += 4) {
            for (int c = 0; c < 3; c++) level[i + c] = uint8_t((px[i + c] * 63u + 127u) / 255u);
            level[i + 3] = alpha == TextureAlpha::CutOut ? (px[i + 3] >= 128 ? 31 : 0) : uint8_t((px[i + 3] * 31u + 127u) / 255u);
        }
        out.levels.push_back(std::move(level));
        if (w == 1 && h == 1) return out;
        halve();
    }
}

TexturePack::TexturePack(TexturePackOptions options) : o_(std::move(options)) {
    rescan();
    thread_ = std::thread([this] { work(); });
}

TexturePack::~TexturePack() {
    {
        std::lock_guard<std::mutex> lock(job_mutex_);
        closing_ = true;
    }
    job_cv_.notify_one();
    thread_.join();
}

size_t TexturePack::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return files_.size();
}

size_t TexturePack::rescan() {
    std::vector<fs::path> found;
    if (!o_.replace.empty()) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(o_.replace, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code file_ec;
            if (it->is_regular_file(file_ec)) found.push_back(it->path());
        }
    }
    std::sort(found.begin(), found.end());  // (two files for one texture: the first by name, on every system)
    std::unordered_map<uint64_t, TextureFile> files;
    for (const fs::path& p : found)
        if (const uint64_t id = texture_id_of(utf8(p.filename()))) files.emplace(id, TextureFile{p, {}, 0});
    for (const fs::path& p : found) {
        if (!o_.list_zip || lower(utf8(p.extension())) != ".zip") continue;
        std::vector<TextureFile> in;
        o_.list_zip(p, in);
        for (TextureFile& f : in)
            if (const uint64_t id = texture_id_of(f.entry)) files.emplace(id, std::move(f));
    }
    std::lock_guard<std::mutex> lock(mutex_);
    files_ = std::move(files);
    kept_.clear(), came_.clear();
    bytes_ = 0, scan_++;
    return files_.size();
}

const TexturePicture* TexturePack::get(const uint8_t* px, uint32_t width, uint32_t height, bool changing, uint64_t& waiting) {
    waiting = 0;
    const uint64_t id = texture_id(px, width, height);
    if (!changing && !o_.dump.empty()) write_out(id, px, width, height);

    std::unique_lock<std::mutex> lock(mutex_);
    const auto file = files_.find(id);
    if (file == files_.end()) return nullptr;
    if (const auto it = kept_.find(id); it != kept_.end()) {
        it->second.used = ++clock_;
        if (!it->second.picture) {
            waiting = id;
            return nullptr;
        }
        it->second.taken = true;
        make_room(id);
        current_ = it->second.picture;
        return current_.get();
    }
    kept_[id].used = ++clock_;
    waiting = id;
    job([this, id, from = file->second, scan = scan_, alpha = texture_alpha(px, width, height)] {
        std::vector<uint8_t> rgba;
        uint32_t w = 0, h = 0;
        auto picture = std::make_shared<TexturePicture>();
        if (o_.load && o_.load(from, rgba, w, h) && w <= kMaxRead && h <= kMaxRead)
            *picture = make_texture_picture(std::move(rgba), w, h, alpha, o_.max_side);
        std::lock_guard<std::mutex> lock(mutex_);
        if (scan != scan_) return;
        if (picture->levels.empty()) {  // (the game's own is kept)
            std::fprintf(stderr, "textures: cannot read %s%s%s\n", utf8(from.file).c_str(), from.entry.empty() ? "" : ": ", from.entry.c_str());
            files_.erase(id), kept_.erase(id);
            return;
        }
        Kept& k = kept_[id];
        for (const auto& level : picture->levels) k.bytes += level.size();
        bytes_ += k.bytes;
        k.picture = std::move(picture);
        came_.push_back(id);
    });
    return nullptr;
}

// (mutex_ held)
void TexturePack::make_room(uint64_t keep) {
    while (bytes_ > o_.memory) {
        auto oldest = kept_.end();
        for (auto it = kept_.begin(); it != kept_.end(); ++it)
            if (it->second.taken && it->first != keep && (oldest == kept_.end() || it->second.used < oldest->second.used)) oldest = it;
        if (oldest == kept_.end()) return;
        bytes_ -= oldest->second.bytes;
        kept_.erase(oldest);
    }
}

bool TexturePack::poll() {
    fresh_.clear();
    std::lock_guard<std::mutex> lock(mutex_);
    fresh_.insert(came_.begin(), came_.end());
    came_.clear();
    return !fresh_.empty();
}

void TexturePack::write_out(uint64_t id, const uint8_t* px, uint32_t width, uint32_t height) {
    if (dumped_.count(id)) return;
    {
        std::lock_guard<std::mutex> lock(job_mutex_);
        if (jobs_.size() >= kMaxDumpsWaiting) return;
    }
    dumped_.insert(id);
    std::vector<uint8_t> rgba(px, px + size_t(width) * height * 4);
    job([this, rgba = std::move(rgba), width, height, name = texture_file_name(id, width, height)]() mutable {
        const fs::path to = o_.dump / name;
        std::error_code ec;
        if (!o_.save || fs::exists(to, ec)) return;
        for (size_t i = 0; i < rgba.size(); i += 4) {
            for (int c = 0; c < 3; c++) rgba[i + c] = uint8_t((rgba[i + c] * 255u + 31u) / 63u);
            rgba[i + 3] = uint8_t((rgba[i + 3] * 255u + 15u) / 31u);
        }
        fs::create_directories(o_.dump, ec);
        fs::path part = to;
        part += ".part";  // (closed half way, there is no broken PNG that looks done)
        if (o_.save(part, rgba, width, height)) fs::rename(part, to, ec);
        else fs::remove(part, ec);
    });
}

void TexturePack::job(std::function<void()> f) {
    {
        std::lock_guard<std::mutex> lock(job_mutex_);
        jobs_.push_back(std::move(f));
    }
    job_cv_.notify_one();
}

void TexturePack::work() {
    std::unique_lock<std::mutex> lock(job_mutex_);
    for (;;) {
        job_cv_.wait(lock, [this] { return closing_ || !jobs_.empty(); });
        if (closing_) return;
        std::function<void()> f = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        f();
        f = nullptr;
        lock.lock();
    }
}

}  // namespace ntr

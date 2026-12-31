// SPDX-License-Identifier: GPL-3.0-or-later
#include "music_player.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace pt::remaster::audio {
namespace {
constexpr float kStopSeconds = 0.05f;  // a stopped song fades out this fast instead of clicking
constexpr uint32_t kMostLeaving = 16;

// The volume of the tracks a file stands for: the loudest one's. False: all of them are over.
bool loudest(const DriverPlayer& p, uint32_t tracks, float& out) {
    out = -1000;
    for (uint32_t t = 0; t < p.tracks.size(); t++)
        if ((tracks & p.live) >> t & 1) out = std::max(out, p.tracks[t]);
    return (tracks & p.live) != 0;
}

float gainOf(float decibels) { return decibels <= -72.0f ? 0.0f : std::pow(10.0f, decibels / 20.0f); }
}  // namespace

MusicPlayer::~MusicPlayer() { stopThread(); }

void MusicPlayer::stopThread() {
    {
        std::lock_guard<std::mutex> g(lock_);
        quit_ = true;
        streams_.clear();
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    quit_ = poked_ = false;
}

void MusicPlayer::setPack(std::shared_ptr<const MusicPack> pack) {
    for (Voice& v : voices_) drop(v);
    leaving_.clear();
    restored_.clear(), restoring_ = false;
    if (!pack || pack->songs.empty()) stopThread();
    pack_ = std::move(pack);
}

bool MusicPlayer::playing() const {
    if (!leaving_.empty()) return true;
    for (const Voice& v : voices_)
        if (v.stream) return true;
    return false;
}

void MusicPlayer::start(Voice& v, uint64_t hash, std::shared_ptr<const PackSong> song, uint64_t microseconds) {
    v = {};
    v.hash = hash;
    v.at = int64_t(double(microseconds) * song->rate / 1e6);
    v.stream = std::make_shared<Stream>();
    v.stream->song = std::move(song);
    v.stream->at = v.at;
    const int64_t head = int64_t(v.stream->song->head.size() / 2);
    v.stream->from = v.stream->to = v.at < head ? head : v.at;
    v.stream->ring.resize(size_t(kRing) * 2);
    {
        std::lock_guard<std::mutex> g(lock_);
        streams_.push_back(v.stream);
        poked_ = true;
        if (!thread_.joinable()) thread_ = std::thread([this] { work(); });
    }
    wake_.notify_all();
}

void MusicPlayer::drop(Voice& v) {
    if (v.stream) {
        std::lock_guard<std::mutex> g(v.stream->lock);
        v.stream->closed = true;
    }
    v = {};
}

void MusicPlayer::update(const std::array<DriverPlayer, kPlayers>& players) {
    if (!pack_) return;
    if (restoring_) {  // another moment of the game: nothing of this one goes on
        for (Voice& v : voices_) drop(v);
        for (Voice& v : leaving_) drop(v);
        leaving_.clear();
    }
    for (uint32_t n = 0; n < voices_.size(); n++) {
        const uint32_t i = n / kSongFiles, layer = n % kSongFiles;
        const DriverPlayer& p = players[i];
        Voice& v = voices_[n];
        const auto found = p.song ? pack_->songs.find(p.song) : pack_->songs.end();
        if (v.stream && (found == pack_->songs.end() || p.song != v.hash)) {
            v.stopping = true, v.paused = false;
            v.target = std::max(v.target, v.gain);  // (the stop fade goes down from here, also amid a fade to nothing)
            v.tail = p.ended && !p.song && v.at < v.stream->song->loopEnd;  // (its last notes may ring on)
            if (leaving_.size() >= kMostLeaving) drop(leaving_.front()), leaving_.erase(leaving_.begin());
            leaving_.push_back(std::exchange(v, {}));
        }
        if (found == pack_->songs.end() || layer > found->second->layers.size()) continue;
        const std::shared_ptr<const PackSong>& song = layer ? found->second->layers[layer - 1] : found->second;
        float own;
        const bool live = loudest(p, song->tracks, own);
        // (its tracks are over: what they left rings on as loud as it was)
        const float gain = live || !v.stream ? gainOf(p.decibels + (live ? own : 0) + (p.wide ? song->wider : 0)) * song->gain : v.target;
        if (!v.stream) {
            uint64_t from = p.microseconds;
            for (const Place& r : restored_)
                if (r.player == i && r.song == p.song) from = r.microseconds;
            start(v, p.song, song, from);
            v.gain = gain;
        }
        v.target = gain, v.paused = p.paused;
    }
    restored_.clear(), restoring_ = false;
}

void MusicPlayer::render(float* out, uint32_t frames, uint32_t channels, uint32_t rate, float volume) {
    bool read = false;
    for (Voice& v : voices_)
        if (v.stream && !v.paused) mix(v, out, frames, channels, rate, volume), read = true;
    for (size_t i = 0; i < leaving_.size();) {
        read = true;
        if (mix(leaving_[i], out, frames, channels, rate, volume)) i++;
        else drop(leaving_[i]), leaving_.erase(leaving_.begin() + std::ptrdiff_t(i));
    }
    if (!read) return;
    {
        std::lock_guard<std::mutex> g(lock_);
        poked_ = true;
    }
    wake_.notify_one();
}

// False: a stopped song has gone quiet.
bool MusicPlayer::mix(Voice& v, float* out, uint32_t frames, uint32_t channels, uint32_t rate, float volume) {
    const PackSong& song = *v.stream->song;
    const double step = double(song.rate) / rate;
    const int64_t first = v.at - 1, count = int64_t(v.fraction + step * frames) + 4;

    // The samples this takes, one before and two after for the curve between them.
    piece_.assign(size_t(count) * 2, 0);
    {
        const int64_t head = int64_t(song.head.size() / 2);
        std::lock_guard<std::mutex> g(v.stream->lock);
        const Stream& s = *v.stream;
        for (int64_t i = 0; i < count; i++) {
            const int64_t at = first + i;
            if (at < 0) continue;
            const int16_t* from = nullptr;
            const int64_t place = song.place(at);
            if (place < 0) continue;
            if (place < head) from = &song.head[size_t(place) * 2];
            else if (at >= s.from && at < s.to) from = &s.ring[size_t(at & (kRing - 1)) * 2];
            else { missed++; continue; }
            piece_[size_t(i) * 2] = from[0], piece_[size_t(i) * 2 + 1] = from[1];
        }
    }

    const bool fades = v.stopping && !v.tail;
    const float goal = fades ? 0.0f : v.target;
    const float slope = fades ? -v.target / (kStopSeconds * float(rate)) : (goal - v.gain) / float(frames);
    float gain = v.gain;
    for (uint32_t i = 0; i < frames; i++) {
        const double x = v.fraction + step * i;
        const int64_t whole = int64_t(x);
        const float t = float(x - double(whole));
        const int16_t* p = &piece_[size_t(whole) * 2];
        gain = fades ? std::max(0.0f, gain + slope) : gain + slope;
        const float g = gain * volume / 32768.0f;
        for (uint32_t side = 0; side < 2; side++) {
            const float a = p[side], b = p[side + 2], c = p[side + 4], d = p[side + 6];
            const float y = t == 0 ? b
                                   : b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
            out[i * channels + side] += y * g;
        }
    }
    v.gain = fades ? gain : goal;
    const double end = v.fraction + step * frames;
    v.at += int64_t(end), v.fraction = end - double(int64_t(end));
    {
        std::lock_guard<std::mutex> g(v.stream->lock);
        v.stream->at = v.at - 1;
    }
    if (!v.stopping) return true;
    return v.tail ? v.at < song.loopEnd : v.gain > 0;
}

std::vector<MusicPlayer::Place> MusicPlayer::places() const {
    std::vector<Place> out;
    for (uint32_t i = 0; i < kPlayers; i++)
        if (const Voice& v = voices_[i * kSongFiles]; v.stream)  // (its other files are at the same place)
            out.push_back({i, v.hash, uint64_t(double(v.at) * 1e6 / v.stream->song->rate)});
    return out;
}

void MusicPlayer::restore(std::vector<Place> places) { restored_ = std::move(places), restoring_ = true; }

// One piece more in the ring; false: it is full, or the stream is over.
bool MusicPlayer::fill(Stream& s) {
    if (s.failed) return false;
    int64_t to;
    {
        std::lock_guard<std::mutex> g(s.lock);
        if (s.closed) return false;
        if (s.at > s.to) s.from = s.to = s.at;  // (it fell behind)
        to = s.to;
        if (to + kPiece > std::max<int64_t>(s.at, 0) + kRing) return false;
    }
    if (!s.opened) {
        std::string error;
        s.opened = true;
        if (!s.wav.open(s.song->file, error) || s.wav.frames < s.song->loopEnd) s.failed = true;
        if (s.failed) return false;
    }
    int16_t piece[kPiece * 2];
    for (int64_t done = 0; done < kPiece;) {  // (in as many parts as loops end in it)
        const int64_t place = s.song->place(to + done);
        const int64_t run = place < 0 ? kPiece - done : std::min(kPiece - done, s.song->loopEnd - place);
        if (place < 0) std::fill(piece + done * 2, piece + (done + run) * 2, int16_t(0));
        else s.wav.read(place, piece + done * 2, size_t(run));
        done += run;
    }
    std::lock_guard<std::mutex> g(s.lock);
    for (int64_t i = 0; i < kPiece; i++) {
        const size_t slot = size_t((to + i) & (kRing - 1)) * 2;
        s.ring[slot] = piece[i * 2], s.ring[slot + 1] = piece[i * 2 + 1];
    }
    s.to = to + kPiece;
    s.from = std::max(s.from, s.to - kRing);
    return true;
}

void MusicPlayer::work() {
    std::vector<std::shared_ptr<Stream>> now;
    for (;;) {
        now.clear();  // (a file is closed here, not on the game's thread)
        {
            std::unique_lock<std::mutex> g(lock_);
            wake_.wait(g, [this] { return quit_ || poked_; });
            if (quit_) return;
            poked_ = false;
            std::erase_if(streams_, [](const std::shared_ptr<Stream>& s) {
                std::lock_guard<std::mutex> one(s->lock);
                return s->closed;
            });
            now = streams_;
        }
        for (bool more = true; more;) {  // (by turns: a new song's first pieces do not wait for another's last)
            more = false;
            for (const auto& s : now) more |= fill(*s);
        }
    }
}

}  // namespace pt::remaster::audio

// Phantom Hourglass's side of the shared developer menu (dev_menu.hpp): where Link is and the armed warp, both from
// ph_warp.hpp (unchanged: its FindExit hook in ph_temple.cpp rewrites the next exit Link takes).
#include <cstdio>
#include <cstring>
#include <vector>

#include "dev_menu.hpp"
#include "game.hpp"
#include "ntr/recomp.h"
#include "ph_warp.hpp"

namespace ph {
namespace {

namespace pw = ph::warp;

class DevAdapter final : public ntr::dev::Adapter {
public:
    DevAdapter() {
        for (int c = 0; c < pw::kCourseCount; c++) warps_.push_back({c, pw::course_name(c), pw::course_label(c)});
    }

    void frame(const std::function<uint32_t(uint32_t)>& peek32) override { pw::frame(peek32); }
    ntr::dev::Where where() const override { return {pw::current_course(), pw::current_map()}; }
    void overlay_lines(std::vector<std::string>& out) const override {
        out.push_back(pw::where_text());  // (the game's course and map)
        if (std::string armed = pw::armed_text(); !armed.empty()) out.push_back(std::move(armed));
    }

    // The 71 courses (zeldaret/ph docs/courses.md): index = course id.
    std::span<const ntr::dev::WarpEntry> warps() const override { return warps_; }
    int find_warp(const std::string& text) const override { return pw::parse_course(text); }
    bool warp(int index, int room, int entrance, ntr::dev::WarpMode mode, std::string& why_not) override {
        if (index < 0 || index >= int(warps_.size())) {
            why_not = "no such course";
            return false;
        }
        if (mode == ntr::dev::WarpMode::Now) {
            if (pw::current_course() < 0) {
                why_not = "not in a course yet";
                return false;
            }
            pw::go(warps_[size_t(index)].scene, room, entrance);
            return true;
        }
        pw::arm(warps_[size_t(index)].scene, room, entrance);  // (armed: the next exit Link takes)
        return true;
    }
    void cancel_warp() override { pw::disarm(); }
    bool warp_armed() const override { return pw::armed(); }
    bool can_warp_now() const override { return true; }

private:
    std::vector<ntr::dev::WarpEntry> warps_;
};

}  // namespace
}  // namespace ph

namespace ph::warp {

// Immediate warp (func_ov005_02100ae0, US 0x02100A60, EU 0x02100AE0): called from ph_camera_planes once per frame
// while a go() is queued. Keeps the request pending while the overlay is unloaded or the game returns 0 (busy).
bool go_now(NtrCpu* c, uint32_t handler) {
    if (!handler) return false;
    const int course = current_course();
    if (course < 0 || course >= kCourseCount) return false;
    int dest_course = 0, dest_map = 0, dest_entrance = 0;
    if (!peek_go(dest_course, dest_map, dest_entrance)) return false;

    const uint32_t obj = ntr_rd32(c, 0x027E0D38u);
    // The handler lives in an overlay that is not in memory while a room loads. Calling it then crashes the game.
    const bool there = ntr_rd32(c, handler) == 0xE92D4070u && ntr_rd32(c, handler + 4u) == 0xE1A06000u;
    if (obj < 0x02000000u || obj >= 0x02400000u || !there) return false;

    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    const uint32_t sp = (saved[13] - 0x100u) & ~7u, e = sp + 0x40u;  // Exit record, 0x18 bytes, on guest stack
    for (uint32_t i = 0; i < 0x18u; i += 4) ntr_wr32(c, e + i, 0);
    ntr_wr32(c, e + 0x0Cu, uint32_t(-2));
    ntr_wr32(c, e, uint32_t(dest_course));
    ntr_wr8(c, e + 0x12u, uint8_t(dest_map));
    ntr_wr8(c, e + 0x13u, uint8_t(dest_entrance));
    c->r[13] = sp;
    c->r[0] = obj;
    c->r[1] = e;
    c->r[2] = 1;
    ntr_call(c, handler);
    const bool accepted = c->r[0] != 0;  // false: game is busy, try again next frame
    std::memcpy(c->r, saved, sizeof saved);
    if (accepted) {
        complete_go();
        std::fprintf(stderr, "warp: go accepted -> course %d %s map %d entrance %d\n", dest_course,
                     course_name(dest_course), dest_map, dest_entrance);
    }
    return accepted;
}

}  // namespace ph::warp

namespace ntr::game {

ntr::dev::Adapter* dev_tools() {
    static ph::DevAdapter adapter;
    return &adapter;
}

}  // namespace ntr::game

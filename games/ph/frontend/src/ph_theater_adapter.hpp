// Concrete Phantom Hourglass IGameStateAdapter wiring SandboxSession / Theater Mode
// onto ph::warp and frontend dialogue/cutscene probes.
#pragma once

#include <cstdint>
#include <functional>
#include <map>

#include "GameStateAdapter.h"
#include "ph_warp.hpp"

namespace ph {

class PhTheaterAdapter final : public ntr::remaster::hooks::IGameStateAdapter {
public:
    using DialogueReader = std::function<ntr::remaster::hooks::DialogueSnapshot()>;
    using CutsceneReader = std::function<ntr::remaster::hooks::CutsceneProbe()>;
    using AdvanceFn = std::function<bool()>;
    using ChoiceFn = std::function<bool(int32_t)>;

    PhTheaterAdapter(DialogueReader dialogue_reader = nullptr,
                     CutsceneReader cutscene_reader = nullptr,
                     AdvanceFn advance_fn = nullptr,
                     ChoiceFn choice_fn = nullptr)
        : dialogue_reader_(std::move(dialogue_reader)),
          cutscene_reader_(std::move(cutscene_reader)),
          advance_fn_(std::move(advance_fn)),
          choice_fn_(std::move(choice_fn)) {}

    ntr::remaster::hooks::GameId game_id() const override {
        return ntr::remaster::hooks::GameId::PhantomHourglass;
    }

    bool RequestSceneWarp(const ntr::remaster::hooks::WarpRequest& request) override {
        if (!ph::warp::course_name(request.course_id)) return false;
        ph::warp::arm(request.course_id, request.map_id, request.entrance_id);
        return ph::warp::armed();
    }

    bool SetFlag(uint32_t flag_id, bool value) override {
        sandbox_flags_[flag_id] = value;
        return true;
    }

    bool ReadFlag(uint32_t flag_id) const override {
        const auto it = sandbox_flags_.find(flag_id);
        return it != sandbox_flags_.end() ? it->second : false;
    }

    bool SetInventory(const ntr::remaster::hooks::InventoryPatch& patch) override {
        sandbox_inventory_[patch.item_id] = patch;
        return true;
    }

    ntr::remaster::hooks::DialogueSnapshot ReadDialogue() const override {
        if (dialogue_reader_) return dialogue_reader_();
        return {};
    }

    bool SelectDialogueChoice(int32_t choice_index) override {
        if (choice_fn_) return choice_fn_(choice_index);
        return false;
    }

    bool AdvanceDialogue() override {
        if (advance_fn_) return advance_fn_();
        return false;
    }

    ntr::remaster::hooks::CutsceneProbe ProbeCutscene() const override {
        if (cutscene_reader_) return cutscene_reader_();
        ntr::remaster::hooks::CutsceneProbe probe{};
        probe.course_id = ph::warp::current_course();
        probe.map_id = ph::warp::current_map();
        return probe;
    }

private:
    DialogueReader dialogue_reader_;
    CutsceneReader cutscene_reader_;
    AdvanceFn advance_fn_;
    ChoiceFn choice_fn_;
    std::map<uint32_t, bool> sandbox_flags_;
    std::map<uint32_t, ntr::remaster::hooks::InventoryPatch> sandbox_inventory_;
};

}  // namespace ph

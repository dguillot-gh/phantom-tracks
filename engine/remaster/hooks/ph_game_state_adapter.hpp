// Phantom Hourglass (AZEE / AZEP) implementation of IGameStateAdapter.
// Uses verified DTCM singleton pointers from zeldaret/ph (USA AZEE & Europe AZEP).
#pragma once

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "game_state_adapter.hpp"

namespace ntr::remaster::hooks {

class PHGameStateAdapter final : public IGameStateAdapter {
public:
    explicit PHGameStateAdapter(IGameMemoryBridge& bridge);

    GameId game_id() const override { return GameId::PhantomHourglass; }
    bool is_supported_rom() const override;

    SceneInfo GetCurrentScene() const override;
    bool GetFlag(FlagId flag) const override;
    bool SetFlag(FlagId flag, bool value) override;
    InventorySnapshot GetInventory() const override;
    bool GrantItem(ItemId item, int qty = 1) override;
    bool RevokeItem(ItemId item) override;
    bool RequestSceneWarp(const WarpRequest& req) override;

    uint32_t RegisterCheckIntercept(CheckCallback cb) override;
    void UnregisterCheckIntercept(uint32_t token) override;
    void SetNativeWarpHandler(NativeWarpHandler handler) override { warp_handler_ = std::move(handler); }

    void Tick() override;

private:
    uint32_t read_ptr(uint32_t dtcm_addr) const;
    bool item_bit_for(ItemId item, uint16_t& bank_out, uint16_t& bit_out) const;
    void dispatch_check(CheckEvent& ev);

    IGameMemoryBridge& bridge_;
    NativeWarpHandler warp_handler_;

    uint32_t next_token_ = 1;
    std::vector<std::pair<uint32_t, CheckCallback>> interceptors_;

    // Snapshot of item & salvage flags for edge-triggered check interception.
    bool baseline_valid_ = false;
    std::array<uint32_t, 4> prev_item_flags_{};
    uint32_t prev_salvage_flags_ = 0;
};

}  // namespace ntr::remaster::hooks

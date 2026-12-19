#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <string_view>

// A local layer of the existing 48 kHz mono mixer. The owning GameAudioOutput
// applies its own master gain once and clamps only after all layers are mixed.
class TownSupplySound {
public:
    enum class Zone { Street, HallEntryOpen, Hall, HallStockOpen, StockOpen, StockClosed };

    TownSupplySound();
    ~TownSupplySound();
    bool load(const std::filesystem::path &root) noexcept;
    void clear() noexcept;
    void setZone(Zone zone, float rain01, float windowDistance = 0.F) noexcept;
    // 0..5 = actual search target, 6 = working lock, -1 = cancelled or idle.
    void setAction(int target) noexcept;
    void setPaused(bool paused,bool inventoryOnly=false) noexcept;
    void stopWindow() noexcept;
    // Use the source action/receipt serial, not a render frame counter.
    bool play(std::string_view event, std::uint64_t serial) noexcept;

private:
    friend class GameAudioOutput;
    friend struct TownSupplySoundTestAccess;
    struct State;
    std::unique_ptr<State> state_;
    std::mutex mutex_;
    void mix(std::span<float> output, float masterGain) noexcept;
};

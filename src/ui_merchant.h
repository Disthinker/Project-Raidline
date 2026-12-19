#pragma once

#include "ui_merchant_projection.h"
#include "vec2.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>

// Caller refreshes the projection when the profile, revision or language changes.
// The controller always submits a single domain command (never a loop of UI clicks).
class UiMerchant {
  public:
    struct Request {
        ItemDefinitionId definition;
        AssetInstanceId instance{}; // 0 buys, non-zero sells this exact stack
        bool stash{};
        AssetInstanceId owner{}; // equipped backpack if !stash
        std::uint32_t quantity{1};
        std::uint64_t unitPrice{};
        ProfileRevision revision{};
        bool blackMarket{};
    };
    struct Limit {
        std::uint32_t maximum{};
        std::string reason; // localized rejection, or reason for the upper bound
    };
    struct View {
        const UiMerchantProjection &data;
        std::function<Limit(const Request &)> query;
        bool busy{};
    };
    enum class Action { None, Trade, Close, Services };
    struct Result {
        Action action{};
        Request request{};
    };
    enum class Pointer { Down, Up, Move, Wheel, Cancel };
    // Wheel delta is positive towards later pages / larger quantities.
    struct Event {
        Pointer kind{};
        Vec2 position{};
        int delta{};
    };
    // Art receives a padded destination. Draw only when a real texture exists.
    using Art = std::function<bool(const UiMerchantItem &, SDL_FRect)>;

    UiMerchant();
    ~UiMerchant();
    UiMerchant(const UiMerchant &) = delete;
    UiMerchant &operator=(const UiMerchant &) = delete;
    [[nodiscard]] bool init(SDL_Renderer *, const std::filesystem::path &assetsRoot);
    void release();
    void drawFallback(const ItemDefinition &, ItemOrientation, SDL_FRect);
    void reset();
    void cancelPointer();
    bool dialogOpen() const;
    [[nodiscard]] Result pointer(View, const Event &);
    [[nodiscard]] Result key(View, SDL_Keycode key, bool repeat = false, bool shift = false);
    // Call with the domain result, before the next draw. Message is for failures.
    void finish(bool succeeded, std::string_view message = {});
    [[nodiscard]] bool draw(View, const Art &art = {});

  private:
    struct State;
    std::unique_ptr<State> state_;
};

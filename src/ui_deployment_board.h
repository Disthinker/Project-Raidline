#pragma once

#include "ui_base_deployment_presentation.h"
#include "ui_deployment_kit.h"

#include <filesystem>
#include <functional>
#include <memory>

// The client owns one board per raid gate and resets it when leaving the gate.
// Input is in the same 1280x720 logical coordinates as the rest of the base UI.
class UiDeploymentBoard {
  public:
    enum class Page { Map, Kit, Intelligence, Plans, Purchase, Briefing, Travel, Warning };
    enum class Key { Back, Accept, Next, Previous, FocusNext, FocusPrevious, Brief, Travel, Squad, MapIndex };
    struct Result {
        std::optional<UiDeploymentHit> action;
        std::optional<InventoryMoveCommand> move;
        bool clearWarning{}; // Clear App's matching confirmation latch too.
        std::string feedback;
    };
    struct View {
        const UiDeploymentProjection &raid;
        const UiDeploymentKit &kit;
        UiDeploymentState &ui;
        // Owned by the host. Do not pass an old receipt after navigation.
        std::string_view feedback{};
    };
    struct Art {
        // Reuse the host item painter. False means no texture, use a guide.
        std::function<bool(AssetInstanceId, SDL_FRect)> item;
        std::function<void(EquipmentSlotKind, SDL_FRect, SDL_Color)> guide;
    };

    UiDeploymentBoard();
    ~UiDeploymentBoard();
    UiDeploymentBoard(const UiDeploymentBoard &) = delete;
    UiDeploymentBoard &operator=(const UiDeploymentBoard &) = delete;

    [[nodiscard]] bool init(SDL_Renderer *, const std::filesystem::path &assetsRoot);
    void release();       // before destroying the renderer
    void reset();         // on opening, closing, or switching profile
    void cancelPointer(); // loss of input ownership, overlay or focus
    [[nodiscard]] Page page() const;
    [[nodiscard]] bool draw(View, const Art &, float elapsedSeconds);
    // Refresh projections before down, up and discrete keys. Dispatch the
    // returned intent through the existing controller, then refresh again.
    [[nodiscard]] Result pointer(View, const UiDeploymentEvent &);
    [[nodiscard]] Result key(View, Key, bool repeat = false, std::size_t mapIndex = 0);

  private:
    struct State;
    std::unique_ptr<State> state_;
};

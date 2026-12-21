#pragma once

#include <SDL3/SDL.h>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class UiTextRenderer;

// One window for the selected weapon. All keys are opaque host IDs, never labels.
// Host owns transactions and the input gate. All coordinates are logical 1280x720.
class UiGunPresets {
public:
    struct Pick {
        std::string slot, component; // Empty component = explicitly empty slot.
        bool operator==(const Pick&) const = default;
    };
    using Draft = std::vector<Pick>;
    struct Choice {
        std::string id, name;
        int owned{-1}; // -1 omits the count. Zero still allows theoretical preview.
    };
    struct Slot {
        std::string id, name;
        std::vector<Choice> choices; // Include {"","..."} only if removing is supported.
    };
    struct Preset {
        std::string id, name;
        Draft picks;
        bool vacant{}; // Select a vacant destination without changing current draft.
    };
    struct Model {
        std::string weapon; // display name; capture weapon identity/revision in hooks
        Draft current;
        std::vector<Slot> slots;
        std::vector<Preset> presets; // same weapon only. Empty = one unnamed destination.
    };
    struct Stat {
        std::string name, current, planned;
        int sign{}; // positive = improvement, negative = penalty, zero = neutral
        bool operator==(const Stat&) const = default;
    };
    struct View {
        std::vector<Stat> stats;
        std::vector<std::string> issues; // complete localized list, not just first blocker
        bool canSave{}, canApply{};
        bool operator==(const View&) const = default;
    };
    enum class Kind { None, Close, Save, Apply };
    struct Result { bool ok{}; std::string error; };
    struct Hooks {
        // Pure projection. Called on change and again at both confirmation boundaries.
        std::function<View(const Draft&)> query;
        // Exactly once per explicit confirmation. Revalidate atomically in host.
        // destination is preset ID for Save (empty if unnamed), empty for Apply.
        std::function<Result(Kind, const std::string& destination, const Draft&)> commit;
        // Optional. Draw an already composed sprite inside bounds. false = no mapping.
        std::function<bool(SDL_Renderer*, SDL_FRect, const Draft&, bool current)> picture;
    };
    void open(Model model, Hooks hooks);
    void refresh(); // after external inventory changes; disarms any pending confirmation
    [[nodiscard]] Kind handle(const SDL_Event&, std::optional<SDL_FPoint> pointer);
    void draw(SDL_Renderer*, UiTextRenderer&, std::optional<SDL_FPoint> pointer);
    [[nodiscard]] const Draft& draft() const noexcept { return draft_; }
    [[nodiscard]] const View& view() const noexcept { return view_; }
    [[nodiscard]] bool active() const noexcept { return active_; }

private:
    enum class Ctrl { Nil, Back, Reset, PrevPreset, NextPreset, Load,
        Slot, Choice, PrevSlot, NextSlot, PrevChoice, NextChoice,
        PrevStat, NextStat, PrevIssue, NextIssue, Save, Apply, Confirm, Cancel };
    struct Hit {
        Ctrl ctrl{};
        int index{};
        bool operator==(const Hit&) const = default;
    };
    Model model_;
    Hooks hooks_;
    Draft draft_;
    View view_;
    bool active_{}, changed_{};
    int slot_{}, preset_{}, slotsPage_{}, choicesPage_{}, statsPage_{}, issuesPage_{};
    float wheel_{};
    Hit pressed_;
    Ctrl discard_{Ctrl::Nil};
    std::vector<std::string> lines_;
    bool needWrap_{true};
    Kind pending_{Kind::None};
    std::string error_;
    [[nodiscard]] Hit hit(SDL_FPoint) const;
    [[nodiscard]] Kind execute(Hit);
    [[nodiscard]] bool allowed(Kind) const;
    void evaluate();
    void edit(Draft);
    void close();
};

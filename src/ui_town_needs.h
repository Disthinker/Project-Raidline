#pragma once

#include <SDL3/SDL.h>
#include <optional>
#include <span>
#include <string>
#include <vector>

class UiTextRenderer;

// The host owns visibility, transactions and projection. Pass the full selectable
// catalogue on every call, one row per stable id, with disjoint stock counts.
class UiTownNeeds {
public:
    struct Row {
        std::string id, name;
        int base{}, carried{}, required{}, reserve{};
    };
    // Set carries 1..9999, Clear carries 0. Both address only a manual target.
    enum class Kind { None, Close, Set, Clear };
    struct Action {
        Kind kind{Kind::None};
        std::string id;
        int target{};
    };
    enum class Filter { Missing, Reserve, All };

    // open() on the opening N press. Consume that press in the host.
    // Route subsequent events exclusively here while visible, even on None.
    // Pass the logical 1280x720 pointer, nullopt outside or on focus loss.
    void open();
    [[nodiscard]] Action handle(const SDL_Event& event, std::span<const Row> rows,
                                std::optional<SDL_FPoint> pointer);
    void draw(SDL_Renderer* renderer, UiTextRenderer& text, std::span<const Row> rows,
              std::optional<SDL_FPoint> pointer);
    [[nodiscard]] static int missing(const Row& row) noexcept;
    [[nodiscard]] Filter filter() const noexcept { return filter_; }
    [[nodiscard]] int offset() const noexcept { return offset_; }
    [[nodiscard]] bool editing() const noexcept { return !editingId_.empty(); }

private:
    enum class Control { None, Exit, Missing, Reserve, All, Item, Up, Down,
                         Minus, Plus, Clear, Cancel, Apply, Number };
    struct Hit {
        Control control{};
        std::string id;
        bool operator==(const Hit&) const = default;
    };
    Filter filter_{Filter::Missing};
    int offset_{}, draft_{}, original_{};
    bool replaceDigits_{true}, overflow_{};
    float wheel_{};
    std::string editingId_, focusId_;
    Hit pressed_;
    std::vector<std::size_t> visible_;

    void sync(std::span<const Row> rows);
    void scroll(int delta);
    void change(Filter filter);
    void cancel();
    [[nodiscard]] Hit hit(std::span<const Row> rows, std::optional<SDL_FPoint> pointer) const;
    [[nodiscard]] Action activate(const Hit& target, std::span<const Row> rows);
};

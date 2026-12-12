#include "ui_deployment_board.h"
#include "ui_deployment_paint.h"
#include "ui_deployment_scene.h"

#include <algorithm>
#include <cmath>
#include <fmt/format.h>
#include <utility>

namespace {
using Board = UiDeploymentBoard;
using View = Board::View;
using Page = Board::Page;
using Result = Board::Result;
using Control = UiDeploymentControl;
using Align = UiTextAlign;
using Mode = UiDeploymentScene::Mode;

constexpr SDL_Color ivory{241, 231, 207, 255}, linen{214, 196, 163, 255}, muted{166, 156, 134, 255};
constexpr SDL_Color gold{229, 182, 114, 255}, rust{180, 79, 56, 255}, danger{255, 151, 115, 255};
constexpr SDL_Color rule{95, 85, 68, 255}, sage{198, 215, 155, 255}, panel{45, 43, 38, 255};
constexpr SDL_FRect mainButton{996, 581, 208, 72};
constexpr int visibleMaps = 5, visiblePlans = 3;
enum class Part {
    Back,
    Main,
    Map,
    Difficulty,
    Time,
    Brief,
    Travel,
    Regional,
    Lost,
    Squad,
    Clear,
    Slot,
    Item,
    Intel,
    Plans,
    Plan,
    More,
    Less,
    Fuel,
    Permit,
    Cancel
};
struct Target {
    Part part;
    std::size_t index{};
    bool operator==(const Target &) const = default;
};
struct Node {
    Target target;
    SDL_FRect r;
};
struct Gesture {
    Target target;
    Page page;
    std::string raid, ui, kit;
    ProfileRevision revision;
    std::uint32_t currency;
    bool matches(View v, Page current) const {
        return current == page && v.raid.revision == revision && v.raid.currency == currency &&
               raid == v.raid.contextKey && kit == v.kit.contextKey && ui == uiDeploymentViewKey(v.ui);
    }
};
Gesture bindGesture(Target t, Page page, View v) {
    return {t,
            page,
            v.raid.contextKey,
            uiDeploymentViewKey(v.ui),
            v.kit.contextKey,
            v.raid.revision,
            v.raid.currency};
}
std::string_view msg(View v, std::string_view cn, std::string_view en) {
    return v.raid.language == UiLanguage::English ? en : cn;
}
std::string tr(View v, std::string_view label) {
    return localizeUiText(v.raid.language, label);
}
std::string clockText(const WorldClockProjection &t) {
    return fmt::format("{:02}:{:02}", t.hour, t.minute);
}
std::string duration(std::uint32_t m) {
    if (m < 60)
        return fmt::format("{}min", m);
    if (m % 60 == 0)
        return fmt::format("{}h", m / 60);
    return fmt::format("{}h  {}min", m / 60, m % 60);
}
int sceneIndex(const MapDefinitionId &id) {
    constexpr std::array<std::string_view, 5> ids{"map.v0.test", "map.raid.riverside", "map.raid.industrial",
                                                  "map.raid.frontier_exchange", "map.raid.hospital_district"};
    auto it = std::find(ids.begin(), ids.end(), id.value());
    return it == ids.end() ? 0 : static_cast<int>(it - ids.begin());
}
Mode mode(Page page) {
    switch (page) {
    case Page::Map:
        return Mode::Map;
    case Page::Kit:
        return Mode::Kit;
    case Page::Briefing:
    case Page::Travel:
        return Mode::Brief;
    case Page::Warning:
        return Mode::Near;
    default:
        return Mode::Intel;
    }
}
std::size_t firstMap(const UiDeploymentProjection &p) {
    return p.selectedMapIndex / visibleMaps * visibleMaps;
}
Result changed(View v) {
    Result out;
    out.feedback = tr(v, "DEPLOYMENT CHANGED - REVIEW AND CLICK AGAIN");
    return out;
}
UiDeploymentHit actionTarget(const UiDeploymentProjection &p, Control c, std::size_t index = 0) {
    UiDeploymentHit hit{c, index};
    hit.mapId = c == Control::Map ? p.maps.at(index).id : p.selectedMapId;
    if (c == Control::IntelligenceAction)
        hit.category = p.intelligence.at(index).category;
    if (c == Control::InteriorAction)
        hit.interiorId = p.interiors.at(index).id;
    return hit;
}
} // namespace

struct UiDeploymentBoard::State {
    SDL_Renderer *renderer{};
    UiDeploymentPaint paint;
    UiDeploymentScene scene;
    Page current{Page::Map};
    Page beforeBrief{Page::Map};
    Page beforeTravel{Page::Map};
    std::size_t planStart{};
    std::optional<Gesture> pressed, order;
    std::optional<UiDeploymentKitDrag> drag;
    std::optional<Target> focus;
    std::vector<Node> nodes;
    Vec2 cursor{-100, -100};
    std::string confirmedKit;
    MapDefinitionId confirmedMap;
    int lastScene{-1}, previous{-1};
    float elapsed{1};
    // Composite at the authored resolution to keep the grid and type crisp.
    // Reuse the last texture on page changes. No GPU to CPU readback.
    struct FreeFrame {
        void operator()(SDL_Texture *t) const { SDL_DestroyTexture(t); }
    };
    using Frame = std::unique_ptr<SDL_Texture, FreeFrame>;
    Frame front, backFrame;
    std::optional<Page> lastPage;
    float fade{1};
    bool direct{};
    bool renderPage(View, const Art &, float);
    bool bindFrame() {
        if (!front) {
            front.reset(
                SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, 1280, 720));
            if (!front || !SDL_SetTextureScaleMode(front.get(), SDL_SCALEMODE_NEAREST) ||
                !SDL_SetTextureBlendMode(front.get(), SDL_BLENDMODE_BLEND))
                return false;
        }
        return SDL_SetRenderTarget(renderer, front.get());
    }

    void cancel() {
        pressed.reset();
        drag.reset();
        focus.reset();
        cursor = {-100, -100};
    }
    void enter(Page to) {
        cancel();
        current = to;
        if (to != Page::Purchase)
            order.reset();
        if (to == Page::Map || to == Page::Kit) {
            confirmedKit.clear();
            confirmedMap = {};
            planStart = 0;
        }
    }
    std::optional<Target> at(Vec2 point) const {
        for (const auto &n : nodes)
            if (uiContains(n.r, point))
                return n.target;
        return std::nullopt;
    }
    std::optional<Target> active() const { return focus ? focus : at(cursor); }
    bool sync(View v);
    void layout(View v);
    Result activate(View v, Target target);
    Result main(View v);
    Result back(View v);
    void header(View v);
    void body(View v);
    void renderNode(View v, const Node &node, const Art &art, bool hot);
    void renderTooltip(View v, const Node &node);
    void section(float x, float y, std::string_view label, float width = 250);
    void drawItem(const Art &art, const UiDeploymentKitItem &item, SDL_FRect rect);
    std::string_view mainText(View v) const;
};

// Synchronize only presentation state. A domain change invalidates a pending
// price, press or risk acknowledgement, never a fresh selection by itself.
bool UiDeploymentBoard::State::sync(View v) {
    const auto &p = v.raid;
    const bool armed =
        p.requiresConfirmation && v.ui.confirmationKey && *v.ui.confirmationKey == p.contextKey;
    bool invalidated = false;
    if (confirmedMap.valid() && (confirmedMap != p.selectedMapId || confirmedKit != v.kit.contentsKey)) {
        v.ui.confirmationKey.reset();
        v.ui.tab = UiDeploymentTab::Briefing;
        enter(confirmedMap != p.selectedMapId ? Page::Map : Page::Kit);
        invalidated = true;
    } else if (current == Page::Intelligence && armed) {
        enter(Page::Warning);
    } else if (current == Page::Warning && !armed) {
        enter(Page::Intelligence);
        invalidated = true;
    } else if (current == Page::Purchase && (!order || !order->matches(v, order->page))) {
        enter(order ? order->page : Page::Intelligence);
        invalidated = true;
    }
    if (planStart >= p.interiors.size())
        planStart = 0;
    layout(v);
    return !invalidated;
}

void UiDeploymentBoard::State::layout(View v) {
    const auto &p = v.raid;
    nodes.clear();
    const auto add = [&](Part part, SDL_FRect r, std::size_t index = 0) {
        nodes.push_back({{part, index}, r});
    };
    add(Part::Back, {54, 33, 76, 66});
    switch (current) {
    case Page::Map: {
        const auto start = firstMap(p);
        if (p.mapValid) {
            add(Part::Difficulty,
                {86.f + 48.f * static_cast<float>(
                                   p.language == UiLanguage::English ? 6 : tr(v, p.mapName).size() / 3),
                 420, 82, 54});
            add(Part::Time, {72, 488, 217, 52});
        }
        for (std::size_t i = start; i < std::min(p.maps.size(), start + visibleMaps); ++i)
            add(Part::Map, {65.f + 91.f * static_cast<float>(i - start), 576, 76, 86}, i);
        if (p.maps.size() > visibleMaps) {
            add(Part::Less, {526, 582, 58, 70});
            add(Part::More, {592, 582, 58, 70});
        }
        if (p.recoveryRecordId)
            add(Part::Clear, {76, 337, 420, 50});
        add(Part::Brief, {881, 585, 66, 64});
        break;
    }
    case Page::Kit:
        for (std::size_t i = 0; i < v.kit.slots.size(); ++i)
            add(Part::Slot, v.kit.slots[i].rect, i);
        for (const auto &grid : v.kit.grids)
            for (const auto &item : grid.items)
                add(Part::Item, item.rect, item.id);
        add(Part::Squad, {1059, 33, 66, 64});
        add(Part::Lost, {1147, 33, 66, 64});
        break;
    case Page::Intelligence:
        for (std::size_t i = 0; i < p.intelligence.size(); ++i)
            add(Part::Intel, {80, 199 + 108.f * i, 680, 106}, i);
        if (!p.interiors.empty())
            add(Part::Plans, {70, 584, 211, 66});
        add(Part::Brief, {881, 585, 66, 64});
        break;
    case Page::Plans:
        for (std::size_t i = planStart; i < std::min(p.interiors.size(), planStart + visiblePlans); ++i)
            add(Part::Plan, {80, 199 + 108.f * (i - planStart), 680, 106}, i);
        if (planStart)
            add(Part::Less, {80, 582, 58, 70});
        if (planStart + visiblePlans < p.interiors.size())
            add(Part::More, {160, 582, 58, 70});
        break;
    case Page::Briefing:
        if (p.fuelExit)
            add(Part::Fuel, {69, 267, 500, 66});
        if (p.credentialUnlocked)
            add(Part::Permit, {69, 356, 500, 66});
        add(Part::Travel, {68, 585, 66, 64});
        add(Part::Regional, {167, 585, 66, 64});
        break;
    case Page::Travel:
        break;
    case Page::Purchase:
    case Page::Warning:
        add(Part::Cancel, {67, 581, 216, 72});
        break;
    }
    add(Part::Main, current == Page::Kit        ? SDL_FRect{968, 581, 236, 72}
                    : current == Page::Purchase ? SDL_FRect{944, 581, 260, 72}
                                                : mainButton);
}

Result UiDeploymentBoard::State::back(View v) {
    Result out;
    switch (current) {
    case Page::Map:
        out.action = UiDeploymentHit{Control::Close};
        break;
    case Page::Kit:
        enter(Page::Map);
        break;
    case Page::Intelligence:
        v.ui.tab = UiDeploymentTab::Briefing;
        enter(Page::Kit);
        break;
    case Page::Purchase:
        enter(order->page);
        break;
    case Page::Plans:
        enter(Page::Intelligence);
        break;
    case Page::Travel:
        enter(beforeTravel);
        break;
    case Page::Briefing:
        enter(beforeBrief);
        break;
    case Page::Warning:
        v.ui.confirmationKey.reset();
        out.clearWarning = true;
        enter(Page::Intelligence);
        break;
    }
    return out;
}

Result UiDeploymentBoard::State::main(View v) {
    Result out;
    const auto &p = v.raid;
    switch (current) {
    case Page::Map:
        if (p.mapValid)
            enter(Page::Kit);
        break;
    case Page::Kit:
        if (p.mapValid) {
            confirmedKit = v.kit.contentsKey;
            confirmedMap = p.selectedMapId;
            v.ui.tab = UiDeploymentTab::Intelligence;
            enter(Page::Intelligence);
        }
        break;
    case Page::Intelligence:
    case Page::Warning:
        if (uiDeploymentEnabled(Control::Deploy, v.ui, p))
            out.action = actionTarget(p, Control::Deploy);
        else
            out.feedback = tr(v, uiDeploymentUnavailable({Control::Deploy}, v.ui, p));
        break;
    case Page::Purchase: {
        const auto t = order->target;
        const auto c = t.part == Part::Plan ? Control::InteriorAction : Control::IntelligenceAction;
        if (uiDeploymentEnabled(c, v.ui, p, t.index))
            out.action = actionTarget(p, c, t.index);
        else
            out = changed(v);
        enter(order->page);
        break;
    }
    case Page::Briefing:
        if (beforeBrief == Page::Map && p.mapValid)
            enter(Page::Kit);
        else
            return back(v);
        break;
    default:
        return back(v);
    }
    return out;
}
Result UiDeploymentBoard::State::activate(View v, Target target) {
    const auto &p = v.raid;
    const auto i = target.index;
    Result out;
    auto send = [&](Control c, std::size_t index = 0) {
        auto h = actionTarget(p, c, index);
        if (uiDeploymentEnabled(c, v.ui, p, index))
            out.action = h;
        else
            out.feedback = tr(v, uiDeploymentUnavailable(h, v.ui, p));
    };
    switch (target.part) {
    case Part::Back:
    case Part::Cancel:
        return back(v);
    case Part::Main:
        return main(v);
    case Part::Map:
        if (i < p.maps.size() && p.maps[i].id != p.selectedMapId) {
            out.clearWarning = true;
            v.ui.confirmationKey.reset();
            planStart = 0;
            send(Control::Map, i);
        }
        break;
    case Part::Less:
    case Part::More:
        if (current == Page::Map && !p.maps.empty()) {
            auto pos = firstMap(p);
            auto last = (p.maps.size() - 1) / visibleMaps * visibleMaps;
            auto dest = target.part == Part::More ? (pos >= last ? 0 : pos + visibleMaps)
                                                  : (pos ? pos - visibleMaps : last);
            return activate(v, {Part::Map, dest});
        }
        if (current == Page::Plans) {
            if (target.part == Part::More && planStart + visiblePlans < p.interiors.size())
                planStart += visiblePlans;
            if (target.part == Part::Less && planStart >= visiblePlans)
                planStart -= visiblePlans;
            cancel();
        }
        break;
    case Part::Brief:
        beforeBrief = current;
        enter(Page::Briefing);
        break;
    case Part::Travel:
    case Part::Time:
        beforeTravel = current;
        enter(Page::Travel);
        break;
    case Part::Squad:
        send(Control::Squad);
        break;
    case Part::Regional:
        send(Control::Regional);
        break;
    case Part::Lost:
        send(Control::LostRecords);
        break;
    case Part::Clear:
        send(Control::RecoveryClear);
        break;
    case Part::Plans:
        planStart = 0;
        enter(Page::Plans);
        break;
    case Part::Plan:
    case Part::Intel: {
        const bool plan = target.part == Part::Plan;
        const Control c = plan ? Control::InteriorAction : Control::IntelligenceAction;
        if (plan && p.interiors.at(i).known)
            break;
        if (!uiDeploymentEnabled(c, v.ui, p, i) || (!plan && p.intelligence.at(i).owned)) {
            send(c, i);
            break;
        }
        const auto quote = plan ? p.interiors.at(i).price : p.intelligence.at(i).price;
        if (!quote)
            return changed(v);
        order = bindGesture(target, current, v);
        enter(Page::Purchase);
        break;
    }
    default:
        break;
    }
    return out;
}

UiDeploymentBoard::UiDeploymentBoard() : state_(std::make_unique<State>()) {}
UiDeploymentBoard::~UiDeploymentBoard() = default;
bool UiDeploymentBoard::init(SDL_Renderer *r, const std::filesystem::path &assetsRoot) {
    release();
    if (!r || !state_->paint.init(r, assetsRoot))
        return false;
    state_->renderer = r;
    return true;
}
void UiDeploymentBoard::release() {
    state_->front.reset();
    state_->backFrame.reset();
    state_->direct = false;
    state_->scene.reset();
    state_->paint.reset();
    state_->renderer = nullptr;
    reset();
}
void UiDeploymentBoard::reset() {
    auto &s = *state_;
    s.enter(Page::Map);
    s.beforeBrief = s.beforeTravel = Page::Map;
    s.lastScene = s.previous = -1;
    s.elapsed = 1;
    s.fade = 1;
    s.lastPage.reset();
}
void UiDeploymentBoard::cancelPointer() {
    state_->cancel();
}
UiDeploymentBoard::Page UiDeploymentBoard::page() const {
    return state_->current;
}

Result UiDeploymentBoard::pointer(View v, const UiDeploymentEvent &ev) {
    auto &s = *state_;
    if (v.ui.squadOpen || v.ui.confirmAfterInventorySave) {
        s.cancel();
        return {};
    }
    if (!s.sync(v))
        return changed(v);
    s.focus.reset();
    s.cursor = ev.position;
    const auto t = s.at(ev.position);
    using Kind = UiDeploymentEventKind;
    if (ev.kind == Kind::Wheel) {
        s.cancel();
        return {};
    }
    if (ev.kind == Kind::Down) {
        s.pressed.reset();
        s.drag.reset();
        if (t) {
            s.pressed = bindGesture(*t, s.current, v);
            if (t->part == Part::Item)
                s.drag = beginUiDeploymentKitDrag(v.kit, ev.position);
        }
        return {};
    }
    if (ev.kind == Kind::Move) {
        if (!s.drag && s.pressed && s.pressed->target != t)
            s.pressed.reset();
        return {};
    }
    const auto press = std::exchange(s.pressed, std::nullopt);
    const auto drag = std::exchange(s.drag, std::nullopt);
    if (!press)
        return {};
    if (!press->matches(v, s.current))
        return changed(v);
    if (drag) {
        Result out;
        out.move = dropUiDeploymentKitDrag(v.kit, *drag, ev.position);
        return out;
    }
    if (!t || *t != press->target)
        return {};
    return s.activate(v, *t);
}
Result UiDeploymentBoard::key(View v, Key k, bool repeat, std::size_t index) {
    auto &s = *state_;
    if (v.ui.squadOpen || v.ui.confirmAfterInventorySave) {
        s.cancel();
        return {};
    }
    if (repeat)
        return {};
    if (!s.sync(v))
        return changed(v);
    if (s.drag || s.pressed) {
        s.cancel();
        return {};
    }
    if (k == Key::Back)
        return s.back(v);
    if (k == Key::FocusNext || k == Key::FocusPrevious) {
        const auto it =
            std::find_if(s.nodes.begin(), s.nodes.end(), [&](const Node &n) { return n.target == s.focus; });
        const auto n = s.nodes.size();
        const auto pos = static_cast<std::size_t>(it - s.nodes.begin());
        s.focus = s.nodes[(pos + (k == Key::FocusNext ? (pos == n ? 0 : 1) : n - 1)) % n].target;
        return {};
    }
    if (k == Key::Accept) {
        if (s.focus) {
            const auto it = std::find_if(s.nodes.begin(), s.nodes.end(),
                                         [&](const Node &n) { return n.target == *s.focus; });
            if (it == s.nodes.end()) {
                s.cancel();
                return {};
            }
            return s.activate(v, it->target);
        }
        return s.main(v);
    }
    if (s.current == Page::Map) {
        const auto count = v.raid.maps.size();
        if (!count)
            return {};
        if (k == Key::MapIndex)
            return s.activate(v, {Part::Map, index});
        if (k == Key::Previous || k == Key::Next)
            return s.activate(
                v, {Part::Map, (v.raid.selectedMapIndex + (k == Key::Next ? 1 : count - 1)) % count});
    }
    if (s.current == Page::Plans && (k == Key::Next || k == Key::Previous))
        return s.activate(v, {k == Key::Next ? Part::More : Part::Less});
    if (k == Key::Brief && s.current == Page::Briefing)
        return s.back(v);
    if (s.current == Page::Map || s.current == Page::Kit || s.current == Page::Intelligence) {
        if (k == Key::Brief)
            return s.activate(v, {Part::Brief});
        if (k == Key::Travel)
            return s.activate(v, {Part::Travel});
        if (k == Key::Squad)
            return s.activate(v, {Part::Squad});
    }
    return {};
}

void UiDeploymentBoard::State::section(float x, float y, std::string_view label, float width) {
    paint.fill({x, y - 10, 4, 20}, rust);
    paint.text({x + 16, y - 16, width - 16, 32}, label, 24, ivory);
}
std::string_view UiDeploymentBoard::State::mainText(View v) const {
    switch (current) {
    case Page::Map:
        return msg(v, "整备", "Prepare");
    case Page::Kit:
        return msg(v, "确认配装", "Confirm kit");
    case Page::Intelligence:
        return msg(v, "出击", "Deploy");
    case Page::Warning:
        return msg(v, "确认", "Confirm");
    case Page::Purchase:
        return order->target.part == Part::Plan ? msg(v, "购买图纸", "Buy plan")
                                                : msg(v, "购买并选用", "Buy & carry");
    case Page::Briefing:
        if (beforeBrief == Page::Map)
            return msg(v, "整备", "Prepare");
        break;
    default:
        break;
    }
    return msg(v, "返回", "Back");
}
void UiDeploymentBoard::State::header(View v) {
    if (current == Page::Map)
        return;
    std::string title = tr(v, v.raid.mapName);
    if (current == Page::Briefing)
        title = msg(v, "行动简报", "Briefing");
    if (current == Page::Travel)
        title = msg(v, "行程", "Journey");
    if (current == Page::Warning)
        title = msg(v, "确认出击", "Confirm deployment");
    paint.text({144, 44, 430, 44}, title, 24, ivory);
    if (current == Page::Intelligence || current == Page::Plans || current == Page::Purchase)
        paint.text({590, 44, 170, 44}, fmt::format("¥  {}", v.raid.currency), 24, linen, Align::Right);
}

void UiDeploymentBoard::State::body(View v) {
    const auto &p = v.raid;
    header(v);
    switch (current) {
    case Page::Map: {
        if (!p.mapValid) {
            paint.text({76, 420, 420, 52}, tr(v, "NO DEPLOYMENT MAPS"), 28, ivory);
            break;
        }
        const auto dangerNode = std::find_if(nodes.begin(), nodes.end(),
                                             [](const Node &n) { return n.target.part == Part::Difficulty; });
        paint.text({76, 412, dangerNode->r.x - 80, 74}, tr(v, p.mapName), 48, ivory);
        break;
    }
    case Page::Kit: {
        section(80, 140, msg(v, "身上装备", "Gear"), 166);
        paint.text({249, 124, 95, 32}, fmt::format("{:.1f} kg", v.kit.weightGrams / 1000.0), 18, linen,
                   Align::Right);
        section(80, 376, msg(v, "快捷装备", "Quick slots"));
        for (std::size_t i = 0; i < v.kit.grids.size(); ++i) {
            const auto &grid = v.kit.grids[i];
            const float y = i ? 376.f : 140.f;
            if (!grid.id) {
                section(400, y, i ? msg(v, "背包", "Backpack") : msg(v, "胸挂", "Chest rig"));
                paint.glyph(i ? "bag" : "rig", 448, i ? 470 : 233, 55, muted);
                paint.text({503, y + 77, 220, 32}, msg(v, "未装备", "Not equipped"), 18, muted);
                continue;
            }
            section(400, y, grid.label, 138);
            paint.text({540, y - 16, 66, 32}, fmt::format("{} / {}", grid.used, grid.cols * grid.rows), 18,
                       linen, Align::Right);
            const auto &r = grid.rect;
            paint.fill(r, {44, 44, 40, 255});
            for (int j = 0; j <= grid.cols; ++j)
                paint.fill({std::round(r.x + grid.cellSize * j), r.y, 1, r.h + 1}, rule);
            for (int j = 0; j <= grid.rows; ++j)
                paint.fill({r.x, std::round(r.y + grid.cellSize * j), r.w + 1, 1}, rule);
        }
        break;
    }
    case Page::Intelligence:
    case Page::Plans: {
        const bool plans = current == Page::Plans;
        section(80, 161, plans ? msg(v, "永久图纸", "Permanent plans") : msg(v, "随行情报", "Intel"));
        paint.fill({80, 197, 680, 2}, {131, 110, 82, 255});
        if (!plans) {
            paint.text({406, 141, 128, 40}, msg(v, "持有", "Owned"), 19, linen, Align::Center);
            paint.text({601, 141, 128, 40}, msg(v, "携带", "Carry"), 19, linen, Align::Center);
        }
        break;
    }
    case Page::Purchase: {
        const auto i = order->target.index;
        const bool plan = order->target.part == Part::Plan;
        const auto price = plan ? p.interiors.at(i).price : p.intelligence.at(i).price;
        const auto name = tr(v, plan ? p.interiors.at(i).name : p.intelligence.at(i).name);
        paint.document(plan ? 3 : static_cast<int>(p.intelligence.at(i).category), 119, 281);
        paint.text({203, 254, 504, 54}, name, 30, ivory);
        if (price)
            paint.text({203, 326, 280, 44}, fmt::format("¥ {}", *price), 24, gold);
        break;
    }
    case Page::Briefing: {
        paint.text({80, 169, 567, 72}, tr(v, p.mapName), 39, ivory);
        if (!p.fuelExit) {
            paint.glyph("terrain", 102, 301, 40, linen);
            paint.text({150, 276, 545, 50}, tr(v, p.warning), 24, ivory);
        }
        if (p.armedScavengerEncounter && !p.credentialUnlocked) {
            paint.glyph("warn", 102, 388, 40, gold);
            paint.text({150, 362, 535, 52}, tr(v, "ARMED SCAVENGERS AT THE SOUTH BUS | PERIMETER OPEN"), 22,
                       gold);
        }
        const auto night = uiNightRendezvousArrivalText(p.nightRendezvous, p.language);
        if (!night.empty())
            paint.text({80, 501, 668, 48}, night, 18, linen);
        break;
    }
    case Page::Travel: {
        paint.text({80, 174, 600, 74}, tr(v, p.routeName), 36, ivory);
        auto time = [&](int x, const WorldClockProjection &t) {
            const bool day = t.timeOfDay == WorldTimeOfDay::Day;
            paint.glyph(day ? "sun" : "clock", x, 313, 36, day ? gold : muted);
            paint.text({x + 43.f, 282, 137, 62}, clockText(t), 36, ivory);
            paint.text({x - 16.f, 356, 230, 40},
                       fmt::format("{} {}  {}", msg(v, "第", "Day"), t.day,
                                   day ? msg(v, "白天", "Daytime") : msg(v, "夜晚", "Night")),
                       18, linen);
        };
        time(100, p.travel.departure);
        time(418, p.travel.arrival);
        paint.glyph("next", 327, 312, 40, linen);
        paint.text({80, 410, 618, 48}, tr(v, p.warning), 21, linen);
        paint.text({80, 463, 618, 48},
                   fmt::format("{}  {}     {}  {}", tr(v, "RETURN TRAVEL"), duration(p.travel.returnMinutes),
                               tr(v, "FAILURE REGROUP"), duration(p.travel.failureRegroupMinutes)),
                   18, linen);
        break;
    }
    case Page::Warning: {
        paint.glyph("warn", 103, 245, 46, danger);
        paint.text({155, 207, 490, 76}, msg(v, "仍要出击？", "Deploy anyway?"), 36, danger);
        float y = 312;
        for (const auto &reason : p.riskReasons) {
            paint.text({80, y, 628, 45}, tr(v, reason), 21, ivory);
            y += 52;
        }
        break;
    }
    }
}
void UiDeploymentBoard::State::drawItem(const Art &art, const UiDeploymentKitItem &item, SDL_FRect r) {
    const SDL_FRect inside{r.x + 2, r.y + 2, r.w - 4, r.h - 4};
    if (!art.item || !art.item(item.id, inside)) {
        paint.glyph("case", static_cast<int>(r.x + r.w * .5f), static_cast<int>(r.y + r.h * .5f),
                    static_cast<int>(std::min(28.f, r.h - 6)), linen);
    }
    if (item.quantity > 1) {
        const auto label = std::to_string(item.quantity);
        paint.text({r.x, r.y + 1, r.w - 2, 18}, label, 14, {16, 14, 12, 255}, Align::Right);
        paint.text({r.x, r.y, r.w - 3, 18}, label, 14, ivory, Align::Right);
    }
}
void UiDeploymentBoard::State::renderNode(View v, const Node &node, const Art &art, bool hot) {
    const auto &p = v.raid;
    const auto [target, r] = node;
    const auto [type, i] = target;
    const int x = static_cast<int>(r.x + r.w / 2), y = static_cast<int>(r.y + r.h / 2);
    const auto color = hot ? ivory : linen;
    switch (type) {
    case Part::Back:
        paint.back(x, y, color);
        break;
    case Part::Main: {
        bool enabled = !(current == Page::Map || current == Page::Kit) || p.mapValid;
        if (current == Page::Intelligence || current == Page::Warning)
            enabled = uiDeploymentEnabled(Control::Deploy, v.ui, p);
        paint.button(r, mainText(v), hot, enabled && !v.ui.confirmAfterInventorySave);
        break;
    }
    case Part::Map: {
        const bool selected = p.maps[i].id == p.selectedMapId;
        paint.landmark(sceneIndex(p.maps[i].id), x, 614 - (hot ? 3 : 0),
                       selected ? SDL_Color{255, 229, 173, 255}
                       : hot    ? ivory
                                : muted);
        if (selected) {
            paint.fill({x - 28.f, 647, 55, 5}, rust);
            paint.fill({x - 32.f, 649, 58, 3}, {222, 100, 66, 255});
        }
        break;
    }
    case Part::Difficulty:
        paint.slash(static_cast<int>(r.x) + 12, y,
                    p.difficulty == "LOW"        ? 1
                    : p.difficulty == "MODERATE" ? 2
                                                 : 3);
        break;
    case Part::Time:
        paint.glyph("clock", 91, 514, 27, color);
        paint.text({123, 495, 201, 38},
                   p.travel.reachable ? duration(p.travel.outboundMinutes) : tr(v, "ROUTE IS NOT AVAILABLE"),
                   24, color);
        break;
    case Part::Less:
        paint.back(x, y, color);
        break;
    case Part::More:
        paint.glyph("next", x, y, 32, color);
        break;
    case Part::Brief:
        paint.glyph("maps", x, y, 38, color);
        break;
    case Part::Travel:
        paint.glyph("route", x, y, 38, color);
        break;
    case Part::Regional:
        paint.glyph("maps", x, y, 38, color);
        break;
    case Part::Squad:
        paint.glyph("people", x, y, 38, uiDeploymentEnabled(Control::Squad, v.ui, p) ? color : muted);
        break;
    case Part::Lost:
        paint.glyph("case", x, y, 38, color);
        break;
    case Part::Clear:
        paint.text(r, msg(v, "取消寻回目标", "Clear recovery target"), 22, color);
        break;
    case Part::Slot: {
        const auto &slot = v.kit.slots[i];
        paint.fill(r, panel);
        paint.edge(r, hot ? gold : rule, hot ? 2 : 1);
        const SDL_FRect inside{r.x + 3, r.y + 3, r.w - 6, r.h - 6};
        if (!slot.id || !art.item || !art.item(slot.id, inside)) {
            if (art.guide)
                art.guide(slot.slot, inside, hot ? gold : slot.id ? linen : muted);
            else
                paint.text(inside, slot.label, 17, slot.id ? linen : muted, Align::Center);
        }
        if (i >= 4)
            paint.text({r.x + 8, r.y + 2, 18, 22}, std::array{"1", "2", "3", "V"}[i - 4], 15, linen);
        break;
    }
    case Part::Item:
        for (const auto &grid : v.kit.grids) {
            const auto it =
                std::find_if(grid.items.begin(), grid.items.end(), [&](const auto &a) { return a.id == i; });
            if (it == grid.items.end())
                continue;
            if (!drag || drag->id != i)
                drawItem(art, *it, r);
            if (hot && !drag)
                paint.edge(r, gold, 2);
            break;
        }
        break;
    case Part::Intel:
    case Part::Plan: {
        const bool plan = type == Part::Plan;
        const bool known = plan && p.interiors[i].known;
        const bool owned = plan ? known : p.intelligence[i].owned != 0;
        const auto cost = plan ? p.interiors[i].price : p.intelligence[i].price;
        const bool can =
            uiDeploymentEnabled(plan ? Control::InteriorAction : Control::IntelligenceAction, v.ui, p, i);
        if (hot && can) {
            paint.fill(r, {215, 170, 105, 18});
            paint.fill({r.x, r.y, 4, r.h}, rust);
        }
        paint.document(plan ? 3 : static_cast<int>(p.intelligence[i].category), 134, y);
        paint.text({212, y - 24.f, plan ? 334.f : 197.f, 48},
                   tr(v, plan ? p.interiors[i].name : p.intelligence[i].name), 24, ivory);
        if (!plan)
            paint.text({414, y - 21.f, 112, 42}, std::to_string(p.intelligence[i].owned), 24,
                       owned ? ivory : muted, Align::Center);
        const SDL_FRect action{584, y - 24.f, 162, 48};
        if (known)
            paint.text(action, msg(v, "已掌握", "Known"), 22, sage, Align::Center);
        else if (owned)
            paint.tick(665, y, p.intelligence[i].selected, hot);
        else {
            paint.edge(action, can ? SDL_Color{135, 105, 68, 255} : rule);
            const auto label =
                cost ? fmt::format("{}  ¥ {}", msg(v, "购买", "Buy"), *cost) : tr(v, "UNAVAILABLE");
            paint.text(action, label, 20, can ? gold : muted, Align::Center);
        }
        paint.fill({80, y + 54.f, 680, 1}, {104, 93, 76, 153});
        break;
    }
    case Part::Plans:
    case Part::Cancel:
        paint.glyph(type == Part::Plans ? "file" : "cancel", 98, 617, 36, color);
        paint.text({134, 594, 210, 46},
                   type == Part::Plans ? msg(v, "永久图纸", "Permanent plans") : msg(v, "取消", "Cancel"), 24,
                   color);
        break;
    case Part::Fuel:
        paint.glyph("warn", 103, 301, 42, danger);
        paint.text({150, 279, 139, 44}, msg(v, "高危撤离", "High risk"), 24, ivory);
        paint.glyph("can", 317, 301, 38, gold);
        paint.text({350, 279, 80, 44}, "× 1", 24, gold);
        paint.glyph("clock", 466, 301, 32, linen);
        paint.text({497, 279, 85, 44}, msg(v, "6秒", "6s"), 24, ivory);
        break;
    case Part::Permit:
        paint.glyph("permit", 103, 388, 43, linen);
        paint.text({150, 366, 188, 44}, msg(v, "通行许可", "Transit permit"), 24, ivory);
        paint.text({350, 366, 220, 44},
                   *p.credentialUnlocked ? msg(v, "已登记", "Registered") : msg(v, "未登记", "Unregistered"),
                   24, gold);
        break;
    }
}

void UiDeploymentBoard::State::renderTooltip(View v, const Node &node) {
    auto [part, i] = node.target;
    const auto &p = v.raid;
    std::string hint;
    switch (part) {
    case Part::Map:
        if (p.maps[i].id != p.selectedMapId)
            hint = tr(v, p.maps[i].name);
        break;
    case Part::Difficulty:
        hint = tr(v, "DIFFICULTY " + p.difficulty);
        break;
    case Part::Time:
        hint = fmt::format("{}  →  {}", clockText(p.travel.departure), clockText(p.travel.arrival));
        break;
    case Part::Brief:
        hint = msg(v, "行动简报", "Briefing");
        break;
    case Part::Travel:
        hint = msg(v, "行程", "Journey");
        break;
    case Part::Regional:
        hint = msg(v, "区域路线", "Regional routes");
        break;
    case Part::Squad:
        hint = msg(v, "远征编队", "Squad");
        break;
    case Part::Lost:
        hint = msg(v, "失物记录", "Lost items");
        break;
    case Part::Slot:
        hint = v.kit.slots[i].label;
        break;
    case Part::Item:
        for (const auto &grid : v.kit.grids)
            for (const auto &a : grid.items)
                if (a.id == i)
                    hint = a.label;
        break;
    case Part::Fuel:
    case Part::Permit:
        if (part == Part::Fuel)
            hint = tr(v, "HIGH RISK FUEL EXIT | CARRY 1 CAN · 6s");
        else
            hint = tr(v, *p.credentialUnlocked
                             ? "TRANSIT PERMIT REGISTERED | HIGH RISK CREDENTIAL EXIT AVAILABLE"
                             : "TRANSIT PERMIT NOT REGISTERED | INVESTIGATE EXCHANGE OFFICE AND EXTRACT");
        paint.text({81, 445, 631, 42}, hint, 19, linen);
        return;
    case Part::Main:
        if (current == Page::Intelligence && !uiDeploymentEnabled(Control::Deploy, v.ui, p))
            hint = tr(v, uiDeploymentUnavailable({Control::Deploy}, v.ui, p));
        break;
    case Part::Intel:
    case Part::Plan: {
        const Control c = part == Part::Intel ? Control::IntelligenceAction : Control::InteriorAction;
        if (!uiDeploymentEnabled(c, v.ui, p, i) && !(part == Part::Plan && p.interiors[i].known))
            hint = tr(v, uiDeploymentUnavailable(actionTarget(p, c, i), v.ui, p));
        break;
    }
    default:
        break;
    }
    if (hint.empty())
        return;
    const SDL_FRect r = node.r;
    const float w = std::clamp(static_cast<float>(hint.size()) * 10 + 30, 124.f, 508.f);
    float x = std::clamp(r.x + (r.w - w) * .5f, 14.f, 1266.f - w);
    const float y = part == Part::Difficulty || part == Part::Time ? 364
                    : r.y > 110                                    ? r.y - 46
                                                                   : r.y + r.h + 5;
    paint.fill({x, y, w, 40}, {10, 13, 15, 245});
    paint.text({x + 8, y, w - 16, 40}, hint, 18, ivory, Align::Center);
}

bool UiDeploymentBoard::draw(View v, const Art &art, float dt) {
    auto &s = *state_;
    if (!s.renderer || v.ui.squadOpen)
        return false;
    s.sync(v);
    if (s.direct)
        return s.renderPage(v, art, dt);
    auto *host = SDL_GetRenderTarget(s.renderer);
    if (s.lastPage && *s.lastPage != s.current) {
        s.front.swap(s.backFrame);
        s.fade = 0;
    }
    if (!s.bindFrame()) {
        s.direct = true;
        return s.renderPage(v, art, dt);
    }
    const bool ok = s.renderPage(v, art, dt);
    if (!SDL_SetRenderTarget(s.renderer, host) || !ok)
        return false;
    s.lastPage = s.current;
    const SDL_FRect screen{0, 0, 1280, 720};
    if (!SDL_SetTextureAlphaMod(s.front.get(), 255) ||
        !SDL_RenderTexture(s.renderer, s.front.get(), nullptr, &screen))
        return false;
    s.fade = std::min(1.f, s.fade + std::max(0.f, dt) / .155f);
    if (s.fade >= 1 || !s.backFrame)
        return true;
    return SDL_SetTextureAlphaMod(s.backFrame.get(), static_cast<Uint8>(255 * (1 - s.fade))) &&
           SDL_RenderTexture(s.renderer, s.backFrame.get(), nullptr, &screen);
}

bool UiDeploymentBoard::State::renderPage(View v, const Art &art, float dt) {
    const int index = sceneIndex(v.raid.selectedMapId);
    if (index != lastScene) {
        previous = lastScene;
        lastScene = index;
        elapsed = previous < 0 ? 1.f : 0.f;
    }
    elapsed = std::clamp(elapsed + std::max(0.f, dt) / .19f, 0.f, 1.f);
    if (!scene.draw(renderer, index, mode(current), elapsed, previous))
        return false;
    const auto hot = active();
    const Node *focused = nullptr;
    body(v);
    for (const auto &n : nodes) {
        if (hot == n.target)
            focused = &n;
        renderNode(v, n, art, n.target == hot);
    }
    if (drag) {
        const auto &d = *drag;
        for (const auto &grid : v.kit.grids)
            for (const auto &a : grid.items)
                if (a.id == d.id) {
                    const SDL_FRect floating{cursor.x - d.offset.x, cursor.y - d.offset.y, d.rect.w,
                                             d.rect.h};
                    drawItem(art, a, floating);
                    paint.edge(floating, dropUiDeploymentKitDrag(v.kit, d, cursor) ? sage : muted);
                }
    } else if (focused) {
        if (focus)
            paint.edge(focused->r, gold, 2);
        renderTooltip(v, *focused);
    }
    if (!v.feedback.empty() && current != Page::Warning)
        paint.text({80, 670, 1120, 40}, v.feedback, 18, ivory);
    return true;
}

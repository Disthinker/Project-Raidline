#include "ui_merchant.h"

#include "ui_deployment_paint.h"
#include "ui_merchant_layout.h"
#include "ui_merchant_paint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>
#include <utility>

namespace {
using Item = UiMerchantItem;
using Group = UiMerchantGroup;
using Glyph = UiMerchantGlyph;
using Align = UiTextAlign;
using View = UiMerchant::View;
using Action = UiMerchant::Action;
using Result = UiMerchant::Result;
constexpr int cell = 36, shopCols = 12, shopRows = 10, stashCols = 12, stashRows = 9;
constexpr SDL_FRect shelf{214, 213, 432, 360}, popup{450, 208, 380, 304};
constexpr SDL_Color rgb(unsigned c, Uint8 a = 255) {
    return {Uint8(c >> 16), Uint8(c >> 8), Uint8(c), a};
}
constexpr auto gold = rgb(0xebc47c), white = rgb(0xeae0c8), muted = rgb(0xafa999), red = rgb(0xff9a7d);
enum class Control {
    None,
    Dealer,
    Pocket,
    Services,
    Close,
    GroupTab,
    StockPage,
    StashPage,
    Buy,
    Sell,
    Less,
    Field,
    More,
    Max,
    Slider,
    Cancel,
    Confirm,
    Outside
};
struct Key {
    Control kind{};
    int index{};
    bool operator==(const Key &) const = default;
};
struct Hit {
    Key key;
    SDL_FRect r;
    bool enabled{true};
};
struct Tile {
    int index, x, y;
};
using Page = std::vector<Tile>;
using Pages = std::vector<Page>;
SDL_FRect box(int x, int y, int w, int h) {
    return {float(x), float(y), float(w), float(h)};
}
SDL_FRect inset(SDL_FRect r, float n) {
    return {r.x + n, r.y + n, r.w - n * 2, r.h - n * 2};
}
bool isItem(Key k) {
    return k.kind == Control::Buy || k.kind == Control::Sell;
}
std::string_view tr(UiLanguage lang, std::string_view zh, std::string_view en) {
    return lang == UiLanguage::SimplifiedChinese ? zh : en;
}

// Repack only the view, never stored origins. A 24x16 stash may contain items
// spanning a visual page boundary. Keep each full rectangle on one page.
Pages pack(const std::vector<Item> &items, bool stock, Group filter) {
    const int width = stock ? shopCols : stashCols, height = stock ? shopRows : stashRows;
    std::vector<int> order;
    for (int i = 0; i < int(items.size()); ++i)
        if (!stock || filter == Group::All || items[i].group == filter)
            order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const auto &x = items[a], &y = items[b];
        if (!stock)
            return std::tie(x.y, x.x, x.instance) < std::tie(y.y, y.x, y.instance);
        auto section = [](const Item &i) {
            return std::tuple{i.w * i.h >= 9, i.group, i.definition.value().starts_with("item.magazine."),
                              -(i.w * i.h)};
        };
        return section(x) < section(y);
    });
    using Mask = std::array<unsigned, shopRows>;
    std::vector<Mask> used(1);
    Pages pages(1);
    int lowerShelf = -1;
    for (int i : order) {
        const Item &d = items[i];
        if (d.w < 1 || d.h < 1 || d.w > width || d.h > height)
            continue;
        // Align bulky goods on one shelf if that still leaves space for them all.
        if (stock && d.w * d.h >= 9 && lowerShelf < 0 && pages.size() == 1) {
            int top = height;
            while (top > 0 && used[0][top - 1] == 0)
                --top;
            int sum = 0, maxH = 0;
            for (auto j : order)
                if (items[j].w * items[j].h >= 9) {
                    sum += items[j].w;
                    maxH = std::max(maxH, items[j].h);
                }
            lowerShelf = sum <= width && top + maxH <= height ? top : 0;
        }
        auto place = [&](std::size_t page) {
            auto &rows = used[page];
            for (int y = page == 0 ? std::max(0, lowerShelf) : 0; y <= height - d.h; ++y)
                for (int x = 0; x <= width - d.w; ++x) {
                    const unsigned bits = ((1u << d.w) - 1u) << x;
                    if (std::any_of(rows.begin() + y, rows.begin() + y + d.h,
                                    [&](auto n) { return (n & bits) != 0; }))
                        continue;
                    for (int r = y; r < y + d.h; ++r)
                        rows[r] |= bits;
                    pages[page].push_back({i, x, y});
                    return true;
                }
            return false;
        };
        std::size_t n = 0;
        while (n < pages.size() && !place(n))
            ++n;
        if (n == pages.size()) {
            used.emplace_back();
            pages.emplace_back();
            place(n);
        }
    }
    return pages;
}
struct Deal {
    UiMerchant::Request request;
    UiMerchant::Limit limit;
    Item item;
    bool replace{true};
    bool overflow{};
    std::string failure;
};
struct Session {
    bool black{}, stash{}, keyboard{}, waiting{}, pendingPage{};
    Group group{};
    int shopPage{}, storedPage{};
    Pages goods, owned;
    int cols{}, rows{};
    Key hover{}, pressed{}, back{};
    Uint64 hoverAt{}, switched{}, flashAt{};
    std::string profile;
    ProfileRevision revision{};
    UiLanguage language{};
    std::uint64_t cash{};
    bool initialized{};
    std::vector<Hit> hits;
    std::optional<Deal> deal;
    std::optional<UiMerchant::Request> last;
    std::map<AssetInstanceId, std::uint32_t> before;
    std::vector<AssetInstanceId> changed;
};
constexpr int maximumQuantity = 999;
constexpr Key ok{Control::Confirm}, field{Control::Field}, cancel{Control::Cancel};
} // namespace

struct UiMerchant::State : Session {
    SDL_Renderer *renderer{};
    UiMerchantPaint surface;
    UiMerchantIcons icons;
    UiDeploymentPaint paint;

    std::string_view label(std::string_view zh, std::string_view en) const { return tr(language, zh, en); }
    void clearInput() {
        pressed = {};
        hover = {};
        keyboard = false;
    }
    void change() {
        clearInput();
        deal.reset();
        last.reset();
        switched = SDL_GetTicks();
    }
    void arrange(View v) {
        goods = pack(v.data.stock[black], true, group);
        owned = pack(v.data.pockets[1].items, false, Group::All);
        shopPage = std::min(shopPage, int(goods.size()) - 1);
        storedPage = std::min(storedPage, int(owned.size()) - 1);
        if (pendingPage && last && revision != last->revision) {
            changed.clear();
            const auto &items = v.data.pockets[last->stash].items;
            for (const auto &item : items) {
                auto it = before.find(item.instance);
                if (item.definition == last->definition && (it == before.end() || it->second != item.count))
                    changed.push_back(item.instance);
            }
            if (stash && last->stash && !last->instance) {
                for (int n = 0; n < int(owned.size()); ++n)
                    if (std::any_of(owned[n].begin(), owned[n].end(),
                                    [&](Tile t) { return highlighted(items[t.index].instance); })) {
                        storedPage = n;
                        break;
                    }
            }
            pendingPage = false;
            before.clear();
        }
    }
    bool highlighted(AssetInstanceId id) const {
        return std::find(changed.begin(), changed.end(), id) != changed.end();
    }
    void sync(View v) {
        const auto &d = v.data;
        if (!initialized || profile != d.profile) {
            static_cast<Session &>(*this) = {};
            initialized = true;
            stash = !d.pockets[0].owner;
            profile = d.profile;
            language = d.language;
            cash = d.cash;
            revision = d.revision;
            arrange(v);
        } else if (revision != d.revision || language != d.language || cash != d.cash) {
            revision = d.revision;
            cash = d.cash;
            language = d.language;
            clearInput();
            if (!waiting)
                deal.reset();
            arrange(v);
        } else if (pendingPage && last && revision != last->revision)
            arrange(v);
        layout(v);
    }
    std::string error() const {
        auto &a = *deal;
        if (!a.failure.empty())
            return a.failure;
        const auto n = a.request.quantity;
        if (a.overflow)
            return std::string(label("数量不能超过 999", "Maximum 999"));
        if (!n)
            return std::string(label("数量至少为 1", "Minimum 1"));
        if (!a.item.blocked.empty())
            return a.item.blocked;
        if (!a.item.price)
            return std::string(label("不可出售", "Not for sale"));
        if (n > a.limit.maximum) {
            if (!a.limit.reason.empty())
                return a.limit.reason;
            return std::string(label("超出可交易数量", "Quantity unavailable"));
        }
        if (a.request.unitPrice > std::numeric_limits<std::uint64_t>::max() / n)
            return std::string(label("金额超限", "Amount too large"));
        return {};
    }
    void layout(View v, bool backdrop = false) {
        hits.clear();
        auto add = [&](Control c, int index, SDL_FRect r, bool enabled = true) {
            hits.push_back({{c, index}, r, enabled});
        };
        if (deal && !backdrop) {
            const auto n = deal->request.quantity, m = deal->limit.maximum;
            add(Control::Less, 0, {542, 323, 44, 44}, n > 1);
            add(Control::Field, 0, {591, 323, 114, 44});
            add(Control::More, 0, {710, 323, 44, 44}, n < m);
            add(Control::Max, 0, {760, 323, 50, 44}, m > 0);
            add(Control::Slider, 0, {468, 373, 344, 34}, m > 1);
            add(Control::Cancel, 0, {470, 450, 114, 44});
            add(Control::Confirm, 0, {596, 450, 214, 44}, error().empty());
            return;
        }
        for (int i = 0; i < 2; ++i)
            add(Control::Dealer, i, box(144 + i * 174, 122, 170, 56));
        add(Control::Services, 0, {490, 127, 44, 44});
        for (int i = 0; i < 2; ++i)
            add(Control::Pocket, i, box(676 + i * 110, 122, 108, 56));
        add(Control::Close, 0, {1088, 125, 46, 48});
        const bool paged = goods.size() > 1;
        const int pitch = paged ? 46 : 60;
        for (int i = 0; i < 6; ++i) {
            const auto &list = v.data.stock[black];
            bool available = i == 0 || std::any_of(list.begin(), list.end(),
                                                   [&](const auto &d) { return int(d.group) == i; });
            add(Control::GroupTab, i, box(157, 215 + pitch * i, 44, pitch - 4), available);
        }
        if (paged)
            for (int i = 0; i < 2; ++i)
                add(Control::StockPage, i, box(157, 492 + 44 * i, 44, 34),
                    i ? shopPage + 1 < int(goods.size()) : shopPage > 0);
        if (stash && owned.size() > 1)
            for (int i = 0; i < 2; ++i)
                add(Control::StashPage, i, box(920 + 100 * i, 128, 44, 44),
                    i ? storedPage + 1 < int(owned.size()) : storedPage > 0);
        for (auto t : goods[shopPage]) {
            auto &d = v.data.stock[black][t.index];
            add(Control::Buy, t.index, box(214 + t.x * cell, 213 + t.y * cell, d.w * cell, d.h * cell));
        }
        const auto &p = v.data.pockets[stash];
        cols = stash ? stashCols : p.cols;
        rows = stash ? stashRows : p.rows;
        auto addOwned = [&](int i, int x, int y) {
            auto &d = p.items[i];
            if (x < 0 || y < 0 || x + d.w > cols || y + d.h > rows)
                return;
            add(Control::Sell, i,
                box(906 - cols * 18 + x * cell, 393 - rows * 18 + y * cell, d.w * cell, d.h * cell));
        };
        if (stash) {
            for (auto t : owned[storedPage])
                addOwned(t.index, t.x, t.y);
        } else
            for (int i = 0; i < int(p.items.size()); ++i)
                addOwned(i, p.items[i].x, p.items[i].y);
    }
    const Item &row(View v, Key k) const {
        return k.kind == Control::Buy ? v.data.stock[black][k.index] : v.data.pockets[stash].items[k.index];
    }
    const Hit *find(Key k) const {
        auto it = std::find_if(hits.begin(), hits.end(), [&](const Hit &h) { return h.key == k; });
        return it == hits.end() ? nullptr : &*it;
    }
    Key at(Vec2 p) const {
        for (auto &h : hits)
            if (h.enabled && uiContains(h.r, p))
                return h.key;
        return deal && !uiContains(popup, p) ? Key{Control::Outside} : Key{};
    }
    void count(int n) {
        auto &a = *deal;
        a.request.quantity = std::clamp(n, 1, std::max(1, int(a.limit.maximum)));
        a.replace = true;
        a.overflow = false;
        a.failure.clear();
    }
    void slide(float x) {
        count(1 + int(std::round(std::clamp((x - 474) / 332.f, 0.f, 1.f) * (int(deal->limit.maximum) - 1))));
    }
    void limit(View v) {
        auto &a = *deal;
        a.limit = {};
        if (!a.item.blocked.empty() || !a.item.price)
            return;
        if (!a.request.instance && !stash && !a.request.owner) {
            a.limit.reason = label("未装备背包", "No backpack");
            return;
        }
        auto request = a.request;
        request.quantity = 1;
        if (v.query)
            a.limit = v.query(request);
        else
            a.limit.reason = label("暂时无法交易", "Unavailable");
        a.limit.maximum = std::min(a.limit.maximum, std::uint32_t(maximumQuantity));
        if (request.instance)
            a.limit.maximum = std::min(a.limit.maximum, a.item.count);
        else if (request.unitPrice > 0)
            a.limit.maximum =
                std::uint32_t(std::min<std::uint64_t>(a.limit.maximum, v.data.cash / request.unitPrice));
    }
    Result activate(View v, Key k) {
        auto h = find(k);
        if (k.kind != Control::Outside && (!h || !h->enabled))
            return {};
        const bool kb = keyboard;
        pressed = {};
        hover = {};
        switch (k.kind) {
        case Control::Dealer:
        case Control::GroupTab:
            change();
            if (k.kind == Control::Dealer) {
                black = k.index != 0;
                const auto &list = v.data.stock[black];
                if (std::none_of(list.begin(), list.end(), [&](const auto &d) { return d.group == group; }))
                    group = Group::All;
            } else
                group = Group(k.index);
            shopPage = 0;
            arrange(v);
            break;
        case Control::Pocket:
            change();
            stash = k.index != 0;
            break;
        case Control::StockPage:
            shopPage += k.index ? 1 : -1;
            change();
            break;
        case Control::StashPage:
            storedPage += k.index ? 1 : -1;
            change();
            break;
        case Control::Buy:
        case Control::Sell: {
            const auto &d = row(v, k);
            back = k;
            last.reset();
            Request r{d.definition,        d.instance, stash, v.data.pockets[stash].owner, 1,
                      d.price.value_or(0), revision,   black};
            deal = Deal{r, {}, d};
            limit(v);
            if (d.instance)
                count(int(std::min<std::uint32_t>(maximumQuantity, d.count)));
            k = field;
            break;
        }
        case Control::Cancel:
        case Control::Outside:
            deal.reset();
            k = back;
            break;
        case Control::Less:
            count(int(deal->request.quantity) - 1);
            break;
        case Control::More:
            count(int(deal->request.quantity) + 1);
            break;
        case Control::Max:
            count(int(deal->limit.maximum));
            break;
        case Control::Field:
            deal->replace = true;
            break;
        case Control::Confirm:
            limit(v);
            if (error().empty()) {
                before.clear();
                changed.clear();
                for (const auto &item : v.data.pockets[stash].items)
                    if (item.definition == deal->request.definition)
                        before[item.instance] = item.count;
                waiting = true;
                return {Action::Trade, deal->request};
            }
            break;
        case Control::Close:
            return {Action::Close, {}};
        case Control::Services:
            return {Action::Services, {}};
        default:
            break;
        }
        layout(v);
        if (kb) {
            keyboard = true;
            auto target = find(k);
            hover = target && target->enabled ? k : deal ? field : Key{};
        }
        return {};
    }
    void navigate(SDL_Keycode code, bool reverse);
    void chrome(const Hit &);
    void tile(View, const Hit &, const Art &);
    void tip(View, const Hit &);
    void dialog(View);
    void rim(SDL_FRect r, SDL_Color c) {
        const float l = std::min(12.f, std::min(r.w, r.h) * .26f);
        for (int i : {0, 1})
            for (int j : {0, 1}) {
                paint.fill({r.x + i * (r.w - l), r.y + j * (r.h - 2), l, 2}, c);
                paint.fill({r.x + i * (r.w - 2), r.y + j * (r.h - l), 2, l}, c);
            }
    }
};

UiMerchant::UiMerchant() : state_(std::make_unique<State>()) {}
UiMerchant::~UiMerchant() = default;
bool UiMerchant::init(SDL_Renderer *r, const std::filesystem::path &root) {
    release();
    auto &s = *state_;
    if (!r || !s.paint.init(r, root) || !s.surface.init(r) || !s.icons.init(r)) {
        release();
        return false;
    }
    s.renderer = r;
    return true;
}
void UiMerchant::drawFallback(const ItemDefinition &def, ItemOrientation orientation, SDL_FRect bounds) {
    state_->icons.item(describeMerchantItem(def,UiLanguage::SimplifiedChinese,orientation),bounds);
}
void UiMerchant::release() {
    state_ = std::make_unique<State>();
}
void UiMerchant::reset() {
    static_cast<Session &>(*state_) = {};
}
void UiMerchant::cancelPointer() {
    state_->clearInput();
}
bool UiMerchant::dialogOpen() const {
    return state_->deal.has_value();
}
void UiMerchant::finish(bool success, std::string_view message) {
    auto &s = *state_;
    if (!s.waiting || !s.deal)
        return;
    s.clearInput();
    s.waiting = false;
    if (success) {
        s.last = s.deal->request;
        s.flashAt = SDL_GetTicks();
        s.pendingPage = true;
        s.deal.reset();
    } else {
        s.deal->failure =
            message.empty() ? std::string(s.label("交易失败", "Trade failed")) : std::string(message);
    }
}

void UiMerchant::State::navigate(SDL_Keycode code, bool reverse) {
    const auto *from = find(hover);
    if (!from || code == SDLK_TAB) {
        int start = from ? int(from - hits.data()) : reverse ? 0 : -1;
        for (int n = 1; n <= int(hits.size()); ++n) {
            const auto &h = hits[(start + (reverse ? -n : n) + int(hits.size())) % int(hits.size())];
            if (h.enabled) {
                hover = h.key;
                return;
            }
        }
        return;
    }
    const bool horizontal = code == SDLK_LEFT || code == SDLK_RIGHT;
    const float sign = code == SDLK_LEFT || code == SDLK_UP ? -1.f : 1.f;
    float best = std::numeric_limits<float>::max();
    for (auto &h : hits) {
        if (!h.enabled)
            continue;
        float dx = h.r.x + h.r.w * .5f - from->r.x - from->r.w * .5f,
              dy = h.r.y + h.r.h * .5f - from->r.y - from->r.h * .5f;
        float dist = sign * (horizontal ? dx : dy), cross = std::abs(horizontal ? dy : dx);
        if (dist <= 0)
            continue;
        float score = dist + 2.3f * cross;
        if (score < best) {
            hover = h.key;
            best = score;
        }
    }
}

UiMerchant::Result UiMerchant::pointer(View v, const Event &event) {
    auto &s = *state_;
    if (v.busy || s.waiting || event.kind == Pointer::Cancel) {
        s.clearInput();
        return {};
    }
    s.sync(v);
    auto k = s.at(event.position);
    if (s.hover != k || s.keyboard)
        s.hoverAt = SDL_GetTicks();
    s.keyboard = false;
    s.hover = k;
    if (event.kind == Pointer::Wheel) {
        s.pressed = {};
        if (!event.delta)
            return {};
        int dir = event.delta > 0 ? 1 : -1;
        if (s.deal) {
            if (uiContains(popup, event.position))
                s.count(int(s.deal->request.quantity) + dir);
            return {};
        }
        if (uiContains(shelf, event.position))
            return s.activate(v, {Control::StockPage, dir > 0});
        if (uiContains({676, 122, 460, 476}, event.position) && s.stash)
            return s.activate(v, {Control::StashPage, dir > 0});
        if (uiContains({154, 209, 50, 368}, event.position)) {
            for (int i = int(s.group) + dir; i >= 0 && i < 6; i += dir) {
                Key key{Control::GroupTab, i};
                if (auto h = s.find(key); h && h->enabled)
                    return s.activate(v, key);
            }
        }
        return {};
    }
    if (event.kind == Pointer::Down)
        s.pressed = k;
    if (s.pressed.kind == Control::Slider && s.deal) {
        s.slide(event.position.x);
        if (event.kind == Pointer::Up)
            s.pressed = {};
        return {};
    }
    if (event.kind == Pointer::Move && s.pressed != k)
        s.pressed = {};
    if (event.kind == Pointer::Up) {
        const auto prev = std::exchange(s.pressed, Key{});
        if (k == prev && k.kind != Control::None)
            return s.activate(v, k);
    }
    return {};
}
UiMerchant::Result UiMerchant::key(View v, SDL_Keycode code, bool repeat, bool shift) {
    auto &s = *state_;
    if (v.busy || s.waiting)
        return {};
    s.sync(v);
    s.pressed = {};
    s.keyboard = true;
    if (code == SDLK_ESCAPE) {
        if (repeat)
            return {};
        return s.deal ? s.activate(v, cancel) : Result{Action::Close, {}};
    }
    const bool enter = code == SDLK_RETURN || code == SDLK_KP_ENTER;
    const bool arrow = code == SDLK_RIGHT || code == SDLK_LEFT || code == SDLK_UP || code == SDLK_DOWN;
    if (s.deal) {
        auto &a = *s.deal;
        if (code == SDLK_KP_0)
            code = SDLK_0;
        else if (code >= SDLK_KP_1 && code <= SDLK_KP_9)
            code = SDLK_1 + (code - SDLK_KP_1);
        if ((code >= SDLK_0 && code <= SDLK_9) || code == SDLK_BACKSPACE || code == SDLK_DELETE) {
            auto &n = a.request.quantity;
            if (code == SDLK_DELETE)
                n = 0;
            else if (code == SDLK_BACKSPACE)
                n /= 10;
            else {
                const auto value = (a.replace ? 0U : n) * 10U + (code - SDLK_0);
                if (value > maximumQuantity) {
                    a.overflow = true;
                    a.replace = true;
                    s.hover = field;
                    return {};
                }
                n = value;
            }
            a.failure.clear();
            a.overflow = false;
            a.replace = false;
            s.hover = field;
            return {};
        }
        if (arrow || code == SDLK_HOME || code == SDLK_END || code == SDLK_PLUS || code == SDLK_MINUS ||
            code == SDLK_EQUALS || code == SDLK_KP_MINUS || code == SDLK_KP_PLUS) {
            const int dir =
                code == SDLK_LEFT || code == SDLK_DOWN || code == SDLK_MINUS || code == SDLK_KP_MINUS ? -1
                                                                                                      : 1;
            s.count(code == SDLK_HOME  ? 1
                    : code == SDLK_END ? int(a.limit.maximum)
                                       : int(a.request.quantity) + dir);
            s.hover = field;
            return {};
        }
        if (enter && (s.hover == field || s.hover.kind == Control::Slider || s.hover.kind == Control::None))
            return repeat ? Result{} : s.activate(v, ok);
    }
    if (enter || code == SDLK_SPACE)
        return repeat || s.hover.kind == Control::Outside ? Result{} : s.activate(v, s.hover);
    if (!s.deal && (code == SDLK_PAGEDOWN || code == SDLK_PAGEUP)) {
        bool right = s.stash && (s.hover.kind == Control::Sell || s.hover.kind == Control::StashPage ||
                                 s.goods.size() == 1);
        return s.activate(v, {right ? Control::StashPage : Control::StockPage, code == SDLK_PAGEDOWN});
    }
    if (code == SDLK_TAB || arrow)
        s.navigate(code, shift);
    return {};
}

namespace {
constexpr std::array<std::string_view, 6> zhGroup{"全部", "医疗", "工具", "弹药", "装备", "配件"};
constexpr std::array<std::string_view, 6> enGroup{"All", "Medical", "Tools", "Ammo", "Gear", "Parts"};
} // namespace
void UiMerchant::State::chrome(const Hit &h) {
    const auto [kind, i] = h.key;
    const SDL_FRect r = h.r;
    bool hot = hover == h.key;
    SDL_Color on = hot ? white : muted;
    const int x = int(r.x), y = int(r.y), cx = x + int(r.w) / 2, cy = y + int(r.h) / 2;
    switch (kind) {
    case Control::Dealer: {
        const bool selected = black == bool(i);
        if (selected || hot) {
            paint.fill(r, selected ? rgb(i ? 0x392624 : 0x363024) : rgb(0x2b2d29));
            paint.fill(box(x, 175, 170, 3), selected ? (i ? rgb(0xd38362) : gold) : muted);
        }
        paint.fill(box(x + 6, y + 5, 44, 44), selected ? rgb(i ? 0x81483a : 0x775c3a) : rgb(0x262a28));
        paint.edge(box(x + 6, y + 5, 44, 44), selected ? rgb(0xae8c61) : rgb(0x515047));
        surface.portrait(i != 0, x + 6, y + 5);
        if (!selected && !hot)
            paint.fill(box(x + 6, y + 5, 44, 44), rgb(0x121413, 60));
        paint.text(box(x + 63, y + 6, 102, 46),
                   i ? label("黑市商人", "Black Market") : label("普通商人", "Trader"), 20, rgb(0x0d0d0b));
        paint.text(box(x + 62, y + 4, 102, 46),
                   i ? label("黑市商人", "Black Market") : label("普通商人", "Trader"), 20,
                   selected ? white : on);
        break;
    }
    case Control::Services:
        for (int dx : {-8, 0, 8})
            paint.fill(box(cx + dx - 2, cy - 2, 4, 4), hot ? gold : muted);
        break;
    case Control::Pocket: {
        bool selected = stash == bool(i);
        if (selected || hot) {
            paint.fill(r, rgb(selected ? 0x30312b : 0x262825));
            paint.fill(box(x, 175, 108, 3), selected ? gold : muted);
        }
        surface.glyph(i ? Glyph::Stash : Glyph::Bag, x + 27, 149, selected ? gold : on);
        paint.text(box(x + 47, y + 6, 58, 46), i ? label("仓库", "Stash") : label("背包", "Bag"), 20,
                   rgb(0x0d0d0b));
        paint.text(box(x + 46, y + 4, 58, 46), i ? label("仓库", "Stash") : label("背包", "Bag"), 20,
                   selected ? white : on);
        break;
    }
    case Control::Close:
        surface.glyph(Glyph::Close, cx, cy, hot ? gold : muted);
        break;
    case Control::GroupTab: {
        bool selected = int(group) == i;
        if (selected || hot)
            paint.fill(r, rgb(selected ? 0x493c29 : 0x393931));
        if (selected) {
            paint.fill(box(x, y, 3, int(r.h)), gold);
            paint.fill(box(x + 3, y, 41, 1), rgb(0x786045));
        }
        if (i < 5)
            paint.fill(box(x + 8, y + int(r.h) + 1, 28, 1), rgb(0x43453e));
        surface.glyph(Glyph(i), cx, cy, selected ? gold : h.enabled ? on : rgb(0x625f56));
        break;
    }
    case Control::StockPage:
    case Control::StashPage: {
        for (int j = -4; j <= 4; ++j) {
            int off = (2 - std::abs(j)) * (i ? 2 : -2);
            bool vertical = kind == Control::StockPage;
            paint.fill(box(cx + (vertical ? j * 2 : off), cy + (vertical ? off : j * 2), 3, 3),
                       h.enabled ? gold : rgb(0x666359));
        }
        break;
    }
    case Control::Buy:
    case Control::Sell:
        return;
    default:
        return;
    }
    if (h.key == pressed)
        paint.fill(r, rgb(0x12120e, 66));
    if (hot && keyboard)
        rim(inset(r, 1), gold);
}
void UiMerchant::State::tile(View v, const Hit &h, const Art &art) {
    const auto &d = row(v, h.key);
    const bool own = h.key.kind == Control::Sell;
    auto r = h.r;
    if (d.w > 1 || d.h > 1) {
        paint.fill(inset(r, 1), rgb(own ? (stash ? 0x303431 : 0x343229) : 0x31302a));
        for (int i = 1; i < d.w; ++i)
            for (float y : {r.y, r.y + r.h - 5})
                paint.fill({r.x + i * cell - 1, y, 1, 5}, rgb(0x746e5b, 144));
        for (int i = 1; i < d.h; ++i)
            for (float x : {r.x, r.x + r.w - 5})
                paint.fill({x, r.y + i * cell - 1, 5, 1}, rgb(0x746e5b, 144));
    }
    bool focus = h.key == hover || (deal && h.key == back);
    if (focus)
        paint.fill(inset(r, 1), rgb(0xedbe62, h.key == pressed ? 54 : 24));
    if (!art || !art(d, inset(r, std::max(3.f, std::round(std::min(r.w, r.h) * .049f)))))
        icons.item(d, r);
    if (own && d.count > 1) {
        const auto n = std::to_string(d.count);
        auto b = SDL_FRect{r.x + 2, r.y + r.h - 17, r.w - 5, 17};
        paint.text({b.x + 1, b.y + 1, b.w, b.h}, n, 14, rgb(0x0b0908), Align::Right);
        paint.text(b, n, 14, white, Align::Right);
    }
    if (focus)
        rim(inset(r, 1), keyboard ? gold : rgb(0xd2bd94));
    if (last && own && last->stash == stash && SDL_GetTicks() - flashAt < 900 && highlighted(d.instance))
        rim(inset(r, 1), rgb(0xbbd89b));
}
void UiMerchant::State::tip(View v, const Hit &h) {
    if (h.key.kind == Control::GroupTab || h.key.kind == Control::Services) {
        auto title = h.key.kind == Control::Services ? label("其他服务", "Services")
                                                     : label(zhGroup[h.key.index], enGroup[h.key.index]);
        SDL_FRect r = h.key.kind == Control::Services ? SDL_FRect{455, 179, 112, 36}
                                                      : SDL_FRect{208, h.r.y + 8, 90, 36};
        paint.fill(r, rgb(0x1c201f));
        paint.edge(r, rgb(0x615b4b));
        paint.text(inset(r, 5), title, 16, white, Align::Center);
        return;
    }
    if (!isItem(h.key))
        return;
    const auto &d = row(v, h.key);
    const int w = 252, ht = 114;
    int x = int(h.r.x + h.r.w + 10), y = std::clamp(int(h.r.y), 20, 690 - ht);
    if (x + w > 1252)
        x = int(h.r.x) - w - 10;
    const bool selling = h.key.kind == Control::Sell;
    SDL_FRect r = box(x, y, w, ht);
    paint.fill(box(x + 4, y + 6, w, ht), rgb(0x080807, 122));
    paint.fill(r, rgb(0x1c201f));
    paint.edge(r, rgb(0x615b4b), 2);
    paint.fill(box(x + 1, y + 2, 4, ht - 4), selling ? rgb(0xa6bb8d) : gold);
    paint.text(box(x + 16, y + 7, 172, 33), d.name, 18, white);
    paint.text(box(x + w - 60, y + 7, 44, 33), std::to_string(d.w) + "×" + std::to_string(d.h), 16, muted,
               Align::Right);
    paint.text(box(x + 16, y + 38, w - 32, 32), d.blocked.empty() ? d.description : d.blocked, 16,
               d.blocked.empty() ? rgb(0xc5bcab) : red);
    paint.fill(box(x + 16, y + 75, w - 32, 1), rgb(0x554f41));
    paint.text(box(x + 16, y + 77, 114, 33),
               selling ? label("回收单价", "Sell price") : label("单价", "Unit price"), 16, muted);
    if (d.price)
        surface.glyph(Glyph::Cash, x + w - 93, y + 94, gold);
    paint.text(box(x + w - 77, y + 77, 60, 33), d.price ? std::to_string(*d.price) : "—", 18, gold,
               Align::Right);
}
void UiMerchant::State::dialog(View v) {
    auto &a = *deal;
    const auto &d = a.item;
    const auto &r = a.request;
    const auto n = r.quantity;
    const bool selling = r.instance != 0;
    auto issue = error();
    bool busy = v.busy || waiting;
    bool invalid = busy || !issue.empty();
    std::uint64_t total =
        n && r.unitPrice > std::numeric_limits<std::uint64_t>::max() / n ? 0 : r.unitPrice * n;
    paint.fill({0, 0, 1280, 720}, rgb(0x090a0b, 191));
    paint.fill(popup, rgb(0x242726));
    paint.edge(popup, rgb(0x615b4b), 2);
    paint.fill({452, 210, 376, 3}, rgb(selling ? 0x8b9d78 : 0xb4844d));
    paint.text({556, 223, 253, 37}, d.name, 20, white);
    paint.text({556, 263, 70, 28}, selling ? label("回收单价", "Sell price") : label("单价", "Unit"), 16,
               muted);
    surface.glyph(Glyph::Cash, 640, 278, gold);
    paint.text({662, 263, 142, 28}, d.price ? std::to_string(*d.price) : "—", 18, gold);
    if (selling && (d.attachments || d.batteries)) {
        const std::string notice = std::string(label("一并出售", "Also sold")) +
            std::string("  ") + std::string(label("配件 ", "Parts ")) + std::to_string(d.attachments) +
            "  /  " + std::string(label("电池 ", "Cells ")) + std::to_string(d.batteries);
        paint.fill({452, 171, 376, 36},rgb(0x332b22));
        paint.text({464, 171, 352, 36},notice,15,gold,Align::Center);
    }
    paint.fill({470, 307, 340, 1}, rgb(0x4f4e42));
    bool units = d.definition.value().starts_with("item.ammunition.");
    paint.text({470, 323, 68, 44}, units ? label("数量(发)", "Rounds") : label("数量", "Qty"), 16, white);
    for (const auto &h : hits) {
        const auto rect = h.r;
        const auto k = h.key;
        bool hot = k == hover;
        const bool enabled = h.enabled && !busy;
        const auto color = enabled ? white : rgb(0x858479);
        if (k == field) {
            paint.fill(rect, rgb(0x161918));
            paint.edge(rect, hot || keyboard ? gold : rgb(0x575549), 2);
            paint.text(rect, a.overflow ? "999+" : std::to_string(n), 20, a.overflow ? red : white,
                       Align::Center);
            continue;
        }
        if (k.kind == Control::Slider) {
            const int pos = std::lround(
                332 * std::clamp((int(n) - 1) / float(std::max(1, int(a.limit.maximum) - 1)), 0.f, 1.f));
            paint.fill({474, 388, 332, 5}, rgb(0x131514));
            paint.fill(box(474, 388, pos, 5), rgb(0xbd9055));
            paint.fill(box(468 + pos, 381, 12, 19), enabled ? (hot ? white : gold) : rgb(0x6d6859));
            if (hot && keyboard)
                rim(rect, gold);
            continue;
        }
        paint.fill(rect, !enabled  ? rgb(0x292b29)
                         : k == ok ? rgb(hot ? 0xa75439 : 0x89412e)
                                   : rgb(hot ? 0x47463c : 0x343733));
        paint.edge(rect, k == ok && enabled ? rgb(0xc2815b) : rgb(0x52554d));
        if (hot && enabled)
            rim(rect, gold);
        if (k == pressed)
            paint.fill(rect, rgb(0, 60));
        if (k == ok) {
            paint.text({614, 451, 60, 42}, selling ? label("出售", "Sell") : label("购买", "Buy"), 18, color);
            if (d.price)
                surface.glyph(Glyph::Cash, 690, 472, color);
            paint.text({710, 451, 86, 42}, d.price ? (selling ? "+" : "") + std::to_string(total) : "—", 18,
                       color, Align::Right);
        } else if (k == cancel)
            paint.text(rect, label("取消", "Cancel"), 18, color, Align::Center);
        else if (k.kind == Control::Max)
            paint.text(rect, label("最大", "Max"), 16, color, Align::Center);
        else {
            paint.fill({rect.x + 14, 343, 16, 4}, color);
            if (k.kind == Control::More)
                paint.fill({rect.x + 20, 337, 4, 16}, color);
        }
    }
    if (invalid)
        paint.text({470, 409, 340, 33}, busy ? label("结算中", "Processing") : std::string_view(issue), 16,
                   busy ? muted : red);
    else {
        surface.glyph(stash ? Glyph::Stash : Glyph::Bag, 482, 426, muted);
        paint.text({502, 409, 110, 33}, stash ? label("仓库", "Stash") : label("背包", "Bag"), 16, muted);
        surface.glyph(Glyph::Cash, 631, 426, muted);
        paint.text({649, 409, 63, 33}, std::to_string(cash), 16, muted, Align::Right);
        paint.glyph("next", 733, 426, 16, muted);
        paint.text({750, 409, 60, 33}, std::to_string(selling ? cash + total : cash - total), 18, white,
                   Align::Right);
    }
}

bool UiMerchant::draw(View v, const Art &art) {
    auto &s = *state_;
    if (!s.renderer)
        return false;
    s.sync(v);
    const auto &p = v.data.pockets[s.stash];
    auto *renderer = s.renderer;
    SDL_BlendMode blend{};
    Uint8 r{}, g{}, b{}, a{};
    SDL_GetRenderDrawBlendMode(renderer, &blend);
    SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const bool drawn = s.surface.background(s.stash, s.cols, s.rows);
    if (drawn) {
        const auto t = SDL_GetTicks();
        s.surface.glyph(Glyph::Cash, 553, 150, gold);
        s.paint.text({571, 129, 67, 41}, std::to_string(s.cash), 22, gold, Align::Right);
        if (s.stash && s.owned.size() > 1)
            s.paint.text({962, 132, 61, 36},
                         std::to_string(s.storedPage + 1) + " / " + std::to_string(s.owned.size()), 16, white,
                         Align::Center);
        if (!s.stash) {
            s.paint.text({796, 216, p.owner ? 137.f : 220.f, 32}, p.name, 16, white);
            if (p.owner)
                s.paint.text({940, 216, 75, 32},
                             std::to_string(p.used) + " / " + std::to_string(p.cols * p.rows), 16, muted,
                             Align::Right);
        }
        if (s.goods.size() > 1)
            s.paint.text({157, 523, 44, 17},
                         std::to_string(s.shopPage + 1) + "/" + std::to_string(s.goods.size()), 14, white,
                         Align::Center);
        // Draw the underlying view while the modal owns all hit testing.
        if (s.deal)
            s.layout(v, true);
        for (auto &h : s.hits) {
            if (isItem(h.key))
                s.tile(v, h, art);
            else
                s.chrome(h);
        }
        if (s.switched && t - s.switched < 115)
            s.paint.fill(shelf, rgb(0x181a18, Uint8(70 * (115 - t + s.switched) / 115)));
        if (s.last && t - s.flashAt < 1200) {
            auto &rec = *s.last;
            const int lift = int(8 * (t - s.flashAt) / 1200);
            s.paint.text(box(514, 99 - lift, 124, 20),
                         (rec.instance ? "+" : "-") + std::to_string(rec.unitPrice * rec.quantity), 16,
                         rec.instance ? rgb(0xb8d196) : red, Align::Right);
        }
        if (s.deal) {
            s.layout(v);
            s.dialog(v);
            const auto &d = s.deal->item;
            if (!art || !art(d, {468, 224, 70, 70}))
                s.icons.item(d, {464, 220, 78, 78});
        } else if (!v.busy && (s.keyboard || t - s.hoverAt >= 175)) {
            if (auto hit = s.find(s.hover))
                s.tip(v, *hit);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, blend);
    SDL_SetRenderDrawColor(renderer, r, g, b, a);
    return drawn;
}

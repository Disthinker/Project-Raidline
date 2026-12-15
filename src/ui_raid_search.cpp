#include "ui_raid_search.h"

#include "ui_text_renderer.h"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace ui_raid_search {
namespace {
constexpr int fontSize = 18;
constexpr float line = 29, gap = 12, edge = 6;
constexpr SDL_Color ready{232, 228, 219, 255}, focused{247, 213, 149, 255},
    searched{177, 177, 171, 255}, unavailable{243, 153, 124, 255},
    ink{16, 15, 14, 219};

struct PixelStyle {
    UiTextRenderer& text;
    bool before;
    explicit PixelStyle(UiTextRenderer& t) : text(t), before(t.pixelStyle()) { text.setPixelStyle(true); }
    ~PixelStyle() { text.setPixelStyle(before); }
};

bool valid(SDL_FRect r) {
    return r.w > 0 && r.h > 0 && std::isfinite(r.x) && std::isfinite(r.y) &&
           std::isfinite(r.w) && std::isfinite(r.h);
}

struct Prompt {
    std::string_view action, note;
    bool opened;
};

Prompt prompt(const Row& row, bool zh) {
    if (row.choice.action == Action::Pick) return {zh ? "撬锁" : "Pick lock", {}, false};
    if (row.choice.action == Action::Unlock) return {zh ? "开锁" : "Unlock", {}, false};
    const bool opened = row.state ? *row.state != SearchState::Unsearched : row.searched;
    std::string_view note;
    if (row.state == SearchState::Empty && row.emptiedByTransfer)
        note = zh ? "空" : "Empty";
    return {zh ? "搜索" : "Search", note, opened};
}

std::string_view keyName(const Row& row, bool zh) {
    if (!row.missingTool) return "[F]";
    if (row.choice.action == Action::Pick) return zh ? "缺工具" : "No tool";
    return zh ? "缺钥匙" : "No key";
}

// Keep the list stationary as focus moves between nearby rows. Its position
// depends on the visible group, not on the number of actions per object.
SDL_FRect place(SDL_FRect anchor, SDL_FRect view, SDL_FRect avatar, float w, float h) {
    const float left = view.x + edge, top = view.y + edge;
    const float right = view.x + view.w - edge, bottom = view.y + view.h - edge;
    if (w > right-left || h > bottom-top) return {};
    const float x = std::clamp(anchor.x + (anchor.w-w)*.5f, left, right-w);
    const float y = anchor.y - h - 14.f;
    const float below = anchor.y + anchor.h + 24.f;
    const SDL_FRect above{x, std::clamp(y < top ? below : y, top, bottom-h), w, h};
    const auto clear = [&](const SDL_FRect& r) { return !SDL_HasRectIntersectionFloat(&r, &anchor); };
    const SDL_FRect label = uiFinalWorldLabelBounds(above, avatar, view, clear);
    if (clear(label)) return label;
    const float sideY = std::clamp(anchor.y, top, bottom-h);
    for (float side : {anchor.x+anchor.w+12, anchor.x-w-12}) {
        const SDL_FRect beside{side, sideY, w, h};
        if (side >= left && side+w <= right && !SDL_HasRectIntersectionFloat(&beside,&avatar))
            return beside;
    }
    return label;
}

// Draw only a glyph outline. Do not obscure the ground between rows.
void caption(SDL_Renderer* r, UiTextRenderer& text, SDL_FRect b, std::string_view str,
             SDL_Color color, UiTextAlign align = UiTextAlign::Left) {
    if (str.empty() || b.w <= 0) return;
    const UiTextStyle style{fontSize, align, 1};
    SDL_SetRenderDrawColor(r, ink.r, ink.g, ink.b, ink.a);
    for (auto delta : {SDL_FPoint{1,0}, SDL_FPoint{-1,0}, SDL_FPoint{0,1}, SDL_FPoint{0,-1}})
        text.renderBox(r, {b.x+delta.x, b.y+delta.y, b.w, b.h}, str, style);
    SDL_SetRenderDrawColor(r, color.r, color.g, color.b, color.a);
    text.renderBox(r, b, str, style);
}
} // namespace

std::optional<Choice> select(std::span<const Row> rows, std::optional<Choice> current, int steps) {
    if (rows.empty()) return {};
    const auto n = static_cast<std::int64_t>(rows.size());
    const auto it = current ? std::ranges::find(rows, *current, &Row::choice) : rows.end();
    const auto index = it == rows.end() ? 0 : it-rows.begin();
    return rows[static_cast<std::size_t>(((index+steps)%n+n)%n)].choice;
}

Menu layout(UiTextRenderer& text, std::span<const Row> rows,
            Choice selected, SDL_FRect viewport, SDL_FRect avatar) {
    const auto it = std::ranges::find(rows, selected, &Row::choice);
    if (it == rows.end() || !valid(viewport) || !valid(it->bounds) ||
        !SDL_HasRectIntersectionFloat(&it->bounds, &viewport)) return {};
    const PixelStyle style(text);
    const bool zh = text.language() == UiLanguage::SimplifiedChinese;
    Menu result;
    const int limit = std::min(6, static_cast<int>((viewport.h-2*edge)/line));
    if (limit < 1) return {};
    result.count = std::min(limit,static_cast<int>(rows.size()));

    float names = 0;
    SDL_FRect group = it->bounds;
    for (const Row& row : rows) {
        if (!valid(row.bounds)) return {};
        const float right = std::max(group.x+group.w, row.bounds.x+row.bounds.w);
        const float bottom = std::max(group.y+group.h, row.bounds.y+row.bounds.h);
        group.x = std::min(group.x, row.bounds.x);
        group.y = std::min(group.y, row.bounds.y);
        group.w = right-group.x;
        group.h = bottom-group.y;
        result.showNames |= row.choice.target != selected.target;
        result.keyWidth = std::max(result.keyWidth,text.measure(keyName(row,zh),fontSize));
        const auto label = prompt(row,zh);
        result.actionWidth = std::max(result.actionWidth,text.measure(label.action,fontSize));
        if (!label.note.empty())
            result.noteWidth = std::max(result.noteWidth,text.measure(label.note,fontSize));
        names = std::max(names,text.measure(row.name,fontSize));
    }
    result.keyWidth = std::ceil(result.keyWidth)+2;
    result.actionWidth = std::ceil(result.actionWidth)+2;
    const float nameMin = gap + 2*fontSize;
    float base = result.keyWidth + gap + result.actionWidth;
    if (result.noteWidth > 0) {
        result.noteWidth = std::ceil(result.noteWidth)+2;
        const float full = base + gap + result.noteWidth;
        if (full + 2*edge + (result.showNames ? nameMin : 0.f) <= viewport.w) {
            base = full;
        } else {
            result.compact = true;
            result.noteWidth = 0;
            // Keep the action visible. Only the stock note moves to the next line.
            result.count = std::min(result.count, static_cast<int>((viewport.h-2*edge)/(2*line)));
            if (result.count < 1) return {};
        }
    }
    if (viewport.w < base+2*edge) return {};
    result.showNames &= viewport.w >= base + 2*edge + nameMin;
    const float w = result.showNames ? std::min(viewport.w-2*edge,base+gap+std::min(248.f,std::ceil(names)+2)) : base;
    // Tight interior viewports can force the group below the top edge.
    // Scroll the visible rows before allowing a label to cross an object or its floor mark.
    SDL_FRect protectedArea = group;
    protectedArea.h += 18;
    for (; result.count>0; --result.count) {
        result.bounds = place(group,viewport,avatar,w,line*result.count*(result.compact ? 2.f : 1.f));
        if (!valid(result.bounds)) continue;
        if (!SDL_HasRectIntersectionFloat(&result.bounds,&protectedArea) &&
            (!valid(avatar) || !SDL_HasRectIntersectionFloat(&result.bounds,&avatar))) break;
        if (result.count==1) break;
    }
    if (!result.count) return {};
    result.first = std::clamp(static_cast<int>(it-rows.begin())-result.count/2, 0,
                              static_cast<int>(rows.size())-result.count);
    return result;
}

void drawWorld(SDL_Renderer* r, UiTextRenderer& text, std::span<const Row> rows,
               Choice selected, SDL_FRect viewport, SDL_FRect avatar, Feedback feedback) {
    if (!r || !valid(viewport)) return;
    const auto it = std::ranges::find(rows, selected, &Row::choice);
    if (it == rows.end() || !valid(it->bounds) ||
        !SDL_HasRectIntersectionFloat(&it->bounds,&viewport)) return;
    const PixelStyle style(text);
    SDL_FColor old{};
    SDL_BlendMode blend{};
    SDL_GetRenderDrawColorFloat(r,&old.r,&old.g,&old.b,&old.a);
    SDL_GetRenderDrawBlendMode(r,&blend);
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);

    const bool picking = selected.action == Action::Pick;
    const bool failed = picking && feedback.phase == Phase::Failed;
    detail::drawCorners(r,it->bounds,failed);
    if (selected.action != Action::Search && !it->missingTool &&
        (feedback.phase == Phase::Holding || failed)) {
        const SDL_FRect area = place(it->bounds,viewport,avatar,picking?128.f:76.f,76);
        if (valid(area))
            detail::drawLock(r,{area.x+38,area.y+38},selected.action,feedback);
    } else {
        const Menu menu = layout(text,rows,selected,viewport,avatar);
        const bool zh = text.language() == UiLanguage::SimplifiedChinese;
        for (int n=0; n<menu.count; ++n) {
            const Row& row = rows[menu.first+n];
            const bool active = row.choice == selected;
            const auto label = prompt(row,zh);
            const SDL_Color color = label.opened ? searched : !active ? ready :
                row.missingTool ? unavailable : focused;
            const float y = std::round(menu.bounds.y + n*line*(menu.compact ? 2.f : 1.f) + (line-fontSize)*.5f);
            float x = menu.bounds.x;
            const float key = menu.keyWidth, action = menu.actionWidth;
            if (active)
                caption(r,text,{x,y,key,line},keyName(row,zh),color,UiTextAlign::Right);
            x += key + gap;
            caption(r,text,{x,y,action,line},label.action,color);
            x += action + gap;
            const float end = menu.bounds.x+menu.bounds.w;
            if (menu.showNames)
                caption(r,text,{x,y,end-x-(menu.noteWidth>0 ? gap+menu.noteWidth : 0.f),line},row.name,color);
            if (!label.note.empty()) {
                const SDL_FRect note = menu.compact
                    ? SDL_FRect{menu.bounds.x,y+line,menu.bounds.w,line}
                    : SDL_FRect{end-menu.noteWidth,y,menu.noteWidth,line};
                caption(r,text,note,label.note,color,menu.compact ? UiTextAlign::Right : UiTextAlign::Left);
            }
        }
    }
    SDL_SetRenderDrawColorFloat(r,old.r,old.g,old.b,old.a);
    SDL_SetRenderDrawBlendMode(r,blend);
}
} // namespace ui_raid_search

#pragma once

#include "enemy.h"
#include "ui_raid_visibility_v6.h"
#include "app_view_support.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace raidline::view {
// Samples are on the same world plane as the observation query. Height is
// independent of the shared walking atlas and the 40 x 50 combat rectangle.
struct TownActorMask {
    static constexpr int cell = 2;
    static constexpr int width = static_cast<int>(kEnemySpriteWidth);
    static constexpr int height = static_cast<int>(kEnemySpriteHeight);
    std::array<int,width/cell> rows{};

    [[nodiscard]] bool full() const noexcept {
        return std::ranges::all_of(rows,[](int n){return n==height;});
    }
    [[nodiscard]] bool empty() const noexcept {
        return std::ranges::none_of(rows,[](int n){return n>0;});
    }

    void draw(SDL_Renderer *renderer, SDL_Texture *texture, SDL_FRect src, SDL_FRect dst) const {
        // Contiguous columns share a single nearest-neighbour crop. Never
        // resize the complete sprite into what remains above a cover edge.
        const float sx=src.w/dst.w, sy=src.h/dst.h;
        for (std::size_t start=0,end;start<rows.size();start=end) {
            end=start+1;
            while (end<rows.size() && rows[start]==rows[end]) ++end;
            if (!rows[start]) continue;
            const auto x=static_cast<float>(start*cell);
            const auto w=static_cast<float>((end-start)*cell);
            const auto h=static_cast<float>(rows[start]);
            const SDL_FRect from{src.x+x*sx,src.y,w*sx,h*sy};
            const SDL_FRect to{dst.x+x,dst.y,w,h};
            SDL_RenderTexture(renderer,texture,&from,&to);
        }
    }
};

[[nodiscard]] inline TownActorMask townActorMask(const Enemy &enemy, const UiRaidVisibilityV6 &view) {
    TownActorMask mask;
    if (enemy.isDead()) return mask;
    const auto body=enemy.bounds();
    const Vec2 anchor{body.position.x+.5F*body.size.x,body.position.y+.5F*body.size.y};
    const bool low=isLowLungeEnemyVariant(enemy.variant()) ||
                   enemy.attackPhase()==EnemyAttackPhase::OffBalance;
    // The reference crawler faces left. Mirror head, chest, hindquarters
    // together. Ordinary targets use shoulders and torso, never weapon tips.
    const float sign=enemy.facingDirection()==EnemyFacingDirection::Left ? 1.F : -1.F;
    struct Site {float x,z;};
    constexpr std::array prone{Site{-12,16},Site{0,12},Site{14,8}};
    constexpr std::array standing{Site{-8,32},Site{0,44},Site{8,32}};
    const auto &sites=low ? prone : standing;
    if (std::ranges::none_of(sites,[&](Site s){
            return view.actorSampleVisible({anchor.x+sign*s.x,anchor.y},s.z);
        })) return mask;

    // Last opaque row of both six-frame sheets ends at source y=300,
    // five destination pixels above the bottom edge. Test each native
    // column independently, including the actor's blind side.
    constexpr float sole=300.F*kEnemySpriteHeight/kEnemyMoveSourceFrameHeight;
    for (std::size_t i=0;i<mask.rows.size();++i) {
        const float x=static_cast<float>(static_cast<int>(i)*mask.cell+mask.cell/2-mask.width/2);
        const Vec2 point{anchor.x+x,anchor.y};
        const auto nearest=std::ranges::min_element(sites,{},[&](Site s){return std::abs(sign*x-s.x);});
        if (!view.actorSampleVisible(point,nearest->z)) continue;
        const float z=view.coveredHeight(point);
        mask.rows[i]=z>0 ? std::max(0,static_cast<int>((sole-z)/mask.cell)*mask.cell) : mask.height;
    }
    return mask;
}
} // namespace raidline::view

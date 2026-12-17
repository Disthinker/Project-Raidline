#include "town_supply_art.h"

#include "authored_player_sprite.h"
#include "home_founding_types.h"
#include "home_town_rooms.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using Json = nlohmann::json;
constexpr std::array<std::string_view,6> keys{"left","right","coldR","till","boxes","stockRack"};
constexpr std::array variants{"fresh","opened","empty"};
constexpr std::array doorNames{"closed","open","damaged"};
constexpr std::array objects{"boxes","storeBWest","stockRack","coldL","coldR","west",
                             "left","right","tillBack","till","basket","basket2"};

std::size_t state(const HomeTownSupply &supply, std::size_t index)
{
    if (!supply.remaining[index]) return 2;
    return supply.opened[index] ? 1 : 0;
}

enum class Passage { None, Under, Cutaway, StockAisle };

float feetY(Vec2 center)
{
    // The standing contact row in playerAvatarBounds ends 35 world units
    // below center. The collision box ends at 26 and is only for movement.
    return center.y + 35.F;
}

Passage passage(Vec2 center)
{
    // Once behind the partition, keep the same section through the whole
    // aisle. Changing it at the jamb makes the wall jump during a sidestep.
    if (center.y < 188) return Passage::StockAisle;
    const float feet = feetY(center);
    if (center.x + kHomePlayerSize.x/2 <= 264 || center.x - kHomePlayerSize.x/2 >= 320 ||
        feet <= 148 || feet >= 274)
        return Passage::None;
    return feet < 242 ? Passage::Cutaway : Passage::Under;
}

bool copyNative(SDL_Renderer *renderer, const Texture &image, SDL_FRect src, float x, float y)
{
    const SDL_FRect dest{x*2,y*2,src.w*2,src.h*2};
    return SDL_RenderTexture(renderer,image.get(),&src,&dest);
}

bool layer(SDL_Renderer *renderer, const Texture &image)
{
    // Transparent margins are skipped, not rescaled into the visible area.
    const SDL_FRect src = image.contentBounds();
    return copyNative(renderer,image,src,src.x,src.y);
}

// Binary foreground alpha is immutable. Coalesce identical opaque runs on
// adjacent rows once, while loading the PNG, in room coordinates.
Texture maskedTexture(SDL_Renderer *renderer, const std::filesystem::path &path,
                      std::vector<SDL_Rect> &opaque)
{
    using Surface = std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
    const auto name = path.u8string();
    Surface raw{IMG_Load(reinterpret_cast<const char *>(name.c_str())),SDL_DestroySurface};
    if (!raw || raw->w != 334 || raw->h != 273) return {};
    Surface pixels{SDL_ConvertSurface(raw.get(),SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    if (!pixels) return {};
    SDL_Rect bounds{};
    for (int y = 0; y < pixels->h; ++y) {
        const auto *row = static_cast<const Uint8 *>(pixels->pixels) + y*pixels->pitch;
        for (int x = 0; x < pixels->w;) {
            if (!row[x*4+3]) { ++x; continue; }
            const int start = x;
            while (x < pixels->w && row[x*4+3]) ++x;
            const SDL_Rect run{start*2,y*2,(x-start)*2,2};
            const auto prev = std::ranges::find_if(opaque,[&](const SDL_Rect &r){
                return r.x == run.x && r.w == run.w && r.y+r.h == run.y;
            });
            if (prev != opaque.end()) prev->h += 2;
            else opaque.push_back(run);
            SDL_GetRectUnion(&bounds,&run,&bounds);
        }
    }
    if (opaque.empty()) return {};
    return Texture{SDL_CreateTextureFromSurface(renderer,pixels.get()),
                   {bounds.x*.5F,bounds.y*.5F,bounds.w*.5F,bounds.h*.5F}};
}

bool aisleCap(SDL_Renderer *renderer, const Texture &base, const SDL_FRect *actor = nullptr)
{
    // Reuse the existing coping, 16 native rows lower. Stop at each jamb;
    // the state-specific door sides alone own the frame of the opening.
    constexpr std::array strips{SDL_FRect{20,74,109,6},SDL_FRect{164,74,6,6}};
    for (const SDL_FRect src : strips) {
        if (actor) {
            const SDL_FRect visible{src.x*2,180,src.w*2,32};
            SDL_FRect overlap{};
            if (!SDL_GetRectIntersectionFloat(actor,&visible,&overlap)) continue;
            // Keep the foreground limited to the actor's columns, including
            // complete native pixels along both edges.
            const float x = std::floor(overlap.x/2);
            const float w = std::ceil((overlap.x+overlap.w)/2)-x;
            if (w > 0 && (!copyNative(renderer,base,{x,74,w,6},x,90) ||
                          !copyNative(renderer,base,{x,96,w,10},x,96))) return false;
        } else if (!copyNative(renderer,base,src,src.x,90)) return false;
    }
    return true;
}
} // namespace

void TownSupplyArt::clear() noexcept
{
    *this = {};
}

bool TownSupplyArt::load(SDL_Renderer *renderer, const std::filesystem::path &root)
{
    clear();
    if (!renderer || root.empty()) return false;
    try {
        std::ifstream index(root / "index.json",std::ios::binary);
        if (!index) return false;
        const auto core = Json::parse(index);
        const auto &fronts = core.at("fronts");
        if (core.at("canvas") != Json{334,273} || core.at("actorFree") != true ||
            core.at("gridWorld") != 2 || core.at("clear") != Json{132,94,28,43} ||
            core.at("threshold") != Json{147,137} || core.at("stock").at("bounds") != Json{12,11,166,63})
            throw std::runtime_error("unexpected room geometry");

        const auto texture = [&](const Json &file, int width = 334, int height = 273, Mask *mask = nullptr) {
            const std::filesystem::path path{file.get<std::string>()};
            if (path.has_root_path() || path.extension() != ".png")
                throw std::runtime_error("invalid room layer path");
            for (const auto &part : path)
                if (part == ".." || part == ".") throw std::runtime_error("unsafe room layer path");
            auto image = mask ? maskedTexture(renderer,root / path,*mask) : loadInventoryTexture(renderer,root / path);
            float w{}, h{};
            if (!image.valid() || !SDL_GetTextureSize(image.get(),&w,&h) || w != width || h != height ||
                !SDL_SetTextureScaleMode(image.get(),SDL_SCALEMODE_NEAREST))
                throw std::runtime_error("missing or mismatched room layer " + path.generic_string());
            return image;
        };
        const auto loadVariants = [&](Variants &out, const Json &record, Front *front = nullptr) {
            for (std::size_t v = 0; v < variants.size(); ++v)
                out[v] = texture(record.at(variants[v]),334,273,front ? &front->mask[v] : nullptr);
        };
        base_ = texture(core.at("base"));
        stock_ = texture(core.at("stock").at("afterCross"));
        hide_ = texture(core.at("stock").at("hideLast"));
        for (std::size_t d = 0; d < doors_.size(); ++d)
            doors_[d] = texture(core.at("doors").at(doorNames[d]));
        const auto &profiles = core.at("door").at("profiles");
        cutaway_ = texture(profiles.at("open").at("cutBeforeActor"));
        for (std::size_t i = 0; i < doorCaps_.size(); ++i) {
            const auto &p = profiles.at(doorNames[i+1]);
            if (p.at("cutBeforeActor") != profiles.at("open").at("cutBeforeActor"))
                throw std::runtime_error("mismatched sill floor");
            doorCaps_[i] = texture(p.at("under"),334,273,&capMasks_[i]);
            doorSides_[i] = texture(p.at("cutAfterActor"),334,273,&sideMasks_[i]);
        }
        for (std::size_t i = 0; i < keys.size(); ++i)
            loadVariants(containers_[i],core.at("states").at(std::string{keys[i]}));

        // Only the privacy-composited exterior can be displayed outside.
        const auto &street = core.at("environment");
        if (street != "street.png") throw std::runtime_error("unmasked exterior");
        street_ = texture(street,480,272);
        for (const auto name : objects) {
            const auto &object = core.at("foreground").at(name);
            auto &front = fronts_.emplace_back();
            front.stock = object.at("room") == "stock";
            front.depth = object.at("sortY").get<float>() * 2;
            if (object.at("key").is_null()) {
                front.faces[0] = texture(fronts.at(name).at("static"),334,273,&front.mask[0]);
            } else {
                const auto key = object.at("key").get<std::string>();
                const auto pos = std::ranges::find(keys,std::string_view{key});
                if (pos == keys.end()) throw std::runtime_error("unknown container key");
                front.container = static_cast<std::size_t>(pos-keys.begin());
                loadVariants(front.faces,fronts.at(name),&front);
            }
        }
        owner_ = renderer;
        return true;
    } catch (const std::exception &error) {
        clear();
        SDL_SetError("Convenience store: %s",error.what());
        return false;
    }
}

bool TownSupplyArt::drawInterior(SDL_Renderer *renderer, const HomeTownSupply &supply, Vec2 center) const
{
    if (!renderer || owner_ != renderer) return false;
    const auto &door = doors_[!supply.doorOpen ? 0 : supply.doorBroken ? 2 : 1];
    if (!layer(renderer,base_) || !layer(renderer,door)) return false;
    const auto drawContainer = [&](std::size_t i) {
        return layer(renderer,containers_[i][state(supply,i)]);
    };
    for (std::size_t i = 0; i < 4; ++i)
        if (!drawContainer(i)) return false;
    if (!supply.doorOpen || !townSupplyInStock(center)) return layer(renderer,hide_);
    if (!layer(renderer,stock_) || !drawContainer(4) || !drawContainer(5)) return false;
    const auto pose = passage(center);
    if (pose == Passage::StockAisle) {
        // Extend the same exposed floor from the opening, without scaling
        // the floor tiles, touching the source art or moving the collision.
        for (float x = 20; x < 170; x += 28)
            if (!copyNative(renderer,cutaway_,{132,74,std::min(28.F,170-x),16},x,74)) return false;
        return layer(renderer,cutaway_) && aisleCap(renderer,base_) &&
               layer(renderer,doorSides_[supply.doorBroken ? 1 : 0]);
    }
    return pose != Passage::Cutaway || layer(renderer,cutaway_);
}

bool TownSupplyArt::clipAvatar(SDL_Renderer *renderer, const HomeTownSupply &supply, Vec2 center,
                               const std::function<void()> &drawSprite) const
{
    if (!renderer || owner_ != renderer || !drawSprite) return false;
    const bool clipped = SDL_RenderClipEnabled(renderer);
    SDL_Rect original{};
    if (clipped) {
        if (!SDL_GetRenderClipRect(renderer,&original)) return false;
    } else {
        if (!SDL_GetRenderViewport(renderer,&original)) return false;
        original.x = original.y = 0;
    }

    // Begin with the entire current viewport (or an existing lens clip).
    // The generous held-weapon extent only culls distant occluders. It never
    // limits sprite drawing to the 90x90 body frame.
    const SDL_Rect extent{static_cast<int>(center.x)-192,static_cast<int>(center.y)-192,385,385};
    std::vector<SDL_Rect> visible{original};
    const auto subtract = [&](SDL_Rect mask) {
        if (!SDL_HasRectIntersection(&extent,&mask)) return;
        for (std::size_t n = visible.size(); n > 0; --n) {
            const auto r = visible[n-1];
            SDL_Rect hit{};
            if (!SDL_GetRectIntersection(&r,&mask,&hit)) continue;
            visible[n-1] = visible.back();
            visible.pop_back();
            const int right = hit.x+hit.w, bottom = hit.y+hit.h;
            if (r.y < hit.y) visible.push_back({r.x,r.y,r.w,hit.y-r.y});
            if (r.y+r.h > bottom) visible.push_back({r.x,bottom,r.w,r.y+r.h-bottom});
            if (r.x < hit.x) visible.push_back({r.x,hit.y,hit.x-r.x,hit.h});
            if (r.x+r.w > right) visible.push_back({right,hit.y,r.x+r.w-right,hit.h});
        }
    };
    const bool stock = supply.doorOpen && townSupplyInStock(center);
    for (const auto &front : fronts_) {
        if ((front.stock && !stock) || feetY(center) >= front.depth) continue;
        for (const auto rect : front.mask[front.container ? state(supply,*front.container) : 0])
            subtract(rect);
    }
    const auto pose = stock ? passage(center) : Passage::None;
    if (pose == Passage::StockAisle) {
        subtract({40,180,218,94});
        subtract({328,180,12,94});
    }
    if (pose != Passage::None) {
        const auto &masks = pose == Passage::Under ? capMasks_ : sideMasks_;
        for (const auto rect : masks[supply.doorBroken ? 1 : 0]) subtract(rect);
    }

    struct RestoreClip {
        SDL_Renderer *renderer;
        const SDL_Rect *previous;
        ~RestoreClip() { SDL_SetRenderClipRect(renderer,previous); }
    } restore{renderer,clipped ? &original : nullptr};
    for (const auto &r : visible) {
        if (SDL_SetRenderClipRect(renderer,&r)) drawSprite();
    }
    return true;
}

void TownSupplyArt::foreground(SDL_Renderer *renderer, const HomeTownSupply &supply, Vec2 center) const
{
    if (!renderer || owner_ != renderer) return;
    const bool stock = supply.doorOpen && townSupplyInStock(center);
    const float feet = feetY(center);
    const auto actor = playerAvatarBounds(
        {center.x-kHomePlayerSize.x/2,center.y-kHomePlayerSize.y/2},kHomePlayerSize);
    for (const auto &front : fronts_) {
        if ((front.stock && !stock) || feet >= front.depth) continue;
        const auto &image = front.faces[front.container ? state(supply,*front.container) : 0];
        const auto src = image.contentBounds();
        const SDL_FRect area{src.x*2,src.y*2,src.w*2,src.h*2};
        if (SDL_HasRectIntersectionFloat(&actor,&area)) layer(renderer,image);
    }
    if (!stock) return;
    const auto pose = passage(center);
    if (pose == Passage::StockAisle) {
        aisleCap(renderer,base_,&actor);
        const SDL_FRect jambs{258,176,70,98};
        if (!SDL_HasRectIntersectionFloat(&actor,&jambs)) return;
    }
    if (pose != Passage::None)
        layer(renderer,(pose == Passage::Under ? doorCaps_ : doorSides_)[supply.doorBroken ? 1 : 0]);
}

bool TownSupplyArt::drawStreet(SDL_Renderer *renderer, Vec2 door) const
{
    if (!renderer || owner_ != renderer) return false;
    // The door's exterior standing point is 58 units north of the existing
    // building edge. Align the sill (186,110) to that edge. The roof starts at
    // y=3780, south of the road ending at y=3776. Exclude sidewalk and street.
    constexpr SDL_FRect src{76,10,224,105};
    const SDL_FRect dest{door.x-220,door.y-142,448,210};
    return SDL_RenderTexture(renderer,street_.get(),&src,&dest);
}

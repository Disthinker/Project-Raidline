#include "ui_native_gun.h"

#include "gun_catalog.h"
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <algorithm>
#include <memory>

namespace {
constexpr int width = 128, height = 56;
using Surface = std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;

// Keep measurements on the authored canvas. Each socket is snapped to ink
// in its own layer so holes in a stock and transparent padding cannot move it.
struct Ink {
    SDL_FRect bounds{};
    std::vector<SDL_FPoint> pixels;
    SDL_FPoint at(float u=.5F, float v=.5F) const {
        const float x = bounds.x + u*bounds.w, y = bounds.y + v*bounds.h;
        return *std::ranges::min_element(pixels,{},[&](SDL_FPoint p){
            return (p.x-x)*(p.x-x)+(p.y-y)*(p.y-y);
        });
    }
    SDL_FPoint exit() const {
        const float x = bounds.x + bounds.w - .5F;
        float first = height, last = 0;
        for (const auto p : pixels) if (p.x == x) {
            first = std::min(first,p.y);
            last = std::max(last,p.y);
        }
        return {x,(first+last)*.5F};
    }
};

Ink measure(SDL_Surface* image) {
    Ink out;
    if (!SDL_LockSurface(image)) return out;
    int x0=width, y0=height, x1=-1, y1=-1;
    for (int y=0; y<height; ++y) {
        const auto* row = static_cast<const Uint8*>(image->pixels) + y*image->pitch;
        for (int x=0; x<width; ++x) if (row[x*4+3]) {
            x0=std::min(x0,x); y0=std::min(y0,y);
            x1=std::max(x1,x); y1=std::max(y1,y);
            out.pixels.push_back({x+.5F,y+.5F});
        }
    }
    out.bounds={float(x0),float(y0),float(x1-x0+1),float(y1-y0+1)};
    SDL_UnlockSurface(image);
    return out;
}

} // namespace

Vec2 NativeGroundArt::size(ItemOrientation orientation) const {
    if (static_cast<int>(orientation)%2) return {source.h*2,source.w*2};
    return {source.w*2,source.h*2};
}

bool NativeGroundArt::draw(SDL_Renderer* renderer,SDL_FRect area,ItemOrientation orientation) const {
    if (!texture) return false;
    const int turn=static_cast<int>(orientation);
    if (turn%2) {
        const float dx=(area.w-area.h)*.5F;
        area.x+=dx;
        area.y-=dx;
        std::swap(area.w,area.h);
    }
    SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
    return SDL_RenderTextureRotated(renderer,texture,&source,&area,90.0*turn,nullptr,SDL_FLIP_NONE);
}

NativeGroundArt nativeGroundArt(const ItemDefinition& item, const UiGunsmithArt::Sprite* assembly,
                                const Texture* loose) {
    if (assembly && assembly->worldPixelSize==2.F)
        return {assembly->texture.get(),assembly->content};
    if (loose && loose->valid() && item.worldTexturePath.starts_with("gunsmith/native39/"))
        return {loose->get(),loose->contentBounds()};
    return {};
}

namespace {
using Layers = std::map<std::string,Ink,std::less<>>;
// Two of the original sample sheets used named lengths instead of slot keys.
std::string socketKey(const std::string& key) {
    if (key.starts_with("tip_")) return "tip";
    if (key.starts_with("can_") || key.starts_with("brake_") ||
        key.starts_with("comp_") || key.starts_with("flash_")) return "muzzle";
    if (key.starts_with("stock_")) return "stock";
    if (key.starts_with("hand_")) return "hand";
    if (key.starts_with("grip_")) return "grip";
    if (key.starts_with("vertical_")) return "foregrip";
    if (key.starts_with("lamp_") || key.starts_with("flood_")) return "top";
    if (key.starts_with("laser_")) return "bottom";
    if (key=="prism" || key=="dot" || key=="lpvo") return "optic";
    return key;
}

void sockets(UiGunsmithArt::Sprite& sprite, const Layers& layers, std::string_view gun) {
    const auto& body = layers.at("body");
    const auto choose = [&](std::initializer_list<std::string_view> keys, const Ink& fallback) -> const Ink& {
        for (const auto key : keys)
            if (const auto it=layers.find(key); it!=layers.end()) return it->second;
        return fallback;
    };
    const auto& tip = choose({"muzzle","tip"},body);
    const auto& rear = choose({"grip"},body);
    const auto& fore = choose({"railFore","receiver","hand"},body);
    const auto& optic = choose({"optic","rail","iron"},body);
    const auto& support = choose({"foregrip","under"},fore);
    auto& a = sprite.anchors;
    a["grip_near"] = rear.at(.5F,.35F);
    // Thumbhole and conventional stocks without a separate grip layer.
    if (!layers.contains("grip")) {
        const bool bullpup = gun=="item.weapon.p90" || gun=="item.weapon.aug" || gun=="item.weapon.qbz95";
        // The stock extends above the trigger on these three. Hold the neck
        // of the thumbhole, not its lower rim, to keep the eye line clear.
        a["grip_near"]=bullpup ? body.at(.77F,.53F) : body.at(.22F,.88F);
    }
    const bool pistol = gun=="item.weapon.g17" || gun=="item.weapon.g18" || gun=="item.weapon.m1911" ||
        gun=="item.weapon.desert_eagle" || gun=="item.weapon.rev357" || gun=="item.weapon.93r";
    if (!pistol) {
        const float reach=a["grip_near"].x+16.F;
        const float u=std::clamp((reach-fore.bounds.x)/fore.bounds.w,0.F,.38F);
        a["grip_far"] = &support==&fore ? fore.at(u,.86F) : support.at(.5F,.4F);
    }
    a["rear_grip"]=a["grip_near"];
    a["grip"]=support.at(.48F,.85F);
    a["handguard"]=fore.at(.4F,.4F);
    a["barrel"]=choose({"hand","railFore"},body).at(.75F);
    a["optic"]=optic.at();
    a["special"]=choose({"receiver","rail"},body).at(.28F,.35F);
    a["stock"]=choose({"stock"},body).at(.22F);
    a["magazine"]=choose({"pouch","feed","mag"},rear).at(.5F,.75F);
    a["muzzle"]=tip.at();
    a["light"]=choose({"top","tactical_l","middle","bottom"},fore).at(.45F,.12F);
    a["aux_light"]=choose({"middle","tactical_r"},fore).at(.7F,.5F);
    a["laser"]=choose({"bottom","middle","top","tactical_l"},fore).at(.82F,.88F);
    a["tactical"]=choose({"bipod","tactical_l","rest"},fore).at(.5F,.62F);
    sprite.muzzleExit=tip.exit();
    a["ejection_port"]=body.at(.65F,.35F);
    sprite.casingLength=pistol ? 5.F : 6.F;
}
} // namespace

std::optional<UiGunsmithArt::Sprite> composeNativeGun(SDL_Renderer* renderer,
    const std::filesystem::path& root, std::string_view gun,
    const std::vector<std::string>& partIds, bool left, bool held) {
    const auto appearance=gun39::resolve(gun,partIds);
    if (!renderer || !appearance.valid || appearance.keys.size()!=appearance.layers.size()) return {};
    Surface canvas{SDL_CreateSurface(width,height,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
    if (!canvas || !SDL_FillSurfaceRect(canvas.get(),nullptr,0)) return {};
    Layers layers;
    for (std::size_t i=0; i<appearance.layers.size(); ++i) {
        const auto& file=appearance.layers[i];
        if (!file.starts_with("png/") || file.find_first_of("/\\:",4)!=std::string::npos ||
            !file.ends_with(".png")) return {};
        const auto path=(root / std::filesystem::u8path(file)).u8string();
        Surface image{IMG_Load(reinterpret_cast<const char*>(path.c_str())),SDL_DestroySurface};
        if (!image || image->w!=width || image->h!=height) return {};
        if (image->format!=SDL_PIXELFORMAT_RGBA32)
            image.reset(SDL_ConvertSurface(image.get(),SDL_PIXELFORMAT_RGBA32));
        if (!image) return {};
        auto ink=measure(image.get());
        if (ink.pixels.empty() || !SDL_BlitSurface(image.get(),nullptr,canvas.get(),nullptr)) return {};
        layers.insert_or_assign(socketKey(appearance.keys[i]),std::move(ink));
    }
    if (!layers.contains("body") || (!layers.contains("muzzle") && !layers.contains("tip"))) return {};
    UiGunsmithArt::Sprite out;
    sockets(out,layers,gun);
    // Mirror the finished assembly, never the pieces around their own centers.
    if (left) {
        if (!SDL_FlipSurface(canvas.get(),SDL_FLIP_HORIZONTAL)) return {};
        for (auto& [key,point] : out.anchors) point.x=width-point.x;
        out.muzzleExit->x=width-out.muzzleExit->x;
    }
    out.content=measure(canvas.get()).bounds;
    if (out.content.w<=0 || out.content.h<=0) return {};
    out.texture=Texture{SDL_CreateTextureFromSurface(renderer,canvas.get()),out.content};
    if (!out.texture.valid() || !SDL_SetTextureScaleMode(out.texture.get(),SDL_SCALEMODE_NEAREST) ||
        !SDL_SetTextureBlendMode(out.texture.get(),SDL_BLENDMODE_BLEND)) return {};
    out.nativeWorldPixels=held;
    out.worldPixelSize=2.F;
    return out;
}

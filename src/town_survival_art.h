#pragma once
#include "home_town_rooms.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <map>
#include <string>

struct TownReveal;
struct TownFade;
class UiRaidVisibilityV6;
class TownSurvivalArt {
    friend struct AppTownSupplyTestAccess;
    using Image=std::shared_ptr<SDL_Texture>;
    // Only depth-sorted outdoor sprites need an editable copy. Keep their
    // original alpha so a cutout exposes the actual scene under the sprite.
    struct StreetCutout {
        Image texture;
        std::vector<Uint32> pixels;
        SDL_Texture *apply(const SDL_FRect &,const TownFade &) const;
    };
    struct Layer {
        Image image;
        SDL_FRect bounds{};
        int depth{};
        int receiver{-1};
        std::vector<SDL_Rect> mask;
        std::shared_ptr<StreetCutout> cutout;
    };
    struct Room {
        Layer outside;
        std::vector<Layer> apron;
        std::vector<Layer> layers;
        std::size_t floor{};
        std::size_t cabinet{};
        Layer alternate;
        bool empty{};
    };
    struct StreetMask {
        SDL_FRect bounds;
        float depth;
        std::vector<SDL_Rect> runs;
        bool nearPlayer(Vec2 center) const;
    };
    std::vector<StreetMask> streetMasks_;
    std::map<std::string,Room,std::less<>> rooms_;
    std::map<std::string,Image,std::less<>> drops_;
public:
    bool load(SDL_Renderer *,const std::filesystem::path &);
    static void sealHidden(SDL_Renderer *,const HomeTownRoom *,Vec2 observer);
    void syncPoliceCabinet(const struct HomeTownSupply &);
    bool interior(SDL_Renderer *,std::string_view,Vec2) const;
    bool street(SDL_Renderer *,std::string_view,Vec2,const TownFade *fade=nullptr,float actorY=0) const;
    bool nearStreetForeground(Vec2) const;
    bool clipStreet(SDL_Renderer *,Vec2,const std::function<void()> &,const TownReveal &) const;
    bool item(SDL_Renderer *,std::string_view,SDL_FRect) const;
    void revealFloor(SDL_Renderer *,std::string_view,const std::vector<SDL_Rect> &) const;
    void receivers(UiRaidVisibilityV6 &,std::string_view) const;
    bool clipAvatar(SDL_Renderer *,std::string_view,Vec2,const std::function<void()> &,const TownReveal *pose=nullptr) const;
};

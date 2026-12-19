#pragma once
#include "home_town_rooms.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <map>
#include <string>

struct TownReveal;
class UiRaidVisibilityV6;
class TownSurvivalArt {
    friend struct AppTownSupplyTestAccess;
    using Image=std::shared_ptr<SDL_Texture>;
    struct Layer {
        Image image;
        SDL_FRect bounds{};
        int depth{};
        int receiver{-1};
        std::vector<SDL_Rect> mask;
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
    std::map<std::string,Room,std::less<>> rooms_;
    std::map<std::string,Image,std::less<>> drops_;
public:
    bool load(SDL_Renderer *,const std::filesystem::path &);
    static void sealHidden(SDL_Renderer *,const HomeTownRoom *,Vec2 observer);
    void syncPoliceCabinet(const struct HomeTownSupply &);
    bool interior(SDL_Renderer *,std::string_view,Vec2) const;
    bool street(SDL_Renderer *,std::string_view,Vec2) const;
    bool item(SDL_Renderer *,std::string_view,SDL_FRect) const;
    void revealFloor(SDL_Renderer *,std::string_view,const std::vector<SDL_Rect> &) const;
    void receivers(UiRaidVisibilityV6 &,std::string_view) const;
    bool clipAvatar(SDL_Renderer *,std::string_view,Vec2,const std::function<void()> &,const TownReveal *pose=nullptr) const;
};

#pragma once

#include "texture.h"
#include <SDL3/SDL_rect.h>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class ContentRegistry;
struct ProfileState;
struct UiGunsmithMountedPart {
    std::string slot, definition;
    friend bool operator==(const UiGunsmithMountedPart&, const UiGunsmithMountedPart&) = default;
};

// Source coordinates are native pixels measured from the top left of the authored canvas.
class UiGunsmithArt {
public:
    using Anchors = std::map<std::string, SDL_FPoint>;
    struct Sprite {
        Texture texture;
        SDL_FRect content{};
        Anchors anchors;
        bool premultiplied{};
        bool nativeWorldPixels{};
        std::optional<SDL_FPoint> muzzleExit;
        float casingLength{};
        float worldPixelSize{1.F};
    };
    [[nodiscard]] static SDL_FRect place(const Sprite &, SDL_FRect bounds) noexcept;
    [[nodiscard]] static SDL_FPoint placeAnchor(const Sprite &, SDL_FRect placed, SDL_FPoint anchor) noexcept;
    bool load(SDL_Renderer*, const std::filesystem::path&);
    bool loadHeldScalePilot(SDL_Renderer*, const std::filesystem::path&);
    bool loadNative39(const std::filesystem::path&);
    // Read-only draft. The returned texture is borrowed until preview cache eviction.
    [[nodiscard]] const Sprite* preview(SDL_Renderer*, std::string_view gun,
        const std::vector<std::string>& partIds, bool facingLeft = false) const;
    [[nodiscard]] bool nativeCatalogEnabled() const noexcept { return nativeCatalogEnabled_; }
    [[nodiscard]] const Sprite* sprite(SDL_Renderer*, const ProfileState&, const ContentRegistry&,
        std::uint64_t weaponId, std::optional<bool> facingLeft = {}, bool held = false);
    [[nodiscard]] const Anchors* mounts(std::string_view gun, const std::vector<UiGunsmithMountedPart>& installed) const;
    [[nodiscard]] const std::vector<std::string>* slots(std::string_view gun, const std::vector<UiGunsmithMountedPart>& installed) const;
    const std::vector<UiGunsmithMountedPart>& mountedParts(const ProfileState&, const ContentRegistry&, std::uint64_t id);
    void invalidateProfileCache() noexcept { cachedProfile_ = nullptr; }
    [[nodiscard]] bool loaded() const noexcept { return attempted_; }
    [[nodiscard]] bool ready() const noexcept { return !guns_.empty(); }
    std::optional<Anchors> draw(SDL_Renderer*, const std::string& gun,
        const std::vector<UiGunsmithMountedPart>&, SDL_FRect bounds,
        std::optional<bool> facingLeft = {}, SDL_FRect* contentBounds = nullptr) const;
private:
    struct Part { std::string image; SDL_FPoint pivot{}; int layer{}; };
    struct Mount {
        std::optional<std::string> image;
        std::optional<SDL_FPoint> pivot;
        SDL_FPoint offset{};
        std::optional<int> layer;
    };
    struct BaseLayer { std::string image; int depth{}; std::vector<std::string> hideWhen; };
    struct View {
        std::string body;
        SDL_FPoint size{};
        std::optional<SDL_FPoint> muzzleExit;
        Anchors anchors;
        std::vector<std::string> supportedSlots;
        std::vector<BaseLayer> baseLayers;
        std::map<std::string,Mount> overrides;
    };
    struct Variant {
        View main;
        std::optional<View> alternate;
        std::vector<std::string> requiresParts, hiddenParts;
    };
    struct Gun { Variant base; std::vector<Variant> variants; bool facingLeft{}; };
    struct RenderLayer {
        const Texture *image;
        SDL_FRect rect;
        int order;
        bool flip;
    };
    struct Assembly {
        std::vector<RenderLayer> layers;
        Anchors anchors;
        std::optional<SDL_FPoint> muzzleExit;
    };
    Assembly assemble(const Variant &, const View &, const std::vector<UiGunsmithMountedPart> &,
                      SDL_FRect bodyBox, bool reflect, bool alternate, bool nativeParts) const;
    [[nodiscard]] SDL_FRect bareBounds(const View &, bool reflect) const;
    [[nodiscard]] static SDL_FRect visibleBounds(const RenderLayer &);
    static void renderLayer(SDL_Renderer*, const RenderLayer &);
    static const Variant& selectVariant(const Gun&, const std::vector<UiGunsmithMountedPart>&);
    std::map<std::string,Gun,std::less<>> guns_;
    std::map<std::string,Part> parts_;
    std::map<std::string,Texture> textures_;
    std::filesystem::path nativeRoot_;
    bool nativeCatalogEnabled_{};
    struct Draft {
        std::string gun;
        std::vector<std::string> parts;
        bool left{};
        friend auto operator<=>(const Draft&, const Draft&) = default;
    };
    mutable std::map<Draft,Sprite> drafts_;
    std::map<std::string,std::array<Texture,2>,std::less<>> heldScalePilot_;
    std::map<std::string, std::array<SDL_FPoint,2>, std::less<>> pilotMuzzles_;
    struct Instance {
        std::string definition;
        std::vector<UiGunsmithMountedPart> parts;
        std::array<std::optional<Sprite>,4> directions;
    };
    std::map<std::uint64_t,Instance> instances_;
    std::map<std::uint64_t,std::vector<UiGunsmithMountedPart>> installed_;
    void refreshInstalled(const ProfileState&, const ContentRegistry&);
    const ProfileState* cachedProfile_{};
    std::string cachedProfileId_;
    std::uint64_t cachedRevision_{};
    bool attempted_{};
};

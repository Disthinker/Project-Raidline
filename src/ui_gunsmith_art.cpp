#include "ui_gunsmith_art.h"
#include "ui_native_gun.h"

#include "content_registry.h"
#include "profile_state.h"
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

namespace {
std::vector<std::string> definitions(const std::vector<UiGunsmithMountedPart>& parts) {
    std::vector<std::string> out;
    out.reserve(parts.size());
    for (const auto& part : parts) out.push_back(part.definition);
    return out;
}

SDL_FPoint point(const nlohmann::json& p) {
    const auto xy = p.get<std::array<float,2>>();
    if (!std::isfinite(xy[0]) || !std::isfinite(xy[1]))
        throw std::runtime_error("invalid gunsmith coordinate");
    return {xy[0], xy[1]};
}
}

const UiGunsmithArt::Variant& UiGunsmithArt::selectVariant(const Gun& gun,
    const std::vector<UiGunsmithMountedPart>& installed) {
    const auto* active = &gun.base;
    for (const auto& variant : gun.variants) {
        const bool applies = std::all_of(variant.requiresParts.begin(), variant.requiresParts.end(), [&](const auto& id) {
            return std::any_of(installed.begin(), installed.end(), [&](const auto& part) { return part.definition == id; });
        });
        if (applies && variant.requiresParts.size() > active->requiresParts.size()) active = &variant;
    }
    return *active;
}
const UiGunsmithArt::Anchors* UiGunsmithArt::mounts(std::string_view id,
    const std::vector<UiGunsmithMountedPart>& installed) const {
    const auto it = guns_.find(id);
    return it == guns_.end() ? nullptr : &selectVariant(it->second, installed).main.anchors;
}
const std::vector<std::string>* UiGunsmithArt::slots(std::string_view id,
    const std::vector<UiGunsmithMountedPart>& installed) const {
    const auto it = guns_.find(id);
    return it == guns_.end() ? nullptr : &selectVariant(it->second, installed).main.supportedSlots;
}

bool UiGunsmithArt::load(SDL_Renderer* renderer, const std::filesystem::path& root) {
    *this = {};
    attempted_ = true;
    std::ifstream input(root / "catalog.json");
    if (!input) return false;
    try {
        const auto catalog = nlohmann::json::parse(input);
        const auto image = [&](const nlohmann::json& value) {
            const auto name = value.get<std::string>();
            const auto path = std::filesystem::u8path(name);
            if (path.has_root_name() || path.has_root_directory() || path.empty() ||
                std::find(path.begin(), path.end(), std::filesystem::path("..")) != path.end())
                throw std::runtime_error("invalid gunsmith image path");
            if (!textures_.contains(name)) {
                auto texture = loadInventoryTexture(renderer, root / path);
                if (!texture.valid()) throw std::runtime_error("missing gunsmith image " + name);
                SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_NEAREST);
                textures_.emplace(name, std::move(texture));
            }
            return name;
        };
        for (const auto& [id,src] : catalog.at("parts").items())
            parts_.emplace(id, Part{image(src.at("image")), point(src.at("pivot")), src.value("layer",1)});
        const auto view = [&](const nlohmann::json& src, SDL_FPoint defaultSize) {
            View v;
            v.body = image(src.at("body"));
            if (src.contains("muzzleExit")) v.muzzleExit = point(src.at("muzzleExit"));
            v.size = src.contains("canvas") ? point(src.at("canvas")) : defaultSize;
            if (v.size.x <= 0 || v.size.y <= 0) throw std::runtime_error("invalid gunsmith canvas");
            for (const auto& [slot,pos] : src.at("anchors").items()) v.anchors.emplace(slot, point(pos));
            if (src.contains("supportedSlots")) v.supportedSlots = src.at("supportedSlots").get<std::vector<std::string>>();
            else for (const auto& [key,position] : v.anchors) v.supportedSlots.push_back(key);
            if (src.contains("baseLayers")) for (const auto& layer : src.at("baseLayers"))
                v.baseLayers.push_back({image(layer.at("image")), layer.at("layer").get<int>(),
                    layer.value("hideWhen", std::vector<std::string>{})});
            if (src.contains("overrides")) for (const auto& [part,settings] : src.at("overrides").items()) {
                Mount m;
                if (settings.contains("layer")) m.layer = settings.at("layer").get<int>();
                if (settings.contains("offset")) m.offset = point(settings.at("offset"));
                if (settings.contains("pivot")) m.pivot = point(settings.at("pivot"));
                if (settings.contains("image")) m.image = image(settings.at("image"));
                v.overrides.emplace(part, std::move(m));
            }
            return v;
        };
        for (const auto& [id,src] : catalog.at("guns").items()) {
            Gun gun;
            const auto variant = [&](const nlohmann::json& data, SDL_FPoint size) {
                Variant v;
                v.main = view(data, size);
                if (data.contains("alternate")) v.alternate = view(data.at("alternate"), v.main.size);
                v.requiresParts = data.value("requires", std::vector<std::string>{});
                v.hiddenParts = data.value("hiddenParts", std::vector<std::string>{});
                return v;
            };
            gun.base = variant(src, {});
            gun.facingLeft = src.value("facingLeft", false);
            if (src.contains("variants")) for (const auto& data : src.at("variants")) {
                auto v = variant(data, gun.base.main.size);
                if (v.requiresParts.empty()) throw std::runtime_error("missing gunsmith variant condition");
                gun.variants.push_back(std::move(v));
            }
            guns_.emplace(id, std::move(gun));
        }
    } catch (const std::exception& e) {
        SDL_Log("Gunsmith artwork: %s", e.what());
        guns_.clear(); parts_.clear(); textures_.clear();
        return false;
    }
    return ready();
}

bool UiGunsmithArt::loadNative39(const std::filesystem::path& root) {
    if (!std::filesystem::is_regular_file(root / "index.json") ||
        !std::filesystem::is_directory(root / "png")) return false;
    nativeRoot_ = root;
    nativeCatalogEnabled_ = true;
    instances_.clear();
    drafts_.clear();
    return true;
}

const UiGunsmithArt::Sprite* UiGunsmithArt::preview(SDL_Renderer* renderer,
    std::string_view gun, const std::vector<std::string>& partIds, bool left) const {
    if (!renderer || nativeRoot_.empty()) return nullptr;
    Draft key{std::string(gun),partIds,left};
    if (const auto found = drafts_.find(key); found != drafts_.end()) return &found->second;
    auto image = composeNativeGun(renderer,nativeRoot_,gun,partIds,left,false);
    if (!image) return nullptr;
    if (drafts_.size() >= 128) drafts_.erase(drafts_.begin());
    return &drafts_.emplace(std::move(key),std::move(*image)).first->second;
}

bool UiGunsmithArt::loadHeldScalePilot(SDL_Renderer* renderer, const std::filesystem::path& root)
{
    struct Model {
        const char *name;
        float width, height, muzzleRow;
    };
    constexpr std::array models{
        Model{"g17",37,25,9.5F}, Model{"mp5",84,34,14}, Model{"akm",100,29,13},
        Model{"awm",131,16,8.5F}, Model{"pkm",131,29,13}
    };
    heldScalePilot_.clear();
    pilotMuzzles_.clear();
    for (const auto &model : models) {
        std::array<Texture,2> directions;
        for (int left = 0; left < 2; ++left) {
            const auto path = root / model.name / (left ? "left.png" : "right.png");
            auto texture = loadInventoryTexture(renderer, path);
            if (!texture.valid()) break;
            const auto pixels = texture.contentBounds();
            const auto *raw = texture.get();
            if (pixels.x != 6 || pixels.y != 6 ||
                pixels.w != model.width || pixels.h != model.height ||
                raw->w != model.width + 12 || raw->h != model.height + 12)
                break;
            SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_NEAREST);
            directions[left] = std::move(texture);
        }
        if (directions[0].valid() && directions[1].valid()) {
            const auto id = std::string("item.weapon.") + model.name;
            pilotMuzzles_[id] = {SDL_FPoint{model.width - 0.5F, model.muzzleRow - 6},
                                 SDL_FPoint{0.5F, model.muzzleRow - 6}};
            heldScalePilot_.emplace(id, std::move(directions));
        }
    }
    return heldScalePilot_.size() == models.size();
}

void UiGunsmithArt::refreshInstalled(const ProfileState& profile, const ContentRegistry& content) {
    if (cachedProfile_ != &profile || cachedRevision_ != profile.revision || cachedProfileId_ != profile.profileId) {
        if (cachedProfileId_ != profile.profileId) instances_.clear();
        std::erase_if(instances_, [&](const auto& entry) { return !profile.assets.find(entry.first); });
        cachedProfile_ = &profile;
        cachedRevision_ = profile.revision;
        cachedProfileId_ = profile.profileId;
        installed_.clear();
        for (const auto& [partId,part] : profile.assets.records()) {
            if (const auto* magazine = std::get_if<InstalledMagazineLocation>(&part.location)) {
                if (content.item(part.definitionId).inventoryTexturePath.starts_with("gunsmith/native39/"))
                    installed_[magazine->weaponAssetId].push_back({"magazine",std::string(part.definitionId.value())});
                continue;
            }
            const auto* location = std::get_if<InstalledWeaponComponentLocation>(&part.location);
            if (!location) continue;
            const auto* parent = profile.assets.find(location->weaponAssetId);
            if (!parent) continue;
            if (const auto slot = weaponComponentSlotFor(content.item(part.definitionId), parent->definitionId))
                installed_[location->weaponAssetId].push_back({std::string(weaponComponentSlotKey(*slot)),
                                                              std::string(part.definitionId.value())});
        }
    }
}

const std::vector<UiGunsmithMountedPart>& UiGunsmithArt::mountedParts(
    const ProfileState& profile, const ContentRegistry& content, std::uint64_t id) {
    refreshInstalled(profile, content);
    const auto found = installed_.find(id);
    static const std::vector<UiGunsmithMountedPart> none;
    return found == installed_.end() ? none : found->second;
}

const UiGunsmithArt::Sprite* UiGunsmithArt::sprite(SDL_Renderer* renderer, const ProfileState& profile,
    const ContentRegistry& content, std::uint64_t id, std::optional<bool> facingLeft, bool held) {
    if (!renderer || (!ready() && nativeRoot_.empty())) return nullptr;
    const auto* weapon = profile.assets.find(id);
    if (!weapon) return nullptr;
    const auto definition = weapon->definitionId.value();
    if (!definition.starts_with("item.weapon.")) return nullptr;
    const auto gun = guns_.find(definition);
    const auto& parts = mountedParts(profile, content, id);
    auto& instance = instances_[id];
    if (instance.definition != definition || instance.parts != parts) {
        instance.definition = definition;
        instance.parts = parts;
        instance.directions = {};
    }
    const auto standardFeed = [&](const auto& part) {
        if (!part.definition.starts_with("item.magazine.")) return false;
        // These two starter platforms also accept the historic save defaults.
        if ((definition=="item.weapon.g17" && part.definition=="item.magazine.g17_17") ||
            (definition=="item.weapon.mp5" && part.definition=="item.magazine.mp5_30")) return true;
        const auto& standard=content.item(weapon->definitionId).compatibleMagazineDefinitionId;
        return standard && standard->value()==part.definition;
    };
    const bool newerPart = std::ranges::any_of(parts, [&](const auto& part) {
        return part.definition.starts_with("item.component.native_") ||
            (part.definition.starts_with("item.magazine.") && !standardFeed(part));
    });
    // Only the five calibrated pilot sprites have their own world scale.
    // Fitting other long guns into the legacy pose shrinks them on unequip.
    const bool useCatalog = gun == guns_.end() || newerPart ||
        (nativeCatalogEnabled_ && (!held || !heldScalePilot_.contains(definition)));
    if (useCatalog && !nativeRoot_.empty()) {
        const bool left = facingLeft.value_or(false);
        auto& sprite = instance.directions[static_cast<std::size_t>(left) + (held ? 2U : 0U)];
        if (!sprite) sprite = composeNativeGun(renderer,nativeRoot_,definition,definitions(parts),left,held);
        if (sprite) return &*sprite;
        if (newerPart || gun==guns_.end()) return nullptr;
    }
    if (gun == guns_.end()) return nullptr;
    const bool left = facingLeft.value_or(gun->second.facingLeft);
    const auto pilot = held ? heldScalePilot_.find(gun->first) : heldScalePilot_.end();
    const bool native = pilot != heldScalePilot_.end();
    auto& entry = instance.directions[static_cast<std::size_t>(left) +
        ((native || (held && nativeCatalogEnabled_)) ? 2U : 0U)];
    if (entry) return &*entry;
    const auto& body = selectVariant(gun->second, parts);
    const bool opposite = left != gun->second.facingLeft;
    const bool alternate = opposite && body.alternate.has_value();
    const bool reflect = opposite && !alternate;
    const auto& view = alternate ? *body.alternate : body.main;

    SDL_FRect canvas{0,0,view.size.x,view.size.y};
    Assembly assembly;
    float casingLength=0.F;
    if (native) {
        const auto& preview = pilot->second[left];
        const auto artwork = preview.contentBounds();
        const auto original = bareBounds(view, reflect);
        if (original.w <= 0 || original.h <= 0) return nullptr;
        // Fit the unmodified gun to the approved bounds. Attachments use
        // these transformed mounts but keep their own source pixel size.
        const float sx = artwork.w / original.w, sy = artwork.h / original.h;
        const SDL_FRect bodyBox{-original.x * sx, -original.y * sy, view.size.x * sx, view.size.y * sy};
        assembly = assemble(body, view, parts, bodyBox, reflect, alternate, true);
        // The previous support points landed along the barrel after the
        // enlargement. Use the fore-end pixels of these two held drawings.
        std::optional<SDL_FPoint> support;
        if (gun->first == "item.weapon.awm") support = SDL_FPoint{40.0F, 22.5F};
        if (gun->first == "item.weapon.pkm") support = SDL_FPoint{48.5F, 24.5F};
        if (support && assembly.anchors.contains("grip_far")) {
            const auto x = reflect ? view.size.x - support->x : support->x;
            assembly.anchors.at("grip_far") = {bodyBox.x + x*sx, bodyBox.y + support->y*sy};
        }
        struct Port { std::string_view id; SDL_FPoint right, left; float length; };
        constexpr std::array ports{
            Port{"item.weapon.g17",{19.5F,4.5F},{17.5F,4.5F},5.F},
            Port{"item.weapon.mp5",{44.5F,7.5F},{39.5F,7.5F},5.4F},
            Port{"item.weapon.akm",{45.5F,6.5F},{54.5F,6.5F},6.F},
            Port{"item.weapon.awm",{53.5F,3.5F},{77.5F,3.5F},6.4F},
            Port{"item.weapon.pkm",{54.5F,7.5F},{76.5F,7.5F},6.1F}
        };
        if (const auto port = std::ranges::find(ports, gun->first, &Port::id); port != ports.end()) {
            assembly.anchors["ejection_port"] = left ? port->left : port->right;
            casingLength=port->length;
        }
        if (std::ranges::all_of(parts,standardFeed)) {
            assembly.muzzleExit = pilotMuzzles_.at(gun->first)[left];
            const auto *texture = preview.get();
            assembly.layers = {{&preview, {-artwork.x, -artwork.y,
                static_cast<float>(texture->w), static_cast<float>(texture->h)}, 0, false}};
        }
        SDL_FRect visible{};
        for (const auto &layer : assembly.layers) {
            const auto pixels = visibleBounds(layer);
            if (visible.w <= 0 || visible.h <= 0) visible = pixels;
            else SDL_GetRectUnionFloat(&visible, &pixels, &visible);
        }
        const float leftEdge = std::floor(visible.x), topEdge = std::floor(visible.y);
        canvas = {0, 0, std::ceil(visible.x + visible.w) - leftEdge, std::ceil(visible.y + visible.h) - topEdge};
        for (auto &layer : assembly.layers) {
            layer.rect.x -= leftEdge;
            layer.rect.y -= topEdge;
        }
        if (assembly.muzzleExit) {
            assembly.muzzleExit->x -= leftEdge;
            assembly.muzzleExit->y -= topEdge;
        }
        for (auto &[name, point] : assembly.anchors) {
            point.x -= leftEdge;
            point.y -= topEdge;
        }
    } else {
        assembly = assemble(body, view, parts, canvas, reflect, alternate, false);
    }

    Texture target{SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
        static_cast<int>(canvas.w), static_cast<int>(canvas.h))};
    if (!target.valid()) return nullptr;
    SDL_SetTextureScaleMode(target.get(), SDL_SCALEMODE_NEAREST);
    const bool premultiplied = SDL_SetTextureBlendMode(target.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    if (!premultiplied) SDL_SetTextureBlendMode(target.get(), SDL_BLENDMODE_BLEND);
    SDL_Texture* previous = SDL_GetRenderTarget(renderer);
    SDL_Color color{};
    SDL_GetRenderDrawColor(renderer, &color.r, &color.g, &color.b, &color.a);
    if (!SDL_SetRenderTarget(renderer, target.get())) return nullptr;
    // Restore the scene's target, including when called from a scope pass.
    struct Restore {
        SDL_Renderer* renderer; SDL_Texture* previous; SDL_Color color;
        ~Restore() { SDL_SetRenderTarget(renderer, previous); SDL_SetRenderDrawColor(renderer,color.r,color.g,color.b,color.a); }
    } restore{renderer, previous, color};
    SDL_SetRenderDrawColor(renderer, 0,0,0,0);
    if (!SDL_RenderClear(renderer)) return nullptr;
    SDL_FRect visible{};
    for (const auto &layer : assembly.layers) {
        renderLayer(renderer, layer);
        const auto pixels = visibleBounds(layer);
        SDL_FRect within{};
        if (!SDL_GetRectIntersectionFloat(&pixels, &canvas, &within)) continue;
        if (visible.w <= 0 || visible.h <= 0) visible = within;
        else SDL_GetRectUnionFloat(&visible, &within, &visible);
    }
    // Keep native texels at an integer sampling boundary after rotation.
    const auto region = native || visible.w <= 0 || visible.h <= 0 ? canvas : visible;
    entry.emplace(Sprite{std::move(target), region, std::move(assembly.anchors), premultiplied, native, assembly.muzzleExit, casingLength});
    return &*entry;
}

SDL_FRect UiGunsmithArt::place(const Sprite &sprite, SDL_FRect bounds) noexcept
{
    const float fit = std::min(bounds.w / sprite.content.w, bounds.h / sprite.content.h);
    const float scale = fit >= 1.F ? std::floor(fit) : fit;
    const float width = sprite.content.w * scale, height = sprite.content.h * scale;
    return {bounds.x + (bounds.w - width) / 2, bounds.y + (bounds.h - height) / 2, width, height};
}
SDL_FPoint UiGunsmithArt::placeAnchor(const Sprite &sprite, SDL_FRect placed, SDL_FPoint anchor) noexcept
{
    const float scale = placed.w / sprite.content.w;
    return {placed.x + (anchor.x - sprite.content.x) * scale,
            placed.y + (anchor.y - sprite.content.y) * scale};
}

SDL_FRect UiGunsmithArt::visibleBounds(const RenderLayer &layer)
{
    auto pixels = layer.image->contentBounds();
    const auto *texture = layer.image->get();
    if (layer.flip) pixels.x = texture->w - pixels.x - pixels.w;
    const float sx = layer.rect.w / texture->w, sy = layer.rect.h / texture->h;
    return {layer.rect.x + pixels.x * sx, layer.rect.y + pixels.y * sy,
            pixels.w * sx, pixels.h * sy};
}

SDL_FRect UiGunsmithArt::bareBounds(const View &view, bool reflect) const
{
    const SDL_FRect canvas{0, 0, view.size.x, view.size.y};
    auto visible = visibleBounds({&textures_.at(view.body), canvas, 0, reflect});
    for (const auto &layer : view.baseLayers) {
        const auto pixels = visibleBounds({&textures_.at(layer.image), canvas, layer.depth, reflect});
        SDL_GetRectUnionFloat(&visible, &pixels, &visible);
    }
    return visible;
}

UiGunsmithArt::Assembly UiGunsmithArt::assemble(const Variant &body, const View &view,
    const std::vector<UiGunsmithMountedPart> &installed, SDL_FRect bodyBox, bool reflect,
    bool alternate, bool nativeParts) const
{
    const float sx = bodyBox.w / view.size.x, sy = bodyBox.h / view.size.y;
    const auto screenX = [&](float left, float width) {
        return bodyBox.x + (reflect ? view.size.x - left - width : left) * sx;
    };
    Assembly out;
    out.layers.push_back({&textures_.at(view.body), bodyBox, 0, reflect});
    for (const auto& layer : view.baseLayers) {
        const bool hidden = std::any_of(installed.begin(), installed.end(), [&](const auto& mount) {
            return std::find(layer.hideWhen.begin(), layer.hideWhen.end(), mount.definition) != layer.hideWhen.end();
        });
        if (!hidden) out.layers.push_back({&textures_.at(layer.image), bodyBox, layer.depth, reflect});
    }
    for (const auto& [slot,pt] : view.anchors)
        out.anchors.emplace(slot, SDL_FPoint{screenX(pt.x,0), bodyBox.y + pt.y*sy});
    if (view.muzzleExit)
        out.muzzleExit = SDL_FPoint{screenX(view.muzzleExit->x, 0), bodyBox.y + view.muzzleExit->y * sy};
    for (const auto& mount : installed) {
        if (std::find(body.hiddenParts.begin(), body.hiddenParts.end(), mount.definition) != body.hiddenParts.end()) continue;
        const auto part = parts_.find(mount.definition);
        const auto anchor = view.anchors.find(mount.slot);
        if (part == parts_.end() || anchor == view.anchors.end()) continue;
        const auto tweak = view.overrides.find(mount.definition);
        const Mount defaults{};
        const auto& m = tweak == view.overrides.end() ? defaults : tweak->second;
        const auto& image = textures_.at(m.image ? *m.image : part->second.image);
        const auto* texture = image.get();
        const bool mirrorPartOnly = alternate && !m.image;
        auto pivot = m.pivot.value_or(part->second.pivot);
        if (mirrorPartOnly && !m.pivot) pivot.x = texture->w - pivot.x;
        const float x = anchor->second.x + m.offset.x, y = anchor->second.y + m.offset.y;
        const SDL_FRect area = nativeParts
            ? SDL_FRect{std::round(screenX(x,0) - (reflect ? texture->w - pivot.x : pivot.x)),
                        std::round(bodyBox.y + y*sy - pivot.y),
                        static_cast<float>(texture->w), static_cast<float>(texture->h)}
            : SDL_FRect{screenX(x-pivot.x,texture->w), bodyBox.y+(y-pivot.y)*sy, texture->w*sx, texture->h*sy};
        out.layers.push_back({&image, area, m.layer.value_or(part->second.layer), reflect || mirrorPartOnly});
    }
    std::stable_sort(out.layers.begin(), out.layers.end(),
        [](const auto& a, const auto& b){ return a.order < b.order; });
    return out;
}

void UiGunsmithArt::renderLayer(SDL_Renderer *renderer, const RenderLayer &layer)
{
    SDL_RenderTextureRotated(renderer, layer.image->get(), nullptr, &layer.rect, 0, nullptr,
                             layer.flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
}

std::optional<UiGunsmithArt::Anchors> UiGunsmithArt::draw(SDL_Renderer* renderer,
    const std::string& id, const std::vector<UiGunsmithMountedPart>& installed,
    SDL_FRect box, std::optional<bool> facingLeft, SDL_FRect* contentBounds) const
{
    if (box.w <= 0 || box.h <= 0) return std::nullopt;
    if (nativeCatalogEnabled_) {
        if (const auto* image = preview(renderer,id,definitions(installed),facingLeft.value_or(false))) {
            const auto placed = place(*image,box);
            if (!SDL_RenderTexture(renderer,image->texture.get(),&image->content,&placed)) return std::nullopt;
            if (contentBounds) *contentBounds = placed;
            auto anchors = image->anchors;
            for (auto& [name, p] : anchors) p = placeAnchor(*image,placed,p);
            return anchors;
        }
        if (std::ranges::any_of(installed,[](const auto& part) {
                return part.definition.starts_with("item.component.native_") ||
                    part.definition.starts_with("item.magazine.");
            })) return std::nullopt;
    }
    const auto it = guns_.find(id);
    if (it == guns_.end()) return std::nullopt;
    const auto& gun = it->second;
    const auto& body = selectVariant(gun, installed);
    const bool opposite = facingLeft && *facingLeft != gun.facingLeft;
    const bool alternate = opposite && body.alternate.has_value();
    const auto& view = alternate ? *body.alternate : body.main;
    const float scale = std::min(box.w / view.size.x, box.h / view.size.y);
    const float width = view.size.x * scale, height = view.size.y * scale;
    const auto assembly = assemble(body, view, installed, {box.x + (box.w - width)/2,
        box.y + (box.h - height)/2, width, height}, opposite && !alternate, alternate, false);
    SDL_Rect clip{int(box.x), int(box.y), int(box.w), int(box.h)}, saved{};
    const bool clipped = SDL_RenderClipEnabled(renderer);
    SDL_GetRenderClipRect(renderer, &saved);
    if (clipped && !SDL_GetRectIntersection(&clip, &saved, &clip)) return assembly.anchors;
    SDL_SetRenderClipRect(renderer, &clip);
    for (const auto& layer : assembly.layers) {
        renderLayer(renderer, layer);
        if (contentBounds) {
            const auto region = visibleBounds(layer);
            SDL_FRect visible{};
            if (SDL_GetRectIntersectionFloat(&region, &box, &visible)) {
                if (contentBounds->w <= 0 || contentBounds->h <= 0) *contentBounds = visible;
                else SDL_GetRectUnionFloat(contentBounds, &visible, contentBounds);
            }
        }
    }
    SDL_SetRenderClipRect(renderer, clipped ? &saved : nullptr);
    return assembly.anchors;
}

#include "authored_weapon_layer.h"
#include "town_reveal.h"
#include "authored_weapon_pose.h"
#include "texture.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <map>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace
{
using Json = nlohmann::json;
using Layer = AuthoredSpritePart;

struct Part
{
    SDL_FRect rect{};
    SDL_FPoint pivot{}, farGrip{};
    std::optional<SDL_FPoint> muzzleExit;
};

struct Placement
{
    const Part *part{};
    SDL_FPoint at{};
    float angle{};
    bool attached{};
};

struct Overlay
{
    Placement gun, nearHand, farHand;
    std::array<Layer, 6> order{};
};

struct Frame
{
    SDL_FRect body{}, upper{}, footFar{}, footNear{};
    SDL_FPoint torso{};
    std::array<SDL_FPoint,2> soles{};
    std::array<Overlay, 3> profiles{};
    bool armed{};
};

using Clip = std::vector<Frame>;
using PartMap = std::map<std::string, Part, std::less<>>;

template<class T>
const T &frameAt(const std::vector<T> &clip, std::size_t index)
{
    return clip[std::min(index, clip.size() - 1)];
}

SDL_FPoint add(SDL_FPoint a, SDL_FPoint b) { return {a.x + b.x, a.y + b.y}; }
SDL_FPoint subtract(SDL_FPoint a, SDL_FPoint b) { return {a.x - b.x, a.y - b.y}; }
SDL_FPoint blend(SDL_FPoint a, SDL_FPoint b, float t) { return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)}; }
SDL_FPoint rotate(SDL_FPoint point, float degrees)
{
    const float radians = degrees * std::numbers::pi_v<float> / 180.0F;
    const float c = std::cos(radians), s = std::sin(radians);
    return {point.x * c - point.y * s, point.x * s + point.y * c};
}

SDL_FPoint readPoint(const Json &j) { return {j.at(0).get<float>(), j.at(1).get<float>()}; }
SDL_FRect readRect(const Json &j, SDL_FRect bounds)
{
    SDL_FRect rect{j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>(), j.at(3).get<float>()};
    if (rect.x < 0 || rect.y < 0 || rect.w <= 0 || rect.h <= 0 ||
        rect.x + rect.w > bounds.w || rect.y + rect.h > bounds.h)
        throw std::runtime_error("sprite rectangle outside texture");
    return rect;
}

constexpr std::array<std::pair<std::string_view, Layer>, 6> layerNames{{
    {"footFar", Layer::FarFoot}, {"upper", Layer::UpperBody}, {"footNear", Layer::NearFoot},
    {"far", Layer::FarHand}, {"weapon", Layer::Gun}, {"near", Layer::NearHand}
}};

Overlay readOverlay(const Json &j, const PartMap &parts)
{
    const auto placement = [&](const Json &sprite) {
        return Placement{&parts.at(sprite.at("part").get<std::string>()), readPoint(sprite.at("at")),
                         sprite.at("angle").get<float>(), sprite.value("attached", false)};
    };
    Overlay result;
    result.gun = placement(j.at("weapon"));
    result.nearHand = placement(j.at("hands").at("near"));
    result.farHand = placement(j.at("hands").at("far"));
    const auto &order = j.at("order");
    if (order.size() != result.order.size()) throw std::runtime_error("invalid layer count");
    for (std::size_t i = 0; i < result.order.size(); ++i)
    {
        const auto &name = order.at(i).get_ref<const std::string &>();
        const auto it = std::find_if(layerNames.begin(), layerNames.end(),
                                     [&](const auto &entry) { return entry.first == name; });
        if (it == layerNames.end() || std::find(result.order.begin(), result.order.begin() + i, it->second) != result.order.begin() + i)
            throw std::runtime_error("unknown or repeated sprite layer");
        result.order[i] = it->second;
    }
    return result;
}

SDL_FPoint findSole(SDL_Surface *sheet,SDL_FRect source)
{
    if (sheet) for(int y=static_cast<int>(source.h)-1;y>=0;--y) {
        int first=static_cast<int>(source.w),last=-1;
        for (int x=0;x<source.w;++x) {
            Uint8 r{},g{},b{},a{};
            if (SDL_ReadSurfacePixel(sheet,int(source.x)+x,int(source.y)+y,&r,&g,&b,&a) && a>=160) {
                first=std::min(first,x);
                last=x;
            }
        }
        if (last>=0) return {(first+last+1)*.5F,y+1.F};
    }
    return {32.F,61.F};
}

Clip readClip(const Json &j, const PartMap &parts, SDL_FRect bounds,SDL_Surface *sheet)
{
    Clip clip;
    for (const auto &f : j.at("frames"))
    {
        Frame frame;
        frame.body = readRect(f.at("body"), bounds);
        frame.upper = readRect(f.at("upper"), bounds);
        frame.footFar = readRect(f.at("footFar"), bounds);
        frame.footNear = readRect(f.at("footNear"), bounds);
        frame.torso = readPoint(f.at("torsoPivot"));
        frame.soles={findSole(sheet,frame.footNear),findSole(sheet,frame.footFar)};
        const auto &profiles = f.at("loadouts");
        frame.armed = !profiles.empty();
        if (frame.armed)
        {
            frame.profiles[0] = readOverlay(profiles.at("large"), parts);
            frame.profiles[1] = readOverlay(profiles.at("compact"), parts);
            frame.profiles[2] = readOverlay(profiles.at("small"), parts);
        }
        clip.push_back(frame);
    }
    if (clip.empty()) throw std::runtime_error("empty authored clip");
    return clip;
}

// Foot planes have separate pivots. All jacket-to-hair planes share a pivot.
using YouthPixels = std::array<std::array<bool,48>,48>;

std::vector<SDL_Rect> youthRuns(const YouthPixels &pixels)
{
    std::vector<SDL_Rect> result;
    for (int y=0;y<48;++y) {
        for (int x=0;x<48;) {
            if (!pixels[y][x]) { ++x; continue; }
            const int start=x;
            while (x<48 && pixels[y][x]) ++x;
            result.push_back({start,y,x-start,1});
        }
    }
    return result;
}

template<class Emit>
void visitYouthPlanes(const SDL_FRect &bounds,const AuthoredWeaponComposition &composition,
                      const AuthoredSpriteDraw &d,Emit emitPlane)
{
    const float sx=bounds.w/64.F, sy=bounds.h/64.F;
    // Keep the original authored pivots, free/attached hands and render order.
    // All eleven planes share the designer's 48x48 canvas and sole (24,45).
    const bool left=composition.facingLeft;
    auto plane=[&](int n,float x,float y,float px,float py) {
        const float scale=std::abs(bounds.w-90.F)<.01F ? 2.F : std::min(sx,sy)*64.F/48.F;
        const float snap=scale==2.F?2.F:1.F;
        SDL_FRect dst{snap*std::round((x-scale*(left?48-px:px))/snap),
            snap*std::round((y-scale*py)/snap),48*scale,48*scale};
        emitPlane(n,dst,left);
    };
    const float footY=bounds.y+61*sy, cx=bounds.x+32*sx;
    const float bob=(composition.torso.y-51.5F)*sy;
    auto shoe=[&](bool near){
        auto pos=composition.soles[near?0:1];
        plane(near?2:1,bounds.x+pos.x*sx,bounds.y+pos.y*sy,near?28.5F:18.5F,45);
    };
    const auto upper=[&]{
        for(int n=3;n<=9;++n)plane(n,cx,footY+bob,24,45);
    };
    if(d.part==Layer::Body){
        const auto swing=(composition.soles[0].x-composition.soles[1].x)*.25F;
        plane(0,cx-swing,footY+bob,24,45);
        shoe(false); shoe(true);upper();
        plane(10,cx+swing,footY+bob,24,45);
    } else if(d.part==Layer::UpperBody)upper();
    else if(d.part==Layer::NearFoot || d.part==Layer::FarFoot)shoe(d.part==Layer::NearFoot);
    else {
        const bool near=d.part==Layer::NearHand;
        plane(near?10:0,bounds.x+d.position.x*sx,bounds.y+d.position.y*sy,
              near?10.F:37.5F,near?32.F:30.5F);
    }
}

Texture loadSheet(SDL_Renderer *renderer, const std::filesystem::path &path, YouthPixels *ink=nullptr)
{
    const auto utf8 = path.u8string();
    const auto *file = reinterpret_cast<const char *>(utf8.c_str());
    Texture image;
    if (ink) {
        // Extract occupancy directly from the same original pixels uploaded to SDL.
        const std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> sheet{IMG_Load(file),SDL_DestroySurface};
        if (!sheet || sheet->w!=48 || sheet->h!=48)
            throw std::runtime_error("invalid youth plane");
        for (int y=0;y<48;++y) for (int x=0;x<48;++x) {
            Uint8 r{},g{},b{},a{};
            if (!SDL_ReadSurfacePixel(sheet.get(),x,y,&r,&g,&b,&a))
                throw std::runtime_error(SDL_GetError());
            if (a>180) (*ink)[y][x]=true;
        }
        image=Texture{SDL_CreateTextureFromSurface(renderer,sheet.get())};
    } else {
        image=Texture{IMG_LoadTexture(renderer,file)};
    }
    if (!image.valid() || !SDL_SetTextureScaleMode(image.get(), SDL_SCALEMODE_NEAREST) ||
        !SDL_SetTextureBlendMode(image.get(), SDL_BLENDMODE_BLEND))
        throw std::runtime_error(SDL_GetError());
    return image;
}

// Align overlay samples on the moving body's torso before blending.
Overlay aligned(const Frame &frame, std::size_t profile, SDL_FPoint torso)
{
    auto overlay = frame.profiles[profile];
    const auto offset = subtract(torso, frame.torso);
    for (auto *piece : {&overlay.gun, &overlay.nearHand, &overlay.farHand})
        piece->at = add(piece->at, offset);
    return overlay;
}

Placement blendPiece(const Placement &a, const Placement &b, float t)
{
    Placement p = t < 0.5F ? a : b;
    p.at = blend(a.at, b.at, t);
    p.angle = a.angle + std::remainder(b.angle - a.angle, 360.0F) * t;
    return p;
}

Overlay blendOverlay(const Overlay &a, const Overlay &b, float t)
{
    return {blendPiece(a.gun, b.gun, t), blendPiece(a.nearHand, b.nearHand, t),
            blendPiece(a.farHand, b.farHand, t), t < 0.5F ? a.order : b.order};
}

AuthoredSpriteDraw sprite(Layer kind, const Placement &p)
{
    return {kind, p.part->rect, p.at, p.part->pivot, p.angle, p.attached, p.part->muzzleExit};
}
}

struct AuthoredWeaponLayer::Data
{
    Texture body, parts;
    std::array<Texture,11> youth;
    std::array<std::vector<SDL_Rect>,3> youthInk;
    Texture revealScratch;
    bool young{};
    PartMap definitions;
    std::map<std::string, Clip, std::less<>> clips;
    std::array<std::map<std::string, const Clip *, std::less<>>, 2> byKey;
    std::array<std::array<Clip, 8>, 2> unarmedStart;
};

AuthoredWeaponLayer::AuthoredWeaponLayer() = default;
AuthoredWeaponLayer::~AuthoredWeaponLayer() = default;
AuthoredWeaponLayer::AuthoredWeaponLayer(AuthoredWeaponLayer &&) noexcept = default;
AuthoredWeaponLayer &AuthoredWeaponLayer::operator=(AuthoredWeaponLayer &&) noexcept = default;

bool AuthoredWeaponLayer::load(SDL_Renderer *renderer, const std::filesystem::path &assetRoot)
{
    try
    {
        const auto directory = assetRoot / "characters/player/authored_weapon_v1";
        auto data = std::make_unique<Data>();
        const auto hero=assetRoot/"characters/player/young_v5";
        if(std::filesystem::exists(hero)){
            constexpr std::array names{"far_hand","far_foot","near_foot","jacket","patch","snaps",
                "head","ear","expression","hair","near_hand"};
            std::array<YouthPixels,3> masks{};
            for(size_t i=0;i<names.size();++i){
                auto *ink=(i>=1 && i<=9)?&masks[i<=2?i-1:2]:nullptr;
                auto t=loadSheet(renderer,hero/(std::string(names[i])+".png"),ink);
                if(t.get()->w!=48 || t.get()->h!=48)return false;
                data->youth[i]=std::move(t);
            }
            for (std::size_t i=0;i<masks.size();++i) data->youthInk[i]=youthRuns(masks[i]);
            Texture scratch{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,384,384)};
            if (scratch.valid() && SDL_SetTextureScaleMode(scratch.get(),SDL_SCALEMODE_NEAREST) &&
                SDL_SetTextureBlendMode(scratch.get(),SDL_BLENDMODE_BLEND))
                data->revealScratch=std::move(scratch);
            data->young=true;
        }
        data->body = loadSheet(renderer, directory / "body.png");
        data->parts = loadSheet(renderer, directory / "parts.png");
        const auto bodyPath=(directory/"body.png").u8string();
        const std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> bodyPixels{
            IMG_Load(reinterpret_cast<const char*>(bodyPath.c_str())),SDL_DestroySurface};
        const auto bodyBounds = data->body.contentBounds(), partBounds = data->parts.contentBounds();
        std::ifstream input(directory / "atlas.json", std::ios::binary);
        const auto atlas = Json::parse(input);
        if (atlas.at("schema") != "raidline-authored-weapon-v1" || atlas.at("anchor") != Json::array({32, 60}))
            throw std::runtime_error("unsupported authored player atlas");
        for (const auto &[name, part] : atlas.at("parts").items())
        {
            const auto pivot = readPoint(part.at("pivot"));
            data->definitions.emplace(name, Part{readRect(part.at("rect"), partBounds), pivot,
                                                  part.contains("farGrip") ? readPoint(part.at("farGrip")) : pivot,
                                                  part.contains("muzzleExit") ? std::optional{readPoint(part.at("muzzleExit"))} : std::nullopt});
        }
        for (const auto &j : atlas.at("clips"))
        {
            const bool left = j.at("facing") == "left";
            const auto [entry, added] = data->clips.emplace(j.at("id").get<std::string>(), readClip(j, data->definitions, bodyBounds,bodyPixels.get()));
            if (!added || !data->byKey[left].emplace(j.at("key").get<std::string>(), &entry->second).second)
                throw std::runtime_error("duplicate authored clip");
        }
        for (const auto &j : atlas.at("unarmedEntryVariants"))
        {
            auto &variant = data->unarmedStart[j.at("facing") == "left"].at(j.at("walkFrame").get<std::size_t>());
            if (!variant.empty()) throw std::runtime_error("duplicate walk-to-run entry");
            variant = readClip(j, data->definitions, bodyBounds,bodyPixels.get());
        }
        for (const auto &side : data->unarmedStart)
            for (const auto &entry : side)
                if (entry.empty()) throw std::runtime_error("missing walk-to-run entry");
        if (data->clips.size() != 68) throw std::runtime_error("incomplete authored clip set");
        data_ = std::move(data);
        return true;
    }
    catch (const std::exception &e)
    {
        SDL_SetError("Authored player atlas: %s", e.what());
        return false;
    }
}

AuthoredWeaponComposition AuthoredWeaponLayer::compose(const AuthoredWeaponPoseFrame &pose) const
{
    AuthoredWeaponComposition result;
    if (!data_) return result;
    const auto bodyClip = data_->clips.find(pose.bodyClip);
    if (bodyClip == data_->clips.end()) return result;
    const bool left = pose.motion.left;
    const Clip *clip = &bodyClip->second;
    if (pose.gun == AuthoredGunKind::Unarmed &&
        (pose.motion.clip == PlayerMotionClip::WalkToRunNear || pose.motion.clip == PlayerMotionClip::WalkToRunFar))
    {
        const auto entry = (pose.motion.clip == PlayerMotionClip::WalkToRunFar ? 4 : 0) + pose.motion.entryPhase % 4;
        clip = &data_->unarmedStart[left][entry];
    }
    const Frame &body = frameAt(*clip, pose.bodyIndex);
    result.soles=body.soles;
    result.facingLeft=left;
    result.torso=body.torso;
    if (pose.gun == AuthoredGunKind::Unarmed)
    {
        result.draws[result.count++] = {Layer::Body, body.body};
        return result;
    }
    if (!body.armed) return result;
    const auto profile = static_cast<std::size_t>(pose.gun) - 1;
    auto overlay = body.profiles.at(profile);
    const float height = std::clamp(pose.aimHeight, 0.0F, 1.0F);
    const bool small = pose.gun == AuthoredGunKind::Pistol;
    const auto &byKey = data_->byKey[left];
    if (pose.drawing)
    {
        const auto &hip = frameAt(*byKey.at(small ? "small_draw_hip" : "large_draw_hip"), pose.upperIndex);
        const auto &aim = frameAt(*byKey.at(small ? "small_draw_aim" : "large_draw_aim"), pose.upperIndex);
        overlay = blendOverlay(aligned(hip, profile, body.torso), aligned(aim, profile, body.torso), height);
    }
    else if (height > 0.0F)
    {
        const auto upperClip = data_->clips.find(pose.upperClip);
        if (upperClip == data_->clips.end()) return result;
        const auto &track = upperClip->second;
        const float progress = pose.aimingUp ? height : 1.0F - height;
        const float index = progress * static_cast<float>(track.size() - 1);
        const auto i = static_cast<std::size_t>(index);
        const auto &a = track[i], &b = frameAt(track, i + 1);
        const float t = index - static_cast<float>(i);
        auto aimed = blendOverlay(aligned(a, profile, body.torso), aligned(b, profile, body.torso), t);
        // Carry the gait's authored grip offset into the lift and let it taper at full ADS.
        const auto hip = aligned(pose.aimingUp ? track.front() : track.back(), profile, body.torso);
        const auto hipOffset = subtract(overlay.gun.at, hip.gun.at);
        const auto offset = blend(hipOffset, {}, height);
        for (auto *piece : {&aimed.gun, &aimed.nearHand, &aimed.farHand})
            piece->at = add(piece->at, offset);
        overlay = aimed;
    }

    float aimAngle = 0.0F;
    if (pose.aimDirection.x != 0.0F || pose.aimDirection.y != 0.0F)
        aimAngle = std::remainder(std::atan2(pose.aimDirection.y, pose.aimDirection.x) * 180.0F /
                                  std::numbers::pi_v<float> - (left ? 180.0F : 0.0F), 360.0F);
    // A stowed gun keeps its authored angle; the near hand steers it after pickup.
    float carried = 1.0F;
    if (pose.drawing)
    {
        const float lift = small ? 35.0F / 210.0F : 75.0F / 315.0F;
        carried = std::clamp((pose.drawProgress - lift) / (1.0F - lift), 0.0F, 1.0F);
        aimAngle *= carried;
    }
    // Lower the shared grip in body space before rotating or projecting sockets.
    // At 90 world units per 64 pose units this drops hip/ADS by 2/3 art pixels.
    const float drop = (4.0F + 2.0F * height) * (64.0F / 90.0F) * carried;
    for (auto *piece : {&overlay.gun, &overlay.nearHand, &overlay.farHand})
        piece->at.y += drop;
    overlay.gun.angle += aimAngle;
    for (auto *hand : {&overlay.farHand, &overlay.nearHand})
    {
        if (!hand->attached) continue;
        const auto grip = hand == &overlay.nearHand ? SDL_FPoint{} : subtract(overlay.gun.part->farGrip, overlay.gun.part->pivot);
        hand->at = add(overlay.gun.at, rotate(grip, overlay.gun.angle));
        hand->angle += aimAngle;
    }

    for (const auto layer : overlay.order)
    {
        auto &draw = result.draws[result.count++];
        switch (layer)
        {
        case Layer::FarFoot:   draw = {layer, body.footFar}; break;
        case Layer::NearFoot:  draw = {layer, body.footNear}; break;
        // The draw/lift tracks animate the separate hands and gun. Their neutral
        // torsos would erase the moving body's authored lean and breathing.
        case Layer::UpperBody: draw = {layer, body.upper}; break;
        case Layer::Gun:       draw = sprite(layer, overlay.gun); break;
        case Layer::NearHand:  draw = sprite(layer, overlay.nearHand); break;
        case Layer::FarHand:   draw = sprite(layer, overlay.farHand); break;
        default: break;
        }
    }
    return result;
}

namespace {
struct HeldTransform {
    float scale{1};
    SDL_FPoint pivot{};
};
HeldTransform heldTransform(const AuthoredSpriteDraw &gun, const AuthoredGunSprite &art)
{
    const auto src = art.source;
    return {art.nativeWorldPixels ? art.worldPixelSize * (64.0F / 90.0F) :
                std::min(gun.source.w / src.w, gun.source.h / src.h),
            art.nearGrip ? subtract(*art.nearGrip, {src.x, src.y})
                         : SDL_FPoint{gun.pivot.x * src.w / gun.source.w, gun.pivot.y * src.h / gun.source.h}};
}
}

void AuthoredWeaponLayer::applyRecoil(AuthoredWeaponComposition &pose, const SDL_FRect &bounds,
                                      SDL_FPoint direction, float backPixels, float liftDegrees)
{
    if (backPixels <= 0.F && liftDegrees <= 0.F) return;
    const auto end = pose.draws.begin() + pose.count;
    const auto gun = std::find_if(pose.draws.begin(), end, [](const auto &part){ return part.part == Layer::Gun; });
    if (gun == end || bounds.w <= 0.F || bounds.h <= 0.F) return;
    const SDL_FPoint anchor = gun->position;
    const float sx = bounds.w / 64.F, sy = bounds.h / 64.F;
    const float turn = -direction.x * liftDegrees;
    for (auto it = pose.draws.begin(); it != end; ++it) {
        if (it->part != Layer::Gun && it->part != Layer::NearHand && it->part != Layer::FarHand) continue;
        const auto arm = subtract(it->position, anchor);
        const auto rotated = rotate({arm.x * sx, arm.y * sy}, turn);
        it->position = {anchor.x + (rotated.x - direction.x * backPixels) / sx,
                        anchor.y + (rotated.y - direction.y * backPixels) / sy};
        it->angle += turn;
    }
}

std::optional<SDL_FPoint> AuthoredWeaponLayer::muzzlePoint(const SDL_FRect &bounds,
    const AuthoredWeaponComposition &pose, const AuthoredGunSprite *art)
{
    for (std::size_t i = 0; i < pose.count; ++i) {
        const auto &gun = pose.draws[i];
        if (gun.part != Layer::Gun) continue;
        auto offset = gun.muzzleExit;
        auto pivot = gun.pivot;
        float scale = 1;
        if (art && art->texture && art->source.w > 0 && art->source.h > 0) {
            const auto transform = heldTransform(gun, *art);
            scale = transform.scale;
            pivot = transform.pivot;
            offset = art->muzzleExit;
            if (offset) *offset = subtract(*offset, {art->source.x, art->source.y});
        }
        if (!offset) return std::nullopt;
        const float sx = bounds.w / 64, sy = bounds.h / 64;
        const auto turn = rotate({(offset->x - pivot.x) * scale * sx, (offset->y - pivot.y) * scale * sy},
                                 static_cast<float>(gun.angle));
        return SDL_FPoint{bounds.x + gun.position.x * sx + turn.x, bounds.y + gun.position.y * sy + turn.y};
    }
    return std::nullopt;
}

std::optional<SDL_FPoint> AuthoredWeaponLayer::ejectionPoint(const SDL_FRect &bounds,
    const AuthoredWeaponComposition &pose,const AuthoredGunSprite &art)
{
    if (!art.ejectionPort) return std::nullopt;
    auto socket = art;
    socket.muzzleExit = art.ejectionPort;
    return muzzlePoint(bounds,pose,&socket);
}

void AuthoredWeaponLayer::revealPose(SDL_Renderer *renderer,const SDL_FRect &bounds,
    const AuthoredWeaponComposition &composition,TownReveal &out) const
{
    out.ink.clear();
    out.scratch=nullptr;
    out.facing=composition.facingLeft?-1:1;
    if (!renderer || !data_ || !data_->young || bounds.w<=0 || bounds.h<=0 ||
        !composition.count || composition.count>composition.draws.size() ||
        SDL_GetRendererFromTexture(data_->youth[1].get())!=renderer) return;
    const auto append=[&](int n,const SDL_FRect &dst,bool left){
        // Plane 3 represents the pre-unioned upper body. Hands never open a reveal.
        if (n<1 || n>3) return;
        const float scale=dst.w/48.F;
        const auto edge=[&](float origin,int pixel){
            return static_cast<int>(std::round(origin+pixel*scale));
        };
        for (const SDL_Rect &run:data_->youthInk[n-1]) {
            const int col=left?48-run.x-run.w:run.x;
            const int x=edge(dst.x,col),y=edge(dst.y,run.y);
            const int w=edge(dst.x,col+run.w)-x,h=edge(dst.y,run.y+run.h)-y;
            if(w>0 && h>0) out.ink.push_back({x,y,w,h});
        }
    };
    for (std::size_t i=0;i<composition.count;++i) {
        const auto &d=composition.draws[i];
        if (d.part==Layer::Body || d.part==Layer::UpperBody ||
            d.part==Layer::NearFoot || d.part==Layer::FarFoot)
            visitYouthPlanes(bounds,composition,d,append);
    }
    if (!out.ink.empty()) out.scratch=data_->revealScratch.get();
}

void AuthoredWeaponLayer::draw(SDL_Renderer *renderer, const SDL_FRect &bounds,
                               const AuthoredWeaponComposition &composition,
                               const AuthoredGunSprite *replacement) const
{
    if (!data_) return;
    const float sx = bounds.w / 64.0F, sy = bounds.h / 64.0F;
    const bool replace = replacement && replacement->texture && replacement->source.w > 0 && replacement->source.h > 0;
    float artScale = 1.0F;
    SDL_FPoint artPivot{};
    std::optional<SDL_FPoint> attachedFarPosition;
    if (replace) {
        const auto gun = std::find_if(composition.draws.begin(), composition.draws.begin() + composition.count,
            [](const auto& d) { return d.part == Layer::Gun; });
        if (gun != composition.draws.begin() + composition.count) {
            const auto src = replacement->source;
            const auto transform = heldTransform(*gun, *replacement);
            artScale = transform.scale;
            artPivot = transform.pivot;
            if (replacement->farGrip) {
                const auto far = subtract(subtract(*replacement->farGrip,{src.x,src.y}),artPivot);
                attachedFarPosition = add(gun->position,rotate({far.x*artScale,far.y*artScale},static_cast<float>(gun->angle)));
            }
        }
    }
    for (std::size_t i = 0; i < composition.count; ++i)
    {
        auto d = composition.draws[i];
        if (replace && d.part == Layer::Gun) {
            const auto src = replacement->source;
            const SDL_FPoint pivot{artPivot.x * artScale * sx, artPivot.y * artScale * sy};
            const SDL_FRect target{bounds.x + d.position.x*sx - pivot.x, bounds.y + d.position.y*sy - pivot.y,
                                   src.w*artScale*sx, src.h*artScale*sy};
            if (artScale*sx>=0.9999F && artScale*sy>=0.9999F) {
                SDL_RenderTextureRotated(renderer,replacement->texture,&src,&target,d.angle,&pivot,SDL_FLIP_NONE);
                continue;
            }
            // Sample the reduced source in one transformed quad. A scaled intermediate
            // blit can discard an entire one-texel barrel before rotating.
            const auto vertex = [&](float x, float y) {
                const auto p = rotate({target.w*x-pivot.x,target.h*y-pivot.y},static_cast<float>(d.angle));
                return SDL_Vertex{{target.x+pivot.x+p.x,target.y+pivot.y+p.y},{1,1,1,1},
                    {(src.x+src.w*x)/replacement->texture->w,(src.y+src.h*y)/replacement->texture->h}};
            };
            const std::array vertices{vertex(0,0),vertex(1,0),vertex(1,1),vertex(0,1)};
            constexpr int triangles[]{0,1,2,0,2,3};
            SDL_RenderGeometry(renderer,replacement->texture,vertices.data(),4,triangles,6);
            continue;
        }
        if (d.part == Layer::FarHand && d.attached && attachedFarPosition) d.position = *attachedFarPosition;
        if(data_->young && d.part!=Layer::Gun) {
            visitYouthPlanes(bounds,composition,d,[&](int n,const SDL_FRect &dst,bool left) {
                SDL_RenderTextureRotated(renderer,data_->youth[n].get(),nullptr,&dst,0,nullptr,
                    left?SDL_FLIP_HORIZONTAL:SDL_FLIP_NONE);
            });
            continue;
        }
        const bool fromParts = d.part == Layer::Gun || d.part == Layer::NearHand || d.part == Layer::FarHand;
        auto *sheet = (fromParts ? data_->parts : data_->body).get();
        const SDL_FRect dst{bounds.x + (d.position.x - d.pivot.x) * sx, bounds.y + (d.position.y - d.pivot.y) * sy,
                            d.source.w * sx, d.source.h * sy};
        if (d.angle == 0.0) SDL_RenderTexture(renderer, sheet, &d.source, &dst);
        else
        {
            const SDL_FPoint center{d.pivot.x * sx, d.pivot.y * sy};
            SDL_RenderTextureRotated(renderer, sheet, &d.source, &dst, d.angle, &center, SDL_FLIP_NONE);
        }
    }
}


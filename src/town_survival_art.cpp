#include "town_survival_art.h"
#include "home_town_spatial.h"
#include "home_founding_types.h"
#include "ui_raid_visibility_v6.h"
#include "town_reveal.h"
#include "town_supply_art.h"
#include <SDL3_image/SDL_image.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>
#include <cstring>

namespace {
Vec2 streetOrigin(Vec2 door) { return {door.x,door.y-58}; }
}

bool TownSurvivalArt::load(SDL_Renderer *renderer,const std::filesystem::path &root)
{
    using Json=nlohmann::json;
    using Surface=std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
    const auto texture=[&](const Json &entry, Layer &layer,const std::filesystem::path &base){
        const auto file=(base/entry.at("file").get<std::string>()).u8string();
        Surface raw{IMG_Load(reinterpret_cast<const char *>(file.c_str())),SDL_DestroySurface};
        if (!raw || raw->w*2!=layer.bounds.w || raw->h*2!=layer.bounds.h) return false;
        layer.image=Image(SDL_CreateTextureFromSurface(renderer,raw.get()),SDL_DestroyTexture);
        if (!layer.image || !SDL_SetTextureScaleMode(layer.image.get(),SDL_SCALEMODE_NEAREST)) return false;
        if (!layer.depth && !layer.cutout) return true;
        Surface surface{SDL_ConvertSurface(raw.get(),SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface};
        if (!surface) return false;
        if (layer.cutout) {
            auto &cut=*layer.cutout;
            cut.texture=Image(SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,
                SDL_TEXTUREACCESS_STREAMING,surface->w,surface->h),SDL_DestroyTexture);
            if (!cut.texture || !SDL_SetTextureScaleMode(cut.texture.get(),SDL_SCALEMODE_NEAREST) ||
                !SDL_SetTextureBlendMode(cut.texture.get(),SDL_BLENDMODE_BLEND)) return false;
            cut.pixels.resize(surface->w*surface->h);
            for(int y=0;y<surface->h;++y)
                std::memcpy(cut.pixels.data()+y*surface->w,
                    static_cast<const Uint8 *>(surface->pixels)+y*surface->pitch,surface->w*4);
        }
        for (int y=0; y<surface->h; ++y) {
            const auto row=static_cast<const Uint8 *>(surface->pixels)+y*surface->pitch;
            for (int x=0;x<surface->w;) {
                if (row[4*x+3]<128) { ++x; continue; }
                const int start=x;
                while (x<surface->w && row[4*x+3]>=128) ++x;
                const SDL_Rect run{int(layer.bounds.x)+2*start,int(layer.bounds.y)+2*y,2*(x-start),2};
                auto last=std::find_if(layer.mask.rbegin(),layer.mask.rend(),[&](const auto &rect){
                    return rect.x==run.x && rect.w==run.w && rect.y+rect.h==run.y;
                });
                if (last!=layer.mask.rend()) last->h+=2;
                else layer.mask.push_back(run);
            }
        }
        return true;
    };
    TownSurvivalArt staged;
    try {
        std::ifstream in(root/"index.json");
        auto index=Json::parse(in);
        if (index.at("version")!=1 || index.at("artUnitWorld")!=2) return false;
        const auto station=root.parent_path().parent_path().parent_path()/"town_armament/v1/art";
        std::ifstream stationIn(station/"index.json");
        const auto police=Json::parse(stationIn);
        if (police.at("version")!=1 || police.at("artUnitWorld")!=2 ||
            police.at("rooms").size()!=1 || police.at("rooms").at(0).at("id")!="police") return false;
        index.at("rooms").push_back(police.at("rooms").at(0));
        std::ifstream streetIn(root.parent_path()/"apron/index.json");
        const auto street=Json::parse(streetIn);
        for (const auto &entry:index.at("rooms")) {
            const auto id=entry.at("id").get<std::string>();
            const auto *room=findHomeTownRoom(id);
            const auto &base=id=="police" ? station : root;
            const auto size=entry.at("size").get<std::array<int,2>>();
            if (!room || !survivalInterior(id) || size[0]*2!=room->size.x || size[1]*2!=room->size.y) return false;
            auto &record=staged.rooms_[id];
            for (const auto &item:entry.at("furniture")) {
                const auto key=item.at("key").get<std::string>();
                const auto k=townFurnitureIndex(*room,key);
                if(k>=room->walls.size()) return false;
                const auto &b=room->walls[k];
                const auto foot=item.at("foot").get<std::array<int,4>>();
                if(b.position.x!=2*foot[0] || b.position.y!=2*foot[1] ||
                   b.size.x!=2*foot[2] || b.size.y!=2*foot[3]) return false;
            }
            const auto addStreetLayer=[&](const Json &detail,const std::filesystem::path &folder,int anchorX) {
                auto &layer=record.apron.emplace_back();
                const auto b=detail.at("draw").get<std::array<int,4>>();
                layer.bounds={2.F*(b[0]-anchorX),2.F*(b[1]-214),2.F*b[2],2.F*b[3]};
                const int sortY=detail.value("sortY",0);
                if(sortY) {
                    layer.depth=2*(sortY-214);
                    layer.cutout=std::make_shared<StreetCutout>();
                }
                if(!texture(detail,layer,folder)) return false;
                if(!sortY) return true;
                // Store in world coordinates once. All sublayers (including
                // decals and lights) use the contact row of the same object.
                const auto origin=streetOrigin(room->doors.front().outdoorPoint);
                auto bounds=layer.bounds;
                bounds.x+=origin.x;
                bounds.y+=origin.y;
                for(auto &run:layer.mask) {
                    run.x+=int(origin.x);
                    run.y+=int(origin.y);
                }
                staged.streetMasks_.push_back({bounds,origin.y+layer.depth,std::move(layer.mask)});
                return true;
            };
            for (const auto &spec:entry.at("layers")) {
                auto &layer=record.layers.emplace_back();
                const auto b=spec.at("draw").get<std::array<int,4>>();
                layer.bounds={2.F*b[0],2.F*b[1],2.F*b[2],2.F*b[3]};
                layer.depth=2*spec.at("sortY").get<int>();
                if (!texture(spec,layer,base)) return false;
                if (id=="police" && spec.at("file")=="room/floor.png")
                    record.floor=record.layers.size()-1;
                // Match in authored space by the contact row and horizontal overlap.
                // Stacked details inherit the contact row of their host furniture.
                if (layer.depth) {
                    const auto key=spec.value("receiver",
                        std::filesystem::path(spec.at("file").get<std::string>()).stem().string());
                    if(id=="police" && key=="safe4") record.cabinet=record.layers.size()-1;
                    const auto owner=townFurnitureIndex(*room,key);
                    if(owner<room->walls.size()) { layer.receiver=int(owner); continue; }
                    float best=0;
                    for(std::size_t k=0;k<room->walls.size();++k){
                        if(townOcclusion(*room,k)==TownOcclusion::Solid) continue;
                        const auto &f=room->walls[k];
                        const float overlap=std::min(f.position.x+f.size.x,layer.bounds.x+layer.bounds.w)-
                                            std::max(f.position.x,layer.bounds.x);
                        const float depth=std::abs(layer.depth-f.position.y-f.size.y);
                        if(depth<=4 && overlap>best){best=overlap;layer.receiver=int(k);}
                    }
                }
            }
            if (id=="police") {
                if (!record.floor || !record.cabinet || entry.at("furniture").size()!=room->furniture.size() ||
                    entry.at("street").empty() || entry.at("street").front().at("file")!="street/street.png" ||
                    entry.at("layers").at(record.cabinet-1).at("file")!="safes/shadow4.png") return false;
                auto &cabinet=record.layers[record.cabinet];
                const auto &locked=entry.at("locked");
                const auto b=locked.at("draw").get<std::array<int,4>>();
                auto &closed=record.alternate;
                closed.bounds={2.F*b[0],2.F*b[1],2.F*b[2],2.F*b[3]};
                closed.depth=cabinet.depth;
                closed.receiver=cabinet.receiver;
                if (closed.receiver<0 || !texture(locked,closed,base)) return false;
                std::swap(cabinet,closed); // Default to one closed and five open.
                for(const auto &detail:entry.at("street"))
                    if(!addStreetLayer(detail,base,350)) return false;
                continue;
            }
            const auto &front=entry.at("facade");
            const auto anchor=front.at("anchor").get<std::array<int,2>>();
            const auto dims=front.at("size").get<std::array<int,2>>();
            record.outside.bounds={-2.F*anchor[0],-2.F*anchor[1],2.F*dims[0],2.F*dims[1]};
            if (!texture(front,record.outside,root)) return false;
            for (const auto &detail:street.at(id))
                if (!addStreetLayer(detail,root.parent_path()/"apron",320)) return false;
        }
        for (const auto &entry:index.at("items")) {
            Layer l;
            l.bounds={0,0,32,32};
            if (!texture(Json{{"file",entry.at("native")}},l,root)) return false;
            staged.drops_.emplace(entry.at("id").get<std::string>(),std::move(l.image));
        }
    } catch (const Json::exception &) { return false; }
    for(const auto &scene:townScenes)
        if(scene.art==TownArt::Modular && !staged.rooms_.contains(scene.id)) return false;
    if (staged.drops_.size()!=2) return false;
    *this=std::move(staged);
    return true;
}

bool TownSurvivalArt::StreetMask::nearPlayer(Vec2 center) const
{
    return depth>center.y+kTownSoleY && center.x+192>=bounds.x && center.y+192>=bounds.y &&
        center.x-192<bounds.x+bounds.w && center.y-192<bounds.y+bounds.h;
}

bool TownSurvivalArt::nearStreetForeground(Vec2 center) const
{
    return std::any_of(streetMasks_.begin(),streetMasks_.end(),
        [&](const StreetMask &mask){return mask.nearPlayer(center);});
}

bool TownSurvivalArt::clipStreet(SDL_Renderer *renderer,Vec2 center,
    const std::function<void()> &sprite,const TownReveal &pose) const
{
    return drawTownClipped(renderer,center,sprite,[&](const auto &subtract) {
        for(const auto &layer:streetMasks_) if(layer.nearPlayer(center))
            for(const auto &run:layer.runs) subtract(run);
    },true,&pose);
}

SDL_Texture *TownSurvivalArt::StreetCutout::apply(const SDL_FRect &dest,const TownFade &fade) const
{
    // Every opening is a horizontal run of 2x2 world cells. Apply the
    // exact same runs as the avatar clip before lighting, never on the HUD.
    const int width=int(dest.w)/2, height=int(dest.h)/2;
    const SDL_Rect rect{int(dest.x),int(dest.y),int(dest.w),int(dest.h)};
    if(std::none_of(fade.holes.begin(),fade.holes.end(),
                    [&](const SDL_Rect &h){return SDL_HasRectIntersection(&h,&rect);})) return nullptr;
    void *data{};
    int pitch{};
    if(!SDL_LockTexture(texture.get(),nullptr,&data,&pitch)) return nullptr;
    auto *base=static_cast<Uint8 *>(data);
    for(int y=0;y<height;++y)
        std::memcpy(base+y*pitch,pixels.data()+y*width,width*4);
    for(const auto &h:fade.holes) {
        const int y=(h.y-int(dest.y))/2;
        if(y<0 || y>=height) continue;
        const int x=(h.x-int(dest.x))/2;
        const int left=std::max(0,x), right=std::min(width,x+h.w/2);
        if(left<right) std::memset(base+y*pitch+left*4,0,(right-left)*4);
    }
    SDL_UnlockTexture(texture.get());
    return texture.get();
}

bool TownSurvivalArt::street(SDL_Renderer *renderer,std::string_view id,Vec2 door,const TownFade *fade,float actorY) const
{
    const auto origin=streetOrigin(door);
    const auto image=[&](const Layer &layer,const SDL_FRect &dest) {
        if(layer.cutout && fade && origin.y+layer.depth>actorY+kTownSoleY) {
            if(auto *tex=layer.cutout->apply(dest,*fade)) return tex;
        }
        return layer.image.get();
    };
    const bool shop=id=="food";
    auto it=rooms_.find(shop?"tools":id);
    if (it==rooms_.end()) return false;
    if (id=="police") {
        // Keep the real roads, kerbs and surroundings. Only the sidewalk
        // strip comes from the staged street background, at native scale.
        for(const auto &layer:it->second.apron) {
            auto dest=layer.bounds;
            dest.x+=origin.x;
            dest.y+=origin.y;
            if (&layer==&it->second.apron.front()) {
                const SDL_FRect src{0,216,640,83};
                dest.y+=2*src.y;
                dest.h=2*src.h;
                if(!SDL_RenderTexture(renderer,layer.image.get(),&src,&dest)) return false;
                // The real street is 60 units farther south than in the review
                // crop. Repeat one course at 1:1 instead of stretching the art.
                const SDL_FRect paving{0,240,640,30};
                const SDL_FRect apron{dest.x,dest.y+dest.h,dest.w,60};
                if (!SDL_RenderTexture(renderer,layer.image.get(),&paving,&apron)) return false;
            } else if(!SDL_RenderTexture(renderer,image(layer,dest),nullptr,&dest)) return false;
        }
        return true;
    }
    const auto &front=it->second.outside;
    auto rect=front.bounds;
    rect.x+=origin.x;
    rect.y+=origin.y;
    for (const auto &layer:it->second.apron) {
        if (&layer==&it->second.apron.front()) {
            const float width=shop ? 240.F : std::min(344.F,rect.w*.5F+16);
            const SDL_FRect source{320-width*.5F,196,width,103};
            const SDL_FRect dest{door.x-width,door.y-94,width*2,206};
            SDL_RenderTexture(renderer,layer.image.get(),&source,&dest);
            // Only share the paving, never the tool shop's loose props.
            if (shop) return false;
        } else {
            auto dest=layer.bounds;
            dest.x+=origin.x;
            dest.y+=origin.y;
            SDL_RenderTexture(renderer,image(layer,dest),nullptr,&dest);
        }
    }
    return SDL_RenderTexture(renderer,front.image.get(),nullptr,&rect);
}

bool TownSurvivalArt::item(SDL_Renderer *renderer,std::string_view id,SDL_FRect target) const
{
    const auto it=drops_.find(id);
    return it!=drops_.end() && SDL_RenderTexture(renderer,it->second.get(),nullptr,&target);
}

void TownSurvivalArt::syncPoliceCabinet(const HomeTownSupply &supply)
{
    const auto it=rooms_.find("police");
    if(it==rooms_.end()) return;
    auto &room=it->second;
    const bool empty=supply.empty(kTownPoliceGun) && supply.empty(kTownPoliceMagazine) &&
        supply.empty(kTownPoliceAmmo);
    if(room.empty==empty) return;
    // Use the same selected texture, receiver mask and actor clipping in
    // all views. No frame-dependent open event or hidden inventory read.
    std::swap(room.layers[room.cabinet],room.alternate);
    room.empty=empty;
}

bool TownSurvivalArt::interior(SDL_Renderer *renderer,std::string_view id,Vec2 center) const
{
    const auto it=rooms_.find(id);
    if (it==rooms_.end()) return false;
    for (const auto &layer:it->second.layers) {
        const auto &b=layer.bounds;
        if(layer.depth && !survivalVisible(id,center,{b.x+b.w*.5F,float(layer.depth)}) &&
            layer.receiver>=0) continue;
        if (it->second.cabinet && !it->second.empty && &layer==&it->second.layers[it->second.cabinet-1]) {
            // Closed leaf casts no projecting door shadow (R5 shadow crop).
            const SDL_FRect src{0,0,20,12},dst{b.x,b.y,40,24};
            if(!SDL_RenderTexture(renderer,layer.image.get(),&src,&dst)) return false;
        } else if(!SDL_RenderTexture(renderer,layer.image.get(),nullptr,&b)) return false;
    }
    // Cover the interior behind the facade of each partition until the
    // observer actually crosses its sill. The front wall stays readable.
    for (const auto &part:townPartitions(id)) if(!part.contains(center)) {
        const SDL_FRect rect{float(part.left),0,float(part.right-part.left),float(part.back)};
        SDL_SetRenderDrawColor(renderer,28,31,31,255);
        SDL_RenderFillRect(renderer,&rect);
    }
    return true;
}

// Apply after lighting, ground objects and the observation layer, in world
// coordinates and before the player/HUD. Never cover a door face or lintel.
void TownSurvivalArt::sealHidden(SDL_Renderer *r,const HomeTownRoom *room,Vec2 eye) {
    if(!room || (townPartitions(room->id).empty() && room->id!="food")) return;
    SDL_BlendMode blend{};
    SDL_GetRenderDrawBlendMode(r,&blend);
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_NONE);
    Uint8 red{},green{},blue{},alpha{};
    SDL_GetRenderDrawColor(r,&red,&green,&blue,&alpha);
    if(room->id=="food" && !townSupplyInStock(eye)) {
        const SDL_FRect rect{0,0,room->size.x,148};
        SDL_SetRenderDrawColor(r,19,20,22,255);
        SDL_RenderFillRect(r,&rect);
    }
    for (const auto &p:townPartitions(room->id)) if(!p.contains(eye)) {
        const SDL_FRect rect{float(p.left),0,float(p.right-p.left),float(p.back)};
        SDL_SetRenderDrawColor(r,13,14,14,255);
        SDL_RenderFillRect(r,&rect);
    }
    SDL_SetRenderDrawColor(r,red,green,blue,alpha);
    SDL_SetRenderDrawBlendMode(r,blend);
}

void TownSurvivalArt::revealFloor(SDL_Renderer *r,std::string_view id,const std::vector<SDL_Rect> &holes) const {
    const auto it=rooms_.find(id);
    if(it==rooms_.end() || it->second.layers.empty()) return;
    const auto &floor=it->second.layers[it->second.floor];
    for(const auto &run:holes) {
        const SDL_FRect strip{float(run.x),float(run.y),float(run.w),float(run.h)};
        SDL_FRect dst{};
        if(!SDL_GetRectIntersectionFloat(&strip,&floor.bounds,&dst)) continue;
        const SDL_FRect src{(dst.x-floor.bounds.x)/2,(dst.y-floor.bounds.y)/2,dst.w/2,dst.h/2};
        // The floor PNG is cut out underneath each partition. Supply its
        // missing backing only inside the current dither runs. Repeat the
        // last intact 22-row course, keeping tile/board joints aligned.
        // Never resample a composited room (it could contain hidden loot).
        for (const auto &part:townPartitions(id)) {
            const float top=float(part.back),left=float(part.left);
            if (dst.y<top || dst.y>=part.front || dst.x+dst.w<=left || dst.x>=part.right) continue;
            auto backing=src;
            auto patch=dst;
            const float skip=std::max(0.F,left-dst.x);
            patch.x+=skip;
            patch.w=std::min(patch.w-skip,float(part.right)-patch.x);
            backing.x+=skip*.5F;
            backing.w=patch.w*.5F;
            backing.y=(top-floor.bounds.y)*.5F-22+static_cast<int>((dst.y-top)*.5F)%22;
            SDL_RenderTexture(r,floor.image.get(),&backing,&patch);
        }
        SDL_RenderTexture(r,floor.image.get(),&src,&dst);
    }
}

void TownSurvivalArt::receivers(UiRaidVisibilityV6 &vis,std::string_view id) const
{
    const auto it=rooms_.find(id);
    if(it==rooms_.end()) return;
    for(const auto &layer:it->second.layers) {
        if (!layer.depth) continue;
        vis.receiver(static_cast<std::size_t>(layer.receiver),layer.mask);
    }
}

bool TownSurvivalArt::clipAvatar(SDL_Renderer *r,std::string_view id,Vec2 center,
                                 const std::function<void()> &sprite,const TownReveal *avatar) const
{
    const auto it=rooms_.find(id);
    if (it==rooms_.end()) return false;
    return drawTownClipped(r,center,sprite,[&](const auto &subtract) {
        for (const auto &layer:it->second.layers) {
            if (layer.depth<=center.y+kTownSoleY || layer.bounds.x>center.x+192 ||
                layer.bounds.x+layer.bounds.w<center.x-192) continue;
            for (const auto &rect:layer.mask) subtract(rect);
        }
    },true,avatar);
}

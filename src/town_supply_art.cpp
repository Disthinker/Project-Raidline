#include "town_supply_art.h"
#include "home_town_spatial.h"
#include "home_town_spatial.h"
#include "ui_raid_visibility_v6.h"
#include "town_reveal.h"

#include "authored_player_sprite.h"
#include "home_founding_types.h"
#include "home_town_rooms.h"
#include "town_supply_aging.h"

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

// Authored masks use half-open coordinates in the 334 x 273 interior.
// Keep day-independent fields on the CPU. Only the visible state layer for
// each object is composited, so a looted shelf cannot retain a dusty product.
namespace aging {
using namespace town_supply_aging;
enum class Material { None, Fixture, Floor, Stone, Cap, Frame };
struct Cell {
    Material material{};
    float load{}, pigment{}, seep{};
};
constexpr int stride = 334;

std::vector<Cell> materialMap()
{
    using enum Material;
    std::vector<Cell> map(stride * 273);
    const auto plane = [&](int x, int y, int r, int b, float weight, Material kind=Fixture) {
        for (int j=y; j<b; ++j)
            std::fill(map.begin()+stride*j+x,map.begin()+stride*j+r,Cell{kind,weight});
    };
    plane(20,137,317,259,37,Floor);
    plane(20,60,170,74,28,Floor);
    constexpr int edges[][4]={{20,138,316,145},{20,144,25,258},{309,147,317,258},
        {20,253,151,259},{219,254,317,259},{38,159,46,250},{209,172,219,221},
        {72,222,93,226},{132,222,155,226}};
    for (const auto &[x,y,r,b] : edges) plane(x,y,r,b,56,Floor);
    plane(151,253,219,260,0,None);
    plane(86,242,128,259,0,None); // basket silhouettes
    for (int x : {21,69}) {
        plane(x-1,106,x+46,155,0,None);
        plane(x,107,x+45,154,9);
        plane(x,107,x+45,111,100);
        plane(x+1,111,x+44,113,73);
        plane(x+1,149,x+44,151,62);
        plane(x+1,153,x+43,154,53);
        for (int y : {124,134,144}) {
            plane(x+2,y,x+20,y+1,29);
            plane(x+24,y,x+42,y+1,29);
        }
    }
    constexpr int shelves[][5]={{73,160,90,219,197},{134,160,151,219,197},{21,161,35,250,226}};
    for (const auto &[x,y,r,b,lip] : shelves) {
        plane(x-1,y-1,r+1,b+1,0,None);
        plane(x+1,y+1,r,lip,83); plane(x+1,lip,r,b,13); plane(x,y,r,y+1,100);
        for (int i=x+2; i<r; i+=7) plane(i,y+2,i+1,lip,65);
        for (int j=y+10; j<lip; j+=10) plane(x+1,j,r,j+1,94);
        for (int j=lip; j<b; j+=7) plane(x+1,j,r,j+1,80);
    }
    // Counter top, till, drawer and receipt slot have different exposure.
    plane(219,166,317,192,0,None); plane(219,167,246,225,0,None); plane(294,147,317,170,0,None);
    plane(220,169,245,224,12); plane(245,176,317,190,12);
    plane(221,168,246,209,98); plane(245,167,316,176,100);
    plane(221,208,245,210,82); plane(246,175,316,176,90);
    plane(233,177,244,207,33); plane(250,156,269,168,5); plane(251,156,268,158,91);
    plane(296,149,316,153,85); plane(296,154,316,170,15);
    for (int j=154; j<166; j+=3) plane(296,j,316,j+1,46);
    plane(250,176,271,191,8); plane(250,175,271,176,58);
    plane(269,162,277,171,9); plane(284,163,293,173,9); plane(254,167,270,172,9);
    plane(22,19,63,65,14);
    plane(23,34,42,42,80); plane(43,19,61,27,80); plane(33,43,51,51,80); plane(42,28,61,32,80);
    for (int x : {73,122}) {
        plane(x,19,x+43,62,11); plane(x+2,20,x+41,27,92);
        for (int y : {35,47,59}) plane(x+2,y-2,x+41,y+1,82);
    }
    plane(180,122,234,124,92); plane(256,122,311,124,88);
    struct Drain { int x; float width; int length; };
    constexpr Drain drains[]={{179,5,10},{186,2,6},{192,1.6F,4},{201,3,6},{227,2,5},{231,4,11},
        {256,4,9},{262,2,4},{276,1.7F,6},{299,2,5},{306,2.2F,7},{310,4,10}};
    for (int y=11; y<266; ++y) for (int x=13; x<325; ++x) {
        auto &m = map[y*stride+x];
        if (m.material != None) {
            const bool floor=m.material==Floor;
            const float w=floor?18.F:7.F, h=floor?10.F:4.F;
            const float n=.58F*field(x,y,w,h,8131)+.35F*field(x,y,std::max(3.F,w/3),std::max(2.F,h/3),21983)
                +.07F*sample(x,y,1599);
            m.seep=std::max(0.F,std::round(260*(n-.17F))); // dust threshold
            m.pigment=std::floor(field(x,y,w*.65F,h*.63F,421)*4.4F);
            continue;
        }
        const auto box=[=](int l,int t,int r,int b) {return x>=l && y>=t && x<r && y<b;};
        const bool stock=box(20,19,170,54);
        const bool cap=box(13,11,177,19)||box(13,19,19,74)||box(171,19,177,74)||box(13,74,325,81)||
            box(13,81,19,266)||box(318,81,325,266)||box(19,259,151,266)||box(219,259,318,266);
        if (!cap && !stock && !box(20,81,318,137)) continue;
        if (stock && (box(21,19,70,54)||box(71,19,117,54)||box(120,19,166,54))) continue;
        if (box(20,106,115,137)||box(132,91,160,137)) continue;
        const float large=field(x,y,13,11,931), patch=field(x,y,6,4,253), fine=field(x,y,3,5,573);
        const float n=quantize(.56F*large+.31F*patch+.13F*fine,12);
        m.pigment=quantize(field(x,y,13,6,891),6);
        if (cap) { m.material=Cap; m.load=.11F+.23F*n; continue; }
        if (box(129,88,164,137)) {
            m.material=Frame; m.load=.23F+.2F*n+.24F*unit((y-119)/16.F); continue;
        }
        if (box(179,90,234,125)||box(255,90,311,125)) {
            // Panes, holes and cracks belong exclusively to TownSupplyWeather.
            if (box(181,92,206,121)||box(208,92,232,121)||box(257,92,282,121)||box(284,92,309,121)) continue;
            m.material=Frame; m.load=.30F+n*.39F+.15F*(y>=119); continue;
        }
        m.material=Stone;
        const int side=stock?std::min(x-20,169-x):std::min({x-20,317-x,std::abs(x-129),std::abs(x-163)});
        const float foot=unit((y-(stock?54:137)+16+6*(n-.5F))/16);
        const float ledge=unit(1-std::abs(y-(stock?19:81))/6.F);
        const float body=field(x,y,22,13,1137)*.44F+large*.56F;
        float soil=.065F+.436F*body+.182F*unit(1-side/13.F)+.135F*ledge+.37F*foot;
        if (y>=125) for (const auto &drain : drains) {
            const float v=float(y-125)/drain.length;
            if (v<1 && std::abs(x-drain.x+std::round(fine-.5F))<drain.width*(1-v*.67F)) {
                soil+=(.22F+.15F*field(x,y,2,4,859))*(1-v*.48F);
                m.seep=std::max(m.seep,.76F-.5F*v);
            }
        }
        if (y<106 && x<115) soil+=unit((y-95)/10.F)*(.04F+.135F*large);
        if (y>=89 && ((x<129 && x>123)||(x>=164 && x<=167))) soil+=.08F+.11F*patch;
        m.load=quantize(soil,16);
    }
    return map;
}

SDL_Color weathered(SDL_Color c, const Cell &m, float age, float lift, int x, int y)
{
    using enum Material;
    if (!c.a || m.material==None) return c;
    const float light=(2*c.r+3*c.g+c.b)/6.F;
    const auto channel=[](float v) {return static_cast<Uint8>(std::clamp(std::round(v),0.F,255.F));};
    const auto tint=[&](SDL_Color color,float t) {
        return SDL_Color{channel(std::lerp(float(c.r),float(color.r),t)),channel(std::lerp(float(c.g),float(color.g),t)),
                         channel(std::lerp(float(c.b),float(color.b),t)),c.a};
    };
    if (m.material==Floor || m.material==Fixture) {
        const bool floor=m.material==Floor;
        const int sat=std::max({c.r,c.g,c.b})-std::min({c.r,c.g,c.b});
        if (light<43 || (floor && (sat>26 || light<119 || light>200))) return c;
        if (floor && x>=155 && x<219 && y>=211 && (c.b>c.r+3 || c.r>c.g+18)) return c;
        const float level=lift*(floor?175:191)+10-m.seep;
        if (level<0) return c;
        float density=(.11F+.53F*lift)*(.24F+.76F*unit(level/61));
        if (sat>41) density*=.39F;
        if (light<85) density*=.52F;
        constexpr SDL_Color pigments[]={{130,117,94,255},{158,145,119,255},{187,174,147,255},
                                        {208,196,168,255},{220,209,183,255}};
        return tint(pigments[int(m.pigment)],quantize(density*m.load*.01F,32));
    }
    const bool stone=m.material==Stone;
    const float u=unit(age*m.load), crust=unit((u-.32F)*1.8F);
    const float dark=std::max(0.F,std::min(light-32,(stone?74:60)*u+23*crust))*
                     (stone?1.F:m.material==Cap?.86F:.83F);
    const float warmth=(stone?1.F:.57F)*(1+m.pigment*.6F);
    c.r=channel(c.r-.89F*dark);
    c.g=channel(c.g-.94F*dark-2*u*warmth);
    c.b=channel(c.b-.95F*dark-12*u*warmth);
    if (stone && m.seep>0) return tint({89,69,44,255},.37F*m.seep*age);
    if (m.material==Frame) return tint({109,91,65,255},age*m.load*.24F);
    return c;
}
} // namespace aging

std::size_t state(const HomeTownSupply &supply, std::size_t index)
{
    if (supply.empty(index)) return 2;
    return supply.opened[index] ? 1 : 0;
}

enum class Passage { None, Under, Cutaway, StockAisle };

float feetY(Vec2 center)
{
    // The standing contact row in playerAvatarBounds ends 35 world units
    // below center. The collision box ends at 26 and is only for movement.
    return center.y + kTownSoleY;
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
Texture interiorTexture(SDL_Renderer *renderer, const std::filesystem::path &path,
                        std::vector<SDL_Rect> *opaque, SDL_Rect &area, std::vector<SDL_Color> &original)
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
            SDL_GetRectUnion(&bounds,&run,&bounds);
            if (!opaque) continue;
            const auto prev = std::ranges::find_if(*opaque,[&](const SDL_Rect &r){
                return r.x == run.x && r.w == run.w && r.y+r.h == run.y;
            });
            if (prev != opaque->end()) prev->h += 2;
            else opaque->push_back(run);
        }
    }
    if (SDL_RectEmpty(&bounds)) return {};
    area={bounds.x/2,bounds.y/2,bounds.w/2,bounds.h/2};
    original.resize(area.w*area.h);
    for (int y=0; y<area.h; ++y) {
        const auto *row=static_cast<const Uint8 *>(pixels->pixels)+(area.y+y)*pixels->pitch+area.x*4;
        SDL_memcpy(original.data()+y*area.w,row,area.w*sizeof(SDL_Color));
    }
    Texture image{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STATIC,334,273),
                  {bounds.x*.5F,bounds.y*.5F,bounds.w*.5F,bounds.h*.5F}};
    if (!image.valid() || !SDL_SetTextureBlendMode(image.get(),SDL_BLENDMODE_BLEND) ||
        !SDL_UpdateTexture(image.get(),nullptr,pixels->pixels,pixels->pitch)) return {};
    return image;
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

bool TownSupplyArt::ageSurfaces(std::uint64_t completedDays) const
{
    const int day=static_cast<int>(std::min<std::uint64_t>(completedDays,59));
    if (day==appliedDay_) return true;
    // Only update on a day change or save restore. Always derive from clean
    // pixels, including matching foreground sprites. No renderer readbacks.
    static const auto map=aging::materialMap();
    const float phase=day/59.F;
    const float age=phase*(1.34F-.34F*phase);
    const float lift=1-std::pow(1-(day+1)/60.F,1.55F);
    std::vector<SDL_Color> scratch;
    appliedDay_=-1;
    for (const auto &layer : surfaces_) {
        const auto &a=layer.area;
        const auto *source=layer.original.data();
        if (day) {
            scratch.resize(layer.original.size());
            for (int y=0; y<a.h; ++y) for (int x=0; x<a.w; ++x) {
                const int i=x+y*a.w;
                const auto &m=map[a.x+x+(a.y+y)*aging::stride];
                scratch[i]=aging::weathered(source[i],m,age,lift,a.x+x,a.y+y);
            }
            source=scratch.data();
        }
        if (!SDL_UpdateTexture(layer.image,&a,source,a.w*static_cast<int>(sizeof(SDL_Color)))) return false;
    }
    appliedDay_=day;
    return true;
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
            // Keep privacy masks, the moved threshold floor and the exterior
            // unmodified. None of those planes contains exposed room material.
            const bool interior=width==334 && file!=core.at("stock").at("hideLast") &&
                                file!=core.at("door").at("profiles").at("open").at("cutBeforeActor");
            SurfaceLayer surface;
            auto image = interior ? interiorTexture(renderer,root/path,mask,surface.area,surface.original)
                                  : loadInventoryTexture(renderer,root/path);
            float w{}, h{};
            if (!image.valid() || !SDL_GetTextureSize(image.get(),&w,&h) || w != width || h != height ||
                !SDL_SetTextureScaleMode(image.get(),SDL_SCALEMODE_NEAREST))
                throw std::runtime_error("missing or mismatched room layer " + path.generic_string());
            if (interior) {
                surface.image=image.get();
                surfaces_.push_back(std::move(surface));
            }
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
        // A separate native, privacy-safe storefront with its own roof. Never
        // stretch a strip of the reference street across the town footprint.
        const auto outside=root.parent_path().parent_path().parent_path()/"town_survival/v1/food";
        street_=loadInventoryTexture(renderer,outside/"facade.png");
        float width{},height{};
        if (!street_.valid() || !SDL_GetTextureSize(street_.get(),&width,&height) ||
            width!=224 || height!=200 || !SDL_SetTextureScaleMode(street_.get(),SDL_SCALEMODE_NEAREST))
            throw std::runtime_error("missing convenience store facade");
        for (const auto name : objects) {
            const auto &object = core.at("foreground").at(name);
            auto &front = fronts_.emplace_back();
            const std::string_view key=name;
            const auto &shop=*findHomeTownRoom("food");
            front.receiver=townFurnitureIndex(shop,key=="storeBWest" ? "stockRack" : key=="coldL" ? "coldR" : key);
            if(front.receiver>=shop.walls.size()) throw std::runtime_error("unbound foreground");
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

bool TownSupplyArt::drawInterior(SDL_Renderer *renderer, const HomeTownSupply &supply, Vec2 center,
                                 std::uint64_t completedDays) const
{
    if (!renderer || owner_ != renderer || !ageSurfaces(completedDays)) return false;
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

bool drawTownClipped(SDL_Renderer *renderer,Vec2 center,const std::function<void()> &drawSprite,
    const std::function<void(const std::function<void(SDL_Rect)> &)> &occluders,bool reveal,const TownReveal *avatar)
{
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
    // Only body/foot ink may open the foreground. The gun never opens its
    // own sight line. Build the union before removing any pixels so that
    // intersecting shelves and jambs have one world-locked pattern.
    const bool posed=avatar && !avatar->ink.empty();
    auto *fade=avatar?avatar->fade:nullptr;
    const bool preparing=avatar && avatar->prepare && fade;
    if(preparing) fade->holes.clear();
    int cx=static_cast<int>(std::round(center.x*.5F));
    int cy=static_cast<int>(std::round(center.y*.5F));
    if(fade && fade->initialized && !preparing) {
        cx=fade->cx;
        cy=fade->cy;
    }
    constexpr int rx=33,ry=29,cols=2*rx,rows=2*ry;
    const int x0=(cx-rx)*2,y0=(cy-ry)*2;
    std::array<bool,cols*rows> blocked{};
    std::array<int,cols> bottom{};
    std::vector<SDL_FRect> cover;
    bool touches=false;
    occluders([&](SDL_Rect mask){
        if(!SDL_HasRectIntersection(&extent,&mask)) return;
        cover.push_back({float(mask.x),float(mask.y),float(mask.w),float(mask.h)});
        if(!reveal || mask.x>=x0+cols*2 || mask.x+mask.w<=x0 ||
           mask.y>=y0+rows*2 || mask.y+mask.h<=y0) return;
        if(!touches) touches=!posed || std::any_of(avatar->ink.begin(),avatar->ink.end(),
            [&](const SDL_Rect &run){return SDL_HasRectIntersection(&run,&mask);});
        for(int i=std::max(0,(mask.x-x0)/2);i<cols && x0+i*2<mask.x+mask.w;++i) {
            bottom[i]=std::max(bottom[i],mask.y+mask.h);
            for(int j=std::max(0,(mask.y-y0)/2);j<rows && y0+j*2<mask.y+mask.h;++j)
                blocked[j*cols+i]=true;
        }
    });
    if(preparing) {
        // Only the simulation clock advances. Scope redraws reuse the same exposure.
        if(!fade->initialized || std::abs(cx-fade->cx)>rx || std::abs(cy-fade->cy)>ry)
            fade->level=touches?1.F:0.F;
        else fade->level=std::clamp(fade->level+fade->seconds*(touches?10.F:-1.F/.15F),0.F,1.F);
        if(fade->level<1.e-5F) fade->level=0;
        fade->seconds=0;
        fade->initialized=true;
        fade->cx=cx;
        fade->cy=cy;
        fade->touching=touches;
    }
    if(cover.empty()) {if(!preparing) drawSprite();return true;}
    const float amount=fade && fade->initialized ? fade->level : (touches?1.F:0.F);
    touches=reveal && amount>0;
    std::vector<SDL_Rect> holes;
    std::vector<SDL_FRect> erase;
    if(touches && posed && !preparing) {
        // Keep the rectangle exterior to the reveal window.
        const SDL_Rect window{x0,y0,cols*2,rows*2};
        for(const auto &m:cover) {
            const SDL_Rect rect{int(m.x),int(m.y),int(m.w),int(m.h)};
            SDL_Rect hit{};
            if(!SDL_GetRectIntersection(&rect,&window,&hit)) {erase.push_back(m);continue;}
            const float l=float(hit.x),t=float(hit.y),r=l+hit.w,b=t+hit.h;
            if(t>m.y) erase.push_back({m.x,m.y,m.w,t-m.y});
            if(b<m.y+m.h) erase.push_back({m.x,b,m.w,m.y+m.h-b});
            if(l>m.x) erase.push_back({m.x,t,l-m.x,b-t});
            if(r<m.x+m.w) erase.push_back({r,t,m.x+m.w-r,b-t});
        }
    }
    if(touches) for(int j=0;j<rows;++j) {
        const int y=y0/2+j;
        int start=-1,cut=-1;
        for(int i=0;i<=cols;++i) {
            const int x=x0/2+i;
            const bool open=i<cols && blocked[j*cols+i] &&
                // Keep the contact strip at a planted base only. A lintel
                // above the actor's center has no ground-contact edge.
                (posed ? (!avatar->keepContactEdge || bottom[i]<=cy*2 || y*2<bottom[i]-6)
                       : std::abs(x-cx)<16 && std::abs(y-cy)<17) &&
                vision::reveal(x-cx,y-cy,x,y,posed?35./26.:.8,amount);
            const bool hide=!preparing && posed && !open && i<cols && blocked[j*cols+i];
            if(hide && cut<0) cut=i;
            if(!hide && cut>=0) {
                erase.push_back({float(x0+cut*2),float(y*2),float((i-cut)*2),2});
                cut=-1;
            }
            if(open && start<0) start=i;
            if(!open && start>=0) {
                holes.push_back({x0+start*2,y*2,2*(i-start),2});
                start=-1;
            }
        }
    }
    if(preparing) {
        fade->holes=std::move(holes);
        return true;
    }
    // Render the current pose just once into transparent space. Cut the
    // non-revealed cells there, not into the scene or the live visibility mask.
    if(posed && avatar->scratch) {
        auto *target=SDL_GetRenderTarget(renderer);
        SDL_Rect viewport{};
        const bool hasViewport=SDL_RenderViewportSet(renderer);
        SDL_GetRenderViewport(renderer,&viewport);
        float sx{},sy{};
        SDL_GetRenderScale(renderer,&sx,&sy);
        SDL_BlendMode mode{};
        Uint8 r{},g{},b{},a{};
        SDL_GetRenderDrawBlendMode(renderer,&mode);
        SDL_GetRenderDrawColor(renderer,&r,&g,&b,&a);
        if(SDL_SetRenderTarget(renderer,avatar->scratch)) {
            // 32767 + a positive offset can invalidate the entire D3D11
            // viewport. Only world positions up to the local target's far edge matter.
            const SDL_Rect view{-extent.x,-extent.y,std::max(384,extent.x+384),std::max(384,extent.y+384)};
            SDL_SetRenderScale(renderer,1,1);
            SDL_SetRenderClipRect(renderer,nullptr);
            SDL_SetRenderViewport(renderer,&view);
            SDL_SetRenderDrawColor(renderer,0,0,0,0);
            SDL_RenderClear(renderer);
            drawSprite();
            SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(renderer,0,0,0,0);
            const auto &cuts=touches?erase:cover;
            if(!cuts.empty()) SDL_RenderFillRects(renderer,cuts.data(),int(cuts.size()));
            SDL_SetRenderTarget(renderer,target);
            SDL_SetRenderScale(renderer,sx,sy);
            SDL_SetRenderViewport(renderer,hasViewport?&viewport:nullptr);
            SDL_SetRenderClipRect(renderer,clipped?&original:nullptr);
            SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
            const SDL_FRect dst{float(extent.x),float(extent.y),384,384};
            SDL_RenderTexture(renderer,avatar->scratch,nullptr,&dst);
            SDL_SetRenderDrawBlendMode(renderer,mode);
            SDL_SetRenderDrawColor(renderer,r,g,b,a);
            return true;
        }
    }
    // Legacy sprites and renderers without target textures.
    for(const auto &m:cover) subtract({int(m.x),int(m.y),int(m.w),int(m.h)});
    for(const auto &run:holes) {
        SDL_Rect hit{};
        if(SDL_GetRectIntersection(&run,&original,&hit))visible.push_back(hit);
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

// This shop's base PNG already contains furniture. Sample an unobstructed
// floor tile in the same aged texture, aligned to the 24px floor joints.
// Restore only the dither openings BEFORE lighting, never after the veil.
void TownSupplyArt::revealFloor(SDL_Renderer *r,std::string_view,const std::vector<SDL_Rect> &holes) const {
    for(const auto &run:holes) {
        for(int x=run.x;x<run.x+run.w;) {
            const int u=(x/2)%24;
            const int n=std::min(24-u,(run.x+run.w-x)/2);
            const SDL_FRect src{float(168+u),float(168+(run.y/2)%24),float(n),1};
            const SDL_FRect dst{float(x),float(run.y),float(2*n),2};
            SDL_RenderTexture(r,base_.get(),&src,&dst);
            x+=2*n;
        }
    }
}

void TownSupplyArt::receivers(UiRaidVisibilityV6 &vis,const HomeTownSupply &supply,Vec2 center) const
{
    // Partition the shared cold cabinet and warehouse runs by their original owner.
    const bool stock=supply.doorOpen && townSupplyInStock(center);
    for(std::size_t i=0;i<fronts_.size();++i) {
        const auto &front=fronts_[i];
        if (front.stock && !stock) continue;
        vis.receiver(front.receiver,front.mask[front.container?state(supply,*front.container):0]);
    }
}

bool TownSupplyArt::clipAvatar(SDL_Renderer *renderer, const HomeTownSupply &supply, Vec2 center,
                               const std::function<void()> &drawSprite,bool reveal,const TownReveal *avatar) const
{
    if (!renderer || owner_ != renderer || !drawSprite) return false;
    return drawTownClipped(renderer,center,drawSprite,[&](const auto &subtract){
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
    // Room access controls which layers are submitted above, never whether
    // the local actor can show through a visible wall, jamb or shelf.
    },reveal,avatar);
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
    const SDL_FRect dest{door.x-220,door.y-58-400,448,400};
    return SDL_RenderTexture(renderer,street_.get(),nullptr,&dest);
}

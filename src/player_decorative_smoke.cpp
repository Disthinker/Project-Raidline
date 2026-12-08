#include "player_decorative_smoke.h"

#include "decorative_smoke_exhale_samples.h"
#include "muzzle_smoke_motion.h"
#include "raid_space_spatial_index.h"
#include "texture.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <numbers>
#include <vector>

namespace {
constexpr double kStep = 1.0 / 120;
constexpr float dt = static_cast<float>(kStep);
constexpr float pi = std::numbers::pi_v<float>;
constexpr int kTileSize = 64;
constexpr std::size_t kMaximumTiles = 80;
constexpr std::size_t kMaximumWisps = 192;
constexpr std::size_t kMaximumRings = 3;
constexpr int kExhaleTicks = 48;
constexpr int kTipTicks = 276;
constexpr int kRingTicks = 228;
constexpr float kRingLife = 1.90F;

float smooth(float x)
{
    x = std::clamp(x, 0.F, 1.F);
    return x*x*(3.F-2.F*x);
}

using Motion = muzzle_smoke::Motion;
using Tick = long long;
using Socket = DecorativeSmokeSocket;

Motion birth(const Socket& socket, Vec2 velocity = {}, float lift = 0.F)
{
    return {socket.ground, velocity, socket.height, lift};
}

void transport(Motion& m, Vec2 air, float lift, float drag)
{
    const float relax = -std::expm1(-drag*dt);
    const auto step = [&](float& position, float& velocity, float flow) {
        position += flow * dt + (velocity - flow) * relax / drag;
        velocity += (flow - velocity) * relax;
    };
    step(m.ground.x, m.velocity.x, air.x);
    step(m.ground.y, m.velocity.y, air.y);
    step(m.height, m.rise, lift);
}

Socket lerpSocket(const std::optional<Socket>& previous, const Socket& next, float weight)
{
    if (!previous || std::hypot(previous->ground.x-next.ground.x,previous->ground.y-next.ground.y)>32.F)
        return next;
    return {{std::lerp(previous->ground.x,next.ground.x,weight),
             std::lerp(previous->ground.y,next.ground.y,weight)},
            std::lerp(previous->height,next.height,weight),
            previous->heading + weight*std::remainder(next.heading-previous->heading,2*pi)};
}

struct Knot {
    Motion motion;
    Vec2 origin;
    Tick born;
    float phase;
    std::uint64_t chain;
};

struct Wisp {
    Motion motion;
    Vec2 origin;
    Tick born;
    float life, phase, side, size, mass, heading;
};

struct RingNode {
    Motion motion;
    float theta, phase;
};

struct Ring {
    Motion center;
    std::array<RingNode, 56> nodes;
    Vec2 origin;
    Tick born;
    float heading;

    Motion goal(float theta, float age) const
    {
        const float radius = 2.15F + 8.2F*(-std::expm1(-4.8F*age)) + 1.25F*age;
        const float variation = 1.F + (.025F+.10F*smooth(age/1.2F))*std::sin(3*theta+1.2F*age+.7F)
            + .033F*std::sin(5*theta-.9F*age);
        const float a = radius*variation*std::cos(theta);
        const float b = radius*variation*std::sin(theta);
        const float x = .68F*a-.13F*b, y = .48F*a;
        const float dx = std::cos(heading), dy = std::sin(heading);
        Motion result = center;
        result.ground.x += dx*x - dy*y;
        result.ground.y += dy*x + dx*y;
        result.height += b/.80F+.22F*a;
        return result;
    }
};

struct Stamp {
    Vec2 center, ground;
    float rx, ry, angle, depth, phase, erosion;
};

struct Tile {
    int x{}, y{};
    std::array<float,kTileSize*kTileSize> density;
    Texture texture;
    bool ready{};
};

struct Paint {
    explicit Paint(std::vector<Tile>& tilePool, const RaidSpaceBlockerIndex* geometry)
        : tiles(tilePool), walls(geometry) {}

    std::vector<Tile>& tiles;
    const RaidSpaceBlockerIndex* walls;
    std::map<std::pair<int,int>,std::size_t> used;
    std::vector<std::size_t> blockers;

    void deposit(const Stamp& s)
    {
        if (s.depth <= .0008F || s.rx <= .05F || s.ry <= .05F) return;
        const float ca = std::cos(s.angle), sa = std::sin(s.angle);
        const float ex = std::hypot(s.rx*ca,s.ry*sa)*1.22F+1.F;
        const float ey = std::hypot(s.rx*sa,s.ry*ca)*1.22F+1.F;
        float x0 = s.center.x-ex, x1 = s.center.x+ex;
        float y0 = s.center.y-ey, y1 = s.center.y+ey;
        if (walls) {
            const Vec2 source = s.ground;
            if (!walls->hasLineOfSight(source,s.center)) return;
            walls->queryCandidateIndices({{x0,y0},{x1-x0,y1-y0}},blockers);
            for (const auto index : blockers) {
                const auto& wall = walls->blockerBounds(index);
                const float left = wall.position.x, right = left+wall.size.x;
                const float top = wall.position.y, bottom = top+wall.size.y;
                if (right <= x0 || left >= x1 || bottom <= y0 || top >= y1) continue;
                const float dx = std::max(left-source.x,source.x-right);
                const float dy = std::max(top-source.y,source.y-bottom);
                if (dx < 0 && dy < 0) return;
                if (dx >= dy) {
                    if (source.x <= left) x1 = std::min(x1,std::floor(left-.5F));
                    else x0 = std::max(x0,std::ceil(right-.5F));
                } else if (source.y <= top) y1 = std::min(y1,std::floor(top-.5F));
                else y0 = std::max(y0,std::ceil(bottom-.5F));
            }
        }
        const int left = static_cast<int>(std::floor(x0)), right = static_cast<int>(std::ceil(x1));
        const int top = static_cast<int>(std::floor(y0)), bottom = static_cast<int>(std::ceil(y1));
        if (left > right || top > bottom) return;
        const auto tileOrigin = [](int coordinate) {
            return coordinate>=0 ? coordinate/kTileSize*kTileSize
                                 : ((coordinate+1)/kTileSize-1)*kTileSize;
        };
        const float cosX = ca/s.rx, sinX = sa/s.rx, cosY = ca/s.ry, sinY = sa/s.ry;
        for (int ty=tileOrigin(top); ty<=bottom; ty+=kTileSize) {
            for (int tx=tileOrigin(left); tx<=right; tx+=kTileSize) {
                const auto key = std::pair{tx,ty};
                auto entry = used.find(key);
                if (entry == used.end()) {
                    const auto index = used.size();
                    if (index == kMaximumTiles) continue;
                    if (index == tiles.size()) tiles.emplace_back();
                    auto& tile = tiles[index];
                    tile.x=tx;
                    tile.y=ty;
                    tile.density.fill(0.F);
                    tile.ready=false;
                    entry=used.emplace(key,index).first;
                }
                auto& field = tiles[entry->second].density;
                for (int y=std::max(top,ty); y<=std::min(bottom,ty+kTileSize-1); ++y) {
                    const float dy = y+.5F-s.center.y;
                    for (int x=std::max(left,tx); x<=std::min(right,tx+kTileSize-1); ++x) {
                        const float dx = x+.5F-s.center.x;
                        const float u = dx*cosX+dy*sinX, v = -dx*sinY+dy*cosY;
                        const float distance = u*u+v*v;
                        if (distance >= 1.48F) continue;
                        const float ripple = .57F*std::sin(4.7F*u+2.4F*v+s.phase)
                            + .43F*std::sin(6.3F*v-2.1F*u-s.phase*.71F);
                        const float rim = 1.F-distance+(.055F+.19F*s.erosion)*ripple;
                        if (rim <= 0.F) continue;
                        const float lobe = .66F+.34F*std::sin(4.1F*u-2.9F*v+s.phase+1.48F*std::sin(2.6F*v+s.phase*.4F));
                        const float torn = std::clamp((lobe-.26F*s.erosion)*3.1F,0.F,1.F);
                        field[(y-ty)*kTileSize+x-tx] += s.depth*rim*rim*(.66F+.34F*lobe)*torn;
                    }
                }
            }
        }
    }
};
} // namespace

struct PlayerDecorativeSmoke::State {
    bool tipEnabled{};
    std::optional<Socket> pendingBreath, pendingRing;
    std::uint64_t tipChain{};
    Tick tick{};
    std::vector<Tick> breaths;
    std::optional<Socket> tipRoot;
    DecorativeSmokeSockets previous{};
    std::vector<Knot> tip;
    std::vector<Wisp> wisps;
    std::vector<Ring> rings;
    std::vector<std::size_t> blockers;
    mutable std::vector<Tile> tiles;
    mutable Tick painted{-1};
    mutable const Rect* paintedBlockers{};
    mutable std::size_t paintedCount{};

    void createRing(const Socket&, const RaidSpaceBlockerIndex*);
    void createPacket(const Socket&, int elapsed);
    void step(float wind, const DecorativeSmokeSockets&, const RaidSpaceBlockerIndex*);
    void paintTip(Paint&, Tick) const;
    void paintBreath(Paint&, Tick) const;
    void paintRings(Paint&, Tick) const;
    void paint(SDL_Renderer*, const RaidSpaceBlockerIndex*) const;

    void constrain(Motion& motion, Vec2 before, Vec2 origin, const RaidSpaceBlockerIndex* walls)
    {
        if (walls) muzzle_smoke::constrain(motion,before,origin,*walls,blockers);
    }
};

void PlayerDecorativeSmoke::State::createRing(const Socket& socket, const RaidSpaceBlockerIndex* walls)
{
    if (rings.size() == kMaximumRings) rings.erase(rings.begin());
    auto& ring = rings.emplace_back();
    ring.center = birth(socket,{102.F*std::cos(socket.heading),102.F*std::sin(socket.heading)},6.F);
    ring.origin = socket.ground;
    ring.born = tick;
    ring.heading = socket.heading;
    for (std::size_t j=0; j<ring.nodes.size(); ++j) {
        const float theta=2*pi*static_cast<float>(j)/ring.nodes.size();
        auto& n=ring.nodes[j];
        n={ring.goal(theta,0.F),theta,theta+.6F*std::sin(3*theta+.8F)};
        constrain(n.motion,socket.ground,ring.origin,walls);
    }
}

void PlayerDecorativeSmoke::State::createPacket(const Socket& s, int elapsed)
{
    const auto& samples = kDecorativeExhaleSamples[elapsed/4];
    const float progress = elapsed/static_cast<float>(kExhaleTicks-1);
    const float front = 1.F-progress;
    const float pulse = (.46F+.54F*smooth(progress/.14F))*(1.F-.70F*smooth((progress-.55F)/.45F));
    const float dx=std::cos(s.heading), dy=std::sin(s.heading);
    const float swirl = std::lerp(-pi,pi,samples[0]);
    if (wisps.size()+6 > kMaximumWisps) wisps.erase(wisps.begin(),wisps.begin()+6);
    for (int j=0; j<6; ++j) {
        const float theta = swirl + (j<5 ? j*2*pi/5 : 0.F);
        const float edge = j<5 ? 1.F : .16F, side = edge*std::sin(theta);
        const float speed = (82.F+62.F*front)*std::lerp(.87F,1.12F,samples[1+j*4]);
        const float lateral = std::cos(theta)*edge*(13.F+31.F*front);
        const Motion motion = birth(s,{dx*speed-dy*lateral,dy*speed+dx*lateral},11.F+side*(13.F+30.F*front));
        wisps.push_back({motion,s.ground,tick,std::lerp(1.21F,1.74F,samples[2+j*4])+.20F*front,
            theta,side,(5.3F+5.7F*front)*std::lerp(.81F,1.21F,samples[3+j*4]),
            pulse*std::lerp(.15F,.25F,samples[4+j*4])*(j<5 ? 1.F : 1.02F),s.heading});
    }
}

void PlayerDecorativeSmoke::State::step(float wind, const DecorativeSmokeSockets& sockets,
                                         const RaidSpaceBlockerIndex* walls)
{
    const float time = static_cast<float>(tick)*dt;
    const auto root = tipEnabled ? sockets.tip : std::nullopt;
    if (!root || !tipRoot ||
        std::hypot(root->ground.x-tipRoot->ground.x,root->ground.y-tipRoot->ground.y)>32.F)
        ++tipChain;
    tipRoot = root;
    for (auto& n : tip) {
        const float age = static_cast<float>(tick-n.born)*dt;
        const Vec2 before = n.motion.ground;
        const auto air = muzzle_smoke::air(before,time,wind);
        const float gain=smooth((age-.045F)/.46F);
        const float z=n.motion.height;
        const float sway=27.F*std::sin(.145F*z-2.1F*time+.6F)+15.F*std::sin(.238F*z+1.7F*time+1.4F);
        transport(n.motion,{(.13F+.80F*gain)*air.x+gain*sway,(.11F+.68F*gain)*air.y},
                  32.F+8.F*std::exp(-age*1.9F)+4.F*std::sin(n.phase)*gain,4.7F);
        constrain(n.motion,before,n.origin,walls);
    }
    std::erase_if(tip,[&](const Knot& n){ return tick-n.born >= kTipTicks; });
    if (tipRoot && tick%3 == 0) {
        tip.push_back({birth(*tipRoot,{},47.F),tipRoot->ground,tick,2.55F*time+.50F*std::sin(1.67F*time),tipChain});
    }

    for (auto& w : wisps) {
        const float age = static_cast<float>(tick-w.born)*dt;
        const Vec2 before = w.motion.ground;
        const auto air = muzzle_smoke::air(before,time,wind);
        const float roll = std::sin(age*6.F+w.phase*.45F)*std::exp(-1.8F*age);
        transport(w.motion,{air.x*.83F-10.F*std::cos(w.heading)*std::abs(w.side)*roll,
                            air.y*.67F+9.F*std::cos(w.phase)*roll},13.F+10.F*w.side*roll,2.6F);
        constrain(w.motion,before,w.origin,walls);
    }
    std::erase_if(wisps,[&](const Wisp& w){ return static_cast<float>(tick-w.born)*dt >= w.life; });
    if (pendingBreath && sockets.mouth) {
        if (breaths.size() == 4) breaths.erase(breaths.begin());
        breaths.push_back(tick);
    }
    std::erase_if(breaths,[&](Tick since){ return tick-since >= kExhaleTicks; });
    if (sockets.mouth) {
        for (const auto start : breaths) {
            if ((tick-start)%4 == 0)
                createPacket(start==tick && pendingBreath ? *pendingBreath : *sockets.mouth,
                             static_cast<int>(tick-start));
        }
    }

    pendingBreath.reset();

    std::erase_if(rings,[&](const Ring& r){ return tick-r.born >= kRingTicks; });
    for (auto& r : rings) {
        const float age = static_cast<float>(tick-r.born)*dt;
        const Vec2 before = r.center.ground;
        const auto air = muzzle_smoke::air(before,time,wind);
        transport(r.center,{.88F*air.x,.75F*air.y},13.F,2.15F);
        constrain(r.center,before,r.origin,walls);
        for (auto& n : r.nodes) {
            const Vec2 previous = n.motion.ground;
            const auto flow=muzzle_smoke::air(previous,time,wind);
            transport(n.motion,{flow.x+14.F*std::cos(n.theta+.68F),flow.y+11.F*std::sin(n.theta)},
                      13.F+14.F*std::sin(n.phase+age),3.5F);
            const auto aim = r.goal(n.theta,age);
            const float split=.57F+.12F*std::cos(n.theta-1.F);
            const float attach=1.F-smooth((age-split)/.44F);
            const auto relax = [&](float& position,float& velocity,float goal) {
                const float correction=(goal-position)*attach;
                position+=correction;
                velocity+=correction/dt*.42F;
            };
            relax(n.motion.ground.x,n.motion.velocity.x,aim.ground.x);
            relax(n.motion.ground.y,n.motion.velocity.y,aim.ground.y);
            relax(n.motion.height,n.motion.rise,aim.height);
            constrain(n.motion,previous,r.origin,walls);
        }
    }
    if (pendingRing && sockets.mouth) createRing(*pendingRing,walls);
    pendingRing.reset();
    ++tick;
}

void PlayerDecorativeSmoke::State::paintTip(Paint& paint, Tick frame) const
{
    const auto connect = [&](const Knot& a, const Knot& b) {
        if (a.chain!=b.chain || b.born-a.born>3 || (paint.walls && !paint.walls->hasLineOfSight(a.motion.ground,b.motion.ground))) return;
        const auto p=a.motion.projected(), q=b.motion.projected();
        const float length=std::hypot(p.x-q.x,p.y-q.y);
        // A discontinuous socket (a cut or teleport) cannot draw a ribbon
        // through the intervening world.
        if (length > 32.F) return;
        const float age=(static_cast<float>(frame-a.born)+static_cast<float>(frame-b.born))*.5F*dt;
        const float fraction=std::min(1.F,age/2.30F);
        const float roll=smooth((age-.22F)/1.22F);
        const Vec2 center{(p.x+q.x)*.5F,(p.y+q.y)*.5F};
        const Vec2 ground{(a.motion.ground.x+b.motion.ground.x)*.5F,(a.motion.ground.y+b.motion.ground.y)*.5F};
        const float tangent=std::atan2(p.y-q.y,p.x-q.x);
        const float nx=-std::sin(tangent), ny=std::cos(tangent);
        const float phase=.5F*(a.phase+b.phase);
        const float twist=std::sin(phase*2.7F+age*3.1F+.7F*std::sin(phase*1.31F));
        const float width=.87F+roll*(1.65F+.78F*(1.F+twist));
        const float fade=1.F-smooth((fraction-.59F)/.41F);
        const float gaps=1.F-roll*.89F*smooth((.5F+.5F*std::sin(phase*5.2F-age*3.6F)-.44F)/.48F);
        const float mass=(.76F-.27F*fraction)*fade*length*gaps;
        const float spread=roll*(1.F+2.8F*roll)*twist;
        paint.deposit({center,ground,width+length*.65F,width*.95F,tangent,
                       mass/std::max(.62F,width*.77F),phase,roll*.76F});
        for (const float sign : {-1.F,1.F}) {
            const float mix=.5F+.5F*std::sin(phase+sign*1.65F);
            const float split=spread*sign*(.75F+.47F*mix);
            paint.deposit({{center.x+nx*split,center.y+ny*split},ground,
                           1.35F+roll*1.9F,.76F+roll*1.06F,tangent,
                           (.13F+.24F*mix)*roll*fade*length*gaps,phase+sign,roll});
        }
    };
    for (std::size_t i=1; i<tip.size(); ++i) connect(tip[i-1],tip[i]);
    if (tipRoot && !tip.empty() && tip.back().born!=frame) {
        const float time=static_cast<float>(frame)*dt;
        connect(tip.back(),{birth(*tipRoot),tipRoot->ground,frame,2.55F*time+.50F*std::sin(1.67F*time),tipChain});
    }
}

void PlayerDecorativeSmoke::State::paintBreath(Paint& paint, Tick frame) const
{
    for (const auto& w : wisps) {
        const float age=static_cast<float>(frame-w.born)*dt;
        const float fraction=age/w.life;
        const float radius=1.8F+w.size*(1.F-std::exp(-3.2F*age))+3.2F*fraction;
        const float thickness=w.mass*(1.F-smooth((fraction-.44F)/.56F))
            /std::pow(1.F+.74F*age,1.45F)*(.62F+.38F*smooth(age/.085F));
        const float angle=w.heading+.34F*std::sin(w.phase+age*2.4F)+.30F*w.side*age;
        const auto p=w.motion.projected();
        const auto ground=w.motion.ground;
        paint.deposit({p,ground,radius*(.96F+.64F*std::exp(-11.F*age)),radius*(.72F+.23F*fraction),
                       angle,thickness,w.phase+age*.56F,fraction});
        const float lip=radius*.67F, roll=w.phase+age*2.9F;
        paint.deposit({{p.x+lip*std::cos(roll),p.y+lip*std::sin(roll)},ground,
                       radius*.85F,radius*.40F,roll+pi*.40F,thickness*.95F,w.phase-1.06F+age*.36F,fraction});
    }
}

void PlayerDecorativeSmoke::State::paintRings(Paint& paint, Tick frame) const
{
    for (const auto& ring : rings) {
        const float age=static_cast<float>(frame-ring.born)*dt;
        const float fraction=age/kRingLife;
        const auto& nodes=ring.nodes;
        for (std::size_t j=0; j<nodes.size(); ++j) {
            const auto& n=nodes[j];
            const Vec2 center=n.motion.projected(), ground=n.motion.ground;
            const auto before=nodes[(j+nodes.size()-1)%nodes.size()].motion.projected();
            const auto after=nodes[(j+1)%nodes.size()].motion.projected();
            const float dx=after.x-before.x,dy=after.y-before.y;
            const float tangent=std::atan2(dy,dx), ds=std::max(.18F,.5F*std::hypot(dx,dy));
            const float theta=n.theta;
            const float thin=.5F+.5F*std::cos(theta-.55F);
            const float arcA=std::pow(.5F+.5F*std::cos(theta+1.36F),5.F);
            const float arcB=std::pow(.5F+.5F*std::cos(theta-2.48F),7.F);
            const float fracture=.50F+.31F*(1.F-thin)+.65F*arcA+.57F*arcB+.10F*std::cos(3*theta+1.F);
            const float gap=1.F-.98F*smooth((age-fracture)/.24F);
            const float fade=1.F-smooth((age-1.05F)/.85F);
            const float width=1.04F+1.17F*smooth(age/.33F)+1.27F*fraction+.37F*std::sin(theta*2.F-.4F);
            const float mass=(.73F+.26F*std::sin(theta+1.1F)+.14F*std::cos(3*theta-.55F))*gap*fade*(.72F+.28F*smooth(age/.08F));
            const float density=mass*ds/(1.F+.88F*fraction);
            paint.deposit({center,ground,std::max(1.2F,width*1.33F),width,tangent,
                           density/width,n.phase+age*.70F,fraction});
            const float sinTangent=std::sin(tangent), cosTangent=std::cos(tangent);
            const float drift=(.55F+1.65F*fraction)*std::sin(theta*3.F-2.6F*age+.5F);
            paint.deposit({{center.x-sinTangent*drift,center.y+cosTangent*drift},ground,
                           width*1.45F,width*.60F,tangent,density*.29F/width,n.phase-.8F,fraction});
            const float shed=smooth(age/.34F);
            const float behind=(1.6F+5.F*arcA+3.3F*arcB)*shed;
            const float curl=(.6F+4.2F*fraction)*std::sin(2*theta+2.8F*age);
            paint.deposit({{center.x-behind*std::cos(ring.heading)-sinTangent*curl,
                            center.y-behind*std::sin(ring.heading)+cosTangent*curl},ground,
                           width*(1.2F+.85F*fraction),width*(.72F+.43F*fraction),
                           tangent+.52F*std::sin(theta),(.20F+.74F*arcA+.60F*arcB)*mass*ds*shed/width,
                           n.phase+1.6F,fraction});
        }
    }
}

void PlayerDecorativeSmoke::State::paint(SDL_Renderer* renderer, const RaidSpaceBlockerIndex* walls) const
{
    const auto geometry = walls ? walls->allBlockerBounds() : std::span<const Rect>{};
    if (painted==tick && paintedBlockers==geometry.data() && paintedCount==geometry.size()) return;
    painted=tick;
    paintedBlockers=geometry.data();
    paintedCount=geometry.size();
    for (auto& tile : tiles) tile.ready=false;
    Paint field{tiles,geometry.empty() ? nullptr : walls};
    const Tick frame=tick-1;
    paintTip(field,frame);
    paintBreath(field,frame);
    paintRings(field,frame);

    std::array<Uint8,kTileSize*kTileSize*4> rgba{};
    for (std::size_t index=0; index<field.used.size(); ++index) {
        auto& tile=tiles[index];
        bool hasSmoke=false;
        for (std::size_t i=0; i<tile.density.size(); ++i) {
            const float mass=tile.density[i];
            const auto alpha=mass==0.F ? Uint8{} : static_cast<Uint8>(std::lround(-255.F*std::expm1(-mass)));
            rgba[i*4+3]=alpha;
            if (alpha==0) {
                rgba[i*4]=rgba[i*4+1]=rgba[i*4+2]=0;
                continue;
            }
            hasSmoke=true;
            const float tone=std::min(.75F*mass,1.F);
            rgba[i*4]=static_cast<Uint8>(std::lround(178.F+35.F*tone));
            rgba[i*4+1]=static_cast<Uint8>(std::lround(194.F+20.F*tone));
            rgba[i*4+2]=static_cast<Uint8>(std::lround(199.F+8.F*tone));
        }
        if (!hasSmoke) continue;
        if (!tile.texture.valid()) {
            tile.texture=Texture{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,
                                                   SDL_TEXTUREACCESS_STREAMING,kTileSize,kTileSize)};
            if (!tile.texture.valid()) continue;
            SDL_SetTextureBlendMode(tile.texture.get(),SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tile.texture.get(),SDL_SCALEMODE_NEAREST);
        }
        tile.ready=SDL_UpdateTexture(tile.texture.get(),nullptr,rgba.data(),kTileSize*4);
    }
}

PlayerDecorativeSmoke::PlayerDecorativeSmoke() = default;
PlayerDecorativeSmoke::~PlayerDecorativeSmoke() = default;

PlayerDecorativeSmoke::State& PlayerDecorativeSmoke::activate()
{
    if (!state_) {
        state_=std::make_unique<State>();
        state_->tick=clockTick_;
    }
    return *state_;
}

void PlayerDecorativeSmoke::setTipEnabled(bool enabled)
{
    if (enabled) activate();
    if (!state_) return;
    state_->tipEnabled=enabled;
    if (!enabled) {
        state_->tipRoot.reset();
        ++state_->tipChain;
    }
}

bool PlayerDecorativeSmoke::tipEnabled() const noexcept
{
    return state_ && state_->tipEnabled;
}

void PlayerDecorativeSmoke::exhale(std::optional<Socket> mouth)
{
    if (!mouth) return;
    activate().pendingBreath=mouth;
}

void PlayerDecorativeSmoke::blowRing(std::optional<Socket> mouth)
{
    if (!mouth) return;
    activate().pendingRing=mouth;
}

void PlayerDecorativeSmoke::advance(float seconds, float wind, const DecorativeSmokeSockets& sockets,
                                     const RaidSpaceBlockerIndex* geometry)
{
    if (!(seconds>0.F) || !std::isfinite(seconds)) return;
    const double elapsed=std::min<double>(seconds,4.0);
    const double previous=remainder_;
    const double total=previous+elapsed;
    const auto steps=static_cast<Tick>((total+1.e-9)/kStep);
    remainder_=total-static_cast<double>(steps)*kStep;
    clockTick_+=steps;
    // Ordinary play advances only these scalars until the first explicit event.
    if (!state_) return;
    auto& s=*state_;
    if (!sockets.mouth) {
        s.pendingBreath.reset();
        s.pendingRing.reset();
        s.breaths.clear();
    }
    if (!sockets.tip && s.tipRoot) {
        s.tipRoot.reset();
        ++s.tipChain;
    }
    double offset=kStep-previous;
    for (Tick j=0;j<steps;++j) {
        const auto weight=static_cast<float>(std::clamp(offset/elapsed,0.0,1.0));
        DecorativeSmokeSockets interpolated;
        if (sockets.tip) interpolated.tip=lerpSocket(s.previous.tip,*sockets.tip,weight);
        if (sockets.mouth) interpolated.mouth=lerpSocket(s.previous.mouth,*sockets.mouth,weight);
        s.step(wind,interpolated,geometry);
        offset+=kStep;
    }
    s.previous=sockets;
}

void PlayerDecorativeSmoke::draw(SDL_Renderer* renderer, const RaidSpaceBlockerIndex* geometry) const
{
    if (!state_ || (state_->tip.empty() && state_->wisps.empty() && state_->rings.empty())) return;
    state_->paint(renderer,geometry);
    for (const auto& tile : state_->tiles) {
        if (!tile.ready) continue;
        const SDL_FRect area{static_cast<float>(tile.x),static_cast<float>(tile.y),kTileSize,kTileSize};
        SDL_RenderTexture(renderer,tile.texture.get(),nullptr,&area);
    }
}

void PlayerDecorativeSmoke::clear()
{
    state_.reset();
    clockTick_=0;
    remainder_=0;
}

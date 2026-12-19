#include "field_pixel_effects.h"
#include "raid_space_spatial_index.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr float tau=2.F*std::numbers::pi_v<float>;
Vec2 add(Vec2 a,Vec2 b) {return {a.x+b.x,a.y+b.y};}
Vec2 scale(Vec2 p,float scale) {return {p.x*scale,p.y*scale};}
Vec2 rotate(Vec2 p,float angle) {
    return {p.x*std::cos(angle)-p.y*std::sin(angle),p.x*std::sin(angle)+p.y*std::cos(angle)};
}
float length(Vec2 p) {return std::hypot(p.x,p.y);}
Vec2 normal(Vec2 p) {const float n=length(p);return n>0.F?scale(p,1.F/n):Vec2{1,0};}
struct Random {
    std::uint64_t state;
    float range(float lo,float hi) {
        state=state*6364136223846793005ULL+1442695040888963407ULL;
        return std::lerp(lo,hi,float(state>>40)/16777216.F);
    }
};
template<class T> void keep(std::vector<T> &v,std::size_t cap,T entry) {
    if (v.size()==cap) v.erase(v.begin());
    v.push_back(entry);
}
Vec2 safeVelocity(Vec2 start,Vec2 velocity,float time,const RaidSpaceBlockerIndex &walls) {
    if (walls.hasLineOfSight(start,add(start,scale(velocity,time)))) return velocity;
    float low=0.F,high=1.F;
    for(int i=0;i<6;++i) {
        const auto middle=(low+high)*.5F;
        if (walls.hasLineOfSight(start,add(start,scale(velocity,time*middle)))) low=middle;
        else high=middle;
    }
    return scale(velocity,low*.95F);
}
bool playerEffectVisible(Vec2 observer,Vec2 p,const FieldPixelEffects::Visibility &normalView,
                         const RaidSpaceBlockerIndex &walls) {
    constexpr float localReach=96.F;
    const float dx=p.x-observer.x,dy=p.y-observer.y;
    if (dx*dx+dy*dy<=localReach*localReach) return walls.hasLineOfSight(observer,p);
    return normalView(p);
}
void color(SDL_Renderer *r,SDL_Color c) {SDL_SetRenderDrawColor(r,c.r,c.g,c.b,c.a);}
void line(SDL_Renderer *r,Vec2 p,Vec2 q,SDL_Color c) {
    color(r,c);
    SDL_RenderLine(r,std::round(p.x),std::round(p.y),std::round(q.x),std::round(q.y));
}
void pixel(SDL_Renderer *r,Vec2 p,float width,SDL_Color c) {
    color(r,c);
    const SDL_FRect bounds{std::round(p.x-width*.5F),std::round(p.y-width*.5F),width,width};
    SDL_RenderFillRect(r,&bounds);
}
Uint8 alpha(float x) {return static_cast<Uint8>(std::clamp(x,0.F,255.F));}

struct PlayerEffectInk {
    SDL_Renderer *renderer;
    float worldPixel{1.F};

    explicit PlayerEffectInk(SDL_Renderer *r):renderer(r) {
        float sx=1.F,sy=1.F;
        SDL_GetRenderScale(r,&sx,&sy);
        worldPixel=1.F/std::clamp(std::min(sx,sy),.01F,1.F);
    }
    void point(Vec2 p,float diameter,SDL_Color c) const {
        pixel(renderer,p,std::max(worldPixel,diameter),c);
    }
    void stroke(Vec2 a,Vec2 b,SDL_Color c) const {
        if (worldPixel<=1.F) {
            line(renderer,a,b,c);
            return;
        }
        // A subpixel SDL line can vanish at scope scale. Keep one screen pixel
        // of coverage using the same world endpoints and renderer viewport.
        const Vec2 delta{b.x-a.x,b.y-a.y};
        const auto forward=scale(normal(delta),worldPixel*.53F);
        const auto side=Vec2{-forward.y,forward.x};
        a=add(a,scale(forward,-1.F));
        b=add(b,forward);
        const SDL_FColor shade{c.r/255.F,c.g/255.F,c.b/255.F,c.a/255.F};
        const auto vertex=[&](Vec2 p) {return SDL_Vertex{{p.x,p.y},shade,{}};};
        const std::array vertices{vertex(add(a,side)),vertex(add(a,scale(side,-1.F))),
                                  vertex(add(b,side)),vertex(add(b,scale(side,-1.F)))};
        constexpr int index[]{0,1,2,1,3,2};
        SDL_RenderGeometry(renderer,nullptr,vertices.data(),int(vertices.size()),index,int(std::size(index)));
    }
};

struct Blend {
    SDL_Renderer *renderer;
    SDL_BlendMode prior{};
    explicit Blend(SDL_Renderer *r):renderer(r) {
        SDL_GetRenderDrawBlendMode(r,&prior);
        SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
    }
    ~Blend() {SDL_SetRenderDrawBlendMode(renderer,prior);}
};
void chip(SDL_Renderer *r,Vec2 at,float angle,float roll,float size,Uint8 opacity) {
    const auto vertex=[&](float x,float y,SDL_FColor c) {
        const auto p=add(at,rotate({x*size,y*size*(.26F+.74F*std::abs(std::cos(roll)))},angle));
        return SDL_Vertex{{p.x,p.y},c,{}};
    };
    const float a=opacity/255.F,back=std::cos(roll)<0?0.72F:1.F;
    const SDL_FColor face{.65F*back,.45F*back,.27F*back,a},edge{.90F*back,.72F*back,.47F*back,a};
    const std::array vertices{vertex(-.58F,-.12F,face),vertex(-.17F,-.34F,edge),vertex(.52F,-.22F,edge),
                              vertex(.34F,.19F,face),vertex(-.35F,.33F,face)};
    constexpr int indices[]{0,1,2,0,2,3,0,3,4};
    SDL_RenderGeometry(r,nullptr,vertices.data(),int(vertices.size()),indices,int(std::size(indices)));
}
}

bool FieldPixelEffects::load(const std::filesystem::path &path,SDL_Renderer *renderer) {
    const auto utf8=path.u8string();
    Texture atlas{IMG_LoadTexture(renderer,reinterpret_cast<const char*>(utf8.c_str()))};
    if (!atlas.valid() || atlas.get()->w!=1248 || atlas.get()->h!=2808) return false;
    SDL_SetTextureScaleMode(atlas.get(),SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(atlas.get(),SDL_BLENDMODE_BLEND);
    casingAtlas_=std::move(atlas);
    return true;
}
void FieldPixelEffects::clear() {
    auto atlas=std::move(casingAtlas_);
    *this={};
    casingAtlas_=std::move(atlas);
}
Vec2 FieldPixelEffects::Fleck::ground(float t) const {
    return add(at,scale(velocity,kind==Kind::Metal ? -std::expm1(-5.F*t)/5.F : t));
}
Vec2 FieldPixelEffects::Fleck::screen(float t) const {
    auto p=ground(t);
    p.y+=kind==Kind::Metal ? 105.F*t*t : -std::max(0.F,lift*t-.5F*gravity*t*t);
    return p;
}
float FieldPixelEffects::Casing::firstTouch() const {
    return (lift+std::sqrt(lift*lift+2.F*gravity*height))/gravity;
}
FieldPixelEffects::Casing::Pose FieldPixelEffects::Casing::sample(float t) const {
    const float touch=firstTouch();
    const float air=std::min(t,touch), hop=std::clamp(t-touch,0.F,2.F*bounce/gravity);
    const float skid=std::clamp(t-touch-2.F*bounce/gravity,0.F,slide);
    const float slowing=skid-.5F*skid*skid/slide;
    auto p=add(origin,scale(velocity,-std::expm1(-.34F*air)/.34F));
    p=add(p,scale(reboundVelocity,hop+.66F*slowing));
    const float h=t<touch ? height+lift*air-.5F*gravity*air*air : bounce*hop-.5F*gravity*hop*hop;
    const float spinTime=air+.46F*hop+.18F*slowing;
    const float settle=skid/slide;
    const float dull=.32F*(1.F-std::exp(-7.F*std::max(0.F,t-touch)))+.68F*settle;
    return {p,std::max(0.F,h),angle+spin*spinTime,roll+spin*1.27F*spinTime,settle,dull,t>=touch+2.F*bounce/gravity};
}
void FieldPixelEffects::advance(float seconds,const RaidSpaceBlockerIndex &walls) {
    if (!(seconds>0.F) || !std::isfinite(seconds)) return;
    std::erase_if(dust_,[&](auto &p){p.age+=seconds;return p.age>=.81F;});
    std::erase_if(flecks_,[&](Fleck &p) {
        p.age+=seconds;
        if (p.age<p.life) return false;
        const auto landing=p.ground(p.life);
        if (p.kind==Kind::Wood || (p.kind==Kind::Mud && walls.hasLineOfSight(p.contact,landing)))
            keep(marks_,160,Mark{landing,p.kind,0.F,p.angle+p.spin*p.life,p.radius,false,0.F,p.observed});
        if (p.kind==Kind::Water && p.radius>1.F && walls.hasLineOfSight(p.contact,landing))
            keep(marks_,160,Mark{landing,Kind::WaterDrop});
        return true;
    });
    std::erase_if(flashes_,[&](Flash &p){p.age+=seconds;return p.age>p.life;});
    std::erase_if(marks_,[&](Mark &p){p.age+=seconds;return p.age>(p.kind==Kind::Water?1.F:p.kind==Kind::WaterDrop?.30F:p.kind==Kind::Wood?6.F:35.F);});
    std::erase_if(casings_,[&](Casing &p){p.age+=seconds;return p.age>20.F;});
}

void FieldPixelEffects::impact(const HitResult &hit,const RaidSpaceBlockerIndex &walls) {
    if (!hit.sceneMaterialImpact || !hit.shotId || hit.shotId==lastImpact_) return;
    lastImpact_=hit.shotId;
    ++impactCount_;
    const auto &event=*hit.sceneMaterialImpact;
    const bool metal=event.material==SceneImpactMaterial::MetalRack;
    const Kind kind=metal?Kind::Metal:Kind::Wood;
    const Vec2 start=add(event.contact,scale(event.normal,2.F));
    keep(flashes_,32,Flash{event.contact,kind,0.F,0.F,false,metal?.065F:.055F});
    Random random{hit.shotId^0xa8273f87ULL};
    for (int i=0;i<(metal?9:4);++i) {
        const auto direction=rotate(event.normal,random.range(-1.F,1.F));
        const float lift=metal?0.F:random.range(61.F,83.F),gravity=metal?0.F:410.F;
        const float life=metal?random.range(.07F,.19F):2.F*lift/gravity;
        const auto velocity=safeVelocity(start,scale(direction,random.range(metal?90.F:76.F,metal?220.F:156.F)),life,walls);
        keep(flecks_,192,Fleck{start,velocity,kind,0,life,lift,gravity,random.range(-3.F,3.F),
                              random.range(8.9F,15.4F),metal?1.F:random.range(4.1F,8.1F)});
    }
}

void FieldPixelEffects::eject(ShotId id,Vec2 port,Vec2 aim,bool left,float size,float height,
    const RaidSpaceBlockerIndex &walls) {
    if (id<=lastCase_) return;
    lastCase_=id;
    if (!(size>0.F) || !std::isfinite(port.x) || !std::isfinite(port.y)) return;
    Random random{id^0x5385e0f3ULL};
    aim=normal(aim);
    const float side=random.range(28.F,64.F)*(left?-1.F:1.F);
    const auto ground=add(port,{0,height});
    const auto velocity=add(scale(aim,-random.range(63.F,102.F)),scale({-aim.y,aim.x},side));
    Casing casing{ground,velocity,{},0,height,size,random.range(119.F,150.F),random.range(675.F,750.F),
                  random.range(73.F,92.F),random.range(.22F,.35F)};
    const float deflect=random.range(-.32F,.32F);
    casing.angle=random.range(-tau,tau);
    casing.spin=random.range(12.F,18.F)*(random.range(0.F,1.F)>.5F?1.F:-1.F);
    casing.roll=random.range(0.F,tau);
    const float touch=casing.firstTouch();
    const float flight=-std::expm1(-.34F*touch)/.34F;
    casing.velocity=safeVelocity(ground,velocity,flight,walls);
    const auto landing=add(ground,scale(casing.velocity,flight));
    casing.reboundVelocity=safeVelocity(landing,scale(rotate(casing.velocity,deflect),std::exp(-.34F*touch)*.58F),
                                         2.F*casing.bounce/casing.gravity+.33F*casing.slide,walls);
    keep(casings_,100,casing);
}

void FieldPixelEffects::sampleFootfall(Vec2 p,PlayerMotionFrame motion,const std::array<FieldFootPose,2> &feet,
    float dt,bool movingInput,const SurfaceQuery &surface,const RaidSpaceBlockerIndex &walls) {
    if (!(dt>0.F) || !std::isfinite(dt)) return;
    const bool initial=!lastPosition_;
    const auto step=initial ? Vec2{} : Vec2{p.x-lastPosition_->x,p.y-lastPosition_->y};
    const float distance=length(step);
    lastPosition_=p;
    const bool moving=motion.clip!=PlayerMotionClip::Idle;
    const auto isRunning=[](PlayerMotionClip clip) {
        return clip==PlayerMotionClip::Run || clip==PlayerMotionClip::StandToRun ||
               clip==PlayerMotionClip::WalkToRunNear || clip==PlayerMotionClip::WalkToRunFar;
    };
    const bool running=isRunning(motion.clip);
    const bool phaseChanged=motion.clip!=lastMotion_.clip || motion.index!=lastMotion_.index ||
                            motion.entryPhase!=lastMotion_.entryPhase;
    const std::array planted{feet[0].onGround,feet[1].onGround};
    const std::array landed{phaseChanged && planted[0] && !lastPlanted_[0],
                            phaseChanged && planted[1] && !lastPlanted_[1]};
    lastMotion_=motion;
    lastPlanted_=planted;
    if (initial || distance>std::max(32.F,450.F*dt)) {
        strideOrigin_=p;
        supportFoot_.reset();
        contactReady_={};
        lastStep_={};
        continuousTravel_=runTravel_=lastSpeed_=0.F;
        return;
    }

    const float speed=distance/dt;
    const float previousSpeed=lastSpeed_;
    lastSpeed_=speed;
    // Count the arc of a continuous step. A stop or a sharp reversal ends
    // that segment; net displacement and bearing foot survive input pauses.
    const float alignment=step.x*lastStep_.x+step.y*lastStep_.y;
    const bool reversing=alignment<-.5F*distance*length(lastStep_);
    continuousTravel_=speed<5.F ? 0.F : (reversing ? distance : continuousTravel_+distance);
    lastStep_=step;
    const float progress=std::max(continuousTravel_,length({p.x-strideOrigin_.x,p.y-strideOrigin_.y}));
    constexpr float strideDistance=96.F;
    const bool brake=!movingInput && !moving && speed<5.F && previousSpeed>=180.F &&
                     runTravel_>=strideDistance && progress>=18.F;
    runTravel_=running && speed>=5.F ? (reversing ? distance : runTravel_+distance) : 0.F;
    const float scaledStride=strideDistance*std::clamp(speed/(running?360.F:240.F),.5F,1.F);
    if (moving && speed>=5.F) {
        for (std::size_t i=0;i<planted.size();++i)
            contactReady_[i]=planted[i] && (contactReady_[i] || landed[i] || previousSpeed<5.F);
    }
    if (!brake && (!moving || speed<5.F || progress<(supportFoot_?scaledStride:5.F))) return;

    // A two-foot start enters the near support phase. Later steps use the opposite sole,
    // even if the movement sprite returned to idle in between.
    std::size_t foot=brake ? supportFoot_.value_or(0U) : supportFoot_ ? 1U-*supportFoot_ : 0U;
    if (brake || !supportFoot_) {
        if (!planted[foot] && planted[1U-foot]) foot=1U-foot;
    }
    if (!planted[foot] || (!brake && !contactReady_[foot])) return;
    if (!brake) supportFoot_=foot;
    strideOrigin_=p;
    continuousTravel_=0.F;
    contactReady_={};

    const auto at=feet[foot].sole;
    const auto ground=surface(at);
    if (ground==FootfallSurface::Dry) {
        if(dust_.size()<12)dust_.push_back({at,0.F,foot?1.F:-1.F});
        return;
    }
    // Calibrate the authored clip to the reference's slow walk and faster run.
    // Actual movement still attenuates a partial step or a slowed gait.
    const bool fast=brake || running;
    const float travelRatio=std::clamp((brake?previousSpeed:speed)/(fast?360.F:240.F),0.F,1.F);
    const float referenceSpeed=travelRatio*(fast?119.F:55.F);
    const float intensity=std::clamp((referenceSpeed-42.F)/78.F,0.F,1.F);
    const bool wet=ground==FootfallSurface::Water;
    const auto kind=wet?Kind::Water:Kind::Mud;
    const float direction=motion.left?-1.F:1.F;
    const bool nearFoot=foot==0;
    const float tilt=nearFoot ? .17F : -.17F;
    keep(marks_,160,Mark{at,kind,0.F,direction,intensity,brake,tilt});
    // At game speed a full-length crown would be left behind the shoe.
    // The footprint and released droplets stay at the contact's world point.
    if (wet) keep(flashes_,32,Flash{at,Kind::Water,0.F,intensity,nearFoot,fast?.050F:.075F});
    Random random{52391ULL+211ULL*++footfallCount_};
    const int count=(wet?4+int(std::round(3*intensity)):2+int(std::round(intensity)))+(brake?(wet?2:1):0);
    for(int i=0;i<count;++i) {
        const float a=tau*(i+random.range(.12F,.88F))/count;
        const auto v=rotate({random.range(.65F,1.22F)*(wet?35.F+55.F*intensity:24.F+38.F*intensity),0},a);
        const float gravity=wet?random.range(450.F,560.F):random.range(610.F,800.F);
        const float lift=std::sqrt(2*gravity*(wet?random.range(5.F,11.F)+5*intensity:random.range(2.6F,5.F)+2*intensity));
        const auto origin=add(at,{4*std::cos(a),2*std::sin(a)});
        const Vec2 launch{v.x+(brake?34.F:wet?-15.F:-29.F)*direction,v.y*.52F};
        const float life=2.F*lift/gravity;
        const float spin=random.range(-10.F,10.F);
        const float radius=random.range(1.F,2.7F)>2.F?2.F:1.F;
        if (walls.hasLineOfSight(at,origin))
            keep(flecks_,192,Fleck{origin,safeVelocity(origin,launch,life,walls),kind,0.F,life,lift,gravity,a,
                                  spin,radius,at});
    }
}
void FieldPixelEffects::drawGround(SDL_Renderer *r,Vec2 observer,const Visibility &visible,
                                   const RaidSpaceBlockerIndex &walls,const Visibility &surface) const {
    if (marks_.empty() && casings_.empty()) return;
    const PlayerEffectInk ink(r);
    const auto exposed=[&](Vec2 p) {return playerEffectVisible(observer,p,visible,walls);};
    const auto stroke=[&](Vec2 origin,Vec2 a,Vec2 b,SDL_Color shade) {
        if (exposed(a) && exposed(b) && walls.hasLineOfSight(origin,a) && walls.hasLineOfSight(a,b))
            ink.stroke(a,b,shade);
    };
    Blend blend(r);
    for (const auto &m:marks_) {
        if(m.kind==Kind::Water || m.kind==Kind::WaterDrop) {
            const auto ripple=[&](float age,float life,float radius,float power) {
            if (age<0.F || age>=life) return;
            const float t=age/life;
            const float rx=2.2F+radius*(1.F-std::pow(1.F-t,1.65F));
            const auto shade=alpha(210.F*power*std::pow(1.F-t,.78F));
            for(int i=0;i<4;++i) {
                const float start=.15F+i*tau*.25F;
                auto point=[&](float a){return add(m.at,{rx*std::cos(a),rx*.36F*std::sin(a)});};
                const auto reachable=[&](Vec2 p) {return exposed(p) && walls.hasLineOfSight(m.at,p);};
                auto from=point(start);
                bool fromVisible=reachable(from);
                for(int j=1;j<=9;++j) {
                    const auto to=point(start+j*.135F);
                    const bool toVisible=reachable(to);
                    if (fromVisible && toVisible && walls.hasLineOfSight(from,to))
                        ink.stroke(from,to,{151,178,173,shade});
                    from=to;
                    fromVisible=toVisible;
                }
            }
            };
            if (m.kind==Kind::WaterDrop) ripple(m.age,.30F,4.5F,.65F);
            else {
                ripple(m.age-.035F,.76F+.21F*m.power,16.F+10.F*m.power+(m.brake?5.F:0.F),1.F);
                if (m.power>.35F || m.brake) ripple(m.age-.15F,.66F,14.F+4.F*m.power,.60F);
            }
        } else if (m.kind==Kind::Wood) {
            if(visible(m.at))m.observed=true;
            if (m.observed && (surface ? surface(m.at) : visible(m.at))) chip(r,m.at,m.direction,m.direction*.82F,m.power,alpha(224.F*std::min(1.F,(6.F-m.age)*2.F)));
        } else if (exposed(m.at)) {
            if(m.direction!=1.F && m.direction!=-1.F) {
                ink.point(m.at,m.power,{70,57,43,180});
                continue;
            }
            const float d=m.direction;
            stroke(m.at,add(m.at,{-5*d,1-5*m.tilt}),add(m.at,{-2*d,1-2*m.tilt}),{70,59,47,214});
            for(float row:{-1.F,0.F,1.F}) {
                const float toe=row==0?6.F:5.F;
                stroke(m.at,add(m.at,{0,row}),add(m.at,{toe*d,row+toe*m.tilt}),{64,53,43,224});
            }
            if (m.brake) stroke(m.at,add(m.at,{-11*d,2}),add(m.at,{-3*d,1}),{67,57,46,219});
        }
    }
    for(const auto &c:casings_) {
        const auto pose=c.sample(c.age);
        if (!exposed(pose.ground)) continue;
        stroke(pose.ground,add(pose.ground,{-2,1}),add(pose.ground,{2,1}),
               {24,26,23,alpha(120.F-94.F*std::min(1.F,pose.height/42.F))});
        if (pose.floor) drawCasing(r,c,pose);
    }
}
void FieldPixelEffects::drawCasing(SDL_Renderer *r,const Casing &c,const Casing::Pose &p,Uint8 light) const {
    if (!casingAtlas_.valid()) return;
    const float x=std::cos(p.angle),y=std::sin(p.angle)*(1.F-.53F*p.rest);
    const int len=std::clamp(static_cast<int>(std::round((c.length*std::hypot(x,y)-2.5F)*2.F)),0,8);
    const int angle=(static_cast<int>(std::round(std::atan2(y,x)*24/tau))+24)%24;
    const int roll=(static_cast<int>(std::round(p.roll*32/tau))%32+32)%32;
    const int dull=p.dull<.30F?0:p.dull<.82F?1:2;
    const int index=((len*24+angle)*32+roll)*3+dull;
    const SDL_FRect src{float(index%96*13),float(index/96*13),13,13};
    const SDL_FRect dst{std::round(p.ground.x)-6,std::round(p.ground.y-p.height)-6,13,13};
    if (light!=255) SDL_SetTextureColorMod(casingAtlas_.get(),light,light,light);
    SDL_RenderTexture(r,casingAtlas_.get(),&src,&dst);
    if (light!=255) SDL_SetTextureColorMod(casingAtlas_.get(),255,255,255);
}
void FieldPixelEffects::drawAir(SDL_Renderer *r,const Visibility &visible,const Visibility &surface) const {
    if (flecks_.empty() && flashes_.empty()) return;
    Blend blend(r);
    for (const auto &f:flashes_) {
        if (f.kind==Kind::Water || !visible(f.at)) continue;
        const bool metal=f.kind==Kind::Metal;
        line(r,add(f.at,metal?Vec2{0,-2}:Vec2{-2,0}),add(f.at,metal?Vec2{0,2}:Vec2{1,-1}),
             metal?SDL_Color{255,235,178,alpha(248.F-1800.F*f.age)}:SDL_Color{210,156,93,alpha(210.F-2100.F*f.age)});
    }
    for (const auto &p:flecks_) {
        if (p.kind!=Kind::Metal && p.kind!=Kind::Wood) continue;
        const auto at=p.screen(p.age);
        // Sparks and wood chips have no live owner after launch. Never
        // disclose a new one in the blind spot or bypass a physical blocker.
        const auto ground=p.ground(p.age);
        if(!p.observed && visible(ground) && visible(at))p.observed=true;
        const auto &allow=p.observed && surface ? surface : visible;
        if (!allow(ground) || !allow(at)) continue;
        if (p.kind==Kind::Metal) {
            const float t=p.age/p.life;
            const auto tail=p.screen(std::max(0.F,p.age-.036F*(1.F-.66F*t)));
            const auto a=alpha(255.F*(1.F-std::pow(t,2.3F)));
            if (allow(tail)) line(r,tail,at,{255,182,87,a});
            pixel(r,at,1.F,{255,242,184,a});
        } else {
            const float angle=p.angle+p.spin*p.age;
            chip(r,at,angle,angle*.82F,p.radius,255);
        }
    }
}

void FieldPixelEffects::drawPlayerAir(SDL_Renderer *r,bool foreground,Vec2 observer,float ambient,
                                      const Visibility &visible,const RaidSpaceBlockerIndex &walls) const {
    if(!foreground && !dust_.empty()){
        Blend blend(r);
        for(const auto &d:dust_) {
            const float t=d.age/.81F;
            for(int i=-2;i<=2;++i) {
                const auto p=add(d.at,{(i*5.F+d.drift*4)*t,-(5.F+2*std::abs(i))*t});
                if(!playerEffectVisible(observer,p,visible,walls) || !walls.hasLineOfSight(d.at,p))continue;
                const SDL_FRect area{2*std::floor(p.x/2),2*std::floor(p.y/2),i?4.F:6.F,2};
                color(r,{180,163,134,alpha((1-t)*(.34F+.66F*ambient)*108)});
                SDL_RenderFillRect(r,&area);
            }
        }
    }
    if (flecks_.empty() && flashes_.empty() && (!foreground || casings_.empty())) return;
    const auto exposed=[&](Vec2 p) {return playerEffectVisible(observer,p,visible,walls);};
    const PlayerEffectInk ink(r);
    const float brightness=.28F+.71F*std::sqrt(std::clamp(ambient,0.F,1.F));
    const auto shade=[&](SDL_Color c) {
        return SDL_Color{alpha(c.r*brightness),alpha(c.g*brightness),alpha(c.b*brightness),c.a};
    };
    Blend blend(r);
    for (const auto &f:flashes_) {
        if (f.kind!=Kind::Water || !exposed(f.at)) continue;
        const float time=std::min(1.F,f.age/f.life);
        const float rise=(4.F+5.F*f.power)*std::sin(std::numbers::pi_v<float>*(.1F+.9F*time));
        const float wing=5.F+7.F*time+2.F*f.power;
        const float side=(foreground==f.nearFoot) ? 1.F : -1.F;
        const auto tip=add(f.at,{side*wing,-rise+side});
        const auto base=add(f.at,{2.F*side,0});
        const auto edge=add(f.at,{(wing-3.F)*side,-1.F});
        if (!exposed(tip) || !walls.hasLineOfSight(f.at,tip)) continue;
        if (exposed(base) && walls.hasLineOfSight(base,tip))
            ink.stroke(base,tip,shade({146,174,171,alpha(230.F*(1.F-.60F*time))}));
        if (exposed(edge) && walls.hasLineOfSight(edge,tip))
            ink.stroke(edge,tip,shade({171,193,183,200}));
        ink.point(tip,1.F,shade({198,210,199,234}));
    }
    for (const auto &p:flecks_) {
        if ((p.kind!=Kind::Water && p.kind!=Kind::Mud) || (p.velocity.y>=0.F)!=foreground) continue;
        const auto ground=p.ground(p.age);
        const auto at=p.screen(p.age);
        if (!exposed(ground) || !exposed(at) ||
            !walls.hasLineOfSight(p.contact,ground) || !walls.hasLineOfSight(ground,at)) continue;
        if (p.kind==Kind::Water) {
            const auto tail=p.screen(std::max(0.F,p.age-.023F));
            if (exposed(tail) && walls.hasLineOfSight(at,tail))
                ink.stroke(tail,at,shade({117,153,155,225}));
            ink.point(at,p.radius,shade({174,205,193,225}));
            ink.point(at,1.F,shade({199,215,207,248}));
        } else {
            const auto tip=add(at,rotate({p.radius,0},p.angle+p.spin*p.age));
            if (exposed(tip) && walls.hasLineOfSight(at,tip))
                ink.stroke(at,tip,shade({63,49,38,250}));
            ink.point(at,p.radius,shade({117,91,64,235}));
        }
    }
    if (!foreground) return;
    for (const auto &c:casings_) {
        const auto p=c.sample(c.age);
        if (p.floor) continue;
        const auto at=add(p.ground,{0,-p.height});
        if (!exposed(p.ground) || !exposed(at) ||
            !walls.hasLineOfSight(c.origin,p.ground) || !walls.hasLineOfSight(p.ground,at)) continue;
        drawCasing(r,c,p,alpha(255.F*brightness));
    }
}

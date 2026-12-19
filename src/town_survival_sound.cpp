#include "town_survival_sound.h"
#include "player_survival.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

namespace {
enum Id : unsigned { Eat, Water, Cola, Open, Close, Light, Heavy, Recover, RadioIn, RadioOut, None };
struct Asset { const char *name; unsigned frames; float gain; };
constexpr std::array<Asset,None> bank{{
    {"eat_can",82560,.46F}, {"drink_water",64800,.47F}, {"drink_cola",72960,.42F},
    {"cabinet_open",27840,.42F}, {"cabinet_close",20640,.41F},
    {"breath_light",360000,.31F}, {"breath_heavy",326400,.34F}, {"breath_recover",219840,.29F},
    {"radioIn",18720,1.F}, {"radioOut",14880,1.F}
}};
constexpr unsigned ms(unsigned t) { return 48U*t; }
using Samples = std::vector<float>;

// Deliberately accept only the fixed, canonical 44-byte WAV header of this bank.
// Validate dimensions before allocation and decode LE explicitly.
bool readClip(const std::filesystem::path &root, Asset item, Samples &out) {
    auto path=root/item.name;
    path += ".wav";
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    const unsigned bytes=item.frames*2U;
    if (!in || in.tellg()!=static_cast<std::streamoff>(bytes+44U)) return false;
    in.seekg(0);
    std::array<unsigned char,44> h{};
    if (!in.read(reinterpret_cast<char*>(h.data()),44)) return false;
    const auto u32=[&](unsigned i) {
        return unsigned(h[i]) | (unsigned(h[i+1])<<8) |
               (unsigned(h[i+2])<<16) | (unsigned(h[i+3])<<24);
    };
    if (std::memcmp(h.data(),"RIFF",4) || u32(4)!=bytes+36 ||
        std::memcmp(h.data()+8,"WAVEfmt ",8) || u32(16)!=16 ||
        u32(20)!=0x00010001U || u32(24)!=48000 || u32(28)!=96000 ||
        u32(32)!=0x00100002U || std::memcmp(h.data()+36,"data",4) || u32(40)!=bytes)
        return false;
    std::vector<unsigned char> data(bytes);
    if (!in.read(reinterpret_cast<char*>(data.data()),bytes)) return false;
    out.resize(item.frames);
    for (unsigned i=0;i<item.frames;++i) {
        const int v=data[2*i]+256*data[2*i+1];
        out[i]=static_cast<float>(v>=32768 ? v-65536 : v)/32768.F;
    }
    return true;
}

struct Ramp {
    float value{}, goal{};
    unsigned left{};
    void to(float target,unsigned samples) noexcept {
        if (goal==target) return;
        goal=target;
        left=samples;
    }
    float tick() noexcept {
        if (left) {
            value+=(goal-value)/static_cast<float>(left);
            if (--left==0) value=goal;
        }
        return value;
    }
};
struct Voice {
    Id id{None};
    unsigned pos{};
    Ramp power{1.F,1.F,0};
    float tick(const std::array<Samples,None> &clips) noexcept {
        if (id==None) return 0.F;
        const float weight=power.tick();
        const float result=clips[id][pos++]*bank[id].gain*
            (weight==1.F ? 1.F : std::sqrt(weight));
        if (weight<=0.F) id=None;
        else if (pos==bank[id].frames) {
            if (id==Light || id==Heavy) pos=0;
            else id=None;
        }
        return result;
    }
};
struct Layer {
    Voice current{}, tail{};
    void start(Id id,unsigned duration) noexcept {
        if (current.id!=None) {
            tail=current;
            tail.power.to(0.F,duration);
        }
        current=Voice{id};
        if (id!=None && tail.id!=None) current.power={0.F,1.F,duration};
    }
    float tick(const std::array<Samples,None> &clips) noexcept {
        return current.tick(clips)+tail.tick(clips);
    }
};
// Presentation thresholds only. Do not change gameplay stamina or recovery.
constexpr double lightAt=30., heavyAt=12.;
struct Playback {
    Layer use{}, cabinet{}, effort{};
    Ramp enemy{};
    Id target{None};
    unsigned wait{};
    void request(Id next) noexcept {
        if (target==next) return;
        target=next;
        wait=0;
        const auto &v=effort.current;
        if (next==v.id) return;
        if (next==None || v.id==Recover || v.id==None) {
            effort.start(next,next==None ? ms(120) : ms(80));
            return;
        }
        // Prefer a phrase boundary within 180 ms, otherwise crossfade immediately.
        constexpr unsigned light[]{1820,3800,5560,7500};
        constexpr unsigned heavy[]{1080,2220,3260,4440,5560,6800};
        const auto stops=v.id==Light ? std::span<const unsigned>(light) : std::span<const unsigned>(heavy);
        for (const unsigned t:stops) {
            if (ms(t)<v.pos) continue;
            if (ms(t)-v.pos<=ms(180)) wait=ms(t)-v.pos;
            break;
        }
        if (!wait) effort.start(next,ms(80));
    }
};
}

struct TownSurvivalSound::State {
    std::array<Samples,None> clips;
    Playback player;
};
TownSurvivalSound::TownSurvivalSound()=default;
TownSurvivalSound::~TownSurvivalSound()=default;

bool TownSurvivalSound::load(const std::filesystem::path &root) noexcept {
    try {
        auto next=std::make_unique<State>();
        for (unsigned i=0;i<RadioIn;++i)
            if (!readClip(root,bank[i],next->clips[i])) return false;
        std::scoped_lock lock{mutex_};
        state_.swap(next);
        return true;
    } catch (...) { return false; }
}
bool TownSurvivalSound::loadRadio(const std::filesystem::path &root) noexcept {
    try {
        Samples in, out;
        if (!readClip(root,bank[RadioIn],in) || !readClip(root,bank[RadioOut],out)) return false;
        std::scoped_lock lock{mutex_};
        if (!state_) return false;
        state_->clips[RadioIn]=std::move(in);
        state_->clips[RadioOut]=std::move(out);
        return true;
    } catch (...) { return false; }
}

void TownSurvivalSound::clear() noexcept {
    std::scoped_lock lock{mutex_};
    if (state_) state_->player={};
}
void TownSurvivalSound::setPaused(bool paused,bool inventoryOnly) noexcept {
    std::scoped_lock lock{mutex_};
    paused_=paused;
    inventoryOnly_=inventoryOnly;
    if (paused && state_) {
        auto &p=state_->player;
        p.use={};
        p.cabinet={};
        // Freeze the breath cursor. Never replay an interrupted confirmation.
    }
}
void TownSurvivalSound::setEnemyActive(bool active) noexcept {
    std::scoped_lock lock{mutex_};
    if (state_) state_->player.enemy.to(active?1.F:0.F,ms(active?12:200));
}
void TownSurvivalSound::play(std::string_view event) noexcept {
    std::scoped_lock lock{mutex_};
    if (paused_ || !state_) return;
    for (unsigned i=0;i<None;++i) {
        if ((i>=Light && i<RadioIn) || state_->clips[i].empty()) continue;
        if (event!=bank[i].name) continue;
        auto &p=state_->player;
        (i<Open ? p.use : p.cabinet).start(static_cast<Id>(i),ms(4));
        return;
    }
}
void TownSurvivalSound::update(float dt,const PlayerSurvival &s) noexcept {
    if (!(dt>0.F) || !std::isfinite(dt)) return;
    std::scoped_lock lock{mutex_};
    if (!state_ || paused_) return;
    auto &p=state_->player;
    if (!std::isfinite(s.stamina) || !std::isfinite(s.recoveryDelay) ||
        !std::isfinite(s.staminaLimit) || s.stamina>=s.staminaLimit) {
        p.request(None);
    } else if (s.recoveryDelay>0.) {
        if (s.winded || s.stamina<=heavyAt) p.request(Heavy);
        else if (s.stamina<=lightAt) p.request(Light);
        else p.request(None);
    } else if (s.stamina>=lightAt) {
        // End on actual recovery out of the fatigue band, not a fixed timer.
        p.request(None);
    } else if (p.target==Light || p.target==Heavy) {
        p.request(Recover);
    }
}
void TownSurvivalSound::mix(std::span<float> output,float masterGain) noexcept {
    std::scoped_lock lock{mutex_};
    if (!state_ || paused_) return;
    auto &p=state_->player;
    for (float &sample:output) {
        if(inventoryOnly_) {
            sample+=masterGain*(p.use.tick(state_->clips)+p.cabinet.tick(state_->clips));
            continue;
        }
        const float duck=p.enemy.tick();
        const float local=p.use.tick(state_->clips)*(1.F-.29F*duck)+p.cabinet.tick(state_->clips);
        const float breath=p.effort.tick(state_->clips)*(1.F-.5F*duck);
        sample+=masterGain*(local+breath);
        if (p.wait && --p.wait==0) p.effort.start(p.target,ms(80));
    }
}


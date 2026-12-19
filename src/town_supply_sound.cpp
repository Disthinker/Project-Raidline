#include "town_supply_sound.h"

#include "game_audio.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace {
constexpr int rate=48000;
constexpr std::array<std::string_view,19> names{
    "rain","growl","knock","entry_open","entry_close","door_open","door_close",
    "search_shelf","search_cold","search_boxes","search_till","lock_work",
    "lock_release","lock_fail","door_hit","door_break","pickup","deliver_food","deny"};
constexpr std::array<std::string_view,6> zones{
    "street","hall_entry_open","hall","hall_stock_open","stock_open","stock_closed"};
constexpr std::array<std::string_view,6> anchors{"left","right","coldR","till","boxes","stockRack"};
constexpr std::size_t indexOf(std::string_view name) {
    return static_cast<std::size_t>(std::find(names.begin(),names.end(),name)-names.begin());
}
constexpr auto rain=indexOf("rain"), growl=indexOf("growl"), knock=indexOf("knock");
constexpr auto lockWork=indexOf("lock_work"), firstSearch=indexOf("search_shelf");
constexpr auto spatialCount=knock+1;
using Samples=std::shared_ptr<const std::vector<float>>;

struct Clip {
    std::vector<Samples> variants;
    float gain{};
    bool loop{};
    std::size_t next{};
    std::optional<std::uint64_t> last;
};

struct Ramp {
    float current{}, target{};
    int left{};
    void change(float to,int count) {
        if (target==to) return;
        target=to;
        left=count;
        if (!count) current=to;
    }
    float step() {
        if (left) {
            current+=(target-current)/static_cast<float>(left);
            --left;
        }
        return current;
    }
};

// Bilinear transform of a two-pole Butterworth lowpass. Compute coefficients
// on load, then interpolate the stable denominator at actual sample cadence.
struct Filter {
    float gain{}, b0{}, a1{}, a2{};
};
Filter lowpass(float gain,float hz) {
    const float k=std::tan(std::numbers::pi_v<float>*hz/rate);
    const float a=std::numbers::sqrt2_v<float>*k;
    const float n=1.F/(1.F+a+k*k);
    return {gain,k*k*n,2.F*(k*k-1.F)*n,(1.F-a+k*k)*n};
}
struct Voice {
    const std::vector<float> *data{};
    std::size_t cursor{};
    Ramp gain, b0, a1, a2;
    float z1{}, z2{};
    void configure(Filter profile,int count) {
        gain.change(profile.gain,count);
        b0.change(profile.b0,count);
        a1.change(profile.a1,count);
        a2.change(profile.a2,count);
    }
    float filtered(float sample) {
        const float feed=b0.step()*sample;
        const float y=feed+z1;
        z1=2.F*feed-a1.step()*y+z2;
        z2=feed-a2.step()*y;
        return y*gain.step();
    }
};

int milliseconds(const nlohmann::json &v, int maximum) {
    if (!v.is_number_unsigned() || v.get<std::uint64_t>()<1 ||
        v.get<std::uint64_t>()>static_cast<std::uint64_t>(maximum))
        throw std::invalid_argument{"invalid supply audio fade"};
    return v.get<int>()*(rate/1000);
}
}

struct TownSupplySound::State {
    std::array<Clip,names.size()> clips;
    std::array<Voice,names.size()> voices;
    std::array<std::array<Filter,spatialCount>,zones.size()> profiles{};
    std::array<std::size_t,7> actions{};
    std::size_t zone{};
    int action{-1}, transition{}, weatherFade{}, release{}, releaseLeft{};
    Voice releasing;
    float releaseGain{};
    Ramp intensity, distance{1.F,1.F,0};
    bool listenerSet{};
    bool paused{},inventoryOnly{};

    void start(std::size_t i) {
        auto &clip=clips[i];
        auto &voice=voices[i];
        voice={};
        voice.data=clip.variants[clip.next].get();
        clip.next=(clip.next+1)%clip.variants.size();
        if (i<spatialCount) voice.configure(profiles[zone][i],0);
    }
    void stopAction() {
        if (action<0) return;
        const auto i=actions[action];
        releasing=voices[i];
        releaseGain=clips[i].gain;
        releaseLeft=release;
        voices[i]={};
        action=-1;
    }
};

TownSupplySound::TownSupplySound()=default;
TownSupplySound::~TownSupplySound()=default;

bool TownSupplySound::load(const std::filesystem::path &root) noexcept {
    try {
        std::ifstream file(root/"events.json",std::ios::binary);
        if (!file) return false;
        const auto manifest=nlohmann::json::parse(file);
        auto state=std::make_unique<State>();
        for (std::size_t i=0; i<names.size(); ++i) {
            auto &clip=state->clips[i];
            const auto &entry=manifest.at("events").at(std::string{names[i]});
            clip.gain=entry.at("gain").get<float>();
            clip.loop=entry.at("loop").get<bool>();
            if (!std::isfinite(clip.gain) || clip.gain<0.F || clip.gain>1.F ||
                clip.loop!=(i==rain || (i>=firstSearch && i<=lockWork)) ||
                entry.at("max_instances")!=1) return false;
            const auto &variants=entry.at("variants");
            if (!variants.is_array() || variants.empty() || variants.size()>8) return false;
            for (const auto &variant:variants) {
                const auto name=variant.get<std::string>();
                if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.")!=std::string::npos ||
                    !name.ends_with(".wav") || name.find("..")!=std::string::npos) return false;
                const auto &info=manifest.at("files").at(name);
                if (info.at("event")!=std::string{names[i]}) return false;
                std::string error;
                auto samples=GameAudioOutput::loadWave(root/name,error);
                if (!samples || samples->empty() || info.at("samples")!=samples->size()) return false;
                if (clip.loop) {
                    const auto &range=info.at("loop_samples");
                    if (range.size()!=2 || range.at(0)!=0 || range.at(1)!=samples->size()) return false;
                }
                clip.variants.push_back(std::move(samples));
            }
        }
        for (std::size_t i=0;i<anchors.size();++i) {
            auto &action=state->actions[i];
            action=indexOf(manifest.at("search_bindings").at(std::string{anchors[i]}).get<std::string>());
            if (action<firstSearch || action>=lockWork) return false;
        }
        state->actions.back()=lockWork;
        const auto &mix=manifest.at("mix");
        state->transition=milliseconds(mix.at("transition_ms"),1000);
        state->weatherFade=milliseconds(mix.at("rain_fade_ms"),5000);
        state->release=milliseconds(manifest.at("lifecycle").at("stop_ms"),4);
        for (std::size_t z=0;z<zones.size();++z) {
            const auto &profile=mix.at("profiles").at(std::string{zones[z]});
            for (std::size_t i=0;i<spatialCount;++i) {
                const auto &pair=profile.at(std::string{names[i]});
                const float gain=pair.at(0).get<float>(), hz=pair.at(1).get<float>();
                if (!(gain>=0.F && gain<=1.F && hz>=20.F && hz<=22000.F)) return false;
                state->profiles[z][i]=lowpass(gain,hz);
            }
        }
        // Do all disk access and conversion outside the audio callback lock.
        std::scoped_lock lock{mutex_};
        state_.swap(state);
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

void TownSupplySound::clear() noexcept {
    std::scoped_lock lock{mutex_};
    if (!state_) return;
    auto &s=*state_;
    s.voices={};
    for (auto &clip:s.clips) {clip.last.reset();clip.next=0;}
    s.action=-1;
    s.releasing={};
    s.releaseLeft=0;
    s.intensity={};
    s.distance={1.F,1.F,0};
    s.listenerSet=false;
    s.zone=0;
}

void TownSupplySound::setZone(Zone zone,float rain01,float windowDistance) noexcept {
    std::scoped_lock lock{mutex_};
    const auto idx=static_cast<std::size_t>(zone);
    if (!state_ || idx>=zones.size() || !std::isfinite(rain01) || !std::isfinite(windowDistance)) return;
    auto &s=*state_;
    if (idx!=s.zone) {
        s.zone=idx;
        for (std::size_t i=0;i<spatialCount;++i)
            if (s.voices[i].data) s.voices[i].configure(s.profiles[idx][i],s.transition);
    }
    s.distance.change(1.F/(1.F+std::max(0.F,windowDistance)/780.F),s.listenerSet ? s.transition : 0);
    s.listenerSet=true;
    s.intensity.change(std::clamp(rain01,0.F,1.F),s.weatherFade);
    if (rain01>0.F && !s.voices[rain].data) s.start(rain);
}

void TownSupplySound::setAction(int target) noexcept {
    std::scoped_lock lock{mutex_};
    if (!state_ || state_->paused || target==state_->action) return;
    auto &s=*state_;
    s.stopAction();
    if (target<0 || target>=static_cast<int>(s.actions.size())) return;
    s.action=target;
    s.start(s.actions[target]);
}

void TownSupplySound::setPaused(bool paused,bool inventoryOnly) noexcept {
    std::scoped_lock lock{mutex_};
    if (!state_) return;
    auto &s=*state_;
    s.inventoryOnly=inventoryOnly;
    if(s.paused==paused) return;
    s.paused=paused;
    if (!paused) return;
    for (std::size_t i=1;i<s.voices.size();++i) s.voices[i]={};
    s.action=-1;
    s.releasing={};
    s.releaseLeft=0;
}

void TownSupplySound::stopWindow() noexcept {
    std::scoped_lock lock{mutex_};
    if (!state_) return;
    state_->voices[knock]={};
    state_->voices[growl]={};
}

bool TownSupplySound::play(std::string_view event,std::uint64_t serial) noexcept {
    const auto i=indexOf(event);
    std::scoped_lock lock{mutex_};
    if (!state_ || i>=names.size()) return false;
    auto &s=*state_;
    auto &clip=s.clips[i];
    if (clip.loop || clip.last==serial) return false;
    clip.last=serial;
    if (s.paused) return false;
    if ((event=="door_hit" && s.clips[indexOf("door_break")].last==serial) ||
        (event=="pickup" && s.clips[indexOf("deliver_food")].last==serial) ||
        (event=="deny" && s.clips[indexOf("lock_fail")].last==serial)) return false;
    if (event=="door_break") s.voices[indexOf("door_hit")]={};
    if (event=="deliver_food" && s.clips[indexOf("pickup")].last==serial) s.voices[indexOf("pickup")]={};
    if (event=="lock_fail" && s.clips[indexOf("deny")].last==serial) s.voices[indexOf("deny")]={};
    if (event=="lock_fail" || event=="lock_release" || event=="door_break") s.stopAction();
    s.start(i);
    return true;
}

void TownSupplySound::mix(std::span<float> output,float masterGain) noexcept {
    std::scoped_lock lock{mutex_};
    if (!state_ || state_->paused) return;
    auto &s=*state_;
    // Distance advances once for both window voices. Local actions have no
    // window lowpass, and the weather loop never restarts at a threshold.
    for (std::size_t i=0;i<s.voices.size();++i) {
        auto &v=s.voices[i];
        if (!v.data || i==growl || i==knock) continue;
        if (s.inventoryOnly && i<spatialCount) continue;
        const float volume=masterGain*s.clips[i].gain;
        for (float &sample:output) {
            if (i==rain && !s.intensity.left && s.intensity.current==0.F) break;
            const float x=(*v.data)[v.cursor++];
            sample+=volume*(i==rain ? v.filtered(x)*s.intensity.step() : x);
            if (v.cursor==v.data->size()) {
                if (!s.clips[i].loop) { v={}; break; }
                v.cursor=0;
            }
        }
    }
    if (s.inventoryOnly) return;
    for (float &sample:output) {
        if (!s.voices[growl].data && !s.voices[knock].data && !s.distance.left && !s.releaseLeft) break;
        const float attenuation=s.distance.step()*masterGain;
        for (const auto i:{growl,knock}) {
            auto &v=s.voices[i];
            if (!v.data) continue;
            sample+=attenuation*s.clips[i].gain*v.filtered((*v.data)[v.cursor++]);
            if (v.cursor==v.data->size()) v={};
        }
        if (s.releaseLeft) {
            auto &v=s.releasing;
            sample+=(*v.data)[v.cursor++]*s.releaseGain*masterGain*static_cast<float>(s.releaseLeft)/s.release;
            if (v.cursor==v.data->size()) v.cursor=0;
            --s.releaseLeft;
        }
    }
}

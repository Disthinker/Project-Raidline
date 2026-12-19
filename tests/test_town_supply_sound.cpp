#include "game_audio.h"
#include "test_temp_directory.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <numeric>
#include <sstream>

struct TownSupplySoundTestAccess {
    static std::vector<float> render(TownSupplySound &sound,std::size_t count,float gain=.72F) {
        std::vector<float> out(count);
        sound.mix(out,gain);
        return out;
    }
};

namespace {
using Zone=TownSupplySound::Zone;
using Audio=TownSupplySoundTestAccess;

double energy(const std::vector<float> &samples) {
    return std::inner_product(samples.begin(),samples.end(),samples.begin(),0.);
}

// Small deterministic 48 kHz mono fixture for builds without an approved pack.
// Setting RAIDLINE_TOWN_SUPPLY_AUDIO_ROOT exercises the very same assertions
// against the real handoff instead. No device, player profile or game required.
void wave(const std::filesystem::path &path,int frequency) {
    std::ofstream out(path,std::ios::binary);
    const auto word=[&](unsigned n,int bytes) {
        for (int i=0;i<bytes;++i) out.put(static_cast<char>((n>>(8*i))&255U));
    };
    out<<"RIFF"; word(36+8192,4); out<<"WAVEfmt "; word(16,4);
    word(1,2); word(1,2); word(48000,4); word(96000,4); word(2,2); word(16,2);
    out<<"data"; word(8192,4);
    for (int i=0;i<4096;++i)
        word(static_cast<unsigned>(static_cast<int>(8000*std::sin(i*.001*frequency))),2);
}

void makeBank(const std::filesystem::path &root) {
    std::ostringstream events,files,profiles;
    int n=0;
    for (const std::string name:{"rain","growl","knock","entry_open","entry_close","door_open","door_close",
            "search_shelf","search_cold","search_boxes","search_till","lock_work","lock_release",
            "lock_fail","door_hit","door_break","pickup","deliver_food","deny"}) {
        if (n) events<<',';
        const bool loop=name=="rain" || name=="lock_work" || name.starts_with("search_");
        events<<'"'<<name<<R"(":{"gain":0.5,"max_instances":1,"loop":)"<<(loop?"true":"false")<<R"(,"variants":[)";
        for (int i=0; i<(name=="knock"?2:1); ++i) {
            const auto filename=name+std::to_string(i)+".wav";
            wave(root/filename,132+n);
            if (i) events<<',';
            if (n++) files<<',';
            events<<'"'<<filename<<'"';
            files<<'"'<<filename<<R"(":{"event":")"<<name<<R"(","samples":4096,"loop_samples":[0,4096]})";
        }
        events<<"]}";
    }
    int z=0;
    for (const auto *zone:{"street","hall_entry_open","hall","hall_stock_open","stock_open","stock_closed"}) {
        if (z) profiles<<',';
        profiles<<'"'<<zone<<R"(":{"rain":[)"<<.6/(z+1)<<','<<16000/(z+1)
                <<R"(],"growl":[1,4500],"knock":[1,7600]})";
        ++z;
    }
    std::ofstream out(root/"events.json");
    out<<R"({"events":{)"<<events.str()<<R"(},"files":{)"<<files.str()
       <<R"(},"search_bindings":{"left":"search_shelf","right":"search_shelf","coldR":"search_cold",)"
       <<R"("till":"search_till","boxes":"search_boxes","stockRack":"search_shelf"},)"
       <<R"("lifecycle":{"stop_ms":4},"mix":{"transition_ms":150,"rain_fade_ms":380,"profiles":{)"
       <<profiles.str()<<"}}}";
}

class TownSupplySoundTest : public ::testing::Test {
protected:
    raidline::test::TemporaryDirectory dir{"raidline-town-sound-"};
    GameAudioOutput output;
    TownSupplySound &sound=output.townSupply();
    TownSupplySound other;
    void SetUp() override {
        auto root=dir.path();
        if (const char *overridePath=SDL_getenv("RAIDLINE_TOWN_SUPPLY_AUDIO_ROOT");
            overridePath && *overridePath) root=std::filesystem::u8path(overridePath);
        else makeBank(root);
        ASSERT_TRUE(sound.load(root)) << root;
        ASSERT_TRUE(other.load(root)) << root;
        EXPECT_FALSE(output.available());
    }
};

TEST_F(TownSupplySoundTest, OptionalBankDoesNotOpenADeviceAndBadReloadIsAtomic) {
    TownSupplySound empty;
    EXPECT_FALSE(empty.load(dir.path()/"missing"));
    empty.setZone(Zone::Street,1.F);
    EXPECT_FALSE(empty.play("knock",0));
    EXPECT_EQ(energy(Audio::render(empty,1024)),0.);
    EXPECT_FALSE(sound.load(dir.path()/"missing"));
    EXPECT_FALSE(sound.play("unknown",1));
    EXPECT_FALSE(sound.play("rain",2));
    EXPECT_TRUE(sound.play("entry_open",3));
    EXPECT_GT(energy(Audio::render(sound,4096)),0.);
    output.shutdown();
    EXPECT_EQ(energy(Audio::render(sound,4096)),0.);
}

TEST_F(TownSupplySoundTest, InventoryFreezesRainButPlaysOneCommittedPickup) {
    sound.setZone(Zone::Street,1.F);
    sound.setPaused(false,true);
    EXPECT_EQ(energy(Audio::render(sound,4096)),0.);
    ASSERT_TRUE(sound.play("pickup",14));
    EXPECT_FALSE(sound.play("pickup",14));
    EXPECT_GT(energy(Audio::render(sound,9600)),0.);
    sound.setPaused(true);
    EXPECT_FALSE(sound.play("pickup",15));
    EXPECT_EQ(energy(Audio::render(sound,4800)),0.);
    sound.setPaused(false);
    EXPECT_GT(energy(Audio::render(sound,4800)),0.);
}

TEST_F(TownSupplySoundTest, ZoneTransitionsRetainRainPhaseAndPauseFreezesCursor) {
    for (auto *s:{&sound,&other}) s->setZone(Zone::Street,1.F);
    ASSERT_EQ(Audio::render(sound,23001),Audio::render(other,23001));
    sound.setZone(Zone::StockClosed,1.F);
    Audio::render(sound,7200);
    Audio::render(other,7200);
    EXPECT_LT(energy(Audio::render(sound,24000)),energy(Audio::render(other,24000)));
    sound.setZone(Zone::Street,1.F);
    Audio::render(sound,12000);
    Audio::render(other,12000);
    sound.setPaused(true);
    EXPECT_FALSE(sound.play("knock",22));
    EXPECT_EQ(energy(Audio::render(sound,12000)),0.);
    sound.setPaused(false);
    EXPECT_FALSE(sound.play("knock",22));
    const auto resumed=Audio::render(sound,2400);
    const auto reference=Audio::render(other,2400);
    EXPECT_EQ(resumed,reference);
    sound.setZone(Zone::Street,0.F);
    Audio::render(sound,18240);
    EXPECT_EQ(energy(Audio::render(sound,1200)),0.);
}

TEST_F(TownSupplySoundTest, SearchAndLockAreContinuousMutuallyExclusiveAndCancelledWithinFourMs) {
    for (int target=0;target<=6;++target) {
        sound.setAction(target);
        other.setAction(target);
        EXPECT_EQ(Audio::render(sound,731),Audio::render(other,731));
        sound.setAction(target);
        const auto frame=Audio::render(sound,4096);
        EXPECT_EQ(frame,Audio::render(other,4096));
        EXPECT_GT(energy(frame),0.);
        for (auto *s:{&sound,&other}) {
            s->setAction(-1);
            Audio::render(*s,192);
            EXPECT_EQ(energy(Audio::render(*s,512)),0.);
        }
    }
    sound.setAction(0);
    sound.setAction(6);
    other.setAction(6);
    Audio::render(sound,192);
    Audio::render(other,192);
    EXPECT_EQ(Audio::render(sound,4096),Audio::render(other,4096));
    sound.setPaused(true);
    sound.setPaused(false);
    EXPECT_EQ(energy(Audio::render(sound,1024)),0.);
}

TEST_F(TownSupplySoundTest, WindowsUseDistanceVariantsAndOnlyOneContactPerAction) {
    sound.setZone(Zone::Hall,0.F,0);
    other.setZone(Zone::Hall,0.F,780);
    ASSERT_TRUE(sound.play("knock",10));
    EXPECT_FALSE(sound.play("knock",10));
    ASSERT_TRUE(other.play("knock",10));
    const auto first=Audio::render(sound,4096);
    EXPECT_GT(energy(first),0.);
    EXPECT_NEAR(energy(Audio::render(other,4096))/energy(first),.25,.00001);
    ASSERT_TRUE(sound.play("knock",11));
    EXPECT_NE(Audio::render(sound,4096),first);
    ASSERT_TRUE(sound.play("growl",11));
    sound.stopWindow();
    EXPECT_EQ(energy(Audio::render(sound,1024)),0.);
}

TEST_F(TownSupplySoundTest, ReceiptsReplaceWeakerEventsAndLocalMixUsesOneMasterGain) {
    ASSERT_TRUE(sound.play("door_hit",11));
    ASSERT_TRUE(sound.play("door_break",11));
    ASSERT_TRUE(other.play("door_break",11));
    EXPECT_FALSE(other.play("door_hit",11));
    ASSERT_TRUE(sound.play("pickup",12));
    ASSERT_TRUE(sound.play("deliver_food",12));
    ASSERT_TRUE(other.play("deliver_food",12));
    EXPECT_FALSE(other.play("pickup",12));
    const auto mixed=Audio::render(sound,4096,.5F);
    const auto full=Audio::render(other,4096,1.F);
    EXPECT_GT(energy(full),0.);
    EXPECT_NEAR(energy(mixed)/energy(full),.25,.00001);
    sound.clear();
    EXPECT_EQ(energy(Audio::render(sound,4096)),0.);
    EXPECT_TRUE(sound.play("door_break",11));
}
} // namespace

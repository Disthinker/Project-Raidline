#include "app.h"
#include "vfx_town_survival.h"
#include "home_town_supply.h"
#include "home_town_rooms.h"

#include <algorithm>
#include <cmath>

void App::updateTownSupplyPresentation(float dt, const HomeTownSupply &before, bool wasShop,
                                       bool delivered, bool inputFailed)
{
    const auto &world = gameFlow_.baseWorld();
    if (world.layout().layoutVersion != kFixedHomeTownLayout ||
        world.siteDefinitionId() != kFoundingRegion.value() || gameFlow_.state()!=GameFlowState::Base)
        return;
    const auto &profile = gameSession_.profile();
    const auto &town = profile.homeFounding.town;
    const auto &supply = town.supply;
    const auto *room = world.townRoom();
    const bool shop = room && room->id=="food";
    const Vec2 center{world.playerPosition().x + world.playerSize().x*.5F,
                      world.playerPosition().y + world.playerSize().y*.5F};
    const bool stock = shop && townSupplyInStock(center);
    const bool hall = shop && !stock;
    const auto cue=townSupplyWeather_.advance(dt,profile.worldClock.elapsedWorldMinutes,hall);
    auto &sound=gameAudio_.townSupply();
    supplySimulated_=true;
    auto &audio=gameAudio_.survival();
    audio.setPaused(!windowHasInputFocus_ || pauseMenu_.isOpen());
    if (survivalVfx_) survivalVfx_->update(dt,town.survival);
    audio.update(dt,town.survival);
    const int target=gameFlow_.townSupplyTarget();
    if (survivalCabinet_>=0 && survivalCabinet_!=target) {
        if (room && survivalInterior(room->id)) audio.play("cabinet_close");
        survivalCabinet_=-1;
    }
    if (room && survivalInterior(room->id)) {
        if ((target==7 || target==8 || target==11) && survivalCabinet_!=target &&
            ((!before.opened[target] && supply.opened[target]) ||
             (supply.opened[target] && gameFlow_.townSupplyProgress()>0))) {
            survivalCabinet_=target;
            audio.play("cabinet_open");
        }
    }
    sound.setPaused(!windowHasInputFocus_ || pauseMenu_.isOpen());
    using Zone=TownSupplySound::Zone;
    auto zone = Zone::Street;
    float volume=townSupplyWeather_.rain();
    if (stock) zone=supply.doorOpen ? Zone::StockOpen : Zone::StockClosed;
    else if (hall) zone=supply.doorOpen ? Zone::HallStockOpen : Zone::Hall;
    else if (!room) {
        const auto *store=findHomeTownRoom("food");
        if (store && !store->doors.empty()) {
            const auto access=store->doors.front().outdoorPoint;
            const float d=std::hypot(access.x-center.x,access.y-center.y);
            volume*=std::clamp((860.F-d)/400.F,0.F,1.F);
        } else volume=0.F;
    } else volume=0.F;
    sound.setZone(zone,volume,hall ? std::hypot(center.x-566.F,center.y-212.F) : 0.F);
    int action=shop && gameFlow_.townSupplyProgress()>0.F ? target : -1;
    if (room && room->id=="police" && target>=0) {
        if(target==kTownPoliceGun && !supply.opened[target] && gameFlow_.townSupplyProgress()>0.F)
            action=6; // mechanical lock, before searching
        if (browsingTown_==target && townSupplyNextUnknown(supply,target)>=0)
            action=target==kTownPoliceNote?0:4; // existing shelf / boxes loops
        if(target==kTownPoliceGun && !before.opened[target] && supply.opened[target])
            sound.play("lock_release",++supplySoundSerial_);
    }
    sound.setAction(action);
    if (!hall) sound.stopWindow();
    if (cue.growl) sound.play("growl",cue.id);
    if (cue.knock) sound.play("knock",cue.id);
    // Compare committed receipts once in update. Drawing, camera changes and
    // save reloads do not replay transfers, failed attempts or door sounds.
    const auto play=[&](std::string_view key){sound.play(key,++supplySoundSerial_);};
    if (shop!=wasShop) play(shop?"entry_open":"entry_close");
    if (shop && wasShop) {
        if (supply.doorBroken && !before.doorBroken) play("door_break");
        else if (supply.doorDamage>before.doorDamage) play("door_hit");
        else if (supply.attempts!=before.attempts) play(supply.doorOpen?"lock_release":"lock_fail");
        if (!supply.doorBroken && supply.doorOpen!=before.doorOpen)
            play(supply.doorOpen?"door_open":"door_close");
        if (inputFailed && supply==before) play("deny");
    }
    if (!delivered && town.returnedFood) play("deliver_food");
}

#include "game_flow.h"
#include "home_town_progress.h"
#include "home_town_rooms.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr Vec2 kFactoryDevice{11456.F,4920.F};
constexpr Vec2 kDeviceSize{146.F,138.F};
constexpr float kReach=92.F;
constexpr float kTowReach=155.F;

Vec2 centerOf(const BaseWorld &world)
{
    const auto p=world.playerPosition(), size=world.playerSize();
    return {p.x+size.x*.5F,p.y+size.y*.5F};
}

bool near(Vec2 a,Vec2 b,float distance)
{
    return std::hypot(a.x-b.x,a.y-b.y)<=distance;
}

Rect deviceBounds(Vec2 center)
{
    return {{center.x-kDeviceSize.x*.5F,center.y-kDeviceSize.y*.5F},kDeviceSize};
}

bool activeTown(const BaseWorld &world)
{
    return world.layout().layoutVersion==kFixedHomeTownLayout &&
           world.siteDefinitionId()==kFoundingRegion.value();
}

// The cart can turn where both wide roads overlap. Test its actual footprint,
// including at intermediate positions, against the road union and solid props.
bool fitsTowRoad(Vec2 center,const BaseWorld &world)
{
    const Rect box=deviceBounds(center);
    const auto inRoad=[](Vec2 p) {
        const bool factory=p.x>=11456-128 && p.x<=11456+128 &&
            p.y>=3520-128 && p.y<=5080;
        const bool main=p.y>=3520-256 && p.y<=3520+256 &&
            p.x>=11456-256 && p.x<=12320;
        return factory || main;
    };
    for (const float x:{box.position.x,box.position.x+box.size.x})
        for (const float y:{box.position.y,box.position.y+box.size.y})
            if (!inRoad({x,y})) return false;
    for (const auto &b:world.playerEffectsGeometry().allBlockerBounds())
        if (box.position.x<b.position.x+b.size.x && box.position.x+box.size.x>b.position.x &&
            box.position.y<b.position.y+b.size.y && box.position.y+box.size.y>b.position.y) return false;
    return true;
}

bool canReach(const BaseWorld &world,Vec2 point,float radius=kReach)
{
    const Vec2 center=centerOf(world);
    return near(center,point,radius) && world.playerEffectsGeometry().hasLineOfSight(center,point);
}

bool atHomeCore(const BaseWorld &world,const ProfileState &profile)
{
    if (!profile.homeFounding.established || world.townRoom()) return false;
    const auto *plot=homePlotDefinition(world.plotId(),kFixedHomeTownLayout);
    return plot && near(centerOf(world),plot->corePosition,140.F);
}

const char *workLabel(float seconds)
{
    if(seconds<kHomeTownClearStageSeconds) return "移开货车";
    if(seconds<kHomeTownClearStageSeconds*2) return "拖开货物";
    return "整理引道";
}

std::string progressText(float seconds,float duration)
{
    if (seconds<=0.F) return {};
    const auto percent=static_cast<int>(std::clamp(seconds/duration,0.F,1.F)*100);
    return " · "+std::to_string(percent)+"%";
}

bool townHomeRoom(std::string_view id)
{
    return townScene(id).search==TownSearch::Homestead;
}
}

void GameFlow::resetTownInteraction()
{
    cancelTownRadio();
    cancelTownSupply();
    supplyResolvedShots_.clear();
    townTowing_=false; townTowTravel_=0; townHoldSeconds_=0; townClearRemainder_=0;
    townHoldTarget_.clear(); townNotice_.clear();
}

bool GameFlow::restoreTownSpace()
{
    if (!activeTown(baseWorld_) || baseWorld_.baseDefenseActive()) return true;
    const auto &town=gameSession_.profile().homeFounding.town;
    baseWorld_.setTownSupplyDoor(town.supply.doorOpen);
    if (!town.hasPlayerPosition) return town.roomId.empty();
    const auto found=town.roomEnemies.find(town.roomId.empty() ? "street" : town.roomId);
    if (found!=town.roomEnemies.end())
        return baseWorld_.setTownRoom(town.roomId,town.playerPosition,found->second,true);
    return baseWorld_.setTownRoom(town.roomId,town.playerPosition);
}

bool GameFlow::storeTownScene(GameSession::TownSave mode)
{
    if (!activeTown(baseWorld_) || baseWorld_.baseDefenseActive()) return true;
    auto town=gameSession_.profile().homeFounding.town;
    const auto *room=baseWorld_.townRoom();
    town.roomId=room ? std::string(room->id) : std::string{};
    town.playerPosition=centerOf(baseWorld_); town.hasPlayerPosition=true;
    town.roomEnemies[room ? town.roomId : "street"]=baseWorld_.townRoomEnemySnapshots();
    if (townTowing_) town.devicePosition=townTowCenter_;
    const auto result=gameSession_.saveHomeTownProgress(town,mode);
    if (!result.succeeded) townNotice_=result.message;
    return result.succeeded;
}

ProfileUiSubmission GameFlow::requestWorldDurabilityBarrier()
{
    if (state_==GameFlowState::Base && !storeTownScene())
        return {0,false,false,DomainErrorCode::IllegalDestination,townNotice_};
    return gameSession_.requestWorldDurabilityBarrier();
}

void GameFlow::switchTownDoor()
{
    const auto *door=baseWorld_.nearbyTownDoor();
    if (!door) return;
    const auto *owner=baseWorld_.townDoorRoom(*door);
    if (!owner) return;
    if (!baseWorld_.townRoom() && townHomeRoom(owner->id) &&
        gameSession_.profile().homeFounding.established && owner->id!=baseWorld_.plotId()) {
        townNotice_="院门已锁，可沿公共路通行";
        return;
    }
    if (!gameSession_.preparePlayerActivityBoundary()) {
        townNotice_=gameSession_.persistenceMessage();
        return;
    }
    auto old=gameSession_.profile().homeFounding.town;
    const auto *current=baseWorld_.townRoom();
    old.roomEnemies[current ? std::string(current->id) : "street"]=baseWorld_.townRoomEnemySnapshots();
    auto target=old;
    const std::string doorId=std::string(owner->id)+"/"+std::string(door->id);
    target.openedDoors.insert(doorId);
    target.roomId=current ? "" : std::string(owner->id);
    target.playerPosition=current ? door->outdoorPoint : door->insidePoint;
    target.hasPlayerPosition=true;
    Vec2 previous=centerOf(baseWorld_);
    const auto previousId=current ? std::string(current->id) : std::string{};
    const auto nextKey=target.roomId.empty() ? std::string("street") : target.roomId;
    const auto found=target.roomEnemies.find(nextKey);
    if (target.roomId=="food") baseWorld_.setTownSupplyDoor(target.supply.doorOpen);
    const bool entered=found!=target.roomEnemies.end()
        ? baseWorld_.setTownRoom(target.roomId,target.playerPosition,found->second,true)
        : baseWorld_.setTownRoom(target.roomId,target.playerPosition);
    if (!entered) {townNotice_="门口被挡住了";return;}
    target.roomEnemies[nextKey]=baseWorld_.townRoomEnemySnapshots();
    const auto saved=gameSession_.saveHomeTownProgress(target);
    if (!saved.succeeded) {
        if (current) static_cast<void>(baseWorld_.setTownRoom(previousId,previous,old.roomEnemies.at(previousId),true));
        else static_cast<void>(baseWorld_.setTownRoom({},previous,old.roomEnemies.at("street"),true));
        townNotice_=saved.message;
        return;
    }
    cancelTownSupply();
    supplyResolvedShots_.clear();
    townHoldTarget_.clear();townHoldSeconds_=0;
    townNotice_=current ? "回到街道" : std::string(owner->name);
}

std::optional<Rect> GameFlow::townTowBounds() const noexcept
{
    if (state_!=GameFlowState::Base || !activeTown(baseWorld_) || baseWorld_.townRoom()) return std::nullopt;
    const auto &town=gameSession_.profile().homeFounding.town;
    return deviceBounds(townTowing_ ? townTowCenter_ : town.deviceRepaired ? town.devicePosition : kFactoryDevice);
}

bool GameFlow::townRadioReady() const
{
    const auto &profile=gameSession_.profile();
    return state_==GameFlowState::Base && !activeBaseFacility_ && !townTowing_ &&
           activeTown(baseWorld_) && !baseWorld_.baseDefenseActive() && !baseWorld_.playerControlled() &&
           profile.homeFounding.town.depletedRooms.contains("police") && !merchantAvailable() &&
           atHomeCore(baseWorld_,profile) && !baseWorld_.nearbyTownDoor();
}

void GameFlow::advanceTownRadio()
{
    if (radioStep_<0) return;
    if (radioStep_>=kRadioLines || !townRadioReady()) { cancelTownRadio(); return; }
    if (radioStep_+1<kRadioLines) { ++radioStep_; return; }
    const auto receipt=gameSession_.finishTownRadio();
    if (receipt.succeeded) ++radioStep_;
    else townNotice_=receipt.message;
}

bool GameFlow::townSupplyContext() const
{
    if (state_!=GameFlowState::Base || !activeTown(baseWorld_) || activeBaseFacility_ ||
        baseWorld_.baseDefenseActive() || townTowing_) return false;
    if (const auto *room=baseWorld_.townRoom()) return interactiveTownRoom(room->id);
    if (const auto *door=baseWorld_.nearbyTownDoor()) {
        const auto *owner=baseWorld_.townDoorRoom(*door);
        return owner && interactiveTownRoom(owner->id);
    }
    const auto &profile=gameSession_.profile();
    return townRadioReady() || (!profile.homeFounding.town.returnedFood && atHomeCore(baseWorld_,profile));
}

std::string GameFlow::townInteractionPrompt() const
{
    if (state_!=GameFlowState::Base || !activeTown(baseWorld_) || activeBaseFacility_ || baseWorld_.baseDefenseActive()) return {};
    const auto &profile=gameSession_.profile();
    const auto &town=profile.homeFounding.town;
    const auto *room=baseWorld_.townRoom();
    if (!room && town.clearanceSeconds<kHomeTownClearTotalSeconds && town.deviceRepaired &&
        near(townTowing_ ? townTowCenter_ : town.devicePosition,kHomeTownCulvertWork,126) && canReach(baseWorld_,kHomeTownCulvertWork,174))
        return std::string("按住 E ")+workLabel(town.clearanceSeconds)+progressText(town.clearanceSeconds+townClearRemainder_,kHomeTownClearTotalSeconds);
    if (townTowing_) return "E 松开牵引设备";
    if (const auto *door=baseWorld_.nearbyTownDoor()) {
        if (room) return std::string(interactiveTownRoom(room->id) ? "F 从" : "E 从")+std::string(door->name)+"离开";
        if (const auto *owner=baseWorld_.townDoorRoom(*door)) {
            if (townHomeRoom(owner->id) && profile.homeFounding.established && owner->id!=baseWorld_.plotId())
                return "院门已锁 · 公共路通行";
            return std::string(interactiveTownRoom(owner->id) ? "F 进入" : "E 进入")+std::string(owner->name)+" · "+std::string(door->name);
        }
    }
    if (room && interactiveTownRoom(room->id)) return townSupplyPrompt();
    if (room && room->id==baseWorld_.plotId()) {
        if (canReach(baseWorld_,room->searchPoint)) return "E 打开家用仓库";
        if (room->id=="home_plot.town_b" && !town.freightRoomRestored && canReach(baseWorld_,kHomeTownWarehouseAnnex))
            return "按住 E 修缮仓间"+progressText(townHoldSeconds_,2.F);
    }
    if (!room && canReach(baseWorld_,kHomeTownMarketStall))
        return town.depletedRooms.contains("market") ? "摊位已搜空" : "按住 E 搜寻集市摊位"+progressText(townHoldSeconds_,.7F);
    if (room && townScene(room->id).search==TownSearch::Cache && canReach(baseWorld_,room->searchPoint))
        return town.depletedRooms.contains(std::string(room->id)) ? "已搜空" : "按住 E 搜寻"+std::string(room->searchName)+progressText(townHoldSeconds_,.7F);
    if (townRadioReady()) return "F 回应无线电联络";
    if (!room && !town.returnedFood && atHomeCore(baseWorld_,profile))
        return needsTownEmergencyMeal(profile) ? "F 领取应急口粮到随身装备（仅一次）" : "F 带粮入库";
    if (!room && canReach(baseWorld_,town.deviceRepaired ? town.devicePosition : kFactoryDevice,kTowReach))
        return town.deviceRepaired ? "E 牵引设备 · 经厂前宽路去东口" : town.depletedRooms.contains("factory")
            ? "按住 E 修复牵引设备"+progressText(townHoldSeconds_,2.F) : "先到厂内搜寻设备操作台";
    return {};
}

std::string GameFlow::takeTownNotice()
{
    return std::exchange(townNotice_,{});
}

void GameFlow::updateTownAction(BaseInput &input,float seconds)
{
    if (!activeTown(baseWorld_) || baseWorld_.baseDefenseActive() ||
        gameSession_.profileUiCommitPending() || gameSession_.baseDailySaveBlocked()) {
        cancelTownSupply();
        return;
    }
    if (!std::isfinite(seconds) || seconds<=0) return;
    seconds=std::min(seconds,.1F);
    if (townSupplyContext()) {
        townHoldTarget_.clear(); townHoldSeconds_=townClearRemainder_=0;
        if (townRadioReady()) {
            if (input.interactJustPressed && !input.inventoryOpen && !input.throwableModal &&
                !input.freezeObservationDirection && !input.firePressed && !input.fireJustPressed &&
                !input.meleePressed && !input.meleeJustPressed && !gameSession_.playerActionState().active() &&
                !gameSession_.blocksInteractionForOptics(input,seconds)) {
                radioStep_=0;
                cancelTownSupply();
                input={};
            }
            input.interactJustPressed=input.interactPressed=false;
            return;
        }
        updateTownSupply(input,seconds);
        return;
    }
    cancelTownSupply();
    supplyPreferred_=-1;
    if (townTowing_) {
        input.sprint=false;
        input.movementSpeedMultiplier=std::min(input.movementSpeedMultiplier,.72F);
    }
    if (input.inventoryOpen || input.throwableModal || input.freezeObservationDirection ||
        (!input.interactJustPressed && !input.interactPressed) || baseWorld_.playerControlled()) {
        townHoldTarget_.clear(); townHoldSeconds_=0; townClearRemainder_=0; return;
    }
    const bool pressed=input.interactJustPressed;
    const auto *room=baseWorld_.townRoom();
    const auto &profile=gameSession_.profile();
    const auto &town=profile.homeFounding.town;
    const bool clearing=!room && town.clearanceSeconds<kHomeTownClearTotalSeconds && town.deviceRepaired &&
        near(townTowing_ ? townTowCenter_ : town.devicePosition,kHomeTownCulvertWork,126) && canReach(baseWorld_,kHomeTownCulvertWork,174);
    const bool approachDevice=!room && canReach(baseWorld_,town.deviceRepaired ? town.devicePosition : kFactoryDevice,kTowReach);
    const bool moving=input.moveUp || input.moveDown || input.moveLeft || input.moveRight;
    if (clearing && !moving) {
        if (townHoldTarget_!="culvert") { townHoldTarget_="culvert"; townClearRemainder_=0; }
        townClearRemainder_+=seconds;
        if (townClearRemainder_>=.5F) {
            auto next=town;
            if (townTowing_) next.devicePosition=townTowCenter_;
            next.clearanceSeconds=std::min(kHomeTownClearTotalSeconds,town.clearanceSeconds+.5F);
            next.hasPlayerPosition=true;next.playerPosition=centerOf(baseWorld_);
            // Dropping the tow and opening each route segment remain atomic.
            const bool stageFinished = std::fmod(next.clearanceSeconds,kHomeTownClearStageSeconds)==0;
            const auto mode = townTowing_ || stageFinished ? GameSession::TownSave::Confirm
                                                         : GameSession::TownSave::Checkpoint;
            const auto saved=gameSession_.saveHomeTownProgress(next,mode);
            if (saved.succeeded) {
                townTowing_=false;townClearRemainder_-=.5F;
                baseWorld_.emitTownWorkNoise(kHomeTownCulvertWork,1200.F);
                baseWorld_.setTownClearanceStage(static_cast<unsigned>(next.clearanceSeconds/kHomeTownClearStageSeconds));
                if (next.clearanceSeconds>=kHomeTownClearTotalSeconds) townNotice_="涵桥已清通，可以从基地出击";
                else if (stageFinished) townNotice_="继续"+std::string(workLabel(next.clearanceSeconds));
            } else { townClearRemainder_=0; townNotice_=saved.message; }
        }
    } else if (townTowing_) {
        if (pressed && storeTownScene()) {townTowing_=false;townNotice_="设备已停放";}
    } else if (baseWorld_.nearbyTownDoor()) {
        if (pressed) switchTownDoor();
    } else if (room && room->id==baseWorld_.plotId() && canReach(baseWorld_,room->searchPoint)) {
        if (pressed) {
            activeBaseFacility_=BaseFacilityKind::Storage;
        }
    } else if (room && room->id=="home_plot.town_b" && room->id==baseWorld_.plotId() &&
               !town.freightRoomRestored && canReach(baseWorld_,kHomeTownWarehouseAnnex)) {
        if (townHoldTarget_!="annex" || moving) {townHoldTarget_="annex";townHoldSeconds_=0;}
        if (!moving) townHoldSeconds_+=seconds;
        if (townHoldSeconds_>=2.F) {
            townNotice_=gameSession_.restoreTownWarehouse({kHomeTownWarehouseAnnex.x,kHomeTownWarehouseAnnex.y+192.F}).message;
            townHoldSeconds_=0;
        }
    } else if ((room && townScene(room->id).search==TownSearch::Cache && canReach(baseWorld_,room->searchPoint)) ||
               (!room && canReach(baseWorld_,kHomeTownMarketStall))) {
        const auto cache=room ? room->id : std::string_view("market");
        if (town.depletedRooms.contains(std::string(cache))) return;
        if (townHoldTarget_!=cache || moving) {townHoldTarget_=cache;townHoldSeconds_=0;}
        if (!moving) townHoldSeconds_+=seconds;
        const float required=.7F;
        if (townHoldSeconds_>=required) {
            townHoldSeconds_=0;
            townNotice_=gameSession_.searchHomeTownRoom(cache).message;
        }
    } else if (approachDevice) {
        if (town.deviceRepaired) {
            if (pressed) {townTowing_=true;townTowCenter_=town.devicePosition;townTowTravel_=0;townNotice_="设备已挂接";}
        } else if (!town.depletedRooms.contains("factory")) {
            if (pressed) townNotice_="先从厂内设备操作台取得机件";
        } else {
            if (townHoldTarget_!="repair_device" || moving) {townHoldTarget_="repair_device";townHoldSeconds_=0;}
            if (!moving) townHoldSeconds_+=seconds;
            if (townHoldSeconds_>=2.F) {
                auto next=town;next.deviceRepaired=true;next.devicePosition=kFactoryDevice;
                next.playerPosition=centerOf(baseWorld_);next.hasPlayerPosition=true;
                const auto saved=gameSession_.saveHomeTownProgress(next);
                townNotice_=saved.succeeded ? "设备已修复 · 再按 E 牵引" : saved.message;
                if (saved.succeeded) baseWorld_.emitTownWorkNoise(kFactoryDevice,900.F);
                townHoldSeconds_=0;
            }
        }
    } else {
        townHoldTarget_.clear();townHoldSeconds_=0;townClearRemainder_=0;return;
    }
    input.interactJustPressed=input.interactPressed=false;
}

void GameFlow::updateTownTow(Vec2 oldCenter)
{
    if (!townTowing_) return;
    if (baseWorld_.townRoom() || !activeTown(baseWorld_)) {townTowing_=false;return;}
    const Vec2 pos=centerOf(baseWorld_);
    const float dx=pos.x-oldCenter.x,dy=pos.y-oldCenter.y;
    const float travel=std::hypot(dx,dy);
    if (travel==0) return;
    if (travel>100 || !near(oldCenter,townTowCenter_,kTowReach+4)) {townTowing_=false;return;}
    const int steps=std::max(1,static_cast<int>(std::ceil(travel/12.F)));
    for (int i=1;i<=steps;++i) {
        const float f=static_cast<float>(i)/steps;
        if (!fitsTowRoad({townTowCenter_.x+dx*f,townTowCenter_.y+dy*f},baseWorld_)) {
            const auto size=baseWorld_.playerSize();
            static_cast<void>(baseWorld_.restorePlayerBody({oldCenter.x-size.x*.5F,oldCenter.y-size.y*.5F},
                baseWorld_.playerFacingDirection(),0,0,true));
            townNotice_="设备受阻，请沿厂前宽路牵引";
            return;
        }
    }
    townTowCenter_={townTowCenter_.x+dx,townTowCenter_.y+dy};
    townTowTravel_+=travel;
    if (townTowTravel_>=192.F && storeTownScene(GameSession::TownSave::Checkpoint)) townTowTravel_=0;
}

void GameFlow::syncTownEnemies()
{
    if (!activeTown(baseWorld_)) return;
    const bool hit=std::any_of(baseWorld_.hitResultsLastUpdate().begin(),baseWorld_.hitResultsLastUpdate().end(),
        [](const auto &h){return h.targetKind==HitTargetKind::Enemy;});
    if (hit || !baseWorld_.perimeterRemovalsLastUpdate().empty())
        static_cast<void>(storeTownScene(GameSession::TownSave::Checkpoint));
}

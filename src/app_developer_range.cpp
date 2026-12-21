#include "app.h"
#include "developer_range_panel.h"
#include "authored_player_sprite.h"
#include "developer_test_range.h"
#include <fmt/format.h>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr std::array<std::size_t, 3> counts{1, 3, 5};
const std::array<EnemyCombatDefinitionId, 2> enemyTypes{
    EnemyCombatDefinitionId{"enemy.infected.basic"}, EnemyCombatDefinitionId{"enemy.infected.armored"}};
}

void App::handleDeveloperRangeClick(MousePosition position)
{
    const auto action = rangePanelActionAt({position.x, position.y});
    if (!action) return;
    const auto weapons = developerRangeWeapons();
    const auto ammo = developerRangeAmmunition(weapons.at(developerRangeSelection_[0] % weapons.size()));
    const auto armor = developerRangeArmor();
    const auto supplies = developerRangeSupplies();
    const std::array<std::size_t, 7> lengths{weapons.size(), ammo.size(), armor.size() + 1,
        supplies.size(), enemyTypes.size(), kDeveloperRangePads.size(), counts.size()};
    const auto value = static_cast<std::size_t>(*action);
    if (value < 14) {
        const auto row = value / 2;
        if (lengths[row]) developerRangeSelection_[row] =
            (developerRangeSelection_[row] + lengths[row] + (value % 2 ? 1 : -1)) % lengths[row];
        if (row == 0) developerRangeSelection_[1] = 0;
        return;
    }
    bool success{};
    switch (*action) {
    case RangePanelAction::GrantKit:
        success = gameSession_.grantDeveloperRangeLoadout(weapons.at(developerRangeSelection_[0]),
            ammo.at(developerRangeSelection_[1]), developerRangeSelection_[2] == 0 ? std::nullopt :
                std::optional{armor.at(developerRangeSelection_[2] - 1)});
        uiMessage_ = success ? "TEST KIT EQUIPPED | LOADED MAGAZINE, AMMO AND MEDKIT" : "TEST KIT REJECTED";
        break;
    case RangePanelAction::GrantSupply:
        success = gameSession_.grantDeveloperRangeItem(supplies.at(developerRangeSelection_[3]));
        uiMessage_ = success ? "TEST ITEM ADDED TO BACKPACK" : "BACKPACK FULL OR ITEM DOES NOT FIT";
        break;
    case RangePanelAction::Spawn:
    case RangePanelAction::Clear:
        success = gameSession_.resetDeveloperRangeEnemies(enemyTypes.at(developerRangeSelection_[4]),
            developerRangeSelection_[5], *action == RangePanelAction::Clear ? 0 : counts.at(developerRangeSelection_[6]));
        uiMessage_ = success ? "TARGETS RESET | PREVIOUS TARGETS AND FLIGHTS CLEARED" : "TARGET RESET REJECTED";
        break;
    case RangePanelAction::Exit:
        static_cast<void>(gameFlow_.leaveDeveloperRange());
        developerRangePanelOpen_ = false;
        uiMessage_ = "RETURNED FROM TEST RANGE | ORIGINAL PROFILE RESTORED";
        break;
    case RangePanelAction::Close:
        developerRangePanelOpen_ = false;
        break;
    default: break;
    }
}

void App::renderDeveloperRangePanel()
{
    if (!developerRangePanelOpen_) return;
    if (lightingConsoleEnabled_ && (gameFlow_.state() == GameFlowState::MainMenu ||
                                   gameSession_.developerLightingPreset())) {
        renderLightingConsole();
        return;
    }
    if (!gameSession_.developerRangeActive()) return;
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    const SDL_FRect panel{100, 35, 1080, 655};
    uiFinalPanel(renderer_,panel);
    SDL_SetRenderDrawColor(renderer_, 230, 240, 238, 255);
    uiFinalText(renderer_,uiTextRenderer_,{130,50,990,30},"COMBAT TEST RANGE | TEMPORARY EQUIPMENT ONLY",20,1);
    uiFinalText(renderer_,uiTextRenderer_,{130,84,990,24},"F8 AT CONSOLE | ESC CLOSE | SIMULATION PAUSED WHILE PANEL OPEN",12,1);
    const auto &content = publishedContentRegistry();
    const auto weapons = developerRangeWeapons();
    const auto &weapon = weapons.at(developerRangeSelection_[0] % weapons.size());
    const auto ammo = developerRangeAmmunition(weapon);
    const auto armor = developerRangeArmor();
    const auto supplies = developerRangeSupplies();
    const auto &round = content.item(ammo.at(developerRangeSelection_[1] % ammo.size()));
    const std::array<std::string, 7> labels{
        fmt::format("RANGE WEAPON: {}", content.item(weapon).displayName),
        fmt::format("RANGE AMMUNITION: {} | PENETRATION: {}", round.displayName, round.ammunitionUse->penetration),
        fmt::format("RANGE BODY ARMOR: {}", developerRangeSelection_[2] == 0 ? "NONE" : content.item(armor.at(developerRangeSelection_[2]-1)).displayName),
        fmt::format("RANGE EXTRA ITEM: {}", content.item(supplies.at(developerRangeSelection_[3] % supplies.size())).displayName),
        developerRangeSelection_[4] == 0 ? "ENEMY: ORDINARY INFECTED" : "ENEMY: TORSO ARMORED INFECTED",
        fmt::format("FIXED TARGET PAD: {}", developerRangeSelection_[5]+1),
        fmt::format("TARGET COUNT: {} | REPLACES ALL CURRENT TARGETS", counts.at(developerRangeSelection_[6]))};
    for (std::size_t row = 0; row < labels.size(); ++row) {
        const SDL_FRect band{122,114+53.0F*static_cast<float>(row),866,44};
        SDL_SetRenderDrawColor(renderer_,row%2?29:24,row%2?40:34,row%2?41:36,255);SDL_RenderFillRect(renderer_,&band);
        uiFinalText(renderer_,uiTextRenderer_,{130,118+53.0F*static_cast<float>(row),850,40},labels[row],14,2);
    }
    const std::array<const char *, 6> commands{"REPLACE / EQUIP TEST KIT", "GRANT EXTRA ITEM", "RESET TARGETS", "CLEAR TARGETS", "EXIT AND RESTORE BASE", "CLOSE / F8"};
    for (int i = 0; i < 20; ++i) {
        const auto bounds = rangePanelButton(static_cast<RangePanelAction>(i));
        const SDL_FRect button{bounds.x, bounds.y, bounds.width, bounds.height};
        renderFoundationButton(22400+i,button,i<14?(i%2?">":"<"):commands[i-14],true,i==17,false,{},13);
    }
    uiFinalText(renderer_,uiTextRenderer_,{130,560,990,40},uiMessage_,13,2);
    uiFinalText(renderer_,uiTextRenderer_,{130,598,990,20},"EQUIPMENT, DAMAGE AND REWARDS NEVER WRITE TO YOUR BASE SAVE",12,1);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}


bool App::routeLightingConsoleEvent(const SDL_Event &event)
{
    if (!lightingConsoleEnabled_ || pauseMenu_.isOpen()) return false;
    const bool menu = gameFlow_.state() == GameFlowState::MainMenu && !settingsOpen_;
    if (!menu && !gameSession_.developerLightingPreset()) return false;

    const bool key = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
    const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT;
    if ((key && event.key.scancode == SDL_SCANCODE_F8) ||
        (click && menu && !developerRangePanelOpen_ &&
         developerPanelContains(lightingConsoleMenuButton, {event.button.x, event.button.y}))) {
        developerRangePanelOpen_ = !developerRangePanelOpen_;
        lightingIgnitionMenu_ = lightingLightMenu_ = false;
        if (developerRangePanelOpen_) {
            closeInventory();
            tacticalMapOpen_ = medicalWheelOpen_ = developerWeaponPanelOpen_ = false;
            cancelThrowableUi();
            cancelMagazineWheel();
            gameSession_.cancelWeaponLightInput();
            pendingMainMenuCommand_.reset();
            uiMessage_.clear();
        }
    } else if (developerRangePanelOpen_) {
        if (key && event.key.scancode == SDL_SCANCODE_ESCAPE) {
            developerRangePanelOpen_ = false;
            lightingIgnitionMenu_ = lightingLightMenu_ = false;
        } else if (click)
            handleLightingConsoleClick({event.button.x, event.button.y});
        else if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP &&
                 event.type != SDL_EVENT_MOUSE_WHEEL && event.type != SDL_EVENT_MOUSE_BUTTON_DOWN &&
                 event.type != SDL_EVENT_MOUSE_BUTTON_UP && event.type != SDL_EVENT_MOUSE_MOTION)
            return false;
    } else return false;

    developerWeaponPanelBlocksGameplayThisFrame_ = true;
    input_.suppressPrimaryPointerUntilRelease();
    return true;
}

DecorativeSmokeSockets App::developerSmokeSockets() const
{
    const auto& player=gameSession_.world().player();
    const auto bounds=playerAvatarBounds(player.position(),{player.size(),player.size()});
    const bool left=playerWeaponPose_.frame().motion.left;
    const auto socket=[&](float x,float y) {
        return DecorativeSmokeSocket{{bounds.x+(left ? bounds.w-x : x),bounds.y+y},0.F,
                                     left ? std::numbers::pi_v<float>+.12F : -.12F};
    };
    return {socket(76.F,66.F),socket(62.F,38.F)};
}

void App::handleLightingConsoleClick(MousePosition position)
{
    using A = LightingConsoleAction;
    const auto action = lightingConsoleActionAt({position.x, position.y}, lightingIgnitionMenu_, lightingLightMenu_);
    if (!action || !lightingConsoleEnabled_) return;
    auto preset = gameSession_.developerLightingPreset();
    if (lightingLightMenu_ && *action == A::Door && !isDeveloperLightEffectPreset(preset)) return;
    const bool sceneChoice = (lightingIgnitionMenu_ || lightingLightMenu_) && *action != A::Exit && *action != A::Reset;
    if (!preset && !sceneChoice && *action != A::IgnitionMenu && *action != A::LightMenu &&
        *action != A::Day && *action != A::Night &&
        *action != A::DarkRoom && *action != A::Impact && *action != A::ImpactLarge &&
        *action != A::SmokeScreen && *action != A::FourEffects && *action != A::HybridFireMelee && *action != A::MuzzleCross && *action != A::Close) return;
    switch (*action) {
    case A::IgnitionMenu:
    case A::IgnitionBack:
    case A::LightMenu:
    case A::LightBack:
        lightingIgnitionMenu_ = *action == A::IgnitionMenu;
        lightingLightMenu_ = *action == A::LightMenu;
        uiMessage_.clear();
        return;
    case A::Close:
        lightingIgnitionMenu_ = lightingLightMenu_ = false;
        developerRangePanelOpen_ = false;
        return;
    case A::SmokeWind:
        if (!lightingConsoleSmokeWind_) lightingConsoleSmokeWind_ = 0.F;
        else if (*lightingConsoleSmokeWind_ == 0.F) lightingConsoleSmokeWind_ = 48.F;
        else lightingConsoleSmokeWind_.reset();
        return;
    case A::TipSmoke:
        decorativeSmoke_.setTipEnabled(!decorativeSmoke_.tipEnabled());
        developerRangePanelOpen_=false;
        return;
    case A::ExhaleSmoke:
        decorativeSmoke_.exhale(developerSmokeSockets().mouth);
        developerRangePanelOpen_=false;
        return;
    case A::SmokeRing:
        decorativeSmoke_.blowRing(developerSmokeSockets().mouth);
        developerRangePanelOpen_=false;
        return;
    case A::SmokeScreen:
        if (preset != DeveloperLightingPreset::SmokeRoom || gameSession_.world().inOutdoorRaidSpace()) {
            preset = DeveloperLightingPreset::SmokeRoom;
            break;
        }
        if (developerSmokeSeconds_) {
            developerSmokeSeconds_.reset();
        } else {
            smokeScreenVfx_.clear();
            developerSmokeSeconds_ = 0.;
        }
        developerRangePanelOpen_ = false;
        return;
    case A::ExplosionSmoke:
        if (explosionSmoke_.ready() && gameSession_.triggerDeveloperExplosionSmoke()) {
            developerRangePanelOpen_=false;
            input_.suppressPrimaryPointerUntilRelease();
            uiMessage_.clear();
        } else uiMessage_="请重置场景，或等待上一次爆炸结束";
        return;
    case A::Dim:
        lightingConsoleAmbient_ = std::max(0.02F, lightingConsoleAmbient_ - 0.1F);
        return;
    case A::Brighten:
        lightingConsoleAmbient_ = std::min(1.0F, lightingConsoleAmbient_ + 0.1F);
        return;
    case A::Door:
        uiMessage_ = gameSession_.toggleDeveloperLightingDoor() ? "" : "门口被占用，请移开后再试";
        return;
    case A::MuzzleCross:
        muzzleCross_ = !muzzleCross_;
        return;
    case A::PreviousGun:
    case A::NextGun: {
        const auto &weapons=muzzleCalibrationWeapons();
        if (weapons.empty()) return;
        const auto step=*action==A::NextGun ? 1U : weapons.size()-1;
        const auto index=(muzzleWeaponIndex_+step)%weapons.size();
        if (gameSession_.equipMuzzleCalibrationWeapon(weapons[index])) {
            muzzleWeaponIndex_=index;
            uiMessage_=publishedContentRegistry().item(weapons[index]).displayName;
        } else uiMessage_="无法发放该测试配装";
        return;
    }
    case A::Observation:
        lightingConsoleObservation_ = !lightingConsoleObservation_;
        return;
    case A::Blockers:
        lightingConsoleBlockers_ = !lightingConsoleBlockers_;
        return;
    case A::Exit:
        if (gameFlow_.leaveDeveloperRange()) {
            decorativeSmoke_.clear();
            explosionSmoke_.clear();
            ignition_.clear();
            fireBottle_.clear();
            flare_.clear();
            hybridGroundFire_.clear();
            developerFireCount_=0;
            fieldPixelEffects_.clear();
            clearRaidEnvironment();
            clearRaidSmokePresentation();
            raidBloodVfx_.clear();
            lightingConsoleSmokeWind_.reset();
            lightingIgnitionMenu_ = lightingLightMenu_ = false;
            developerRangePanelOpen_ = false;
            uiMessage_.clear();
        }
        return;
    case A::FireLoad:
        if (preset != DeveloperLightingPreset::HybridFireMelee) return;
        developerFireCount_ = developerFireCount_ == 0 ? 1 :
            developerFireCount_ == 1 ? 4 : developerFireCount_ == 4 ? 8 : 0;
        hybridGroundFire_.clear();
        for (unsigned i=0; i<developerFireCount_; ++i) {
            // Separate visual-only IDs so bench sources never collide with gameplay events.
            hybridGroundFire_.accept((1ULL<<62)+i+1,kDeveloperFireCenters[i]);
        }
        developerRangePanelOpen_=false;
        return;
    case A::HybridFireMelee: preset = DeveloperLightingPreset::HybridFireMelee; break;
    case A::FourEffects: preset = DeveloperLightingPreset::FourEffects; break;
    case A::Day: preset = DeveloperLightingPreset::Day; break;
    case A::Night: preset = DeveloperLightingPreset::Night; break;
    case A::DarkRoom: preset = DeveloperLightingPreset::DarkRoom; break;
    case A::Impact: preset = DeveloperLightingPreset::Impact; break;
    case A::ImpactLarge: preset = DeveloperLightingPreset::ImpactLarge; break;
    case A::IgnitionGrenade: preset = DeveloperLightingPreset::IgnitionGrenade; break;
    case A::IgnitionBarrel: preset = DeveloperLightingPreset::IgnitionBarrel; break;
    case A::BottleOpen: preset = DeveloperLightingPreset::BottleOpen; break;
    case A::BottleCorner: preset = DeveloperLightingPreset::BottleCorner; break;
    case A::BottleDoor: preset = DeveloperLightingPreset::BottleDoor; break;
    case A::BottleOverlap: preset = DeveloperLightingPreset::BottleOverlap; break;
    case A::LightGrenade: preset = DeveloperLightingPreset::LightGrenade; break;
    case A::LightBarrel: preset = DeveloperLightingPreset::LightBarrel; break;
    case A::LightBottle: preset = DeveloperLightingPreset::LightBottle; break;
    case A::LightFlare: preset = DeveloperLightingPreset::LightFlare; break;
    case A::Reset: break;
    }
    if (!gameFlow_.enterLightingRange(*preset)) {
        uiMessage_ = "场景未能载入，请检查是否使用独立光照试玩档";
        return;
    }
    lightingIgnitionMenu_ = lightingLightMenu_ = false;
    lightingConsoleAmbient_ = (*preset == DeveloperLightingPreset::Day || *preset == DeveloperLightingPreset::FourEffects ||
        *preset == DeveloperLightingPreset::HybridFireMelee || isDeveloperImpactPreset(preset) ||
        isDeveloperIgnitionPreset(preset)) ? 0.94F :
        *preset == DeveloperLightingPreset::Night ? 0.25F :
        *preset == DeveloperLightingPreset::SmokeRoom ? 0.55F : 0.07F;
    developerFireCount_=0;
    gunsmithArt_.invalidateProfileCache();
    // F8 can replace a Raid with another Raid without visiting the menu.
    // Invalidate the old pose owner and run the normal scene boundary now,
    // before either view can sample the new session. No simulation time passes.
    poseScene_ = GameFlowState::MainMenu;
    samplePlayerWeaponPose({}, 0.F);
    const auto &weapons=muzzleCalibrationWeapons();
    const ItemDefinitionId starterId{(isDeveloperImpactPreset(preset) || preset == DeveloperLightingPreset::FourEffects) ? "item.weapon.mp5" : "item.weapon.rifle_5_45_service"};
    const auto starter=std::find(weapons.begin(),weapons.end(),starterId);
    muzzleWeaponIndex_=starter==weapons.end()?0:static_cast<std::size_t>(starter-weapons.begin());
    lightingConsoleObservation_ = lightingConsoleBlockers_ = false;
    pendingRelativeAimMotion_ = {};
    worldAimPointerAnchor_ = raidWorldToScreen(gameSession_.world().weaponAimWorldPosition(),
                                               raidWorldCameraOffset());
    developerRangePanelOpen_ = false;
    uiMessage_.clear();
}

void App::renderLightingConsole()
{
    using A = LightingConsoleAction;
    const auto preset = gameSession_.developerLightingPreset();
    const auto button = [&](A action, std::string_view label, bool enabled, bool selected = false) {
        const auto b = lightingConsoleButton(action);
        renderFoundationButton(22500 + static_cast<int>(action), {b.x,b.y,b.width,b.height},
                               label, enabled, false, selected, {}, 16);
    };
    const SDL_Color muted{163, 181, 183, 255};
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 7, 11, 14, 136);
    const SDL_FRect screen{0, 0, 1280, 720};
    SDL_RenderFillRect(renderer_, &screen);
    constexpr auto b = lightingConsoleBounds;
    uiFinalPanel(renderer_, {b.x,b.y,b.width,b.height});
    const bool active = preset.has_value();
    const bool lightScene = isDeveloperLightEffectPreset(preset);
    const bool doorOpen = active && gameSession_.developerLightingDoorOpen();
    button(A::Exit, "返回主菜单", active);
    button(A::Reset, lightScene ? (doorOpen ? "开门重播" : "关门重播") : "重置当前场景", active);
    button(A::Close, active ? "继续观察" : "关闭", true);
    if (lightingLightMenu_) {
        uiFinalText(renderer_, uiTextRenderer_, {376,114,528,40}, "动态照明与照明弹", 24);
        uiFinalText(renderer_, uiTextRenderer_, {376,166,528,26}, "暗室  ·  选择场景后原速播放", 18);
        button(A::LightGrenade, "手雷 · 瞬时闪光", true, preset == DeveloperLightingPreset::LightGrenade);
        button(A::LightBarrel, "油桶 · 爆闪与地火", true, preset == DeveloperLightingPreset::LightBarrel);
        button(A::LightBottle, "燃烧瓶 · 火势铺开", true, preset == DeveloperLightingPreset::LightBottle);
        button(A::LightFlare, "照明弹 · 临熄三闪", true, preset == DeveloperLightingPreset::LightFlare);
        uiFinalText(renderer_, uiTextRenderer_, {376,341,528,28}, "门口对照", 18);
        const auto doorState = !lightScene ? "首次播放默认开门" :
            doorOpen ? "门已打开，重播时保持开启" : "门已关闭，重播时保持关闭";
        uiFinalText(renderer_, uiTextRenderer_, {376,389,344,32}, doorState, 16);
        button(A::Door, lightScene && !doorOpen ? "打开门扇" : "关闭门扇", lightScene);
        const std::string_view help = uiMessage_.empty() ?
            "播放时按 F8 切换门扇，再选择重播或继续观察。" : std::string_view{uiMessage_};
        uiFinalText(renderer_, uiTextRenderer_, {376,430,528,40}, help, 14, 2, muted);
        button(A::LightBack, "返回调试台", true);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }
    if (lightingIgnitionMenu_) {
        uiFinalText(renderer_, uiTextRenderer_, {376,114,528,40}, "起爆与燃烧瓶", 24);
        uiFinalText(renderer_, uiTextRenderer_, {376,166,528,26}, "单次起爆", 18);
        button(A::IgnitionGrenade, "手雷", true, preset == DeveloperLightingPreset::IgnitionGrenade);
        button(A::IgnitionBarrel, "油桶", true, preset == DeveloperLightingPreset::IgnitionBarrel);
        uiFinalText(renderer_, uiTextRenderer_, {376,281,528,26}, "燃烧瓶", 18);
        button(A::BottleOpen, "空地", true, preset == DeveloperLightingPreset::BottleOpen);
        button(A::BottleCorner, "墙角", true, preset == DeveloperLightingPreset::BottleCorner);
        button(A::BottleDoor, "门口", true, preset == DeveloperLightingPreset::BottleDoor);
        button(A::BottleOverlap, "双区重叠", true, preset == DeveloperLightingPreset::BottleOverlap);
        const std::string_view help = uiMessage_.empty() ?
            "选中场景后原速播放。按 F8 选择「重置当前场景」可重播。" : std::string_view{uiMessage_};
        uiFinalText(renderer_, uiTextRenderer_, {376,428,528,42}, help, 14, 2, muted);
        button(A::IgnitionBack, "返回调试台", true);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }
    uiFinalText(renderer_, uiTextRenderer_, {376,114,344,40}, "光照调试台", 24);
    button(A::LightMenu, "动态照明与照明弹", true, lightScene);
    button(A::Day, "昼间室外", true, preset == DeveloperLightingPreset::Day);
    button(A::Night, "夜间室外", true, preset == DeveloperLightingPreset::Night);
    button(A::DarkRoom, "暗室", true, preset == DeveloperLightingPreset::DarkRoom);
    button(A::Impact, "命中与血迹 · 小型", true, preset == DeveloperLightingPreset::Impact);
    button(A::ImpactLarge, "命中与血迹 · 大型", true, preset == DeveloperLightingPreset::ImpactLarge);

    const std::string_view windLabel = !lightingConsoleSmokeWind_ ? "烟效：场景风" :
        *lightingConsoleSmokeWind_ == 0.F ? "烟效：静风" : "烟效：横风 48";
    button(A::SmokeWind, windLabel, active, lightingConsoleSmokeWind_.has_value());
    const std::string brightness = active ? fmt::format("环境亮度   {}%", std::lround(lightingConsoleAmbient_*100)) : "环境亮度";
    uiFinalText(renderer_, uiTextRenderer_, {376,300,272,30}, brightness, 17);
    button(A::Dim, "调暗", active && lightingConsoleAmbient_ > 0.02F);
    button(A::Brighten, "调亮", active && lightingConsoleAmbient_ < 1.0F);

    const bool smokeRoom = preset == DeveloperLightingPreset::SmokeRoom &&
                           !gameSession_.world().inOutdoorRaidSpace();
    button(A::FourEffects, "四项特效试场", true, preset == DeveloperLightingPreset::FourEffects);
    button(A::SmokeScreen, smokeRoom ? (developerSmokeSeconds_ ? "停止供烟" : "开始三源烟幕")
                                    : "门口烟幕",
           true, smokeRoom && developerSmokeSeconds_.has_value());
    button(A::ExplosionSmoke, "爆炸烟尘",
           active && !smokeRoom && !isDeveloperImpactPreset(preset) && explosionSmoke_.ready());
    button(A::Observation, lightingConsoleObservation_ && active ? "观察线：开" : "观察线：关", active, active && lightingConsoleObservation_);
    button(A::Blockers, lightingConsoleBlockers_ && active ? "遮挡框：开" : "遮挡框：关", active, active && lightingConsoleBlockers_);
    button(A::Door, active && !doorOpen ? "打开门扇" : "关闭门扇", active);
    button(A::MuzzleCross, muzzleCross_ ? "枪口十字点：开" : "枪口十字点：关", true, muzzleCross_);
    button(A::PreviousGun, "上一把枪", active);
    button(A::NextGun, "下一把枪", active);
    button(A::TipSmoke, decorativeSmoke_.tipEnabled() ? "停止烟头细烟" : "烟头细烟", active,
           active && decorativeSmoke_.tipEnabled());
    button(A::ExhaleSmoke, "一口吐烟", active);
    button(A::SmokeRing, "烟圈", active);
    const std::string_view hint = !uiMessage_.empty() ? std::string_view{uiMessage_} :
        lightScene ? "切换门扇后点重播，或选「继续观察」从暂停处恢复。" :
        isDeveloperIgnitionPreset(preset) ? "选择「重置当前场景」重播，或点「起爆与燃烧瓶」切换场景。" :
        muzzleCross_ ? "青色＋ 当前枪口   ·   橙色× 上次击发" :
        isDeveloperImpactPreset(preset) ? "MP5 默认单发   ·   B 切射击模式   ·   1 切步枪开镜" :
        preset == DeveloperLightingPreset::FourEffects ? "上方积水和货架   ·   下方湿泥和托盘   ·   B 切模式" :
        smokeRoom ? "门扇可随时开关   ·   右键瞄准   ·   F8 返回调试台" :
        active ? "U 开关手电   ·   右键瞄准   ·   F8 返回调试台" :
                 "选择场景即可携带手电、低倍镜和照明弹进入。";
    const bool fireMelee = preset == DeveloperLightingPreset::HybridFireMelee;
    uiFinalText(renderer_, uiTextRenderer_, {376,158,528,40}, hint, 14, 2, muted);
    button(A::HybridFireMelee,"油桶地火与近战",true,fireMelee);
    if (fireMelee)
        button(A::FireLoad,fmt::format("火面计时 · {} 处",developerFireCount_),true);
    button(A::IgnitionMenu, "起爆与燃烧瓶", true, isDeveloperIgnitionPreset(preset));
    if (active) {
        const auto exposure = raidVisibilityV6_.exposure(kDeveloperVisibilityProbe);
        const auto numbers = fmt::format("补给箱清晰 {}%  ·  显露 {}%  ·  半径 {:.0f} / {:.0f}",
            std::lround(exposure.sharpness*100),std::lround(exposure.coverage*100),
            raidVisibilityV6_.radius(),raidVisibilityV6_.forwardRadius());
        bool missingMuzzleArt=false;
        if (muzzleCross_) {
            const auto &parts=gunsmithArt_.mountedParts(gameSession_.profile(),publishedContentRegistry(),
                                                       playerWeaponPose_.frame().weaponId);
            missingMuzzleArt=std::any_of(parts.begin(),parts.end(),[](const auto &p){return p.slot=="muzzle" && !p.definition.starts_with("item.component.native_");});
        }
        uiFinalText(renderer_, uiTextRenderer_, {376,600,528,24},
            fireMelee ? "射击油桶 · V 轻击 · Alt+V 重击 · F9 整帧计时" :
                missingMuzzleArt ? "消音器缺少侧视图，十字点标记当前可见枪口" : numbers, 15, 1, muted);
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderLightingConsoleDiagnostics()
{
    if ((!lightingConsoleObservation_ && !lightingConsoleBlockers_) ||
        !lightingConsoleEnabled_ || !gameSession_.developerLightingPreset()) return;
    Uint8 r{},g{},b{},a{};
    SDL_GetRenderDrawColor(renderer_,&r,&g,&b,&a);
    const auto &world = gameSession_.world();
    if (lightingConsoleBlockers_) {
        SDL_SetRenderDrawColor(renderer_, 255, 171, 81, 255);
        for (const auto &blocker : world.ballisticBlockers()) {
            const auto &rect = blocker.bounds;
            const SDL_FRect bounds{rect.position.x,rect.position.y,rect.size.x,rect.size.y};
            SDL_RenderRect(renderer_, &bounds);
        }
    }
    if (lightingConsoleObservation_) {
        SDL_SetRenderDrawColor(renderer_, 86, 223, 219, 255);
        raidVisibilityV6_.drawDiagnostics(renderer_);
    }
    SDL_SetRenderDrawColor(renderer_,r,g,b,a);
}

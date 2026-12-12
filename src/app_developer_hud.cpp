#include "app.h"
#include "app_view_support.h"
#include "app_inventory_layout.h"
#include "ui_field_canvas.h"
#include "first_raid_guidance.h"
#include "content_registry.h"
#include "developer_runtime_panel.h"
#include "developer_range_panel.h"
#include "loadout_progression.h"
#include "profile_container_presentation.h"
#include "raid_tactical_map_presentation.h"
#include <fmt/core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <array>
#include <string>

using namespace raidline::view;

void App::handleDeveloperPanelClick(MousePosition position)
{
    constexpr std::size_t parameterCount{
        static_cast<std::size_t>(DeveloperWeaponParameter::Count)};
    const std::optional<DeveloperPanelAction> action =
        developerPanelActionAt(
            DeveloperPanelPoint{position.x, position.y},
            parameterCount);
    if (!action.has_value())
    {
        return;
    }

    switch (action->kind)
    {
    case DeveloperPanelActionKind::EnterTestRange:
        if(gameSession_.developerRangeActive()) {
            static_cast<void>(gameFlow_.leaveDeveloperRange());developerRangePanelOpen_=false;developerWeaponPanelOpen_=false;
        } else trackProfileUiSubmission(gameFlow_.requestWorldDurabilityBarrier(),[this](const ProfileUiCompletion &completion) {
            if(!completion.succeeded){uiMessage_=completion.message;return;}
            if(!gameFlow_.completeEnterDeveloperRange(completion.requestId)){uiMessage_="RANGE REQUIRES AN IDLE BASE";return;}
            closeInventory();tacticalMapOpen_=false;medicalWheelOpen_=false;developerWeaponPanelOpen_=false;
            developerRangePanelOpen_=true;developerRangeSelection_={};
            savedRangeDeveloperSettings_=std::array{developerInfiniteAmmoEnabled_,developerMapFogEnabled_,developerCrisisRevealEnabled_};
            developerInfiniteAmmoEnabled_=false;uiMessage_="RANGE: SELECT EQUIPMENT, THEN GRANT KIT";
        });
        break;
    case DeveloperPanelActionKind::ToggleMapFog:
        developerMapFogEnabled_ = !developerMapFogEnabled_;
        uiMessage_ = developerMapFogEnabled_
            ? "MAP FOG OF WAR ENABLED"
            : "MAP FOG OF WAR DISABLED - FULL STATIC MAP";
        break;
    case DeveloperPanelActionKind::ToggleInfiniteAmmo:
        developerInfiniteAmmoEnabled_ = !developerInfiniteAmmoEnabled_;
        uiMessage_ = developerInfiniteAmmoEnabled_
            ? "DEVELOPER INFINITE AMMO ENABLED"
            : "DEVELOPER INFINITE AMMO DISABLED";
        break;
    case DeveloperPanelActionKind::ToggleCrisisReveal:
        if (!gameSession_.raidHighRiskCrisisProjection().has_value())
        {
            uiMessage_ = "NO FROZEN CRISIS ON THIS MAP";
            break;
        }
        developerCrisisRevealEnabled_ = !developerCrisisRevealEnabled_;
        uiMessage_ = developerCrisisRevealEnabled_
            ? "DEVELOPER CRISIS HUD REVEAL ENABLED"
            : "DEVELOPER CRISIS HUD REVEAL DISABLED";
        break;
    case DeveloperPanelActionKind::TriggerHighRisk:
        uiMessage_ = gameSession_.triggerDeveloperHighRisk()
            ? "DEVELOPER HIGH RISK ACTIVATED"
            : "HIGH RISK ALREADY ACTIVE OR UNAVAILABLE";
        break;
    case DeveloperPanelActionKind::GrantPublishedCatalog:
    {
        const WarehouseCatalogGrantReceipt receipt =
            gameSession_.grantDeveloperWarehouseCatalog();
        uiMessage_ = !receipt.succeeded
            ? receipt.message
            : receipt.alreadyGranted
                ? "DEVELOPER CATALOG ALREADY GRANTED"
                : fmt::format(
                      "DEVELOPER CATALOG GRANTED | {} DEFINITION(S) ADDED",
                      receipt.addedDefinitionCount);
        gameAudio_.play(receipt.succeeded
            ? SoundEventId::UiConfirm
            : SoundEventId::UiDeny);
        break;
    }
    case DeveloperPanelActionKind::TriggerBaseSiegeWarning:
        uiMessage_ = gameFlow_.state() == GameFlowState::Base &&
                gameSession_.triggerDeveloperBaseSiegeWarning()
            ? "BASE SIEGE WARNING READY | CLOSE F10 TO CHOOSE"
            : "BASE SIEGE DEBUG REQUIRES AN IDLE ESTABLISHED BASE";
        break;
    case DeveloperPanelActionKind::ResetWeaponTuning:
        uiMessage_ = gameSession_.resetDeveloperWeaponTuning()
            ? "RUNTIME WEAPON TUNING RESET"
            : "WEAPON ALREADY USES CONTENT DEFAULTS";
        break;
    case DeveloperPanelActionKind::SelectWeaponParameter:
        developerWeaponParameterIndex_ = action->parameterIndex;
        break;
    case DeveloperPanelActionKind::DecreaseWeaponParameter:
    case DeveloperPanelActionKind::IncreaseWeaponParameter:
        developerWeaponParameterIndex_ = action->parameterIndex;
        if (gameSession_.adjustDeveloperWeaponTuning(
                static_cast<DeveloperWeaponParameter>(
                    action->parameterIndex),
                action->kind ==
                        DeveloperPanelActionKind::IncreaseWeaponParameter
                    ? 1
                    : -1,
                false))
        {
            uiMessage_ = "RUNTIME WEAPON TUNING UPDATED";
        }
        break;
    }
}

void App::renderDebugText()
{
    if(inventoryOverlayState_.isOpen() || tacticalMapOpen_ || medicalWheelOpen_ ||
       throwableWheelOpen_ || magazineWheelOpen_ || developerWeaponPanelOpen_ || developerRangePanelOpen_ || pauseMenu_.isOpen())return;
    const auto &world=gameSession_.world();
    const auto &profile=gameSession_.profile();
    const auto &player=world.player();
    const auto &raid=world.raidSession();
    const bool zh=uiTextRenderer_.language()==UiLanguage::SimplifiedChinese;
    const auto tr=[zh](const char *cn,const char *en){return zh?cn:en;};
    UiRaidHudProjection p;
    p.health=fmt::format("HP {} / {}",player.health(),player.maxHealth());
    p.healthFraction=player.maxHealth()>0?static_cast<float>(player.health())/player.maxHealth():0;
    p.danger=p.healthFraction<0.3F || raid.phase()==RaidPhase::HighRisk;
    p.armor=tr("护甲 —","ARMOR —");
    if(const auto id=equippedAsset(profile,EquipmentSlotKind::BodyArmor))
        if(const auto *a=profile.assets.find(*id))p.armor=fmt::format("{} {:.0f}/{:.0f}",tr("护甲","ARMOR"),a->currentDurability/100.0F,a->currentMaximumDurability/100.0F);
    const auto clock=gameSession_.worldClockProjection();
    p.clock=zh?fmt::format("第 {} 天  {:02}:{:02}",clock.day,clock.hour,clock.minute):fmt::format("DAY {}  {:02}:{:02}",clock.day,clock.hour,clock.minute);
    if(world.emergencyExtractionPoint())
        p.phase=raid.phase()==RaidPhase::Regular?fmt::format("{} {:.0f}s",tr("常规阶段 · 普通撤离开放","REGULAR · NORMAL EXIT OPEN"),raid.raidTimeRemaining()):tr("高风险 · 信号撤离开放","HIGH RISK · SIGNAL EXIT OPEN");
    else p.phase=world.isAlphaRaidWorld()?tr("自由探索 · 无硬性时限","EXPLORE · NO HARD TIME LIMIT"):fmt::format("{} {:.0f}s",tr("剩余","REMAINING"),raid.raidTimeRemaining());
    if(world.emergencyExtractionPoint() && raid.phase()==RaidPhase::Regular && raid.raidTimeRemaining()<=30.0F){p.phase+=tr(" · 即将进入高危"," · HIGH RISK SOON");p.danger=true;}
    if(const auto crisis=gameSession_.raidHighRiskCrisisProjection();crisis){
        p.crisis=(crisis->detailsKnown || developerCrisisRevealEnabled_)?fmt::format("{} · {}",crisis->displayName,crisis->warning):tr("危机未知 · 购买敌情可提前了解","UNKNOWN CRISIS · ENEMY INTELLIGENCE REVEALS IT");
        if(crisis->active)p.crisis=std::string(tr("危机已激活 · ","CRISIS ACTIVE · "))+p.crisis;
    }
    if (const auto blockade = world.roadBlockade();
        blockade && blockade->phase == RaidRoadBlockadePhase::Warning)
        p.crisis = fmt::format("{} · {}s",
            blockade->awaitingClear ? tr("道路有占用 · 暂缓封闭", "ROAD OCCUPIED · CLOSURE DELAYED")
                                    : tr("道路即将封闭", "ROAD CLOSING"),
            static_cast<int>(std::ceil(blockade->phaseSecondsRemaining)));
    const bool highOptic = visibleWeaponOptic() == WeaponOpticMode::High;
    if(raid.extractionRoute()==RaidExtractionRoute::EmergencySignal)p.signal=tr("信号已发送 · 附近敌人已警觉","SIGNAL SENT · NEARBY ENEMIES ALERTED");
    else if(world.signalInterruptedVisible())p.signal=!highOptic && gameSession_.canCallSignalExtraction()?tr("信号中断 · 返回后按 F 重试","SIGNAL INTERRUPTED · RETURN AND PRESS F"):tr("信号中断","SIGNAL INTERRUPTED");
    else if(!highOptic && gameSession_.canCallSignalExtraction())p.signal=tr("F 呼叫撤离 · 会吸引附近敌人","F CALL EXTRACTION · ATTRACTS NEARBY ENEMIES");
    if(profile.pendingRaid){
        if(profile.pendingRaid->credentialExtraction &&
           profile.pendingRaid->credentialExtraction->investigationCompleted &&
           !profile.pendingRaid->credentialExtraction->unlockedAtDeploy)
            p.objective=tr("通行资料已取得 · 成功撤离后登记","TRANSIT DOCUMENTS SECURED | EXTRACT TO REGISTER");
        if(profile.pendingRaid->outpostRestoration)p.objective=gameSession_.outpostRestorationObjectiveSecured()?tr("据点清理完成 · 撤离后恢复路线","OUTPOST SECURED · EXTRACT TO RESTORE ROUTES"):fmt::format("{} {}",tr("清理据点 · 初始敌人剩余","CLEAR OUTPOST · INITIAL HOSTILES"),world.aliveInitialEnemyCount());
        else if(profile.pendingRaid->baseSiteClearance)p.objective=gameSession_.baseSiteClearanceObjectiveSecured()?tr("建家地点已清理 · 撤离解锁","BASE SITE SECURED · EXTRACT TO UNLOCK"):fmt::format("{} {}",tr("清理建家地点 · 初始敌人剩余","CLEAR BASE SITE · INITIAL HOSTILES"),world.aliveInitialEnemyCount());
        else if(profile.pendingRaid->basePerimeterSweep)p.objective=gameSession_.basePerimeterSweepObjectiveSecured()?tr("周边清剿完成 · 撤离降低威胁","PERIMETER SECURED · EXTRACT TO REDUCE THREAT"):fmt::format("{} {}",tr("周边清剿 · 初始敌人剩余","PERIMETER SWEEP · INITIAL HOSTILES"),world.aliveInitialEnemyCount());
    }
    // Compatibility worlds without the published observation scope retain
    // their original public total. Scoped maps never receive this counter.
    if (!world.lightConeObservationEnabled() && world.inOutdoorRaidSpace())
        p.objective=fmt::format("{} {}",tr("敌人剩余","HOSTILES"),world.aliveEnemyCount());
    p.weapon=tr("未装备枪械","NO FIREARM");p.ammunition=tr("F 交互 · Tab 配装","F INTERACT · TAB INVENTORY");
    if(world.isAlphaRaidWorld()){
        if(const auto id=gameSession_.activeAlphaWeapon())if(const auto *a=profile.assets.find(*id)){
            p.weapon=compactUiItemName(publishedContentRegistry().item(a->definitionId),uiTextRenderer_.language());
            if(const auto mode=gameSession_.weaponFireMode(*id))p.weapon+=" · "+std::string(uiWeaponFireModeName(*mode,uiTextRenderer_.language()));
            const auto magazine=installedMagazine(profile,*id);
            p.ammunition=fmt::format("{} {} + {}   ·   R {}",tr("弹药","AMMO"),magazine?magazineRoundCount(profile,*magazine):0U,a->chamberedRound?1:0,tr("换弹","RELOAD"));
            if(a->weaponMalfunction!=WeaponMalfunctionType::None)p.condition=tr("卡弹 · 移动鼠标排障","MALFUNCTION · SWEEP MOUSE TO CLEAR");
            else if(!a->currentDurability)p.condition=tr("枪械损坏 · 需要维修","WEAPON BROKEN · REPAIR REQUIRED");
            else if(!a->chamberedRound && magazine && magazineRoundCount(profile,*magazine)>0)
                p.condition=tr("空膛 · R上膛","EMPTY CHAMBER · R TO CHAMBER");
        }
        for(std::size_t i=0;i<kWeaponEquipmentSlots.size();++i){
            const auto slot=kWeaponEquipmentSlots[i];std::string name=tr("空","EMPTY");
            if(gameSession_.activeAlphaWeaponSlot()==slot)p.activeSlot=i;
            if(const auto id=equippedAsset(profile,slot))if(const auto *a=profile.assets.find(*id))name=compactUiItemName(publishedContentRegistry().item(a->definitionId),uiTextRenderer_.language());
            p.slots[i]=fmt::format("{} {}",i+1,name);
        }
        p.medical = projectUiRaidMedicalStatus(profile.medicalStatus, uiTextRenderer_.language());
        if(player.isControlled())p.medical+=fmt::format(" {} {:.1f}s",tr("受控","CONTROLLED"),player.controlRemaining());
        if(player.isImpactSlowed())p.medical+=fmt::format(" {} {:.1f}s",tr("踉跄","STAGGER"),player.impactSlowRemaining());
        if(const auto &action=gameSession_.raidActionState().active();action){
            const auto name=uiPlayerActionLabel(*action);
            p.actionActive=true;p.actionFraction=gameSession_.raidActionState().progress();p.action=fmt::format("{} {:.0f}%",name,p.actionFraction*100);
        }
    }
    if(world.credentialInvestigationProgress()>0.0F && world.credentialInvestigationInRange()){
        p.actionActive=true;p.actionFraction=world.credentialInvestigationProgress();
        p.action=fmt::format("{} {:.0f}%",tr("调查通行资料","INVESTIGATING TRANSIT DOCUMENTS"),p.actionFraction*100);
    }
    if (const auto freight = gameSession_.raidFreightUnlock(); freight && !highOptic)
    {
        if (freight->progress > 0.0F)
        {
            p.actionActive = true;
            p.actionFraction = freight->progress;
            p.action = fmt::format("{} {:.0f}%", tr("开锁中", "UNLOCKING FREIGHT CRATE"),
                                  p.actionFraction * 100.0F);
        }
        else if (p.action.empty())
            p.action = freight->hasKey ? "HOLD F TO UNLOCK SEALED CRATE"
                                       : "SEALED CRATE | CARRY THE KEY";
    }
    if (p.action.empty() && !highOptic)
    {
        if (const auto breach = gameSession_.raidFreightBreach())
        {
            p.actionFraction = breach->progress;
            p.actionActive = breach->progress > 0.0F;
            p.action = p.actionActive
                ? fmt::format("{} {:.0f}%", tr("破拆中", "BREACHING"), breach->progress * 100.0F)
                : breach->hasTool ? "HOLD F TO BREACH SERVICE DOOR" : "FREIGHT BREACH REQUIRES WEDGES";
        }
        else if (const auto road = gameSession_.raidRoadBlockadeBreach())
        {
            p.actionFraction = road->progress;
            p.actionActive = road->progress > 0.0F;
            p.action = p.actionActive
                ? fmt::format("{} {:.0f}%", tr("破拆路障", "BREACHING ROADBLOCK"), road->progress * 100.0F)
                : road->hasTool ? tr("长按 F 破拆路障", "HOLD F TO BREACH ROADBLOCK")
                                : tr("道路封闭 · 缺破拆楔组", "ROAD CLOSED · WEDGES REQUIRED");
        }
    }
    if (raid.state() == RaidSessionState::Extracting || raid.state() == RaidSessionState::Extracted)
    {
        p.actionActive = true;
        p.actionFraction = raid.extractionProgress();
        const char *label = raid.extractionRoute() == RaidExtractionRoute::Fuel
            ? tr("燃油撤离中", "FUEL EXTRACTION") : tr("撤离中", "EXTRACTING");
        p.action = fmt::format("{} {:.0f}%", label, p.actionFraction * 100.0F);
    }
    else if (p.action.empty() && !highOptic && gameSession_.raidFuelExtractionEnabled() &&
             world.inOutdoorRaidSpace())
    {
        const Vec2 center{player.position().x + player.size() * 0.5F,
                          player.position().y + player.size() * 0.5F};
        if (const auto &exit = world.conditionalExtractionPoint(); exit && exit->contains(center))
        {
            const bool open = raid.conditionalExtractionOpen();
            p.action = raidFuelExitStatusText(open, open && gameSession_.conditionalExtractionEligible());
        }
    }
    // Ashworks can use the legacy objective row for its public enemy count.
    // Keep that row and existing extraction notices, using the free line.
    auto &rendezvousSummary = p.objective.empty() ? p.objective : p.signal;
    if (world.nightRendezvousUnavailable() && rendezvousSummary.empty())
        rendezvousSummary = "NIGHT RENDEZVOUS UNAVAILABLE THIS RAID";
    if (const auto rendezvous = world.nightRendezvousView();
        rendezvous && rendezvous->inRange && rendezvous->discovered)
    {
        const auto language = uiTextRenderer_.language();
        const auto translate = [language](std::string_view key) { return localizeUiText(language, key); };
        if (const auto plan = gameSession_.nightRendezvousAdmissionPlan(); plan && rendezvousSummary.empty())
        {
            rendezvousSummary = translate(rendezvous->secured ? "NIGHT RENDEZVOUS | TRANSFER COMPLETE" : "NIGHT RENDEZVOUS");
            if (!plan->canCommit)
                rendezvousSummary += "\n" + translate(plan->message);
            else
                rendezvousSummary += fmt::format("\n{} {}/{} · {} {}/{}",
                    translate("BEDS"), plan->residentsAfter, plan->bedCapacity,
                    translate("RATIONS"), plan->dailyRationsAfter, tr("天","day"));
        }
        if (p.action.empty() && !rendezvous->secured)
        {
            if (rendezvous->ready && !highOptic)
                p.action = translate("F: RETRY SAFE TRANSFER");
            else if (rendezvous->inProgress)
            {
                const auto label = rendezvous->enemyInRange ? "COVER PAUSED | ENEMIES NEARBY" :
                    rendezvous->interactionBlocked ? "COVER PAUSED" : "COVER THE RENDEZVOUS";
                p.actionActive = true;
                p.actionFraction = rendezvous->progress;
                p.action = fmt::format("{} · {:.1f}s", translate(label), rendezvous->remainingSeconds);
            }
            else if (!highOptic && rendezvous->visible && !rendezvous->interactionBlocked)
                p.action = translate(rendezvous->signalSent ? "F: RESUME COVER" : "F: SIGNAL FOR RENDEZVOUS");
        }
    }
    const auto light = gameSession_.activeWeaponLight();
    const auto vision = gameSession_.activeNightVision();
    const bool tapVision = vision.binding.deviceAssetId && (!light.binding.deviceAssetId ||
        gameSession_.selectedTacticalDevice() == TacticalDeviceKind::NightVision);
    if (light.binding.deviceAssetId) {
        const auto percent = light.capacityMs
            ? static_cast<std::uint64_t>(light.remainingMs) * 100 / light.capacityMs : 0;
        p.light = fmt::format("{} · {}%{}", lightStateLabel(light), percent, tapVision ? "" : " · U");
    } else if (gameSession_.persistenceMessage() == "ONLY WEAPON LIGHT | TAP U" ||
               gameSession_.persistenceMessage() == "NO ACTIVE WEAPON LIGHT") {
        p.light = gameSession_.persistenceMessage();
    }
    if (vision.binding.deviceAssetId) {
        const auto percent = vision.capacityCharges
            ? static_cast<std::uint64_t>(vision.remainingCharges) * 100 / vision.capacityCharges : 0;
        p.nightVision = fmt::format("{} · {}%{}", uiNightVisionStateLabel(vision), percent, tapVision ? " · U" : "");
    }
    p.feedback=raidHudFeedback();
    renderUiRaidHud(renderer_,uiTextRenderer_,p);
    const RaidSession &raidSession=raid;
    if (raidSession.isTerminal() &&
        !gameSession_.world().isAlphaRaidWorld())
    {
        const std::string outcomeText =
            fmt::format(
                "RAID {} RESULT: {}",
                gameSession_.raidNumber(),
                raidSessionStateName(
                    raidSession.state()));

        const RaidSettlementSummary settlementSummary =
            gameSession_.settlement().summary();
        std::string settlementText;

        switch (gameSession_.settlement().state())
        {
        case RaidSettlementState::Blocked:
            settlementText =
                "STASH BLOCKED - INVENTORY PRESERVED";
            break;
        case RaidSettlementState::Extracted:
            settlementText = fmt::format(
                "STORED {} STACKS / {} UNITS",
                settlementSummary.stackCount,
                settlementSummary.unitCount);
            break;
        case RaidSettlementState::PlayerDead:
        case RaidSettlementState::RaidEnded:
            settlementText = fmt::format(
                "LOST {} STACKS / {} UNITS",
                settlementSummary.stackCount,
                settlementSummary.unitCount);
            break;
        case RaidSettlementState::Pending:
            settlementText = "SETTLEMENT PENDING";
            break;
        }

        uiTextRenderer_.render(
            renderer_,
            kStashPanelX + 130.0F,
            kStashPanelY + 42.0F,
            outcomeText.c_str());
        uiTextRenderer_.render(
            renderer_,
            kStashPanelX + 76.0F,
            kStashPanelY + 62.0F,
            settlementText.c_str());

        const std::string nextRaidText =
            gameFlow_.state() ==
                    GameFlowState::RaidResult
                ? "ENTER / CLICK: RETURN TO BASE"
                : "Resolve Stash capacity before returning";

        uiTextRenderer_.render(
            renderer_,
            kStashPanelX + 92.0F,
            kStashPanelY + 82.0F,
            nextRaidText.c_str());
    }

}

void App::renderDeveloperWeaponPanel()
{
    if (!developerWeaponPanelOpen_)
    {
        return;
    }

    const std::optional<DeveloperWeaponTuningSnapshot> tuning =
        gameSession_.developerWeaponTuning();
    const auto sdlRect = [](DeveloperPanelRect rect) noexcept
    {
        return SDL_FRect{rect.x, rect.y, rect.width, rect.height};
    };
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    const SDL_FRect shade{0.0F, 0.0F, 1280.0F, 720.0F};
    SDL_SetRenderDrawColor(renderer_, 4, 7, 8, 175);
    SDL_RenderFillRect(renderer_, &shade);
    const SDL_FRect panel = sdlRect(developerPanelBounds());
    uiFinalPanel(renderer_,panel);

    SDL_SetRenderDrawColor(renderer_, 220, 235, 226, 255);
    uiFinalTextAt(
        renderer_,uiTextRenderer_, panel.x + 22.0F, panel.y + 18.0F,
        "DEVELOPER RUNTIME PANEL",1032,18);
    int buttonId=22000;
    const auto renderButton = [&](DeveloperPanelRect definition,bool active,const char *label) {
        const char *visible=std::string_view(label)=="RESET WEAPON PARAMETERS"
            ? (uiTextRenderer_.language()==UiLanguage::SimplifiedChinese?"重置枪械":"RESET WEAPON") : label;
        renderFoundationButton(buttonId++,sdlRect(definition),visible,true,false,active,label,12);
    };
    renderButton(
        developerFogButton(),
        developerMapFogEnabled_,
        developerMapFogEnabled_ ? "MAP FOG: ON" : "MAP FOG: OFF");
    renderButton(
        developerInfiniteAmmoButton(),
        developerInfiniteAmmoEnabled_,
        developerInfiniteAmmoEnabled_
            ? "INFINITE AMMO: ON"
            : "INFINITE AMMO: OFF");
    const std::optional<RaidHighRiskCrisisProjection> crisis =
        gameSession_.raidHighRiskCrisisProjection();
    renderButton(
        developerCrisisRevealButton(),
        developerCrisisRevealEnabled_,
        developerCrisisRevealEnabled_
            ? "CRISIS HUD: REVEALED"
            : "CRISIS HUD: NORMAL");
    renderButton(
        developerTriggerHighRiskButton(),
        crisis.has_value() && crisis->active,
        crisis.has_value() && crisis->active
            ? "HIGH RISK: ACTIVE"
            : "ACTIVATE HIGH RISK NOW");
    renderButton(
        developerResetWeaponButton(), false, "RESET WEAPON PARAMETERS");
    renderButton(
        developerPublishedCatalogButton(),
        gameSession_.developerWarehouseCatalogGranted(),
        gameSession_.developerWarehouseCatalogGranted()
            ? "PUBLISHED CATALOG: GRANTED"
            : "GRANT PUBLISHED CATALOG");
    if (gameFlow_.state() == GameFlowState::Base)
        renderButton(developerBaseSiegeButton(), gameSession_.baseDefenseActive(),
            "CREATE BASE SIEGE WARNING");
    renderButton({670, 108, 280, 34}, gameSession_.developerRangeActive(),
        gameSession_.developerRangeActive() ? "LEAVE TEST RANGE" : "ENTER COMBAT TEST RANGE");
    const std::string crisisIdentityLine = crisis.has_value()
        ? fmt::format(
              "CRISIS DEBUG: {} | DISTRICT {} | RESOURCE POINT {}",
              crisis->displayName,
              crisis->districtInstanceId,
              crisis->resourcePointInstanceId)
        : "NO FROZEN CRISIS ON THIS MAP";
    const std::string crisisPressureLine = crisis.has_value()
        ? fmt::format(
              "PRESSURE DEBUG: NEXT {:.1f}s | INTERVAL {:.0f}s | WAVE {} | CAP {} | SOURCES {}",
              crisis->nextWaveSeconds,
              crisis->waveIntervalSeconds,
              crisis->waveSize,
              crisis->activeEnemyCap,
              crisis->pressureSpawnCount)
        : "PRESSURE DEBUG: UNAVAILABLE";
    if (!tuning.has_value())
    {
        uiFinalTextAt(
            renderer_,uiTextRenderer_, panel.x + 22.0F, panel.y + 138.0F,
            "NO ACTIVE WEAPON");
        uiFinalTextAt(
            renderer_,uiTextRenderer_, panel.x + 22.0F, 684.0F,
            "CLICK OPTIONS | F10 / ESC CLOSE",1032,12);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        return;
    }

    const std::string weaponLine = fmt::format(
        "{} | ASSET {} | {}",
        tuning->weaponDefinitionId.value(),
        tuning->weaponAssetId,
        tuning->overridden ? "OVERRIDDEN" : "CONTENT DEFAULT");
    uiFinalTextAt(
        renderer_,uiTextRenderer_, panel.x + 22.0F, panel.y + 138.0F,
        weaponLine.c_str(),1032,12);

    constexpr std::array<const char *,
        static_cast<std::size_t>(DeveloperWeaponParameter::Count)> labels{
        "Recoil control", "Stability", "Handling speed", "Ergonomics",
        "Accuracy", "Shot interval", "Base damage", "Effective range",
        "Maximum range", "Logical ballistic speed",
        "High-scope maximum speed", "High-scope control accel",
        "Spread per shot", "Recoil lateral ratio", "Recoil bend duration",
        "Moving spread fraction", "Sprinting spread fraction",
        "Reticle motion spread rate",
        "Near-distance spread scale", "Effective-range distance bloom",
        "Right-click aim accuracy", "Right-click aim stability",
        "Weak tracer length", "Weak tracer opacity",
        "Weak tracer lifetime"};

    const WeaponUseDefinition &weapon = tuning->weaponUse;
    const WeaponHandlingParameters &handling = tuning->handling;
    for (std::size_t index{}; index < labels.size(); ++index)
    {
        const DeveloperWeaponParameter parameter =
            static_cast<DeveloperWeaponParameter>(index);
        std::string value;
        switch (parameter)
        {
        case DeveloperWeaponParameter::RecoilControl:
            value = fmt::format(
                "{}  (recoil speed {:.1f})",
                weapon.recoilControl,
                handling.recoilInitialSpeed);
            break;
        case DeveloperWeaponParameter::Stability:
            value = fmt::format(
                "{}  (max spread {:.2f} deg)",
                weapon.stability,
                handling.maximumSpreadDegrees);
            break;
        case DeveloperWeaponParameter::HandlingSpeed:
            value = fmt::format(
                "{}  (recovery {:.2f} deg/s)",
                weapon.handlingSpeed,
                handling.spreadRecoveryDegreesPerSecond);
            break;
        case DeveloperWeaponParameter::Ergonomics:
            value = fmt::format(
                "{}  (control accel {:.0f})",
                weapon.ergonomics,
                handling.reticleControlAcceleration);
            break;
        case DeveloperWeaponParameter::Accuracy:
            value = fmt::format(
                "{}  (min spread {:.2f} deg)",
                weapon.accuracy,
                handling.minimumSpreadDegrees);
            break;
        case DeveloperWeaponParameter::ShotInterval:
            value = fmt::format("{:.3f} s", weapon.shotIntervalSeconds);
            break;
        case DeveloperWeaponParameter::BaseDamage:
            value = fmt::format("{}", weapon.baseDamage);
            break;
        case DeveloperWeaponParameter::EffectiveRange:
            value = fmt::format("{:.0f} px", weapon.effectiveRange);
            break;
        case DeveloperWeaponParameter::MaximumRange:
            value = fmt::format("{:.0f} px", weapon.maximumRange);
            break;
        case DeveloperWeaponParameter::LogicalBallisticSpeed:
            value = fmt::format(
                "{:.0f} px/s", weapon.logicalBallisticSpeed);
            break;
        case DeveloperWeaponParameter::MaximumReticleSpeed:
            value = fmt::format("{:.0f} px/s", handling.maximumReticleSpeed);
            break;
        case DeveloperWeaponParameter::ReticleControlAcceleration:
            value = fmt::format(
                "{:.0f} px/s2", handling.reticleControlAcceleration);
            break;
        case DeveloperWeaponParameter::SpreadPerShot:
            value = fmt::format("{:.2f} deg", handling.spreadPerShotDegrees);
            break;
        case DeveloperWeaponParameter::RecoilLateralRatio:
            value = fmt::format("{:.2f}", handling.recoilLateralRatio);
            break;
        case DeveloperWeaponParameter::RecoilBendDuration:
            value = fmt::format(
                "{:.3f} s", handling.recoilBendDurationSeconds);
            break;
        case DeveloperWeaponParameter::MovingSpreadFraction:
            value = fmt::format("{:.2f}", handling.movingSpreadFraction);
            break;
        case DeveloperWeaponParameter::SprintingSpreadFraction:
            value = fmt::format("{:.2f}", handling.sprintingSpreadFraction);
            break;
        case DeveloperWeaponParameter::ReticleMotionSpreadRate:
            value = fmt::format(
                "{:.2f} deg/s",
                handling.reticleMotionSpreadDegreesPerSecond);
            break;
        case DeveloperWeaponParameter::NearDistanceSpreadScale:
            value = fmt::format(
                "{:.2f}", handling.nearDistanceSpreadScale);
            break;
        case DeveloperWeaponParameter::DistanceBloomAtEffectiveRange:
            value = fmt::format(
                "{:.2f}", handling.distanceBloomAtEffectiveRange);
            break;
        case DeveloperWeaponParameter::AdsAccuracyMultiplier:
            value = fmt::format(
                "{:.2f}", handling.aimDownSightsAccuracyMultiplier);
            break;
        case DeveloperWeaponParameter::AdsStabilityMultiplier:
            value = fmt::format(
                "{:.2f}", handling.aimDownSightsStabilityMultiplier);
            break;
        case DeveloperWeaponParameter::WeakTracerLength:
            value = fmt::format("{:.0f} px", handling.weakTracerLength);
            break;
        case DeveloperWeaponParameter::WeakTracerOpacity:
            value = fmt::format("{:.2f}", handling.weakTracerOpacity);
            break;
        case DeveloperWeaponParameter::WeakTracerLifetime:
            value = fmt::format(
                "{:.3f} s", handling.weakTracerLifetimeSeconds);
            break;
        case DeveloperWeaponParameter::Count:
            break;
        }

        const DeveloperPanelRect rowDefinition =
            developerParameterRow(index);
        const float rowY = rowDefinition.y + 4.0F;
        if (index == developerWeaponParameterIndex_)
        {
            const SDL_FRect selected = sdlRect(rowDefinition);
            SDL_SetRenderDrawColor(renderer_, 42, 94, 91, 235);
            SDL_RenderFillRect(renderer_, &selected);
            SDL_SetRenderDrawColor(renderer_, 136, 226, 207, 255);
            SDL_RenderRect(renderer_, &selected);
        }
        SDL_SetRenderDrawColor(renderer_, 220, 235, 226, 255);
        uiFinalText(renderer_,uiTextRenderer_,{rowDefinition.x+8,rowDefinition.y,530,19},labels[index],12,1);
        uiFinalText(renderer_,uiTextRenderer_,{660,rowDefinition.y,375,19},value,12,1);

        const SDL_FRect decrease = sdlRect(
            developerParameterDecreaseButton(index));
        const SDL_FRect increase = sdlRect(
            developerParameterIncreaseButton(index));
        renderFoundationButton(22100+static_cast<int>(index)*2,decrease,"-",true,false,false,{},12);
        renderFoundationButton(22101+static_cast<int>(index)*2,increase,"+",true,false,false,{},12);

    }

    uiFinalText(renderer_,uiTextRenderer_,{124,630,1032,16},crisisIdentityLine,11,1);
    uiFinalText(renderer_,uiTextRenderer_,{124,647,1032,16},crisisPressureLine,11,1);
    const std::string derived = fmt::format(
        "RECOIL DECEL {:.0f} | RMB AIM {:.2f}s | MOVE {:.2f}x",
        handling.recoilDeceleration,
        handling.aimDownSightsDurationSeconds,
        handling.aimDownSightsMovementMultiplier);
    uiFinalTextAt(
        renderer_,uiTextRenderer_, panel.x + 22.0F, 664.0F,
        derived.c_str(),1032,11);
    uiFinalTextAt(
        renderer_,uiTextRenderer_, panel.x + 22.0F, 684.0F,
        "CLICK ROW OR - / + | F10 / ESC CLOSE",1032,11);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
}

void App::renderDeveloperPerformanceOverlay()
{
    if(!developerPerformanceOverlayOpen_)return;
    const SDL_FRect panel{656,12,608,408};uiFinalPanel(renderer_,panel);
    uiFinalText(renderer_,uiTextRenderer_,{670,20,580,26},"RAID PERFORMANCE | F9 CLOSE",16,1);
    if(performanceOverlayLines_.front().empty())uiFinalText(renderer_,uiTextRenderer_,{670,50,580,26},"NO FRAME SAMPLES",13,1);
    else for(std::size_t i=0;i<performanceOverlayLines_.size();++i)
        uiFinalText(renderer_,uiTextRenderer_,{670,50+31.0F*static_cast<float>(i),580,31},performanceOverlayLines_[i],11,2);
    uiFinalText(renderer_,uiTextRenderer_,{670,308,580,20},fmt::format("Flow: {} | Session: {} | Raid {}",gameFlowStateName(gameFlow_.state()),gameSessionStateName(gameSession_.state()),gameSession_.raidNumber()),11,1);
    uiFinalText(renderer_,uiTextRenderer_,{670,330,580,20},fmt::format("Settlement: {} | Score: {}",raidSettlementStateName(gameSession_.settlement().state()),gameSession_.world().score()),11,1);
    const auto camera=raidWorldCameraOffset();
    const auto &actors=gameSession_.world().enemies();
    const auto actor=std::find_if(actors.begin(),actors.end(),[&](const Enemy &e){const auto b=e.bounds();return !e.isDead() && b.position.x<camera.x+kWindowWidth && b.position.y<camera.y+kWindowHeight && b.position.x+b.size.x>camera.x && b.position.y+b.size.y>camera.y && (!gameSession_.world().isAlphaRaidWorld() || gameSession_.world().raidEnemyObservable(e.combatTargetId()));});
    const std::string ai=actor==actors.end()?"Enemy AI: none":fmt::format("Visible target AI | {} | {} | Move {} {:.0f}",enemyAwarenessStateName(actor->awarenessState()),enemyTacticalRoleName(actor->tacticalRole()),enemyMovementStateName(actor->movementState()),actor->movementSpeed());
    uiFinalText(renderer_,uiTextRenderer_,{670,352,580,40},ai,11,2);
}

void App::refreshDeveloperPerformanceOverlay()
{
    const FramePerformanceSummary performance = framePerformance_.summary();
    if (performance.sampleCount == 0U)
    {
        performanceOverlayLines_ = {};
        return;
    }
    const RaidSimulationWorkload workload =
        gameFlow_.state() == GameFlowState::Raid
        ? gameSession_.world().simulationWorkloadLastUpdate()
        : RaidSimulationWorkload{};
    const float averageFps = performance.average.totalMilliseconds > 0.0F
        ? 1000.0F / performance.average.totalMilliseconds
        : 0.0F;
    const auto timings = [](const FramePhaseDurations &sample)
    {
        return fmt::format(
            "{:.2f}/{:.2f}/{:.2f}/{:.2f}/{:.2f}",
            sample.eventMilliseconds,
            sample.updateMilliseconds,
            sample.renderMilliseconds,
            sample.pacingMilliseconds,
            sample.totalMilliseconds);
    };
    const std::string header = fmt::format(
        "FRAME EVENT/UPDATE/PRESENT/PACING/TOTAL MS | {:.0f} FPS | {} SAMPLES",
        averageFps,
        performance.sampleCount);
    const std::string pacing = fmt::format(
        "PACING {} | TARGET {:.1f} HZ",
        framePacingConfiguration_.mode == FramePacingMode::VSync
            ? "VSYNC + DEADLINE"
            : "SOFTWARE DEADLINE",
        framePacingConfiguration_.targetRefreshHz);
    const std::string average =
        "AVG  " + timings(performance.average);
    const std::string percentile =
        "P95  " + timings(performance.percentile95);
    const std::string maximum =
        "MAX  " + timings(performance.maximum);
    const std::string simulation = fmt::format(
        "SIM ENEMIES {} | BLOCKERS {} | SUBSTEPS {}",
        workload.activeEnemies,
        workload.activeBlockers,
        workload.enemySubsteps);
    const std::string navigation = fmt::format(
        "NAV QUERY {} | DEFERRED {} | NEIGHBOR {}",
        workload.navigationQueries,
        workload.navigationRefreshesDeferred,
        workload.neighborCandidatesExamined);
    const std::string collision = fmt::format(
        "LOS TESTS {} | MOVE TESTS {}",
        workload.lineOfSightBlockersExamined,
        workload.movementBlockersExamined);
    performanceOverlayLines_ = {
        header, average, percentile, maximum,
        pacing, simulation, navigation, collision};
}

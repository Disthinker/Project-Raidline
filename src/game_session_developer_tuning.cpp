#include "game_session.h"

#include <algorithm>

std::optional<DeveloperWeaponTuningSnapshot>
GameSession::developerWeaponTuning() const
{
    if (!alphaRaidActive_ &&
        (profile_.pendingRaid.has_value() ||
         state_ != GameSessionState::BetweenRaids))
    {
        return std::nullopt;
    }
    const std::optional<AssetInstanceId> weapon = activeAlphaWeapon();
    if (!weapon.has_value())
    {
        return std::nullopt;
    }
    const AssetRecord *asset = profile_.assets.find(*weapon);
    if (asset == nullptr)
    {
        return std::nullopt;
    }

    try
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset->definitionId);
        if (!definition.weaponUse.has_value())
        {
            return std::nullopt;
        }
        if (const auto index = developerWeaponOverrideIndex(*weapon))
        {
            const DeveloperWeaponOverride &entry =
                developerWeaponOverrides_[*index];
            return DeveloperWeaponTuningSnapshot{
                *weapon,
                asset->definitionId,
                entry.weaponUse,
                effectiveDeveloperHandling(entry),
                true};
        }
        return DeveloperWeaponTuningSnapshot{
            *weapon,
            asset->definitionId,
            effectiveWeaponUse(profile_, publishedContentRegistry(), asset->instanceId),
            deriveWeaponHandling(effectiveWeaponUse(profile_, publishedContentRegistry(), asset->instanceId)),
            false};
    }
    catch (...)
    {
        return std::nullopt;
    }
}

bool GameSession::adjustDeveloperWeaponTuning(
    DeveloperWeaponParameter parameter,
    int direction,
    bool coarseStep)
{
    if(profileUiCommitPending())return false;
    const bool activeRaid = alphaRaidActive_ && world_ != nullptr &&
        world_->raidSession().isActive();
    const bool activeBase = !alphaRaidActive_ &&
        !profile_.pendingRaid.has_value() &&
        state_ == GameSessionState::BetweenRaids;
    if ((!activeRaid && !activeBase) ||
        (direction != -1 && direction != 1) ||
        parameter == DeveloperWeaponParameter::Count)
    {
        return false;
    }
    const std::optional<AssetInstanceId> weapon = activeAlphaWeapon();
    if (!weapon.has_value())
    {
        return false;
    }
    const AssetRecord *asset = profile_.assets.find(*weapon);
    if (asset == nullptr)
    {
        return false;
    }

    const ItemDefinition *definition{};
    try
    {
        definition = &publishedContentRegistry().item(asset->definitionId);
    }
    catch (...)
    {
        return false;
    }
    if (!definition->weaponUse.has_value())
    {
        return false;
    }

    std::optional<std::size_t> index =
        developerWeaponOverrideIndex(*weapon);
    const bool createdOverride = !index.has_value();
    if (!index.has_value())
    {
        developerWeaponOverrides_.push_back(DeveloperWeaponOverride{
            *weapon,
            effectiveWeaponUse(profile_, publishedContentRegistry(), asset->instanceId),
            {}});
        index = developerWeaponOverrides_.size() - 1U;
    }
    DeveloperWeaponOverride &entry = developerWeaponOverrides_[*index];
    const DeveloperWeaponOverride previousEntry = entry;
    const WeaponHandlingParameters previousHandling =
        effectiveDeveloperHandling(entry);

    const auto adjustFloat = [direction](
                                 float value,
                                 float fineStep,
                                 float coarse,
                                 float minimum,
                                 float maximum,
                                 bool useCoarse)
    {
        return std::clamp(
            value + static_cast<float>(direction) *
                        (useCoarse ? coarse : fineStep),
            minimum,
            maximum);
    };
    const auto adjustAttribute = [direction, coarseStep](std::uint32_t value)
    {
        const int step = coarseStep ? 5 : 1;
        return static_cast<std::uint32_t>(std::clamp(
            static_cast<int>(value) + direction * step,
            0,
            100));
    };

    switch (parameter)
    {
    case DeveloperWeaponParameter::RecoilControl:
        entry.weaponUse.recoilControl =
            adjustAttribute(entry.weaponUse.recoilControl);
        break;
    case DeveloperWeaponParameter::Stability:
        entry.weaponUse.stability =
            adjustAttribute(entry.weaponUse.stability);
        break;
    case DeveloperWeaponParameter::HandlingSpeed:
        entry.weaponUse.handlingSpeed =
            adjustAttribute(entry.weaponUse.handlingSpeed);
        break;
    case DeveloperWeaponParameter::Ergonomics:
        entry.weaponUse.ergonomics =
            adjustAttribute(entry.weaponUse.ergonomics);
        break;
    case DeveloperWeaponParameter::Accuracy:
        entry.weaponUse.accuracy =
            adjustAttribute(entry.weaponUse.accuracy);
        break;
    case DeveloperWeaponParameter::ShotInterval:
        entry.weaponUse.shotIntervalSeconds = adjustFloat(
            entry.weaponUse.shotIntervalSeconds,
            0.01F,
            0.05F,
            0.03F,
            2.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::BaseDamage:
        entry.weaponUse.baseDamage = std::clamp(
            entry.weaponUse.baseDamage + direction * (coarseStep ? 5 : 1),
            1,
            1000);
        break;
    case DeveloperWeaponParameter::EffectiveRange:
        entry.weaponUse.effectiveRange = adjustFloat(
            entry.weaponUse.effectiveRange,
            10.0F,
            50.0F,
            25.0F,
            entry.weaponUse.maximumRange,
            coarseStep);
        break;
    case DeveloperWeaponParameter::MaximumRange:
        entry.weaponUse.maximumRange = adjustFloat(
            entry.weaponUse.maximumRange,
            10.0F,
            50.0F,
            entry.weaponUse.effectiveRange,
            5000.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::LogicalBallisticSpeed:
        entry.weaponUse.logicalBallisticSpeed = adjustFloat(
            entry.weaponUse.logicalBallisticSpeed,
            100.0F,
            500.0F,
            500.0F,
            20000.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::MaximumReticleSpeed:
        entry.hidden.maximumReticleSpeed = adjustFloat(
            previousHandling.maximumReticleSpeed,
            25.0F,
            100.0F,
            50.0F,
            5000.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::ReticleControlAcceleration:
        entry.hidden.reticleControlAcceleration = adjustFloat(
            previousHandling.reticleControlAcceleration,
            100.0F,
            500.0F,
            100.0F,
            20000.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::SpreadPerShot:
        entry.hidden.spreadPerShotDegrees = adjustFloat(
            previousHandling.spreadPerShotDegrees,
            0.05F,
            0.25F,
            0.0F,
            30.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::RecoilLateralRatio:
        entry.hidden.recoilLateralRatio = adjustFloat(
            previousHandling.recoilLateralRatio,
            0.01F,
            0.05F,
            0.0F,
            1.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::RecoilBendDuration:
        entry.hidden.recoilBendDurationSeconds = adjustFloat(
            previousHandling.recoilBendDurationSeconds,
            0.005F,
            0.025F,
            0.005F,
            0.25F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::MovingSpreadFraction:
        entry.hidden.movingSpreadFraction = adjustFloat(
            previousHandling.movingSpreadFraction,
            0.01F,
            0.05F,
            0.0F,
            previousHandling.sprintingSpreadFraction,
            coarseStep);
        break;
    case DeveloperWeaponParameter::SprintingSpreadFraction:
        entry.hidden.sprintingSpreadFraction = adjustFloat(
            previousHandling.sprintingSpreadFraction,
            0.01F,
            0.05F,
            previousHandling.movingSpreadFraction,
            1.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::ReticleMotionSpreadRate:
        entry.hidden.reticleMotionSpreadDegreesPerSecond = adjustFloat(
            previousHandling.reticleMotionSpreadDegreesPerSecond,
            0.10F,
            0.50F,
            0.0F,
            30.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::NearDistanceSpreadScale:
        entry.hidden.nearDistanceSpreadScale = adjustFloat(
            previousHandling.nearDistanceSpreadScale,
            0.01F,
            0.05F,
            0.0F,
            0.50F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::DistanceBloomAtEffectiveRange:
        entry.hidden.distanceBloomAtEffectiveRange = adjustFloat(
            previousHandling.distanceBloomAtEffectiveRange,
            0.01F,
            0.05F,
            0.0F,
            0.50F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::AdsAccuracyMultiplier:
        entry.hidden.adsAccuracyMultiplier = adjustFloat(
            previousHandling.aimDownSightsAccuracyMultiplier,
            0.01F,
            0.05F,
            0.1F,
            1.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::AdsStabilityMultiplier:
        entry.hidden.adsStabilityMultiplier = adjustFloat(
            previousHandling.aimDownSightsStabilityMultiplier,
            0.01F,
            0.05F,
            0.1F,
            1.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::WeakTracerLength:
        entry.hidden.weakTracerLength = adjustFloat(
            previousHandling.weakTracerLength,
            1.0F,
            5.0F,
            0.0F,
            520.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::WeakTracerOpacity:
        entry.hidden.weakTracerOpacity = adjustFloat(
            previousHandling.weakTracerOpacity,
            0.01F,
            0.05F,
            0.0F,
            1.0F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::WeakTracerLifetime:
        entry.hidden.weakTracerLifetimeSeconds = adjustFloat(
            previousHandling.weakTracerLifetimeSeconds,
            0.005F,
            0.025F,
            0.010F,
            0.250F,
            coarseStep);
        break;
    case DeveloperWeaponParameter::Count:
        return false;
    }

    if (entry == previousEntry)
    {
        if (createdOverride)
        {
            developerWeaponOverrides_.pop_back();
        }
        return false;
    }

    if (activeRaid)
    {
        auto use = entry.weaponUse;
        use.optic = effectiveWeaponUse(profile_, publishedContentRegistry(), asset->instanceId).optic;
        world_->configureWeaponFire(
            use, effectiveDeveloperHandling(entry), true);
        configuredWeaponAssetId_ = *weapon;
        configuredBaseWeaponAssetId_.reset();
    }
    else
    {
        configuredBaseWeaponAssetId_.reset();
    }
    return true;
}

bool GameSession::resetDeveloperWeaponTuning()
{
    if(profileUiCommitPending())return false;
    const bool activeRaid = alphaRaidActive_ && world_ != nullptr &&
        world_->raidSession().isActive();
    const bool activeBase = !alphaRaidActive_ &&
        !profile_.pendingRaid.has_value() &&
        state_ == GameSessionState::BetweenRaids;
    if (!activeRaid && !activeBase)
    {
        return false;
    }
    const std::optional<AssetInstanceId> weapon = activeAlphaWeapon();
    if (!weapon.has_value())
    {
        return false;
    }
    const std::optional<std::size_t> index =
        developerWeaponOverrideIndex(*weapon);
    if (!index.has_value())
    {
        return false;
    }
    const AssetRecord *asset = profile_.assets.find(*weapon);
    if (asset == nullptr)
    {
        return false;
    }
    try
    {
        const ItemDefinition &definition =
            publishedContentRegistry().item(asset->definitionId);
        if (!definition.weaponUse.has_value())
        {
            return false;
        }
        developerWeaponOverrides_.erase(
            developerWeaponOverrides_.begin() +
            static_cast<std::ptrdiff_t>(*index));
        if (activeRaid)
        {
            world_->configureWeaponFire(
                effectiveWeaponUse(profile_, publishedContentRegistry(), asset->instanceId),
                deriveWeaponHandling(effectiveWeaponUse(profile_, publishedContentRegistry(), asset->instanceId)),
                true);
            configuredWeaponAssetId_ = *weapon;
            configuredBaseWeaponAssetId_.reset();
        }
        else
        {
            configuredBaseWeaponAssetId_.reset();
        }
        return true;
    }
    catch (...)
    {
        return false;
    }
}

std::optional<std::size_t>
GameSession::developerWeaponOverrideIndex(
    AssetInstanceId weaponAssetId) const noexcept
{
    for (std::size_t index{}; index < developerWeaponOverrides_.size(); ++index)
    {
        if (developerWeaponOverrides_[index].weaponAssetId == weaponAssetId)
        {
            return index;
        }
    }
    return std::nullopt;
}

WeaponHandlingParameters GameSession::effectiveDeveloperHandling(
    const DeveloperWeaponOverride &override) const noexcept
{
    WeaponHandlingParameters handling = deriveWeaponHandling(override.weaponUse);
    const DeveloperWeaponHiddenOverrides &hidden = override.hidden;
    if (hidden.maximumReticleSpeed.has_value())
    {
        handling.maximumReticleSpeed = *hidden.maximumReticleSpeed;
    }
    if (hidden.reticleControlAcceleration.has_value())
    {
        handling.reticleControlAcceleration =
            *hidden.reticleControlAcceleration;
    }
    if (hidden.spreadPerShotDegrees.has_value())
    {
        handling.spreadPerShotDegrees = *hidden.spreadPerShotDegrees;
    }
    if (hidden.recoilLateralRatio.has_value())
    {
        handling.recoilLateralRatio = *hidden.recoilLateralRatio;
    }
    if (hidden.recoilBendDurationSeconds.has_value())
    {
        handling.recoilBendDurationSeconds =
            *hidden.recoilBendDurationSeconds;
    }
    if (hidden.movingSpreadFraction.has_value())
    {
        handling.movingSpreadFraction = *hidden.movingSpreadFraction;
    }
    if (hidden.sprintingSpreadFraction.has_value())
    {
        handling.sprintingSpreadFraction = *hidden.sprintingSpreadFraction;
    }
    if (hidden.reticleMotionSpreadDegreesPerSecond.has_value())
    {
        handling.reticleMotionSpreadDegreesPerSecond =
            *hidden.reticleMotionSpreadDegreesPerSecond;
    }
    if (hidden.nearDistanceSpreadScale.has_value())
    {
        handling.nearDistanceSpreadScale = *hidden.nearDistanceSpreadScale;
    }
    if (hidden.distanceBloomAtEffectiveRange.has_value())
    {
        handling.distanceBloomAtEffectiveRange =
            *hidden.distanceBloomAtEffectiveRange;
    }
    if (hidden.adsAccuracyMultiplier.has_value())
    {
        handling.aimDownSightsAccuracyMultiplier =
            *hidden.adsAccuracyMultiplier;
    }
    if (hidden.adsStabilityMultiplier.has_value())
    {
        handling.aimDownSightsStabilityMultiplier =
            *hidden.adsStabilityMultiplier;
    }
    if (hidden.weakTracerLength.has_value())
    {
        handling.weakTracerLength = *hidden.weakTracerLength;
    }
    if (hidden.weakTracerOpacity.has_value())
    {
        handling.weakTracerOpacity = *hidden.weakTracerOpacity;
    }
    if (hidden.weakTracerLifetimeSeconds.has_value())
    {
        handling.weakTracerLifetimeSeconds =
            *hidden.weakTracerLifetimeSeconds;
    }
    return handling;
}

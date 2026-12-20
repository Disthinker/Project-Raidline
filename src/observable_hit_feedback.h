#pragma once

#include "hit_feedback_presentation.h"

// Filter a copy for this observer. Do not shorten the original timers when
// turning away. Armor and weak-point facts can come from different shots.
template<class VisiblePoint, class VisibleTarget>
[[nodiscard]] HitFeedbackPresentationSnapshot observableFeedbackFor(
    HitFeedbackPresentationSnapshot feedback,
    VisiblePoint pointVisible, VisibleTarget targetVisible)
{
    const auto visible = [&](const std::optional<HitFeedbackSource> &source)
    {
        return source && source->targetId != kInvalidCombatTargetId &&
               pointVisible(source->position) &&
               (source->targetKilled || targetVisible(source->targetId));
    };
    if (!visible(feedback.semanticSource))
    {
        feedback.remainingSeconds = 0;
        feedback.semantic = HitSemantic::Normal;
    }
    if (!visible(feedback.armorSource))
    {
        feedback.armorFeedbackSeconds = 0;
        feedback.armorBroken = false;
    }
    return feedback;
}

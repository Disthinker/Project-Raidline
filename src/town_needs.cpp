#include "town_needs.h"
#include "content_registry.h"
#include "player_survival.h"
#include "base_resource_domain.h"
#include <algorithm>
#include <array>

int TownNeed::missing() const noexcept {
    return std::max(0, std::max(required,reserve) - base - carried);
}

namespace {
std::uint32_t units(const BaseResourceBundle &pool, BaseSupplyCategory category) {
    switch (category) {
    case BaseSupplyCategory::Food: return pool.food;
    case BaseSupplyCategory::Medical: return pool.hygiene;
    case BaseSupplyCategory::Recreation: return pool.morale;
    case BaseSupplyCategory::Security: return pool.security;
    }
    return 0;
}
}

TownNeeds projectTownNeeds(const ProfileState &p, const ContentRegistry &content) {
    TownNeeds rows;
    for (const auto &[id,n] : p.supplyTargets) rows[id].reserve = static_cast<int>(n);
    const ItemDefinitionId meal{"item.loot.canned_meal"};
    const bool firstMeal = p.homeFounding.layoutVersion == kFixedHomeTownLayout &&
        p.homeFounding.established && p.homeFounding.plots.contains(kFoundingRegion) && !p.homeFounding.town.returnedFood;
    if (firstMeal) rows[meal].required = 1;

    for (const auto &[id,a] : p.assets.records()) {
        if (isMedicalReserveAsset(a) || (a.reliefBatchId && !(firstMeal && townMealReserved(p,a)))) continue;
        if (!std::holds_alternative<StoredAssetLocation>(a.location) &&
            !std::holds_alternative<EquippedAssetLocation>(a.location)) continue;
        const bool carried = assetIsCarried(p,id);
        if (!carried && !assetIsBaseAccessible(p,id)) continue;
        auto &row = rows[a.definitionId];
        auto &n = carried ? row.carried : row.base;
        n += static_cast<int>(std::min<std::uint32_t>(a.quantity, 1000000-n));
    }

    // Material debits for construction and manufacturing occur when the
    // job is started. Never charge a running job again, or speculate about
    // a future recipe. Wishes, unlike daily supply, allow unassigned goods.
    std::map<ItemDefinitionId,int> available;
    for (const auto &[item,r]:rows) available[item]=std::max(0,r.base+r.carried-r.required);
    auto cover=[&](BaseSupplyCategory category, std::int64_t demand, bool policyOnly) {
        if (demand<=0) return;
        std::vector<std::pair<ItemDefinitionId,int>> choices;
        for (const auto &def:content.items()) {
            const auto &id=def.definitionId;
            const auto it=p.baseSupplyPolicy.assignments.find(id);
            if (policyOnly && (it==p.baseSupplyPolicy.assignments.end() || it->second!=category)) continue;
            const int unit=static_cast<int>(baseSupplyContribution(def,category));
            if (unit>0) choices.emplace_back(id,unit);
        }
        // Spend the most specific materials first. The same stock cannot
        // independently satisfy two different needs or the first meal.
        std::stable_sort(choices.begin(),choices.end(),[&](const auto &a,const auto &b) {
            return p.baseSupplyPolicy.assignments.contains(a.first) >
                   p.baseSupplyPolicy.assignments.contains(b.first);
        });
        for (const auto &[id,unit]:choices) {
            int &have=available[id];
            const auto use=std::min<std::int64_t>(have,(demand+unit-1)/unit);
            demand-=use*unit;
            have-=static_cast<int>(use);
            if (demand<=0) return;
        }
        // Each interchangeable row answers "if I use this item alone".
        // Taking one option updates all alternatives on the next projection.
        for (const auto &[id,unit]:choices) {
            auto &r=rows[id];
            r.required=std::max(r.required,r.base+r.carried)+
                static_cast<int>(std::min<std::int64_t>(1000000,(demand+unit-1)/unit));
        }
    };
    constexpr std::array categories{BaseSupplyCategory::Food,BaseSupplyCategory::Medical,
                                    BaseSupplyCategory::Recreation,BaseSupplyCategory::Security};
    for (const auto category:categories)
        cover(category,std::int64_t(units(p.baseResources.lastShortfall,category))-
              units(p.baseResources.pool,category),true);
    for (const auto category:categories) {
        std::int64_t outstanding{};
        for (const auto &wish:p.basePriority.wishes) {
            if (wish.fulfilled) continue;
            const auto &def=content.basePriority(wish.definitionId);
            if (def.category==category) outstanding+=def.requiredContribution;
        }
        cover(category,outstanding,false);
    }
    return rows;
}

#pragma once

#include "inventory_domain.h"
#include "ui_localization.h"
#include <array>
#include <optional>
#include <string>
#include <vector>

enum class UiMerchantGroup { All, Medical, Tools, Ammo, Gear, Parts };
struct UiMerchantItem {
    ItemDefinitionId definition;
    AssetInstanceId instance{}; // zero for a catalog entry
    UiMerchantGroup group{};
    std::string name;
    std::string description;
    std::uint32_t count{1};
    std::optional<std::uint64_t> price; // per unit, including any attached value
    int x{}, y{}, w{1}, h{1};           // oriented footprint in cells
    ItemOrientation orientation{};
    std::string blocked;
    unsigned attachments{}, batteries{};
};
[[nodiscard]] UiMerchantItem describeMerchantItem(const ItemDefinition &, UiLanguage, ItemOrientation);
struct UiMerchantPocket {
    AssetInstanceId owner{};
    int cols{}, rows{}, used{};
    std::string name;
    std::vector<UiMerchantItem> items;
};
struct UiMerchantProjection {
    UiLanguage language{};
    std::string profile;
    ProfileRevision revision{};
    std::uint64_t cash{};
    std::array<std::vector<UiMerchantItem>, 2> stock;
    std::array<UiMerchantPocket, 2> pockets; // equipped backpack and stash
};

[[nodiscard]] UiMerchantProjection projectUiMerchant(const ProfileState &, const ContentRegistry &,
                                                     UiLanguage);

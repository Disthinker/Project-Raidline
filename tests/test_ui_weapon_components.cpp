#include "test_software_render_target.h"
#include "app.h"
#include "gun_presets.h"
#include "ui_app_persistence_wait.h"
#include "test_temp_directory.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <SDL3_image/SDL_image.h>

struct UiWeaponComponentsTestAccess {
    static void bindWindow(App &a,SDL_Window *window){a.window_=window;}
    static auto &flow(App &a) { return a.gameFlow_; }
    static auto &session(App &a) { return a.gameSession_; }
    static auto &rows(App &a) { a.refreshWeaponComponents(); return a.componentRows_; }
    static auto &presets(App &a) { return a.gunPresets_; }
    static void details(App &a, AssetInstanceId id) {
        a.gameFlow_.closeBaseFacility();
        a.resetBaseSupplyUi();
        a.inventoryOverlayState_.openContainerInventory();
        a.profileDetailsAsset_ = id;
    }
    static auto &art(App &a) { return a.gunsmithArt_; }
    static auto &text(App &a) { return a.uiTextRenderer_; }
    static auto &message(App &a) { return a.uiMessage_; }
    static auto &press(App &a) { return a.componentPress_; }
    static auto &scroll(App &a) { return a.componentDetailScroll_; }
    static auto weapon(App &a) { return a.componentWeapon_; }
    static auto command(App &a, AssetInstanceId choice) { return a.weaponComponentCommand(choice); }
    static auto choice(App &a) { return a.componentChoice_; }
    static bool action(App &a) { return a.componentActionSelected_; }
    static auto &hoverPlan(App &a) { return a.componentHoverPlan_; }
    static bool pickerOpen(App &a) { return a.componentPickerOpen_; }
    static bool weaponSelectorOpen(App &a) { return a.componentWeaponSelectorOpen_; }
    static auto activeSlot(App &a) { return a.componentSlot_; }
    static auto &preview(App &a) { return a.componentPreview_; }
    static auto weaponPage(App &a) { return a.componentWeaponPage_; }
    static auto choicePage(App &a) { return a.componentChoicePage_; }
    static bool opened(App &a) { return a.weaponComponentsOpen_ || a.inventoryWeaponComponentsOpen_; }
    static bool inventory(App &a) { return a.inventoryOverlayState_.isOpen(); }
    static void open(App &a, AssetInstanceId id, bool inventory = false) {
        if (inventory) { a.gameFlow_.closeBaseFacility(); a.resetBaseSupplyUi(); a.inventoryOverlayState_.openContainerInventory(); }
        ASSERT_TRUE(a.openWeaponComponentsUi(id));
        a.inventoryWeaponComponentsOpen_ = inventory; a.weaponComponentsOpen_ = !inventory;
    }
    static auto &supply(App &a) { return a.supplyUi_; }
    static auto &presentation(App &a) { return a.profilePresentation_; }
    static void settle(App &a) {
        ASSERT_TRUE(raidline::test::waitForUiAppPersistence(a.gameSession_,
            [&] { return a.profileUiBusy() || static_cast<bool>(a.pendingInventoryBarrierAction_); },
            [&] { a.processEvents(); a.update(0); a.syncRaidPointerCapture(); a.pendingRelativeAimMotion_={}; a.input_.endFrame(); })) << a.gameSession_.persistenceMessage();
    }
    static void frame(App &a) { a.processEvents(); a.update(0); a.syncRaidPointerCapture(); a.pendingRelativeAimMotion_={}; a.input_.endFrame(); settle(a); }
    static void draw(App &a) { a.renderWeaponComponents(); }
    static void drawInventory(App &a) { a.renderProfileInventory(true,false); }
    static void checkStartupTextures(SDL_Renderer* renderer) {
        auto client = std::make_unique<App>();
        client->renderer_ = renderer;
        ASSERT_TRUE(client->loadTextures()) << SDL_GetError();
        ASSERT_TRUE(client->gunsmithArt_.ready());
        std::size_t guns{},parts{};
        for (const auto& item : publishedContentRegistry().items()) {
            if (!item.inventoryTexturePath.starts_with("gunsmith/v1/")) continue;
            const auto* inventory = client->inventoryIconFor(item.definitionId);
            ASSERT_TRUE(inventory && inventory->valid()) << item.definitionId.value();
            const auto legacy = legacyItemId(item.definitionId);
            const auto dynamic = client->catalogWorldIcons_.find(item.definitionId);
            const Texture* world = legacy ? &client->worldItemTextures_[static_cast<std::size_t>(*legacy)] :
                dynamic != client->catalogWorldIcons_.end() ? &dynamic->second : nullptr;
            ASSERT_TRUE(world && world->valid()) << item.definitionId.value();
            EXPECT_NE(inventory->get(),world->get()) << item.definitionId.value();
            guns += item.weaponUse.has_value(); parts += item.weaponComponent.has_value();
        }
        EXPECT_EQ(guns,8U); EXPECT_EQ(parts,15U);
    }
    static void attach(App &a, SDL_Renderer *r, float scale) {
        a.renderer_ = r; ASSERT_TRUE(a.uiTextRenderer_.initialize(r)); a.uiTextRenderer_.setRasterScale(scale);
        const auto root = std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets";
        ASSERT_TRUE(a.gunsmithArt_.load(r, root / "gunsmith/v1"));
        for (const auto& d : publishedContentRegistry().items()) {
            if (!d.inventoryTexturePath.starts_with("gunsmith/v1/")) continue;
            a.catalogWeaponIcons_.emplace(d.definitionId, loadInventoryTexture(r,root / d.inventoryTexturePath));
        }
        for (std::size_t i = 0; i < itemCount(); ++i) {
            const auto &d = publishedContentRegistry().item(legacyItemDefinitionId(static_cast<ItemId>(i)));
            a.inventoryItemTextures_[i] = loadInventoryTexture(r, root / d.inventoryTexturePath);
        }
    }
    static void detach(App &a) {
        a.releaseRenderResources();
        a.renderer_ = nullptr;
    }
};
namespace {
using A = UiWeaponComponentsTestAccess;
using Control = UiComponentControl;
const ItemDefinitionId rifle{"item.weapon.rifle_5_45_service"}, barrel{"item.component.precision_barrel"},
    rail{"item.component.rail_handguard"}, grip{"item.component.vertical_grip"},
    lowOptic{"item.component.optic_1_5x_5_45"}, highOptic{"item.component.optic_4x_5_45"};
Vec2 center(SDL_FRect r) { return {r.x + r.w / 2, r.y + r.h / 2}; }
void pointer(Vec2 p, bool down) {
    SDL_Event e{}; e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.button = SDL_BUTTON_LEFT; e.button.down = down; e.button.x = p.x; e.button.y = p.y; ASSERT_TRUE(SDL_PushEvent(&e));
}
void key(SDL_Scancode scancode) {
    SDL_Event e{}; e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = scancode; e.key.down = true; ASSERT_TRUE(SDL_PushEvent(&e));
    e.type = SDL_EVENT_KEY_UP; e.key.down = false; ASSERT_TRUE(SDL_PushEvent(&e));
}
class UiWeaponComponentsTest : public testing::Test {
protected:
    const ContentRegistry &content = publishedContentRegistry();
    raidline::test::TemporaryDirectory saveDirectory;
    std::unique_ptr<App> app; SDL_Window *window{};
    std::filesystem::path path;
    SDL_Surface *surface{}; SDL_Renderer *renderer{};
    ProfileState &profile() { return const_cast<ProfileState &>(A::session(*app).profile()); }
    AssetInstanceId find(const ItemDefinitionId &id) {
        for (const auto &[n, a] : profile().assets.records()) if (a.definitionId == id) return n;
        return 0;
    }
    void SetUp() override {
        ASSERT_TRUE(SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy"));
        ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS));
        window=SDL_CreateWindow("headless UI capture regression",1280,720,SDL_WINDOW_HIDDEN);
        ASSERT_NE(window,nullptr);
        ASSERT_NO_THROW(saveDirectory.claim("raidline-gunsmith-","panel"));
        path = saveDirectory.path();
        auto p = makeNewAlphaProfile("component-ui", content);
        // Simulates a migrated player's previously owned parts after the new catalog replaced grants.
        for (const auto& id : {rifle,barrel,rail,grip}) {
            const auto& d = content.item(id);
            const auto cell = findFirstProfileFit(p,content,ProfileContainerId::stash(),d,ItemOrientation::Degrees0);
            ASSERT_TRUE(cell);
            static_cast<void>(p.assets.create(d,StoredAssetLocation{ProfileContainerId::stash(),*cell}));
        }
        p.tutorial = TutorialProgress::Complete; p.homeFounding.hintsDismissed = true;
        const auto saved = SaveRepository(path).save(p, content.contentVersion());
        ASSERT_TRUE(saved.succeeded) << saved.message;
        app = std::make_unique<App>();A::bindWindow(*app,window); A::flow(*app).configurePersistence(path); ASSERT_TRUE(A::flow(*app).continueGame());
        A::frame(*app); ASSERT_TRUE(A::flow(*app).openBaseFacilityForManagement(BaseFacilityKind::Supply));A::frame(*app);
        attach(1280, 720); A::open(*app, find(rifle));
    }
    void attach(int w, int h) {
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, renderer, w, h)) << SDL_GetError();
        ASSERT_TRUE(SDL_SetRenderLogicalPresentation(renderer, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX));
        A::attach(*app, renderer, w / 1280.0F);
    }
    void detach() { if (app) A::detach(*app); SDL_DestroyRenderer(renderer); SDL_DestroySurface(surface); }
    void TearDown() override {
        detach(); if(app)A::bindWindow(*app,nullptr);SDL_DestroyWindow(window);window=nullptr;app.reset(); SDL_Quit();
        ASSERT_NO_THROW(saveDirectory.cleanup());
    }
    void click(SDL_FRect r) { const auto p = center(r); pointer(p, true); pointer(p, false); A::frame(*app); }
    void control(Control c) { click(uiComponentControl(c)); }
    void slot(WeaponComponentSlot s) { click(uiComponentSlot(static_cast<std::size_t>(s), A::rows(*app))); }
    void selectInstalled() {
        const auto mounted = A::rows(*app).installed[static_cast<std::size_t>(A::activeSlot(*app))];
        ASSERT_NE(mounted, 0U);
        select(mounted);
    }
    void select(AssetInstanceId id) {
        if (!A::pickerOpen(*app)) slot(A::activeSlot(*app));
        auto rows = A::rows(*app).choices;
        auto it = std::find_if(rows.begin(), rows.end(), [id](const auto &r) { return r.id == id; });
        ASSERT_NE(it, rows.end()); const auto index = static_cast<std::size_t>(it - rows.begin());
        const auto page=index/kUiComponentPageSize;
        for(std::size_t moves=0;A::choicePage(*app)!=page && moves<=rows.size()/kUiComponentPageSize+1;++moves)
            control(A::choicePage(*app)<page?Control::ChoiceNext:Control::ChoicePrevious);
        ASSERT_EQ(A::choicePage(*app),page);
        click(uiComponentChoiceRow(index % kUiComponentPageSize)); ASSERT_TRUE(A::action(*app)); EXPECT_EQ(A::choice(*app), id);
    }
    AssetInstanceId create(const ItemDefinitionId &id) {
        const auto &d = content.item(id); const auto fit = findFirstProfileFit(profile(), content, ProfileContainerId::stash(), d, ItemOrientation::Degrees0);
        if (!fit) { ADD_FAILURE() << "fixture Stash is full"; return 0; }
        const auto result = profile().assets.create(d, StoredAssetLocation{ProfileContainerId::stash(), *fit}); ++profile().revision; return result;
    }
    void install(const ItemDefinitionId &id) {
        const auto &d = content.item(id); const auto receipt = A::session(*app).executeBaseWeaponComponentChange(
            {find(rifle), d.weaponComponent->slot, find(id)}, "fixture-" + std::string{id.value()});
        ASSERT_TRUE(receipt.succeeded) << receipt.message;
    }
    void fullStash(bool bumpRevision = true) {
        const auto &d = content.item(ItemDefinitionId{"item.ammunition.9mm_basic"});
        for (int i = 0; i < 10000; ++i) {
            const auto fit = findFirstProfileFit(profile(), content, ProfileContainerId::stash(), d, ItemOrientation::Degrees0);
            if (!fit) { if (bumpRevision) ++profile().revision; return; }
            static_cast<void>(profile().assets.create(d, StoredAssetLocation{ProfileContainerId::stash(), *fit}, 1));
        }
        FAIL() << "unbounded fixture";
    }
    void wheel(Vec2 p, int delta) {
        SDL_Event e{}; e.type = SDL_EVENT_MOUSE_WHEEL; e.wheel.y = static_cast<float>(-delta);
        e.wheel.mouse_x = p.x; e.wheel.mouse_y = p.y; ASSERT_TRUE(SDL_PushEvent(&e)); A::frame(*app);
    }
    void draw(const std::string &name) {
        SDL_SetRenderDrawColor(renderer, 13, 20, 24, 255); SDL_RenderClear(renderer);
        if (name.starts_with("first-batch-")) A::drawInventory(*app);
        else A::draw(*app);
        ASSERT_TRUE(SDL_RenderPresent(renderer));
        if (const char *dir = std::getenv("RAIDLINE_COMPONENT_QA_DIR")) {
            std::filesystem::create_directories(dir);
            if (name.starts_with("presets-")) {
                ASSERT_TRUE(IMG_SavePNG(surface, (std::filesystem::path(dir) / (name + ".png")).string().c_str())) << SDL_GetError();
            } else {
                ASSERT_TRUE(SDL_SaveBMP(surface, (std::filesystem::path(dir) / (name + ".bmp")).string().c_str()));
            }
        }
    }
};
}

TEST_F(UiWeaponComponentsTest, NativePresetsUseRealPKeySaveAndApplyToTheChosenWeapon) {
    ASSERT_TRUE(A::art(*app).loadNative39(std::filesystem::path{__FILE__}.parent_path().parent_path() /
                                         "assets/gunsmith/native39"));
    A::text(*app).setLanguage(UiLanguage::SimplifiedChinese);
    const ItemDefinitionId model{"item.weapon.m4a1"}, optic{"item.component.panoramic_red_dot"};
    const auto other = create(model), gun = create(model);
    ASSERT_NE(create(optic), 0U);
    auto target = currentGunPreset(profile(), gun);
    target.parts.insert(optic);
    ASSERT_TRUE(queryGunPreset(profile(), content, gun, target).canApply);
    const auto before = profileStateFingerprint(profile());
    A::details(*app, gun);
    key(SDL_SCANCODE_P); A::frame(*app);
    auto &panel = A::presets(*app);
    ASSERT_TRUE(panel.active());
    EXPECT_EQ(A::weapon(*app), gun);
    click({446,435,420,42});
    ASSERT_TRUE(panel.view().canSave);
    ASSERT_TRUE(panel.view().canApply);
    draw("presets-current-and-planned");
    click({896,651,158,44});
    draw("presets-confirm-save");
    EXPECT_EQ(profileStateFingerprint(profile()), before);
    key(SDL_SCANCODE_RETURN); A::frame(*app);
    ASSERT_FALSE(panel.active());
    EXPECT_EQ(A::message(*app), "预设已保存");
    ASSERT_TRUE(profile().gunPresets.contains({model, "preset.a"}));
    EXPECT_EQ(profile().gunPresets.at({model, "preset.a"}), target);
    EXPECT_TRUE(currentGunPreset(profile(), gun).parts.empty());
    draw("presets-saved");
    key(SDL_SCANCODE_P); A::frame(*app);
    ASSERT_TRUE(panel.active());
    click({364,651,112,44});
    ASSERT_TRUE(panel.view().canApply);
    click({1070,651,178,44});
    ASSERT_TRUE(currentGunPreset(profile(), gun).parts.empty());
    click({661,390,194,46});
    ASSERT_FALSE(panel.active());
    EXPECT_EQ(A::message(*app), "配装已应用");
    EXPECT_EQ(currentGunPreset(profile(), gun), target);
    EXPECT_TRUE(currentGunPreset(profile(), other).parts.empty());
    draw("presets-applied");
    GameSession reloaded;
    reloaded.configurePersistence(path);
    ASSERT_TRUE(reloaded.continueProfile());
    EXPECT_EQ(reloaded.profile().gunPresets.at({model, "preset.a"}), target);
    EXPECT_EQ(currentGunPreset(reloaded.profile(), gun), target);
}

TEST_F(UiWeaponComponentsTest, NativePresetsPageThroughAllKnownComponentsWithoutGrantingAny) {
    ASSERT_TRUE(A::art(*app).loadNative39(std::filesystem::path{__FILE__}.parent_path().parent_path() /
                                         "assets/gunsmith/native39"));
    A::text(*app).setLanguage(UiLanguage::SimplifiedChinese);
    const ItemDefinitionId model{"item.weapon.m4a1"};
    const auto gun = create(model);
    std::map<WeaponComponentSlot, std::vector<ItemDefinitionId>> options;
    for (const auto &part : content.items()) {
        if (!part.weaponComponent || part.magazineUse) continue;
        if (const auto slot = weaponComponentSlotFor(part, model)) {
            options[*slot].push_back(part.definitionId);
            profile().knownGunComponents.insert(part.definitionId);
        }
    }
    ++profile().revision;
    A::open(*app, gun);
    const auto before = profileStateFingerprint(profile());
    key(SDL_SCANCODE_P); A::frame(*app);
    auto &panel = A::presets(*app);
    ASSERT_TRUE(panel.active());
    std::size_t group{}, checked{};
    using Clock = std::chrono::steady_clock;
    std::vector<double> selectionMs;
    for (const auto &[slot, parts] : options) {
        if (group && group % 5 == 0) click({378,344,34,34});
        const SDL_FRect row{42,390.f + 45.f * static_cast<float>(group % 5),370,42};
        click(row);
        std::size_t i{};
        for (const auto &part : parts) {
            SCOPED_TRACE(std::string(part.value()));
            ++i;
            const auto start = Clock::now();
            if (i % 5 == 0) wheel({660,444},1);
            click({446,390.f + 45.f * static_cast<float>(i % 5),420,42});
            selectionMs.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
            const auto pick = std::ranges::find(panel.draft(), weaponComponentSlotKey(slot), &UiGunPresets::Pick::slot);
            ASSERT_NE(pick, panel.draft().end());
            ASSERT_EQ(pick->component, part.value());
            EXPECT_FALSE(panel.view().canApply);
            EXPECT_FALSE(panel.view().issues.empty());
            if (slot == WeaponComponentSlot::Optic && i == parts.size()) draw("presets-last-optic-page");
            ++checked;
        }
        click(row);
        click({446,390,420,42});
        ++group;
    }
    ASSERT_GT(checked, 40U);
    EXPECT_GT(group, 5U);
    std::ranges::sort(selectionMs);
    RecordProperty("selection_samples",static_cast<int>(selectionMs.size()));
    RecordProperty("selection_p95_ms",std::to_string(selectionMs[(selectionMs.size()*95-1)/100]));
    RecordProperty("selection_max_ms",std::to_string(selectionMs.back()));
    key(SDL_SCANCODE_ESCAPE); A::frame(*app);
    EXPECT_FALSE(panel.active());
    EXPECT_EQ(before, profileStateFingerprint(profile()));
}

TEST_F(UiWeaponComponentsTest, EnterAndBrowseNeverChooseRestoreOrMutateProfile) {
    const auto before = profileStateFingerprint(profile());
    ASSERT_FALSE(A::action(*app)); EXPECT_FALSE(A::preview(*app));
    control(Control::Confirm); slot(WeaponComponentSlot::Handguard); slot(WeaponComponentSlot::Barrel);
    for (int i = 0; i < 20; ++i) draw("browse");
    EXPECT_FALSE(A::action(*app)); EXPECT_FALSE(A::preview(*app)); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, GearScopeTracksLocationWithoutRevisionAndCannotBorrowStoredParts) {
    const auto gun = find(rifle), part = find(barrel);
    ASSERT_TRUE(executeInventory(profile(),content,InventoryEquipCommand{gun,EquipmentSlotKind::PrimaryWeapon},
                                  {profile().revision,"equip-field-gun"}).succeeded);
    const auto spare = create(rifle);
    A::open(*app,gun,true);
    const auto seen = [](const auto &rows, AssetInstanceId id) {
        return std::ranges::any_of(rows,[&](const auto &entry) { return entry.id==id; });
    };
    ASSERT_TRUE(seen(A::rows(*app).weapons,spare));
    ASSERT_TRUE(seen(A::rows(*app).choices,part));
    const auto unscoped = A::command(*app,part);
    ASSERT_FALSE(unscoped.carriedOnly);
    ASSERT_TRUE(queryWeaponComponentChange(profile(),content,unscoped).canCommit);
    const auto before = profileStateFingerprint(profile());
    auto &world = A::flow(*app).baseWorld();
    const auto parcel = world.baseParcel();
    const auto home = world.playerPosition();
    ASSERT_TRUE(world.canAccessStash());
    bool away = false;
    for (const float x : {parcel.position.x-96, parcel.position.x+parcel.size.x+96}) {
        if (world.restorePlayerBody({x,parcel.position.y+parcel.size.y*.5F},{1,0},0,0) &&
            !world.canAccessStash()) { away=true; break; }
    }
    ASSERT_TRUE(away);
    ASSERT_FALSE(A::session(*app).playerGameplayContext().stashAccessible);
    EXPECT_FALSE(seen(A::rows(*app).weapons,spare));
    EXPECT_TRUE(seen(A::rows(*app).weapons,gun));
    EXPECT_FALSE(seen(A::rows(*app).choices,part));
    const auto scoped = A::command(*app,part);
    EXPECT_TRUE(scoped.carriedOnly);
    EXPECT_FALSE(queryWeaponComponentChange(profile(),content,scoped).canCommit);
    auto copy=profile();
    const auto submission=prepareProfileUiCommand(copy,content,unscoped,
        {copy.revision,"stale-field-command"},&world);
    EXPECT_FALSE(submission.canCommit);
    EXPECT_EQ(profileStateFingerprint(copy),before);
    ASSERT_TRUE(world.restorePlayerBody(home,{1,0},0,0));
    ASSERT_TRUE(world.canAccessStash());
    EXPECT_TRUE(seen(A::rows(*app).weapons,spare));
    EXPECT_TRUE(seen(A::rows(*app).choices,part));
    EXPECT_EQ(profileStateFingerprint(profile()),before);
}

TEST_F(UiWeaponComponentsTest, GearScopeDoesNotReturnRemovedPartsToTheWarehouseFromTheStreet) {
    install(barrel);
    const auto gun=find(rifle);
    ASSERT_TRUE(executeInventory(profile(),content,InventoryEquipCommand{gun,EquipmentSlotKind::PrimaryWeapon},
                                  {profile().revision,"equip-field-gun"}).succeeded);
    A::open(*app,gun,true);
    const auto restore = A::command(*app,find(barrel));
    ASSERT_EQ(restore.componentAssetId,0u);
    ASSERT_TRUE(queryWeaponComponentChange(profile(),content,restore).canCommit);
    auto &world = A::flow(*app).baseWorld();
    const auto parcel = world.baseParcel();
    const auto home = world.playerPosition();
    ASSERT_TRUE(world.canAccessStash());
    bool away = false;
    for (const float x : {parcel.position.x-96, parcel.position.x+parcel.size.x+96}) {
        if (world.restorePlayerBody({x,parcel.position.y+parcel.size.y*.5F},{1,0},0,0) &&
            !world.canAccessStash()) { away=true; break; }
    }
    ASSERT_TRUE(away);
    ASSERT_FALSE(A::session(*app).playerGameplayContext().stashAccessible);
    const auto scoped = A::command(*app,find(barrel));
    const auto plan = queryWeaponComponentChange(profile(),content,scoped);
    ASSERT_TRUE(scoped.carriedOnly);
    if (plan.canCommit) {
        ASSERT_FALSE(plan.returned.empty());
        for (const auto &item:plan.returned)
            EXPECT_NE(item.destination.container,ProfileContainerId::stash());
    } else {
        EXPECT_EQ(plan.error,DomainErrorCode::Capacity);
        const auto before = profileStateFingerprint(profile());
        EXPECT_FALSE(A::session(*app).executeBaseWeaponComponentChange(restore,"stale-field-remove").succeeded);
        EXPECT_EQ(profileStateFingerprint(profile()),before);
    }
}

TEST_F(UiWeaponComponentsTest, ExplicitChoicePreviewAndSingleConfirmationPersistExactlySelectedInstance) {
    const auto weapon = find(rifle), part = find(barrel); const auto before = profileStateFingerprint(profile());
    select(part); ASSERT_TRUE(A::preview(*app)); ASSERT_TRUE(A::preview(*app)->canCommit); EXPECT_EQ(profileStateFingerprint(profile()), before);
    const auto expected = A::preview(*app)->after;
    const auto point = center(uiComponentControl(Control::Confirm)); pointer(point, true); A::frame(*app);
    for (int i = 0; i < 3; ++i) A::frame(*app);
    EXPECT_EQ(profileStateFingerprint(profile()), before); pointer(point, false); A::frame(*app);
    EXPECT_EQ(std::get<InstalledWeaponComponentLocation>(profile().assets.find(part)->location).weaponAssetId, weapon);
    EXPECT_EQ(effectiveWeaponUse(profile(), content, weapon), expected); EXPECT_FALSE(A::action(*app));
    const auto committed = profileStateFingerprint(profile()); pointer(point, false); A::frame(*app); EXPECT_EQ(profileStateFingerprint(profile()), committed);
    GameSession reopened; reopened.configurePersistence(path); ASSERT_TRUE(reopened.continueProfile());
    EXPECT_EQ(effectiveWeaponUse(reopened.profile(), content, weapon), expected);
}
TEST_F(UiWeaponComponentsTest, SlotAndWeaponSwitchClearPendingOperationButKeepAssets) {
    install(barrel); A::open(*app, find(rifle)); const auto before = profileStateFingerprint(profile());
    selectInstalled(); ASSERT_TRUE(A::preview(*app)->canCommit); slot(WeaponComponentSlot::Grip);
    EXPECT_FALSE(A::action(*app)); control(Control::Confirm); EXPECT_EQ(profileStateFingerprint(profile()), before);
    slot(WeaponComponentSlot::Barrel); control(Control::Confirm); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, MissingInterfaceIsExplainedAndCannotCommit) {
    slot(WeaponComponentSlot::Grip); select(find(grip)); ASSERT_TRUE(A::preview(*app));
    EXPECT_FALSE(A::preview(*app)->canCommit); EXPECT_EQ(A::preview(*app)->message, "UNDERBARREL RAIL REQUIRED");
    const auto before = profileStateFingerprint(profile()); control(Control::Confirm); draw("missing-interface"); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, RestoreListsEveryCascadingPartAndReturnsAllWithOriginalIdentity) {
    install(rail); install(grip);
    A::open(*app, find(rifle)); slot(WeaponComponentSlot::Handguard); selectInstalled();
    ASSERT_TRUE(A::preview(*app)->canCommit); ASSERT_EQ(A::preview(*app)->returned.size(), 2);
    EXPECT_EQ(A::preview(*app)->mountConflicts,
              (std::vector<WeaponMountConflict>{{WeaponComponentSlot::Grip, WeaponMountConflictReason::MissingMount}}));
    const auto returned = A::preview(*app)->returned;
    draw("cascade"); control(Control::Confirm);
    for (const auto &r : returned) EXPECT_EQ(std::get<StoredAssetLocation>(profile().assets.find(r.assetId)->location), r.destination);
    EXPECT_FALSE(A::action(*app));
}
TEST_F(UiWeaponComponentsTest, FullWarehouseRejectsEntireRemovalWithoutChangingAnyParticipant) {
    install(rail); install(grip); fullStash(); A::open(*app, find(rifle)); slot(WeaponComponentSlot::Handguard); selectInstalled();
    ASSERT_TRUE(A::preview(*app)); EXPECT_FALSE(A::preview(*app)->canCommit);
    const auto before = profileStateFingerprint(profile()); control(Control::Confirm); draw("full"); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, MoveOutsideAndBackCancelsPress) {
    select(find(barrel)); const auto before = profileStateFingerprint(profile()); const auto p = center(uiComponentControl(Control::Confirm));
    pointer(p, true); A::frame(*app); ASSERT_TRUE(A::press(*app));
    SDL_Event e{}; e.type = SDL_EVENT_MOUSE_MOTION; e.motion.x = 20; e.motion.y = 20; SDL_PushEvent(&e); A::frame(*app);
    pointer(p, false); A::frame(*app); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, WheelCancelsPressAndInvisibleSelection) {
    select(find(barrel)); const auto before = profileStateFingerprint(profile()); const auto p = center(uiComponentControl(Control::Confirm));
    pointer(p, true); A::frame(*app); wheel(center(kUiComponentChoices), 1); pointer(p, false); A::frame(*app);
    EXPECT_FALSE(A::action(*app)); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, FocusLossCancelsArmedConfirmationAcrossFrames) {
    select(find(barrel)); const auto before = profileStateFingerprint(profile()); const auto p = center(uiComponentControl(Control::Confirm));
    pointer(p, true); A::frame(*app);
    SDL_Event e{}; e.type = SDL_EVENT_WINDOW_FOCUS_LOST; SDL_PushEvent(&e); A::frame(*app);
    e.type = SDL_EVENT_WINDOW_FOCUS_GAINED; SDL_PushEvent(&e); A::frame(*app); pointer(p, false); A::frame(*app);
    EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, RevisionChangeInvalidatesPreviewAndNeverChangesAnotherGun) {
    select(find(barrel)); const auto p = center(uiComponentControl(Control::Confirm)); pointer(p, true); A::frame(*app);
    const auto other = create(rifle); const auto before = profileStateFingerprint(profile()); pointer(p, false); A::frame(*app);
    EXPECT_FALSE(A::action(*app)); EXPECT_EQ(profileStateFingerprint(profile()), before); EXPECT_NE(A::weapon(*app), other);
}
TEST_F(UiWeaponComponentsTest, DeletedSelectionWithoutRevisionCannotTurnIntoRestoreDefault) {
    select(find(barrel)); const auto p = center(uiComponentControl(Control::Confirm)); pointer(p, true); A::frame(*app);
    ASSERT_TRUE(profile().assets.erase(find(barrel))); const auto before = profileStateFingerprint(profile()); pointer(p, false); A::frame(*app);
    EXPECT_FALSE(A::action(*app)); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, MissingWeaponNeverFallsBackToFirstSameModel) {
    const auto other = create(rifle); A::open(*app, other); select(find(barrel));
    ASSERT_TRUE(profile().assets.erase(other)); ++profile().revision; draw("missing-weapon");
    EXPECT_EQ(A::weapon(*app), 0); EXPECT_FALSE(A::action(*app)); const auto before = profileStateFingerprint(profile());
    control(Control::Confirm); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, PreviewChangedWithoutRevisionMustBeChosenAgain) {
    install(barrel); A::open(*app, find(rifle)); selectInstalled(); ASSERT_TRUE(A::preview(*app)->canCommit);
    fullStash(false); const auto before = profileStateFingerprint(profile()); control(Control::Confirm);
    EXPECT_FALSE(A::action(*app)); EXPECT_EQ(profileStateFingerprint(profile()), before);
    EXPECT_EQ(A::message(*app), "COMPONENT STATE CHANGED - SELECT AGAIN");
}
TEST_F(UiWeaponComponentsTest, FailedSaveKeepsProfileAndTargetIntact) {
    select(find(barrel)); const auto before = profileStateFingerprint(profile()); const auto blocked = path / "blocked";
    { std::ofstream file(blocked); file << "blocked"; } A::session(*app).configurePersistence(blocked);
    control(Control::Confirm); EXPECT_EQ(profileStateFingerprint(profile()), before); EXPECT_TRUE(A::action(*app));
    EXPECT_FALSE(A::message(*app).empty()); draw("save-failed");
}
TEST_F(UiWeaponComponentsTest, EveryWeaponAndComponentInstanceAcrossIndependentPagesIsReachable) {
    for (int i = 0; i < 7; ++i) { create(rifle); create(barrel); }
    A::open(*app, find(rifle)); const auto before = profileStateFingerprint(profile());
    const auto weapons = A::rows(*app).weapons;
    for (std::size_t i = 0; i < weapons.size(); ++i) {
        ASSERT_FALSE(A::weaponSelectorOpen(*app));
        control(Control::WeaponSelector);
        ASSERT_TRUE(A::weaponSelectorOpen(*app));
        for(std::size_t moves=0; A::weaponPage(*app)!=i/6 && moves<=weapons.size()/6+1; ++moves)
            control(A::weaponPage(*app)<i/6 ? Control::WeaponNext : Control::WeaponPrevious);
        ASSERT_EQ(A::weaponPage(*app),i/6);
        click(uiComponentWeaponRow(i % 6)); EXPECT_EQ(A::weapon(*app), weapons[i].id); EXPECT_FALSE(A::action(*app));
    }
    // Several guns share only some mounts; exercise the specific slot populated above.
    slot(WeaponComponentSlot::Barrel);
    const auto choices = A::rows(*app).choices;
    ASSERT_GT(choices.size(), kUiComponentPageSize);
    for (const auto &c : choices) select(c.id);
    EXPECT_EQ(profileStateFingerprint(profile()), before);
    control(Control::WeaponSelector); control(Control::WeaponPrevious);
    EXPECT_FALSE(A::action(*app)); EXPECT_EQ(A::choicePage(*app), 1);
}
TEST_F(UiWeaponComponentsTest, ReturnPreservesSupplyTabPageAndDropsUnconfirmedAction) {
    A::supply(*app).tab = UiBaseSupplyTab::Recycle; A::supply(*app).pages[1] = 1;
    select(find(barrel)); const auto before = profileStateFingerprint(profile()); control(Control::Back);
    EXPECT_FALSE(A::opened(*app)); EXPECT_EQ(A::supply(*app).tab, UiBaseSupplyTab::Recycle); EXPECT_EQ(A::supply(*app).pages[1], 1);
    EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, InventoryInputReturnsToSameViewportAndEscapeDiscardsPreview) {
    A::open(*app, find(rifle), true); A::presentation(*app).remember(ProfileContainerId::stash(), {8, 8});
    select(find(barrel)); const auto before = profileStateFingerprint(profile()); key(SDL_SCANCODE_ESCAPE); A::frame(*app);
    EXPECT_FALSE(A::opened(*app)); EXPECT_TRUE(A::inventory(*app)); EXPECT_EQ(A::presentation(*app).originFor(ProfileContainerId::stash()), (GridPosition{8, 8}));
    EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, TabClosesInventoryAndLateReleaseCannotConfirm) {
    A::open(*app, find(rifle), true); select(find(barrel)); const auto before = profileStateFingerprint(profile());
    const auto p = center(uiComponentControl(Control::Confirm)); pointer(p, true); A::frame(*app); key(SDL_SCANCODE_TAB); A::frame(*app);
    EXPECT_FALSE(A::opened(*app)); EXPECT_FALSE(A::inventory(*app)); pointer(p, false); A::frame(*app);
    EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, IdleRenderingReusesRowsAndPreviewWithoutCloningAgain) {
    install(barrel); A::open(*app, find(rifle)); selectInstalled(); ASSERT_FALSE(A::preview(*app)->returned.empty());
    const auto *returns = A::preview(*app)->returned.data(); const auto *rows = A::rows(*app).weapons.data();
    const auto before = profileStateFingerprint(profile());
    for (int i = 0; i < 25; ++i) { draw("cached"); EXPECT_EQ(A::preview(*app)->returned.data(), returns); EXPECT_EQ(A::rows(*app).weapons.data(), rows); }
    EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, ReturnCoordinatesUseIsolatedWarehousePageMapping) {
    EXPECT_EQ(uiComponentStashDestination(profile(), content, {8, 0}), "STASH PAGE 2 (1, 1)");
    EXPECT_EQ(uiComponentStashDestination(profile(), content, {0, 8}), "STASH PAGE 4 (1, 1)");
}
TEST_F(UiWeaponComponentsTest, ThreeWindowSizesAndBothLanguagesRenderAllImportantStates) {
    const auto suppressor = create(ItemDefinitionId{"item.component.suppressor_5_45"});
    ASSERT_NE(suppressor, 0U);
    for (const auto size : kUiWindowSizes) for (const auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
        detach(); attach(size.width, size.height); A::text(*app).setLanguage(language);
        const auto suffix = std::to_string(size.width) + (language == UiLanguage::SimplifiedChinese ? "-zh" : "-en");
        A::open(*app, find(rifle)); draw("current-" + suffix);
        select(find(barrel)); draw("preview-" + suffix);
        slot(WeaponComponentSlot::Muzzle); select(suppressor); draw("suppressor-preview-" + suffix);
        slot(WeaponComponentSlot::Grip); select(find(grip)); draw("rejected-" + suffix);
        A::message(*app) = std::string(12, ' ') + "STASH SPACE REQUIRED FOR ALL REMOVED COMPONENTS\n" + std::string(250, 'W');
        draw("long-reason-" + suffix); wheel(center(uiComponentDetails()), 3); draw("scrolled-" + suffix);
    }
    install(rail); install(grip);
    for (const auto size : kUiWindowSizes) for (const auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
        detach(); attach(size.width, size.height); A::text(*app).setLanguage(language);
        const auto suffix = std::to_string(size.width) + (language == UiLanguage::SimplifiedChinese ? "-zh" : "-en");
        A::open(*app, find(rifle)); slot(WeaponComponentSlot::Handguard); selectInstalled(); draw("cascade-" + suffix);
        wheel(center(uiComponentDetails()), 3); draw("cascade-scrolled-" + suffix);
    }
    for (int i = 0; i < 7; ++i) { create(rifle); create(barrel); }
    for (const auto size : kUiWindowSizes) for (const auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
        detach(); attach(size.width, size.height); A::text(*app).setLanguage(language);
        const auto suffix = std::to_string(size.width) + (language == UiLanguage::SimplifiedChinese ? "-zh" : "-en");
        A::open(*app, find(rifle)); draw("paged-first-" + suffix);
        control(Control::WeaponSelector); control(Control::WeaponNext); draw("paged-weapon-last-" + suffix);
        control(Control::WeaponSelector); slot(WeaponComponentSlot::Barrel);
        control(Control::ChoiceNext); draw("paged-parts-last-" + suffix);
    }
}

TEST_F(UiWeaponComponentsTest, MouseLeaveInSameBatchDiscardsQueuedInventoryPress) {
    A::open(*app, find(rifle), true); select(find(barrel)); const auto before = profileStateFingerprint(profile());
    const auto p = center(uiComponentControl(Control::Confirm)); pointer(p, true);
    SDL_Event e{}; e.type = SDL_EVENT_WINDOW_MOUSE_LEAVE; ASSERT_TRUE(SDL_PushEvent(&e)); A::frame(*app);
    EXPECT_FALSE(A::press(*app)); pointer(p, false); A::frame(*app); EXPECT_EQ(profileStateFingerprint(profile()), before);
}
TEST_F(UiWeaponComponentsTest, SameModelDifferentInstanceReceivesOnlyItsOwnConfirmedChange) {
    const auto original = find(rifle), second = create(rifle), part = find(barrel);
    A::open(*app, second); select(part); control(Control::Confirm);
    EXPECT_EQ(std::get<InstalledWeaponComponentLocation>(profile().assets.find(part)->location).weaponAssetId, second);
    EXPECT_EQ(effectiveWeaponUse(profile(), content, original), content.item(rifle).weaponUse.value());
    EXPECT_TRUE(validateProfileState(profile(), content).valid);
}

TEST_F(UiWeaponComponentsTest, LightAndItsBatteryKeepIdentityThroughCascadingRemoval) {
    install(rail); install(grip);
    ItemDefinitionId lightDef, cellDef;
    for (const auto &d : content.items()) {
        if (d.weaponComponent && d.weaponComponent->slot == WeaponComponentSlot::Light && d.weaponComponent->weaponDefinitionId == rifle) lightDef = d.definitionId;
        if (d.battery) cellDef = d.definitionId;
    }
    const auto light = find(lightDef) ? find(lightDef) : create(lightDef);
    const auto cell = find(cellDef) ? find(cellDef) : create(cellDef);
    A::open(*app, find(rifle)); slot(WeaponComponentSlot::Light); select(light); ASSERT_TRUE(A::preview(*app)->canCommit); control(Control::Confirm);
    ASSERT_TRUE(A::session(*app).changeDeviceBattery({light, cell}, "fixture-light-battery").succeeded);
    slot(WeaponComponentSlot::Handguard); selectInstalled(); ASSERT_TRUE(A::preview(*app)->canCommit); EXPECT_EQ(A::preview(*app)->returned.size(), 3);
    control(Control::Confirm);
    EXPECT_TRUE(std::holds_alternative<StoredAssetLocation>(profile().assets.find(light)->location));
    EXPECT_EQ(std::get<InstalledDeviceBatteryLocation>(profile().assets.find(cell)->location).deviceAssetId, light);
    EXPECT_TRUE(validateProfileState(profile(), content).valid);
}
TEST_F(UiWeaponComponentsTest, EmptyWeaponListIsReadableAndDoesNotSendEmptyCommand) {
    for (const auto& row : std::vector<UiWeaponComponentRow>(A::rows(*app).weapons))
        ASSERT_TRUE(A::session(*app).executeProfileEconomy(RecycleCommand{row.id}, "fixture-empty-" + std::to_string(row.id)).succeeded);
    A::open(*app, 0); EXPECT_TRUE(A::rows(*app).weapons.empty()); const auto before = profileStateFingerprint(profile());
    for (const auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
        A::text(*app).setLanguage(language); draw(language == UiLanguage::English ? "empty-en" : "empty-zh"); control(Control::Confirm);
    }
    EXPECT_FALSE(A::action(*app)); EXPECT_EQ(profileStateFingerprint(profile()), before);
}

TEST_F(UiWeaponComponentsTest, EverySlotIncludingOpticHasItsOwnHitTargetAndKeepsBrowsingReadOnly) {
    for (auto slot : {WeaponComponentSlot::Tactical, WeaponComponentSlot::AuxiliaryLight, WeaponComponentSlot::Laser})
        EXPECT_EQ(uiModificationSlotLabel(slot, UiLanguage::SimplifiedChinese), "战术");
    const auto before = profileStateFingerprint(profile());
    const auto &rows = A::rows(*app);
    ASSERT_EQ(rows.installed.size(), kUiComponentSlotCount);
    for (std::size_t i = 0; i < kUiComponentSlotCount; ++i) {
        const auto box = uiComponentSlot(i,rows);
        if (!rows.supported[i]) { EXPECT_EQ(box.w, 0); continue; }
        const auto hit = hitUiWeaponComponents(center(box), rows, 0, 0, std::nullopt, false);
        ASSERT_TRUE(hit);
        EXPECT_EQ(hit->control, Control::Slot);
        EXPECT_EQ(hit->index, i);
        EXPECT_GE(box.x, kUiComponentDiagram.x);
        EXPECT_LE(box.x + box.w, kUiComponentDiagram.x + kUiComponentDiagram.w);
        EXPECT_GE(box.y, kUiComponentDiagram.y);
        EXPECT_LE(box.y + box.h, kUiComponentDiagram.y + kUiComponentDiagram.h);
        for (std::size_t j = 0; j < i; ++j) {
            const auto other = uiComponentSlot(j, rows);
            EXPECT_FALSE(SDL_HasRectIntersectionFloat(&box, &other));
        }
        slot(static_cast<WeaponComponentSlot>(i));
        EXPECT_FALSE(A::action(*app));
    }
    EXPECT_EQ(static_cast<std::size_t>(WeaponComponentSlot::Muzzle), 4U);
    EXPECT_EQ(static_cast<std::size_t>(WeaponComponentSlot::Optic), 5U);
    control(Control::Confirm);
    EXPECT_EQ(profileStateFingerprint(profile()), before);
}

TEST_F(UiWeaponComponentsTest, MuzzlePreviewAndConfirmationUseOneSuppressorWithoutRailAndRestoreDefaults) {
    const ItemDefinitionId suppressor{"item.component.suppressor_5_45"};
    const auto part = create(suppressor), weapon = find(rifle);
    ASSERT_NE(part, 0U);
    A::open(*app, weapon);
    slot(WeaponComponentSlot::Muzzle);
    const auto original = profileStateFingerprint(profile());
    select(part);
    ASSERT_TRUE(A::preview(*app));
    ASSERT_TRUE(A::preview(*app)->canCommit) << A::preview(*app)->message;
    EXPECT_EQ(profileStateFingerprint(profile()), original);
    EXPECT_EQ(A::preview(*app)->after.handlingSpeed + 8U, A::preview(*app)->before.handlingSpeed);
    EXPECT_FLOAT_EQ(A::preview(*app)->before.acoustics.noiseRadiusMultiplier, 1.0F);
    EXPECT_FLOAT_EQ(A::preview(*app)->after.acoustics.noiseRadiusMultiplier, 0.5F);
    for (const auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
        A::text(*app).setLanguage(language);
        draw(language == UiLanguage::English ? "suppressor-preview-en" : "suppressor-preview-zh");
    }
    control(Control::Confirm);
    EXPECT_EQ(std::get<InstalledWeaponComponentLocation>(profile().assets.find(part)->location).weaponAssetId, weapon);
    EXPECT_EQ(A::rows(*app).installed[4], part);
    EXPECT_FLOAT_EQ(effectiveWeaponUse(profile(), content, weapon).acoustics.fireGain, 0.55F);
    selectInstalled();
    ASSERT_TRUE(A::preview(*app)->canCommit);
    EXPECT_FLOAT_EQ(A::preview(*app)->after.acoustics.noiseRadiusMultiplier, 1.0F);
    control(Control::Confirm);
    EXPECT_TRUE(std::holds_alternative<StoredAssetLocation>(profile().assets.find(part)->location));
    EXPECT_EQ(effectiveWeaponUse(profile(), content, weapon), content.item(rifle).weaponUse.value());
}

TEST_F(UiWeaponComponentsTest, SuppressorDetailsAndShortNamesAreChineseAndUseDeclaredCapability) {
    const auto &definition = content.item(ItemDefinitionId{"item.component.suppressor_5_45"});
    AssetRecord part;
    part.definitionId = definition.definitionId;
    part.quantity = 1;
    const auto summary = projectUiItemSummary(part, definition);
    EXPECT_EQ(compactUiItemName(definition, UiLanguage::SimplifiedChinese), "消音器");
    EXPECT_EQ(localizeUiText(UiLanguage::SimplifiedChinese, definition.displayName), "5.45 消音器");
    EXPECT_EQ(localizeUiText(UiLanguage::SimplifiedChinese, "MUZZLE"), "枪口");
    EXPECT_NE(std::find(summary.begin(), summary.end(), "SHOT NOISE RANGE 50%"), summary.end());
    EXPECT_NE(std::find(summary.begin(), summary.end(), "HANDLING -8"), summary.end());
    EXPECT_EQ(localizeUiText(UiLanguage::SimplifiedChinese, "SHOT NOISE RANGE 50%"), "枪声范围 50%");
}

TEST_F(UiWeaponComponentsTest, OpticPreviewSwapAndRemovalKeepInstanceIdentity) {
    const auto weapon = find(rifle);
    const auto low = create(lowOptic);
    const auto high = create(highOptic);
    ASSERT_NE(low, 0U);
    ASSERT_NE(high, 0U);
    A::open(*app, weapon);
    slot(WeaponComponentSlot::Optic);

    A::text(*app).setLanguage(UiLanguage::SimplifiedChinese);
    const auto &choices = A::rows(*app).choices;
    ASSERT_EQ(choices.size(), 2U);
    EXPECT_EQ(choices[0].id, low);
    EXPECT_EQ(choices[0].name, "1.5 倍瞄具");
    EXPECT_EQ(choices[1].id, high);
    EXPECT_EQ(choices[1].name, "4 倍瞄具");
    EXPECT_EQ(localizeUiText(UiLanguage::SimplifiedChinese, uiComponentActionLabel(0, low)), "确认安装");

    const auto before = profileStateFingerprint(profile());
    select(low);
    ASSERT_TRUE(A::preview(*app)->canCommit);
    EXPECT_EQ(A::preview(*app)->after.optic, WeaponOpticMode::Low);
    EXPECT_EQ(profileStateFingerprint(profile()), before);
    control(Control::Confirm);
    EXPECT_EQ(A::rows(*app).installed[static_cast<std::size_t>(WeaponComponentSlot::Optic)], low);
    EXPECT_EQ(std::get<InstalledWeaponComponentLocation>(profile().assets.find(low)->location).weaponAssetId, weapon);

    ASSERT_EQ(A::rows(*app).choices.front().id, low);
    EXPECT_EQ(A::rows(*app).choices.front().definitionId, lowOptic);
    EXPECT_EQ(localizeUiText(UiLanguage::SimplifiedChinese, uiComponentActionLabel(low, high)), "替换");
    select(high);
    ASSERT_TRUE(A::preview(*app)->canCommit);
    EXPECT_EQ(A::preview(*app)->after.optic, WeaponOpticMode::High);
    control(Control::Confirm);
    EXPECT_EQ(A::rows(*app).installed[static_cast<std::size_t>(WeaponComponentSlot::Optic)], high);
    EXPECT_TRUE(std::holds_alternative<StoredAssetLocation>(profile().assets.find(low)->location));

    selectInstalled();
    EXPECT_EQ(A::choice(*app), high);
    EXPECT_EQ(localizeUiText(UiLanguage::SimplifiedChinese, uiComponentActionLabel(high, high)), "卸下");
    ASSERT_TRUE(A::preview(*app)->canCommit);
    EXPECT_EQ(A::preview(*app)->after.optic, WeaponOpticMode::None);
    control(Control::Confirm);
    EXPECT_TRUE(std::holds_alternative<StoredAssetLocation>(profile().assets.find(high)->location));
    EXPECT_TRUE(validateProfileState(profile(), content).valid);
}

TEST_F(UiWeaponComponentsTest, OpticLabelsAndPreviewFitAtSmallAndLargeRasterScales) {
    const auto high = create(highOptic);
    ASSERT_NE(high, 0U);
    const auto opticBox = uiComponentSlot(static_cast<std::size_t>(WeaponComponentSlot::Optic), A::rows(*app));
    for (const UiWindowSize size : {UiWindowSize{1024, 576}, UiWindowSize{1600, 900}, UiWindowSize{1920, 1080}}) {
        for (const auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
            detach();
            attach(size.width, size.height);
            A::text(*app).setLanguage(language);
            A::open(*app, find(rifle));
            slot(WeaponComponentSlot::Optic);
            for (const auto label : {"OPTIC", "NO OPTIC", "1.5×", "4×"}) {
                const auto localized = localizeUiText(language, label);
                EXPECT_LE(A::text(*app).measure(localized, 12), opticBox.w - 4) << localized;
            }
            const auto suffix = std::to_string(size.width) + (language == UiLanguage::SimplifiedChinese ? "-zh" : "-en");
            draw("optic-empty-" + suffix);
            select(high);
            ASSERT_TRUE(A::preview(*app)->canCommit);
            draw("optic-preview-" + suffix);
        }
    }
}

TEST_F(UiWeaponComponentsTest, GameStartupLoadsAllFirstBatchWorldAndInventoryTexturesOffscreen) {
    A::checkStartupTextures(renderer);
}

TEST_F(UiWeaponComponentsTest, AllFirstBatchGunsKeepCalibratedMountsReachableAroundTheDrawing) {
    unsigned guns = 0;
    for (const auto &definition : content.items()) {
        if (!definition.weaponUse || !definition.inventoryTexturePath.starts_with("gunsmith/v1/"))
            continue;
        SCOPED_TRACE(definition.definitionId.value());
        ++guns;
        const auto existing = find(definition.definitionId);
        const auto id = existing ? existing : create(definition.definitionId);
        ASSERT_NE(id, 0U);
        A::open(*app, id, true);
        EXPECT_FALSE(A::pickerOpen(*app));
        const auto *sprite = A::art(*app).sprite(renderer, profile(), content, id);
        ASSERT_NE(sprite, nullptr);
        const auto picture = UiGunsmithArt::place(*sprite, kUiComponentPicture);
        EXPECT_LE(picture.w, kUiComponentDiagram.w * .63F);
        const auto rows = A::rows(*app);
        for (std::size_t i = 0; i < rows.supported.size(); ++i) {
            if (!rows.supported[i]) continue;
            const auto box = uiComponentSlot(i, rows);
            EXPECT_FALSE(SDL_HasRectIntersectionFloat(&box, &picture));
            EXPECT_FALSE(SDL_HasRectIntersectionFloat(&box, &kUiComponentChoices));
            for (std::size_t j = 0; j < i; ++j) {
                const auto other = uiComponentSlot(j, rows);
                EXPECT_FALSE(SDL_HasRectIntersectionFloat(&box, &other));
            }
            const auto slotKind = static_cast<WeaponComponentSlot>(i);
            const auto key = std::string(weaponComponentSlotKey(slotKind));
            if (const auto authored = sprite->anchors.find(key); authored != sprite->anchors.end()) {
                const auto point = UiGunsmithArt::placeAnchor(*sprite, picture, authored->second);
                ASSERT_TRUE(rows.mounts[i]);
                EXPECT_FLOAT_EQ(rows.mounts[i]->x, point.x);
                EXPECT_FLOAT_EQ(rows.mounts[i]->y, point.y);
            } else {
                EXPECT_FALSE(rows.mounts[i]);
            }
            slot(slotKind);
            EXPECT_EQ(A::activeSlot(*app), slotKind);
            EXPECT_TRUE(A::pickerOpen(*app));
        }
        draw("first-batch-ring-" + std::to_string(guns));
    }
    EXPECT_EQ(guns, 8U);
}

TEST_F(UiWeaponComponentsTest, FirstBatchMountsAndHoverAtMinimumAndFullHD) {
    const auto m14 = create(ItemDefinitionId{"item.weapon.m14"});
    const auto frame = create(ItemDefinitionId{"item.component.m14_tactical_frame"});
    const auto scope = create(ItemDefinitionId{"item.component.lr01_scope"});
    const auto lamp = create(ItemDefinitionId{"item.component.weapon_flashlight_basic"});
    ASSERT_NE(m14,0U); ASSERT_NE(frame,0U); ASSERT_NE(scope,0U); ASSERT_NE(lamp,0U);
    for (const auto size : {UiWindowSize{1024,576}, UiWindowSize{1920,1080}}) {
        detach(); attach(size.width,size.height);
        A::text(*app).setLanguage(UiLanguage::SimplifiedChinese);
        A::open(*app,m14,true);
        const auto suffix = "-" + std::to_string(size.width);
        draw("first-batch-m14-base" + suffix);
        const auto* before = A::art(*app).sprite(renderer,profile(),content,m14,false);
        ASSERT_NE(before,nullptr);
        const auto original = before->anchors.at("optic");
        ASSERT_EQ(A::art(*app).sprite(renderer,profile(),content,m14,false),before);
        slot(WeaponComponentSlot::Special);
        select(frame); ASSERT_TRUE(A::preview(*app)->canCommit);
        control(Control::Confirm);
        const auto* variant = A::art(*app).sprite(renderer,profile(),content,m14,false);
        ASSERT_NE(variant,nullptr);
        const auto mounted = variant->anchors.at("optic");
        EXPECT_TRUE(mounted.x != original.x || mounted.y != original.y);
        ASSERT_TRUE(A::rows(*app).supported[static_cast<std::size_t>(WeaponComponentSlot::Tactical)]);
        ASSERT_TRUE(queryWeaponComponentChange(profile(), content, {m14, WeaponComponentSlot::Tactical, lamp}).canCommit);
        slot(WeaponComponentSlot::Optic);
        const auto& choices = A::rows(*app).choices;
        const auto it = std::find_if(choices.begin(), choices.end(), [scope](const auto& r) { return r.id==scope; });
        ASSERT_NE(it,choices.end());
        const auto pos = center(uiComponentChoiceRow(static_cast<std::size_t>(it-choices.begin())));
        SDL_Event e{}; e.type = SDL_EVENT_MOUSE_MOTION; e.motion.x=pos.x; e.motion.y=pos.y;
        ASSERT_TRUE(SDL_PushEvent(&e)); A::frame(*app);
        ASSERT_TRUE(A::hoverPlan(*app));
        draw("first-batch-m14-hover"+suffix);
        slot(WeaponComponentSlot::Special);
        selectInstalled(); control(Control::Confirm);
        // The expanded catalogue keeps the tactical chooser visible. The legacy
        // flashlight still needs the M14 frame and cannot be fitted after removal.
        ASSERT_TRUE(A::rows(*app).supported[static_cast<std::size_t>(WeaponComponentSlot::Tactical)]);
        const auto *restored = A::art(*app).sprite(renderer,profile(),content,m14,false);
        ASSERT_NE(restored, nullptr);
        EXPECT_FLOAT_EQ(restored->anchors.at("optic").x,original.x);
        EXPECT_FLOAT_EQ(restored->anchors.at("optic").y,original.y);
        slot(WeaponComponentSlot::Tactical);
        select(lamp);
        ASSERT_TRUE(A::preview(*app));
        EXPECT_FALSE(A::preview(*app)->canCommit);
        EXPECT_TRUE(std::ranges::any_of(A::preview(*app)->mountConflicts,[](const auto &conflict) {
            return conflict.reason==WeaponMountConflictReason::MissingMount;
        }));
    }
}

TEST_F(UiWeaponComponentsTest, AuthoredArtUsesExactAnchorsReplacementLayersAndConditionalBodies) {
    const auto root = path / "gun-art";
    std::filesystem::create_directory(root);
    const auto bitmap = [&](const char* file, int w, int h, SDL_Color color) {
        SDL_Surface* img = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(img,nullptr);
        ASSERT_TRUE(SDL_FillSurfaceRect(img,nullptr,SDL_MapSurfaceRGBA(img,color.r,color.g,color.b,255)));
        ASSERT_TRUE(SDL_SaveBMP(img,(root / file).string().c_str()));
        SDL_DestroySurface(img);
    };
    const SDL_Color red{255,0,0,255}, blue{0,0,255,255}, green{0,255,0,255}, yellow{255,255,0,255};
    bitmap("body.bmp",8,4,red); bitmap("stock.bmp",8,4,blue);
    bitmap("part.bmp",2,1,green); bitmap("alternate.bmp",8,4,yellow);
    {
        std::ofstream index(root / "catalog.json");
        index << R"({"parts":{"p":{"image":"part.bmp","pivot":[0,0],"layer":4}},
            "guns":{"g":{"body":"body.bmp","canvas":[8,4],"anchors":{"optic":[2,1]},
              "baseLayers":[{"image":"stock.bmp","layer":1,"hideWhen":["p"]}],
              "variants":[{"requires":["frame"],"body":"stock.bmp","anchors":{"optic":[5,2]},
              "hiddenParts":["frame"],"alternate":{"body":"alternate.bmp","anchors":{"optic":[3,1]}}}]}}})";
    }
    UiGunsmithArt art;
    ASSERT_TRUE(art.load(renderer,root)); ASSERT_TRUE(art.ready());
    const auto expectPixel = [&](int x, int y, SDL_Color expected) {
        Uint8 r{},g{},b{},a{};
        ASSERT_TRUE(SDL_FlushRenderer(renderer));
        ASSERT_TRUE(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
        EXPECT_EQ(r,expected.r); EXPECT_EQ(g,expected.g); EXPECT_EQ(b,expected.b);
    };
    const SDL_FRect box{16,16,80,40};
    const auto paint = [&](const std::vector<UiGunsmithMountedPart>& parts,std::optional<bool> left = {}) {
        return art.draw(renderer,"g",parts,box,left);
    };
    ASSERT_TRUE(paint({}));
    expectPixel(20,20,blue);
    ASSERT_TRUE(paint({{"optic","p"}}));
    expectPixel(20,20,red); expectPixel(37,27,green);
    const auto flipped = paint({{"optic","p"}}, true);
    ASSERT_TRUE(flipped);
    EXPECT_FLOAT_EQ(flipped->at("optic").x,76);
    expectPixel(57,27,green); expectPixel(37,27,red);
    const auto variant = paint({{"special","frame"}});
    ASSERT_TRUE(variant); EXPECT_FLOAT_EQ(variant->at("optic").x,66);
    expectPixel(20,20,blue);
    const auto alternate = paint({{"special","frame"}},true);
    ASSERT_TRUE(alternate); EXPECT_FLOAT_EQ(alternate->at("optic").x,46);
    expectPixel(20,20,yellow);
}

TEST_F(UiWeaponComponentsTest, InventoryMountOpensPickerAndMouseMotionPreviewsWithoutSelecting) {
    A::open(*app, find(rifle), true);
    ASSERT_FALSE(A::pickerOpen(*app));
    const auto fingerprint = profileStateFingerprint(profile());
    const auto id = find(barrel);
    slot(WeaponComponentSlot::Barrel);
    ASSERT_TRUE(A::pickerOpen(*app));
    const auto& rows = A::rows(*app);
    const auto pos = std::find_if(rows.choices.begin(), rows.choices.end(), [id](const auto& r) { return r.id == id; });
    ASSERT_NE(pos, rows.choices.end());
    const auto target = uiComponentChoiceRow(static_cast<std::size_t>(pos - rows.choices.begin()) % kUiComponentPageSize);
    EXPECT_LE(target.y + target.h, kUiComponentChoices.y + kUiComponentChoices.h);
    const auto motion = [&](Vec2 point) {
        SDL_Event e{}; e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.x = point.x; e.motion.y = point.y; ASSERT_TRUE(SDL_PushEvent(&e));
        A::frame(*app);
    };
    motion(center(target));
    ASSERT_TRUE(A::hoverPlan(*app));
    EXPECT_TRUE(A::hoverPlan(*app)->canCommit);
    EXPECT_NE(A::hoverPlan(*app)->before, A::hoverPlan(*app)->after);
    EXPECT_FALSE(A::action(*app));
    draw("hover");
    motion({81,64});
    EXPECT_FALSE(A::hoverPlan(*app));
    control(Control::Confirm);
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}

TEST_F(UiWeaponComponentsTest, OpticHoverUsesLocalizedNameAndModeFromDefinition) {
    for (const auto &id : {lowOptic, highOptic}) {
        const auto &definition = content.item(id);
        AssetRecord part;
        part.definitionId = id;
        part.quantity = 1;
        const auto summary = projectUiItemSummary(part, definition);
        const auto behavior = uiWeaponOpticBehaviorText(definition.weaponComponent->optic);
        EXPECT_NE(std::find(summary.begin(), summary.end(), behavior), summary.end());
        EXPECT_NE(std::find(summary.begin(), summary.end(), "5.45 SERVICE RIFLE ONLY"), summary.end());
        EXPECT_EQ(compactUiItemName(definition, UiLanguage::SimplifiedChinese),
                  id == lowOptic ? "1.5 倍瞄具" : "4 倍瞄具");
        EXPECT_EQ(localizeUiText(UiLanguage::SimplifiedChinese, behavior),
                  id == lowOptic ? "开阔前探 · 收紧散布 · 弱曳光" : "远探圆镜 · 收紧散布 · 无曳光");
    }
}

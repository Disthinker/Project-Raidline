#include "app.h"
#include <SDL3_image/SDL_image.h>
#include "authored_player_sprite.h"
#include "ui_app_persistence_wait.h"
#include "ui_pixel_font.h"
#include "test_temp_directory.h"
#include "alpha_content_ids.h"
#include "home_town_rooms.h"
#include "home_town_supply.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <gtest/gtest.h>

struct UiFinalContainersTestAccess {
    static auto &flow(App &a) { return a.gameFlow_; }
    static auto &session(App &a) { return a.gameSession_; }
    static void settle(App &a) {
        ASSERT_TRUE(raidline::test::waitForUiAppPersistence(a.gameSession_,
            [&] { return a.profileUiBusy() || static_cast<bool>(a.pendingInventoryBarrierAction_); },
            [&] { a.windowHasInputFocus_ = true; a.processEvents(); a.update(0); a.input_.endFrame(); })) << a.gameSession_.persistenceMessage();
    }
    static void frame(App &a, float dt = 0) { a.windowHasInputFocus_ = true; a.processEvents(); a.update(dt); a.input_.endFrame(); settle(a); }
    static void attach(App &a, SDL_Renderer *renderer, float scale) {
        a.renderer_ = renderer; ASSERT_TRUE(a.uiTextRenderer_.initialize(renderer));
        a.uiTextRenderer_.setRasterScale(scale);
        const auto assets = std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets";
        for (std::size_t i = 0; i < itemCount(); ++i) {
            const auto &d = publishedContentRegistry().item(legacyItemDefinitionId(static_cast<ItemId>(i)));
            a.inventoryItemTextures_[i] = loadInventoryTexture(renderer, assets / d.inventoryTexturePath);
            ASSERT_TRUE(a.inventoryItemTextures_[i].valid());
        }
        a.playerAtlas_ = loadPlayerAtlas(renderer, assets);
        ASSERT_TRUE(a.playerAtlas_.valid());
    }
    // These pixel checks need the same definition-keyed inventory art as the client.
    static void loadInventoryArt(App &a) {
        ASSERT_TRUE(a.loadTextures()) << SDL_GetError();
    }
    static void detach(App &a) {
        a.releaseRenderResources();
        a.renderer_ = nullptr;
    }
    static void language(App &a, UiLanguage language) { a.uiTextRenderer_.setLanguage(language); }
    static void draw(App &a, bool raid, std::optional<AssetInstanceId> external) {
        a.uiMessage_.clear(); a.renderProfileInventory(false, raid, external);
    }
    static void titleReference(App &a, const char *title) {
        const int size = a.uiTextRenderer_.language() == UiLanguage::English &&
            std::string_view{title} == "BASE GROUND CONTAINER" ? 13 : 16;
        EXPECT_LE(a.uiTextRenderer_.measure(localizeUiText(a.uiTextRenderer_.language(), title), size), 190);
        SDL_SetRenderDrawColor(a.renderer_, 216, 228, 224, 255);
        a.uiTextRenderer_.renderBox(a.renderer_, {808, 64, 190, 24}, title, {size, UiTextAlign::Left, 1});
    }
    static void counterReference(App &a, UiLanguage language) {
        const auto label = language == UiLanguage::English ? "COMP. 1/1" : "储物格 1/1";
        EXPECT_LE(a.uiTextRenderer_.measure(label, 14), 112);
        SDL_SetRenderDrawColor(a.renderer_, 164, 177, 190, 255);
        a.uiTextRenderer_.renderBox(a.renderer_, {1016, 66, 112, 20}, label, {14, UiTextAlign::Center, 1});
    }
    static void openBase(App &a, AssetInstanceId id) { a.openBasePlacedFacility(id); }
    static auto externalBase(App &a) { return a.openedBaseGroundContainerId_; }
    static auto externalRaid(App &a) { return a.openedRaidSceneContainerId_; }
    static void enableFieldKit(App &a) {
        const auto assets = std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets";
        a.fieldKit_ = UiFieldCanvas::create(a.renderer_, assets);
        ASSERT_NE(a.fieldKit_, nullptr);
        ASSERT_TRUE(a.uiTextRenderer_.loadPixelFont(assets / UiPixelFont::asset));
        a.fieldKitReducedMotion_ = true;
    }
    static bool open(const App &a) { return a.inventoryOverlayState_.isOpen(); }
    static auto phase(const App &a) { return a.profileInventoryInteraction_.pointerPhase(); }
    static const auto &projection(const App &a) { return a.fieldKitProjection_; }
    static auto bounds(App &a, std::string_view id) { return a.fieldKit_->bounds(id); }
    static auto supplyCell(App &a) { return a.townSupplyCell(); }
    static void drawTownKit(App &a) {
        ASSERT_TRUE(a.fieldKitActive());
        ASSERT_FALSE(a.profileStashInteractive());
        ASSERT_TRUE(a.inventoryOverlayState_.isOpen());
        a.updateFieldKitMotion(0);
        // Match App::renderBaseScene. renderInventoryOverlay() is the raid path.
        a.renderProfileInventory(a.inventoryOverlayState_.showsExternalContainer() &&
            !a.openedBaseGroundContainerId_,false,a.openedBaseGroundContainerId_);
        ASSERT_TRUE(SDL_RenderPresent(a.renderer_));
        ASSERT_FALSE(a.fieldKitProjection_.inRaid);
        ASSERT_FALSE(a.fieldKitProjection_.includeStash);
        ASSERT_FALSE(a.fieldKitProjection_.grids.empty());
    }
    static void drawSearch(App &a) { a.renderRaidSearchMenu(false); ASSERT_TRUE(SDL_RenderPresent(a.renderer_)); }
    static void drawRaidKit(App &a) {
        ASSERT_TRUE(a.fieldKitActive());
        ASSERT_FALSE(a.profileStashInteractive());
        a.updateFieldKitMotion(0);
        a.renderInventoryOverlay();
        ASSERT_TRUE(SDL_RenderPresent(a.renderer_));
        ASSERT_TRUE(a.fieldKitActive());
        ASSERT_TRUE(a.fieldKitProjection_.inRaid);
        ASSERT_FALSE(a.fieldKitProjection_.includeStash);
        ASSERT_EQ(a.fieldKitProjection_.external, a.openedRaidSceneContainerId_);
        ASSERT_FALSE(a.fieldKitProjection_.slots.empty());
        ASSERT_FALSE(a.fieldKitProjection_.grids.empty());
    }
    static void eventFrame(App &a, InventoryUiEvent event) {
        // Inject after SDL translation. F normally obtains the pointer from the
        // system mouse, which has no position on the software test surface.
        a.windowHasInputFocus_ = true;
        a.processEvents();
        a.pendingInventoryUiEvents_.push_back(event);
        a.update(0);
        a.input_.endFrame();
        settle(a);
    }
    static void probe(App &a, const AssetRecord &asset) {
        SDL_Surface *sample = SDL_CreateSurface(96, 32, SDL_PIXELFORMAT_RGBA32); ASSERT_NE(sample, nullptr);
        ASSERT_TRUE(SDL_FillSurfaceRect(sample, nullptr, SDL_MapSurfaceRGBA(sample, 255, 0, 0, 255)));
        auto *texture = SDL_CreateTextureFromSurface(a.renderer_, sample); SDL_DestroySurface(sample); ASSERT_NE(texture, nullptr);
        a.inventoryItemTextures_[static_cast<std::size_t>(ItemId::Rifle)] = Texture{texture};
        a.renderProfileAsset(asset, {100, 100, 194, 112}, 56, 255, false, true, false);
    }
};

namespace {
using A = UiFinalContainersTestAccess;
class UiFinalContainersTest : public testing::Test {
protected:
    raidline::test::TemporaryDirectory saveDirectory;
    std::unique_ptr<App> app;
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    std::filesystem::path path;
    AssetInstanceId rifle{}, container{};
    const ContentRegistry &content = publishedContentRegistry();
    auto &session() { return A::session(*app); }
    ProfileState &profile() { return const_cast<ProfileState &>(session().profile()); }
    void SetUp() override {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        ASSERT_NO_THROW(saveDirectory.claim("raidline-final-containers-",
            testing::UnitTest::GetInstance()->current_test_info()->name()));
        path = saveDirectory.path();
        auto p = makeNewAlphaProfile("final-containers", content);
        p.tutorial = TutorialProgress::Complete; p.homeFounding.hintsDismissed = true;
        for (const auto &[id, asset] : p.assets.records()) if (asset.definitionId == alpha_content::rifle) { rifle = id; break; }
        ASSERT_NE(rifle, 0U);
        ASSERT_TRUE(executeInventory(p, content, InventoryEquipCommand{rifle, EquipmentSlotKind::PrimaryWeapon}, {p.revision, "container-fixture-rifle"}).succeeded);
        static_cast<void>(p.assets.create(content.item(ItemDefinitionId{"item.container.backpack_expedition"}), EquippedAssetLocation{EquipmentSlotKind::Backpack}));
        ASSERT_TRUE(validateProfileState(p, content).valid);
        ASSERT_TRUE(SaveRepository(path).save(p, content.contentVersion()).succeeded);
        app = std::make_unique<App>(); A::flow(*app).configurePersistence(path); ASSERT_TRUE(A::flow(*app).continueGame());
        A::frame(*app);
    }
    void attach(UiWindowSize size) {
        surface = SDL_CreateSurface(size.width, size.height, SDL_PIXELFORMAT_RGBA32); ASSERT_NE(surface, nullptr);
        renderer = SDL_CreateSoftwareRenderer(surface); ASSERT_NE(renderer, nullptr);
        ASSERT_TRUE(SDL_SetRenderLogicalPresentation(renderer, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX));
        A::attach(*app, renderer, size.width / 1280.0F);
    }
    void detach() {
        A::detach(*app); SDL_DestroyRenderer(renderer); SDL_DestroySurface(surface); renderer = nullptr; surface = nullptr;
    }
    void TearDown() override {
        if (renderer) detach(); app.reset(); SDL_Quit();
        ASSERT_NO_THROW(saveDirectory.cleanup());
    }
    void position(Vec2 center) {
        const auto half = session().world().player().size() / 2;
        ASSERT_TRUE(const_cast<Player &>(session().world().player()).setPosition({center.x - half, center.y - half}));
    }
    void deployAndEnterScene(bool bayStorage = false) {
        ASSERT_TRUE(A::flow(*app).deploy(MapDefinitionId{"map.raid.frontier_exchange"}));
        const auto &rooms = profile().pendingRaid->interiors;
        const auto room = std::find_if(rooms.begin(), rooms.end(), [=](const auto &r) {
            return !bayStorage || r.id == kFreightCrateSpaceId;
        });
        ASSERT_NE(room, rooms.end());
        const auto interior = *room;
        position({interior.exteriorEntrance.position.x + interior.exteriorEntrance.size.x / 2,
                  interior.exteriorEntrance.position.y + interior.exteriorEntrance.size.y / 2});
        GameplayInput input; input.interactJustPressed = true; A::flow(*app).update(input, 0);
        ASSERT_EQ(session().world().activeRaidSpaceId(), interior.id);
        for (const auto &[id, asset] : profile().assets.records())
            if (const auto *scene = std::get_if<RaidSceneContainerAssetLocation>(&asset.location);
                scene && scene->spaceId == interior.id && !session().isRaidPickBox(id) && !session().isRaidFreightCrate(id)) {
                container = id;
                break;
            }
        ASSERT_NE(container, 0U);
        position(std::get<RaidSceneContainerAssetLocation>(profile().assets.find(container)->location).position);
        A::frame(*app);
    }
    void tap(SDL_Scancode key) {
        SDL_Event event{}; event.type = SDL_EVENT_KEY_DOWN; event.key.scancode = key; event.key.down = true;
        ASSERT_TRUE(SDL_PushEvent(&event)); event.type = SDL_EVENT_KEY_UP; event.key.down = false; ASSERT_TRUE(SDL_PushEvent(&event));
        A::frame(*app);
    }
    void openRaidContainer() {
        ASSERT_TRUE(session().canOpenRaidSceneContainer(container));
        tap(SDL_SCANCODE_F); ASSERT_EQ(A::externalRaid(*app), container);
    }
    void finishSearch() {
        for (int step = 0; step < 1024 && !session().raidSearchComplete(container); ++step)
            session().advanceRaidSearch(.1F);
        ASSERT_TRUE(session().raidSearchComplete(container));
    }
    auto personalLayout() {
        std::vector<std::array<float, 4>> boxes;
        for (const auto &slot : A::projection(*app).slots)
            boxes.push_back({slot.bounds.x, slot.bounds.y, slot.bounds.w, slot.bounds.h});
        for (const auto &grid : A::projection(*app).grids) {
            if (grid.carried) boxes.push_back({grid.clip.x, grid.clip.y, grid.clip.w, grid.clip.h});
        }
        return boxes;
    }
    void drawRaidKit(bool external) {
        clear();
        const auto before = profileStateFingerprint(profile());
        ASSERT_NO_FATAL_FAILURE(A::drawRaidKit(*app));
        EXPECT_EQ(profileStateFingerprint(profile()), before);
        const auto &page = A::projection(*app);
        EXPECT_EQ(page.equipped.at(EquipmentSlotKind::Backpack), equippedAsset(profile(), EquipmentSlotKind::Backpack));
        EXPECT_EQ(page.equipped.at(EquipmentSlotKind::PrimaryWeapon), rifle);
        const auto bounds = A::bounds(*app, "stash-grid");
        int rightGrids{};
        for (const auto &grid : page.grids) {
            ASSERT_EQ(grid.container.kind, ProfileContainerKind::AssetCompartment);
            if (grid.carried) continue;
            ++rightGrids;
            EXPECT_EQ(grid.container, ProfileContainerId::compartment(container, 0));
            EXPECT_TRUE(grid.viewport.isolatedPages);
            EXPECT_FLOAT_EQ(grid.viewport.x, bounds.x);
            EXPECT_FLOAT_EQ(grid.viewport.y, bounds.y);
            EXPECT_FLOAT_EQ(grid.viewport.cellSize * grid.viewport.window.width, bounds.w);
        }
        ASSERT_EQ(rightGrids, external ? 1 : 0);
    }
    auto rightGrid() {
        const auto &grids = A::projection(*app).grids;
        return std::find_if(grids.begin(), grids.end(), [](const auto &grid) { return !grid.carried; });
    }
    void makeCorpse() {
        const auto interior = profile().pendingRaid->interiors.front();
        position({interior.interiorExit.position.x + interior.interiorExit.size.x / 2,
                  interior.interiorExit.position.y + interior.interiorExit.size.y / 2});
        GameplayInput input; input.interactJustPressed = true; A::flow(*app).update(input, 0);
        ASSERT_EQ(session().world().activeRaidSpaceId(), outdoorRaidSpaceId());
        const auto &snapshots = profile().pendingRaid->enemies;
        const auto source = std::find_if(snapshots.begin(), snapshots.end(), [](const auto &enemy) { return !enemy.sourceEnemyId.empty(); });
        ASSERT_NE(source, snapshots.end());
        const auto &actors = session().world().enemies();
        const auto actor = std::find_if(actors.begin(), actors.end(), [&](const auto &enemy) { return enemy.position().x == source->position.x && enemy.position().y == source->position.y; });
        ASSERT_NE(actor, actors.end()); static_cast<void>(const_cast<Enemy &>(*actor).takeDamage(actor->maxHealth()));
        A::flow(*app).update({}, 0.01F); container = 0;
        for (const auto &[id, asset] : profile().assets.records())
            if (const auto *body = std::get_if<RaidCorpseContainerAssetLocation>(&asset.location); body && body->deathPosition) {
                container = id; position(*body->deathPosition); break;
            }
        ASSERT_NE(container, 0U); A::frame(*app);
    }
    std::vector<Uint32> pixels(SDL_FRect bounds, float scale, bool titleMask = false,
                              SDL_Color ink = {216, 228, 224, 255}) {
        std::vector<Uint32> result;
        for (int y = static_cast<int>(bounds.y * scale); y < static_cast<int>((bounds.y + bounds.h) * scale); ++y)
            for (int x = static_cast<int>(bounds.x * scale); x < static_cast<int>((bounds.x + bounds.w) * scale); ++x) {
                Uint8 red{}, green{}, blue{}, alpha{}; EXPECT_TRUE(SDL_ReadSurfacePixel(surface, x, y, &red, &green, &blue, &alpha));
                result.push_back(titleMask ? static_cast<Uint32>(red == ink.r && green == ink.g && blue == ink.b) : (Uint32{red} << 24) | (Uint32{green} << 16) | (Uint32{blue} << 8) | alpha);
            }
        return result;
    }
    void clear() { SDL_SetRenderDrawColor(renderer, 8, 15, 20, 255); ASSERT_TRUE(SDL_RenderClear(renderer)); }
    void trace(const char *name) {
        if (const char *dir=SDL_getenv("RAIDLINE_TRACE_FRAMES"); dir && *dir) {
            const auto folder=std::filesystem::u8path(dir);
            std::filesystem::create_directories(folder);
            const auto file=(folder/name).u8string();
            ASSERT_TRUE(IMG_SavePNG(surface,reinterpret_cast<const char *>(file.c_str()))) << SDL_GetError();
        }
    }
    void empty(bool raid) {
        const auto bag = equippedAsset(profile(), EquipmentSlotKind::Backpack); ASSERT_TRUE(bag);
        const auto destination = ProfileContainerId::compartment(*bag, 0);
        std::vector<AssetInstanceId> roots;
        for (const auto *asset : assetsInContainer(profile(), ProfileContainerId::compartment(container, 0)))
            roots.push_back(asset->instanceId);
        for (const auto id : roots) {
            const auto *asset = profile().assets.find(id); ASSERT_NE(asset, nullptr);
            const auto fit = findFirstProfileFit(profile(), content, destination, content.item(asset->definitionId), asset->orientation);
            ASSERT_TRUE(fit) << "The isolated expedition bag must fit this existing container item";
            const InventoryCommand command = InventoryMoveCommand{id, 0, {destination, *fit}};
            const auto receipt = raid
                ? session().executeRaidSceneContainerInventory(container, command, "final-container-empty-" + std::to_string(id))
                : A::flow(*app).executeBaseGroundContainerInventory(container, command, "final-container-empty-" + std::to_string(id));
            ASSERT_TRUE(receipt.succeeded) << receipt.message;
        }
        EXPECT_TRUE(assetsInContainer(profile(), ProfileContainerId::compartment(container, 0)).empty());
        ASSERT_TRUE(validateProfileState(profile(), content).valid) << validateProfileState(profile(), content).message;
    }
    void matrix(const char *name, const char *title, const char *chinese, bool raid) {
        if (raid) { ASSERT_NO_FATAL_FAILURE(finishSearch()); }
        ASSERT_FALSE(assetsInContainer(profile(), ProfileContainerId::compartment(container, 0)).empty());
        ASSERT_EQ(content.item(profile().assets.find(container)->definitionId).containerCompartments.size(), 1U);
        for (const bool isEmpty : {false, true}) {
            if (isEmpty) empty(raid);
            const auto fingerprint = profileStateFingerprint(profile());
            for (const auto size : kUiWindowSizes) for (const auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
                attach(size); A::language(*app, language); const auto scale = size.width / 1280.0F;
                clear(); A::draw(*app, raid, std::nullopt); ASSERT_TRUE(SDL_RenderPresent(renderer));
                const auto left = pixels({32, 100, 754, 532}, scale);
                clear(); A::draw(*app, raid, container); ASSERT_TRUE(SDL_RenderPresent(renderer));
                EXPECT_EQ(left, pixels({32, 100, 754, 532}, scale)) << name << " must not cover the accepted loadout";
                const auto actual = pixels({808, 64, 190, 24}, scale, true);
                const auto counter = pixels({1004, 64, 136, 24}, scale, true, {164, 177, 190, 255});
                ASSERT_GT(std::count(actual.begin(), actual.end(), 1U), 10) << name;
                if (language == UiLanguage::SimplifiedChinese) EXPECT_EQ(localizeUiText(language, title), chinese);
                if (const char *directory = std::getenv("RAIDLINE_UI_FINAL_CONTAINERS_REVIEW_DIR")) {
                    std::filesystem::create_directories(directory);
                    const auto filename = std::string{name} + (isEmpty ? "-empty-" : "-filled-") + std::to_string(size.width) + "-" + uiLanguageCode(language) + ".bmp";
                    ASSERT_TRUE(SDL_SaveBMP(surface, (std::filesystem::path{directory} / filename).string().c_str()));
                }
                clear(); A::titleReference(*app, title); ASSERT_TRUE(SDL_RenderPresent(renderer));
                EXPECT_EQ(actual, pixels({808, 64, 190, 24}, scale, true)) << "real title must match an unobscured reference";
                clear(); A::counterReference(*app, language); ASSERT_TRUE(SDL_RenderPresent(renderer));
                const auto expectedCounter = pixels({1004, 64, 136, 24}, scale, true, {164, 177, 190, 255});
                ASSERT_GT(std::count(expectedCounter.begin(), expectedCounter.end(), 1U), 10);
                EXPECT_EQ(counter, expectedCounter) << "The complete compartment count 1/1 must actually paint without ellipsis";
                EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
                detach();
            }
        }
    }
};
} // namespace

TEST_F(UiFinalContainersTest, RaidFieldKitKeepsPersonalLayoutAndLivePlayerWhileSceneLootTransfersToBag) {
    ASSERT_NO_FATAL_FAILURE(deployAndEnterScene());
    ASSERT_NO_FATAL_FAILURE(attach(kUiWindowSizes.front()));
    ASSERT_NO_FATAL_FAILURE(A::enableFieldKit(*app));
    tap(SDL_SCANCODE_TAB);
    ASSERT_TRUE(A::open(*app));
    ASSERT_FALSE(A::externalRaid(*app));
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(false));
    const auto stats = A::bounds(*app, "stats");
    const auto healthy = pixels(stats, 1);
    auto &player = const_cast<Player &>(session().world().player());
    ASSERT_FALSE(player.takeDamage(5));
    const auto wounded = player.health();
    const auto slow = player.impactSlowRemaining();
    ASSERT_GT(slow, 0.f);
    A::frame(*app, .05f);
    EXPECT_LT(session().world().player().impactSlowRemaining(), slow);
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(false));
    EXPECT_NE(pixels(stats, 1), healthy);
    EXPECT_EQ(session().world().player().health(), wounded);
    const auto layout = personalLayout();
    const auto right = A::bounds(*app, "stash-grid");
    const auto unobstructed = pixels(right, 1);
    tap(SDL_SCANCODE_TAB);
    ASSERT_FALSE(A::open(*app));
    ASSERT_NO_FATAL_FAILURE(openRaidContainer());
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
    EXPECT_EQ(A::projection(*app).lootKind, FieldLootKind::Storage);
    EXPECT_EQ(personalLayout(), layout);
    EXPECT_NE(pixels(right, 1), unobstructed);

    // This area is shared with the base returns tab. A single-compartment
    // raid box cannot switch the right pane to a base inventory.
    const auto tab = A::bounds(*app, "tab-returns");
    const MousePosition tabCenter{tab.x + tab.w / 2, tab.y + tab.h / 2};
    A::eventFrame(*app, InventoryPointerEvent{InventoryPointerEventType::LeftButtonDown, tabCenter});
    A::eventFrame(*app, InventoryPointerEvent{InventoryPointerEventType::LeftButtonUp, tabCenter});
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
    EXPECT_FALSE(A::projection(*app).view.returns);
    EXPECT_EQ(A::projection(*app).view.externalCompartment, 0U);

    // Page Down / Up must target the 10 x 8 crate even over the carried pane.
    const auto carried = A::bounds(*app, "carried-clip");
    const MousePosition overBag{carried.x + carried.w / 2, carried.y + carried.h / 2};
    ASSERT_EQ(rightGrid()->viewport.pageCount(), 2);
    ASSERT_EQ(rightGrid()->viewport.page(), 0);
    ASSERT_FALSE(rightGrid()->items.empty());
    const auto firstItem = rightGrid()->items.front().id;
    const auto carriedScroll = A::projection(*app).view.chestScroll;
    for (const int delta : {1, -1}) {
        A::eventFrame(*app, InventoryNavigationEvent{overBag, delta, 0, 0});
        ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
        EXPECT_EQ(rightGrid()->viewport.pageCount(), 2);
        EXPECT_EQ(rightGrid()->viewport.page(), delta > 0 ? 1 : 0);
        trace(delta>0?"internal-page2.png":"internal-page1.png");
        for (const auto &it:rightGrid()->items) {
            const auto b=it.bounds;
            const auto c=rightGrid()->clip;
            EXPECT_GE(b.x,c.x);
            EXPECT_GE(b.y,c.y);
            EXPECT_LE(b.x+b.w,c.x+c.w+.001f);
            EXPECT_LE(b.y+b.h,c.y+c.h+.001f);
        }
        EXPECT_FLOAT_EQ(rightGrid()->clip.w,(delta > 0 ? 2.f : 8.f)*rightGrid()->viewport.cellSize);
        EXPECT_EQ(personalLayout(), layout);
        EXPECT_EQ(A::projection(*app).view.chestScroll, carriedScroll);
    }
    ASSERT_FALSE(rightGrid()->items.empty());
    EXPECT_EQ(rightGrid()->items.front().id, firstItem);
    ASSERT_FALSE(session().raidSearchKnown(firstItem));
    const auto bounds = rightGrid()->items.front().bounds;
    const auto masked = pixels(bounds, 1);
    const auto before = profileStateFingerprint(profile());
    const MousePosition center{bounds.x + bounds.w / 2, bounds.y + bounds.h / 2};
    A::eventFrame(*app, InventoryQuickTransferEvent{center});
    EXPECT_EQ(profileStateFingerprint(profile()), before);
    ASSERT_NO_FATAL_FAILURE(finishSearch());
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
    EXPECT_TRUE(session().raidSearchKnown(firstItem));
    EXPECT_NE(pixels(bounds, 1), masked);
    EXPECT_EQ(profileStateFingerprint(profile()), before);

    const auto compartment = ProfileContainerId::compartment(container, 0);
    auto remaining = assetsInContainer(profile(), compartment).size();
    ASSERT_GT(remaining, 0U);
    while (remaining) {
        const auto grid = rightGrid();
        ASSERT_FALSE(grid->items.empty());
        const auto cell = grid->items.front();
        const MousePosition point{cell.bounds.x + cell.bounds.w / 2, cell.bounds.y + cell.bounds.h / 2};
        A::eventFrame(*app, InventoryQuickTransferEvent{point});
        ASSERT_EQ(assetsInContainer(profile(), compartment).size(), remaining - 1);
        if (profile().assets.find(cell.id)) EXPECT_TRUE(assetIsCarried(profile(), cell.id));
        --remaining;
        ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
    }
    EXPECT_TRUE(rightGrid()->items.empty());
    EXPECT_EQ(rightGrid()->occupied, 0);
    EXPECT_EQ(personalLayout(), layout);
    EXPECT_EQ(session().world().player().health(), wounded);
    tap(SDL_SCANCODE_ESCAPE);
    EXPECT_FALSE(A::open(*app));
    EXPECT_FALSE(A::externalRaid(*app));
    tap(SDL_SCANCODE_TAB);
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(false));
    EXPECT_EQ(personalLayout(), layout);
    EXPECT_EQ(pixels(right, 1), unobstructed);
    EXPECT_TRUE(validateProfileState(profile(), content).valid);
}

TEST_F(UiFinalContainersTest, OrdinaryBayStorageGraysOnFirstOpenAndOnlyLabelsLastWithdrawal) {
    ASSERT_NO_FATAL_FAILURE(deployAndEnterScene(true));
    ASSERT_NO_FATAL_FAILURE(attach(kUiWindowSizes.front()));
    ASSERT_NO_FATAL_FAILURE(A::enableFieldKit(*app));
    A::language(*app, UiLanguage::SimplifiedChinese);
    const auto grayGlyphs = [&] {
        clear();
        A::drawSearch(*app);
        const auto mask = pixels({0,0,520,360}, 1, true, {177,177,171,255});
        return std::count(mask.begin(), mask.end(), 1U);
    };
    EXPECT_EQ(grayGlyphs(), 0);
    ASSERT_NO_FATAL_FAILURE(openRaidContainer());
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
    const auto counter = A::bounds(*app, "stash-count");
    const auto blank = pixels(counter, 1);
    tap(SDL_SCANCODE_ESCAPE);
    ASSERT_FALSE(A::open(*app));
    ASSERT_FALSE(session().raidSearchComplete(container));
    const auto interrupted = grayGlyphs();
    trace("ordinary-interrupted.png");
    ASSERT_GT(interrupted, 0);
    ASSERT_NO_FATAL_FAILURE(openRaidContainer());
    ASSERT_NO_FATAL_FAILURE(finishSearch());
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
    EXPECT_EQ(pixels(counter, 1), blank);
    ASSERT_NO_FATAL_FAILURE(empty(true));
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
    EXPECT_NE(pixels(counter, 1), blank);
    tap(SDL_SCANCODE_ESCAPE);
    ASSERT_FALSE(A::open(*app));
    EXPECT_GT(grayGlyphs(), interrupted);
    trace("ordinary-empty.png");
}

TEST_F(UiFinalContainersTest, KnownBagItemsHideTitlesAndKeepBottomRightUsesOrStackAndBottomCondition) {
    const auto bag = equippedAsset(profile(), EquipmentSlotKind::Backpack);
    ASSERT_TRUE(bag);
    const auto pocket = ProfileContainerId::compartment(*bag, 0);
    auto &assets = profile().assets;
    const auto add = [&](const ItemDefinitionId &id, int x, unsigned quantity = 1U) {
        return assets.create(content.item(id), StoredAssetLocation{pocket, {x, 0}}, quantity);
    };
    const auto kit = add(alpha_content::medkit, 0);
    const auto used = add(alpha_content::medkit, 1);
    assets.findMutable(used)->remainingCharges = 1;
    const auto single = add(ItemDefinitionId{"item.loot.sealed_water"}, 2);
    const auto stack = add(ItemDefinitionId{"item.loot.sealed_water"}, 3, 2);
    const auto helmet = add(alpha_content::helmet, 4);
    ++profile().revision;
    ASSERT_TRUE(validateProfileState(profile(), content).valid);
    ASSERT_NO_FATAL_FAILURE(deployAndEnterScene());
    ASSERT_NO_FATAL_FAILURE(attach(kUiWindowSizes.front()));
    ASSERT_NO_FATAL_FAILURE(A::loadInventoryArt(*app));
    ASSERT_NO_FATAL_FAILURE(A::enableFieldKit(*app));
    tap(SDL_SCANCODE_TAB);
    const auto cell = [&](AssetInstanceId id) -> SDL_FRect {
        for (const auto &grid : A::projection(*app).grids)
            for (const auto &item : grid.items)
                if (item.id == id) return item.bounds;
        return {};
    };
    const auto ink = [&](SDL_FRect rect, SDL_Color color = {240,229,205,255}) {
        const auto mask = pixels(rect, 1, true, color);
        return std::count(mask.begin(), mask.end(), 1U);
    };
    const auto number = [&](SDL_FRect b) {
        return pixels({b.x+b.w-12, b.y+b.h-16, 12, 15}, 1, true, {240,229,205,255});
    };
    for (const auto language : {UiLanguage::SimplifiedChinese, UiLanguage::English}) {
        A::language(*app, language);
        ASSERT_NO_FATAL_FAILURE(drawRaidKit(false));
        trace(language==UiLanguage::SimplifiedChinese
            ? "known-bag-zh.png" : "known-bag-en.png");
        for (auto id : {kit, used, single, stack, helmet}) {
            const auto b = cell(id);
            ASSERT_GE(b.w, 32.F);
            // No permanent item name in either language. The stack and
            // durability assertions below also guard against a blank panel.
            EXPECT_EQ(ink({b.x+1,b.y,b.w-2,14}), 0);
        }
        const auto oneUse = number(cell(used)), twoBottles = number(cell(stack));
        EXPECT_GT(std::count(oneUse.begin(), oneUse.end(), 1U), 0);
        EXPECT_GT(std::count(twoBottles.begin(), twoBottles.end(), 1U), 0);
        EXPECT_NE(number(cell(kit)), oneUse);
        EXPECT_NE(number(cell(single)), twoBottles);
        const auto h = cell(helmet);
        EXPECT_EQ(ink({h.x+h.w*.5F, h.y+h.h*.5F, h.w*.5F, 14}), 0);
        EXPECT_GT(ink({h.x, h.y+h.h-4, h.w, 4}, {134,160,153,255}), 0);
        const auto grid = A::projection(*app).grids.front().clip;
        EXPECT_EQ(ink({grid.x+grid.w+12, grid.y, 116, 48}, {235,222,196,255}), 0);
    }
}

TEST_F(UiFinalContainersTest, TownKitRechecksShelfAndReturnsOnlyTheDraggedStack) {
    app=std::make_unique<App>();
    auto &flow=A::flow(*app);
    std::filesystem::create_directories(path/"town");
    flow.configurePersistence(path/"town");
    ASSERT_TRUE(flow.startNewGame("kit-town",true,kFixedHomeTownLayout));
    const auto stand=[&](Vec2 center) {
        const auto size=flow.baseWorld().playerSize();
        ASSERT_TRUE(flow.baseWorld().restorePlayerBody(
            {center.x-size.x*.5F,center.y-size.y*.5F},{1,0},0,0));
    };
    const auto inspect=[&] {
        BaseInput input{};
        input.interactPressed=true;
        for (int i=0;i<16;++i) {
            input.interactJustPressed=!i;
            flow.updateBase(input,.05F);
        }
        flow.updateBase({},.05F);
    };
    const auto *shop=findHomeTownRoom("food");
    ASSERT_NE(shop,nullptr);
    stand(shop->doors.front().outdoorPoint);
    inspect();
    ASSERT_EQ(flow.baseWorld().townRoom(),shop);
    stand(townSupplyPoint(0));
    ASSERT_EQ(flow.townSupplyTarget(),0);
    ASSERT_NO_FATAL_FAILURE(attach(kUiWindowSizes.front()));
    ASSERT_NO_FATAL_FAILURE(A::loadInventoryArt(*app));
    ASSERT_NO_FATAL_FAILURE(A::enableFieldKit(*app));
    A::language(*app,UiLanguage::SimplifiedChinese);
    tap(SDL_SCANCODE_TAB);
    ASSERT_TRUE(A::open(*app));
    EXPECT_FALSE(A::supplyCell(*app));
    tap(SDL_SCANCODE_TAB);
    inspect();
    tap(SDL_SCANCODE_TAB);
    clear();
    ASSERT_NO_FATAL_FAILURE(A::drawTownKit(*app));
    const auto left=A::supplyCell(*app);
    ASSERT_TRUE(left && left->stocked);
    ASSERT_EQ(left->index,0);
    ASSERT_EQ(left->item->definitionId.value(),townSupplyItemId(0));
    const auto image=pixels(left->bounds,1);
    trace("town-kit-stocked.png");
    const MousePosition shelf{left->bounds.x+18,left->bounds.y+24};
    const auto send=[&](InventoryPointerEventType type,MousePosition p) {
        A::eventFrame(*app,InventoryPointerEvent{type,p});
    };
    using Pointer=InventoryPointerEventType;
    send(Pointer::LeftButtonDown,shelf);
    send(Pointer::LeftButtonUp,shelf);
    ASSERT_EQ(profile().homeFounding.town.supply.remaining[0],0);
    const auto taken=profileStateFingerprint(profile());
    send(Pointer::LeftButtonUp,shelf);
    EXPECT_EQ(profileStateFingerprint(profile()),taken);
    clear();
    ASSERT_NO_FATAL_FAILURE(A::drawTownKit(*app));
    ASSERT_TRUE(A::supplyCell(*app));
    EXPECT_FALSE(A::supplyCell(*app)->stocked);
    EXPECT_NE(image,pixels(left->bounds,1));
    trace("town-kit-empty.png");
    const auto owner=equippedAsset(profile(),EquipmentSlotKind::Backpack);
    ASSERT_TRUE(owner);
    const auto bag=ProfileContainerId::compartment(*owner,0);
    const auto first=profileAssetAtCell(profile(),content,bag,{0,0});
    ASSERT_TRUE(first);
    tap(SDL_SCANCODE_TAB);
    stand(townSupplyPoint(1));
    inspect();
    tap(SDL_SCANCODE_TAB);
    clear();
    ASSERT_NO_FATAL_FAILURE(A::drawTownKit(*app));
    ASSERT_TRUE(A::supplyCell(*app) && A::supplyCell(*app)->index==1);
    const auto &grids=A::projection(*app).grids;
    const auto grid=std::find_if(grids.begin(),grids.end(),[&](const auto &g){return g.container==bag;});
    ASSERT_NE(grid,grids.end());
    const auto b=grid->viewport.bounds({1,0},{1,1});
    const MousePosition second{b.x+b.width*.5F,b.y+b.height*.5F};
    ASSERT_FALSE(profileAssetAtCell(profile(),content,bag,{1,0}));
    send(Pointer::LeftButtonDown,shelf);
    send(Pointer::Motion,second);
    ASSERT_EQ(A::phase(*app),InventoryPointerPhase::Dragging);
    const auto pending=profileStateFingerprint(profile());
    stand(townSupplyPoint(0));
    send(Pointer::LeftButtonUp,second);
    EXPECT_EQ(profileStateFingerprint(profile()),pending);
    stand(townSupplyPoint(1));
    send(Pointer::LeftButtonDown,shelf);
    send(Pointer::Motion,second);
    send(Pointer::LeftButtonUp,second);
    const auto next=profileAssetAtCell(profile(),content,bag,{1,0});
    ASSERT_TRUE(next);
    ASSERT_NE(next,first);
    ASSERT_EQ(profile().homeFounding.town.supply.remaining[1],0);
    clear();
    ASSERT_NO_FATAL_FAILURE(A::drawTownKit(*app));
    trace("town-kit-two-stacks.png");
    send(Pointer::LeftButtonDown,second);
    send(Pointer::Motion,shelf);
    send(Pointer::LeftButtonUp,shelf);
    EXPECT_NE(profile().assets.find(*first),nullptr);
    EXPECT_EQ(profile().assets.find(*next),nullptr);
    EXPECT_EQ(profile().homeFounding.town.supply.remaining[1],1);
    EXPECT_EQ(profile().homeFounding.town.supply.remaining[0],0);
    EXPECT_TRUE(validateProfileState(profile(),content).valid);
}

TEST_F(UiFinalContainersTest, RaidFieldKitRevokesCorpseDragBeforeQueuedDropWhenOutOfRange) {
    ASSERT_NO_FATAL_FAILURE(deployAndEnterScene());
    ASSERT_NO_FATAL_FAILURE(makeCorpse());
    ASSERT_NO_FATAL_FAILURE(attach(kUiWindowSizes.back()));
    ASSERT_NO_FATAL_FAILURE(A::enableFieldKit(*app));
    ASSERT_NO_FATAL_FAILURE(openRaidContainer());
    ASSERT_NO_FATAL_FAILURE(finishSearch());
    ASSERT_NO_FATAL_FAILURE(drawRaidKit(true));
    EXPECT_EQ(A::projection(*app).lootKind, FieldLootKind::PersonalEffects);
    const auto source = rightGrid();
    ASSERT_FALSE(source->items.empty());
    const auto item = source->items.front();
    const MousePosition from{item.bounds.x + source->viewport.cellSize / 2, item.bounds.y + source->viewport.cellSize / 2};
    const auto &grids = A::projection(*app).grids;
    const auto bag = equippedAsset(profile(), EquipmentSlotKind::Backpack);
    ASSERT_TRUE(bag);
    const auto target = std::find_if(grids.begin(), grids.end(), [&](const auto &grid) {
        return grid.container == ProfileContainerId::compartment(*bag, 0);
    });
    ASSERT_NE(target, grids.end());
    const MousePosition to{target->clip.x + target->viewport.cellSize / 2, target->clip.y + target->viewport.cellSize / 2};
    A::eventFrame(*app, InventoryPointerEvent{InventoryPointerEventType::LeftButtonDown, from});
    A::eventFrame(*app, InventoryPointerEvent{InventoryPointerEventType::Motion, to});
    ASSERT_EQ(A::phase(*app), InventoryPointerPhase::Dragging);
    const auto death = std::get<RaidCorpseContainerAssetLocation>(profile().assets.find(container)->location).deathPosition;
    ASSERT_TRUE(death);
    position({death->x + (death->x > 400 ? -300.f : 300.f), death->y});
    ASSERT_FALSE(session().raidSceneContainerAvailable(container));
    A::eventFrame(*app, InventoryPointerEvent{InventoryPointerEventType::LeftButtonUp, to});
    EXPECT_EQ(A::phase(*app), InventoryPointerPhase::Idle);
    EXPECT_FALSE(A::open(*app));
    EXPECT_FALSE(A::externalRaid(*app));
    const auto *retained = profile().assets.find(item.id);
    ASSERT_NE(retained, nullptr);
    EXPECT_EQ(std::get<StoredAssetLocation>(retained->location).container, ProfileContainerId::compartment(container, 0));
    EXPECT_FALSE(assetIsCarried(profile(), item.id));
}

TEST_F(UiFinalContainersTest, RealSceneStorageFilledAndEmptyRenderWithoutCoveringLoadoutAtEverySizeAndLanguage) {
    deployAndEnterScene(); openRaidContainer(); matrix("scene", "SCENE STORAGE", "场景储物箱", true);
}

TEST_F(UiFinalContainersTest, RealCorpseFilledAndEmptyRenderWithoutCoveringLoadoutAtEverySizeAndLanguage) {
    deployAndEnterScene(); makeCorpse(); openRaidContainer(); matrix("corpse", "CORPSE", "尸体", true);
}

TEST_F(UiFinalContainersTest, BaseGroundStorageFilledAndEmptyUsesOriginalAccessAndPaintsEverySizeAndLanguage) {
    auto &world = A::flow(*app).baseWorld();
    const Vec2 center{world.playerPosition().x + world.playerSize().x / 2, world.playerPosition().y + world.playerSize().y / 2};
    container = profile().assets.create(content.item(ItemDefinitionId{"item.container.base_storage_crate"}),
        BaseGroundAssetLocation{RegionalBaseSiteDefinitionId{world.siteDefinitionId()}, {center.x + 40, center.y}});
    static_cast<void>(profile().assets.create(content.item(alpha_content::ammunition), StoredAssetLocation{ProfileContainerId::compartment(container, 0), {0, 0}}, 12));
    ++profile().revision;
    ASSERT_TRUE(validateProfileState(profile(), content).valid);
    ASSERT_TRUE(A::flow(*app).queryBaseGroundContainerAccess(container).canCommit);
    A::openBase(*app, container); ASSERT_EQ(A::externalBase(*app), container);
    matrix("base-ground", "BASE GROUND CONTAINER", "基地地面容器", false);
}

TEST_F(UiFinalContainersTest, ProductionAssetDrawingRetainsWideImageAspectAtEveryPublishedWindowSize) {
    const auto fingerprint = profileStateFingerprint(profile());
    for (const auto size : kUiWindowSizes) {
        attach(size); clear(); A::probe(*app, *profile().assets.find(rifle)); ASSERT_TRUE(SDL_RenderPresent(renderer));
        const auto scale = size.width / 1280.0F;
        int left = size.width, right = 0, top = size.height, bottom = 0;
        for (int y = static_cast<int>(100 * scale); y < static_cast<int>(212 * scale); ++y)
            for (int x = static_cast<int>(100 * scale); x < static_cast<int>(294 * scale); ++x) {
                Uint8 red{}, green{}, blue{}, alpha{}; ASSERT_TRUE(SDL_ReadSurfacePixel(surface, x, y, &red, &green, &blue, &alpha));
                if (red > 240 && green < 10 && blue < 10) { left = std::min(left, x); right = std::max(right, x); top = std::min(top, y); bottom = std::max(bottom, y); }
            }
        ASSERT_GT(right, left); ASSERT_GT(bottom, top);
        EXPECT_NEAR(static_cast<float>(right - left + 1) / (bottom - top + 1), 3.0F, 0.08F);
        EXPECT_GT(top, static_cast<int>(110 * scale)); EXPECT_LT(bottom, static_cast<int>(202 * scale));
        EXPECT_EQ(profileStateFingerprint(profile()), fingerprint); detach();
    }
}

#include "test_software_render_target.h"
#include "test_temp_directory.h"
#include "app.h"
#include "app_inventory_layout.h"
#include "authored_player_sprite.h"
#include "ui_app_persistence_wait.h"
#include "alpha_content_ids.h"
#include "ui_pixel_font.h"
#include <gtest/gtest.h>
#include <array>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <fstream>
#include <vector>
#include <SDL3_image/SDL_image.h>

struct InventoryPresentationUiTestAccess
{
    static auto &flow(App &a) { return a.gameFlow_; }
    static auto &view(App &a) { return a.profilePresentation_; }
    static auto &gesture(App &a) { return a.profileInventoryInteraction_; }
    static auto menu(App &a) { return a.profileContextMenu_; }
    static void event(App &a, InventoryUiEvent e)
    {
        a.handleProfileInventoryUiEvent(e, false);
        wait(a);
    }
    static void raidEvent(App &a, InventoryUiEvent e)
    {
        a.handleProfileInventoryUiEvent(e, true);
        wait(a);
    }
    static void right(App &a, MousePosition p)
    {
        a.handleProfileRightClick(p, false);
    }
    static void open(App &a)
    {
        a.inventoryOverlayState_.openContainerInventory();
        a.profilePresentationProfileId_ = a.gameSession_.profile().profileId;
    }
    static void cancel(App &a) { a.handleInventoryCancel(); }
    static void close(App &a) { a.closeInventory(); }
    static void hover(App &a, float dt)
    {
        a.updateProfilePresentationHover(dt);
    }
    static void frame(App &a)
    {
        a.processEvents();
        a.update(0);
        a.input_.endFrame();
        wait(a);
    }
    static void wait(App &a)
    {
        ASSERT_TRUE(raidline::test::waitForUiAppPersistence(a.gameSession_,
            [&] { return a.profileUiBusy() || bool(a.pendingInventoryBarrierAction_); },
            [&] { a.processEvents(); a.update(0); a.input_.endFrame(); }));
    }
    static bool isOpen(const App &a)
    {
        return a.inventoryOverlayState_.isOpen();
    }
    static void attach(App &a, SDL_Renderer *r)
    {
        a.renderer_ = r;
        ASSERT_TRUE(a.uiTextRenderer_.initialize(r));
    }
    static void detach(App &a)
    {
        a.fieldKit_.reset();
        for (auto &t : a.inventoryItemTextures_)
            t.reset();
        a.playerAtlas_.reset();a.uiTextRenderer_.shutdown();
        a.renderer_ = nullptr;
    }
    static void draw(App &a, UiLanguage language)
    {
        a.uiTextRenderer_.setLanguage(language);
        a.renderProfileInventory(true, false);
    }
    static void attachFieldKit(App &a)
    {
        const auto assets = std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets";
        a.fieldKit_ = UiFieldCanvas::create(a.renderer_, assets);
        ASSERT_NE(a.fieldKit_, nullptr);
        ASSERT_TRUE(a.uiTextRenderer_.loadPixelFont(assets / UiPixelFont::asset));
    }
    static void walkAcrossBoundary(App &a, bool returning)
    {
        auto &world = flow(a).baseWorld();
        BaseInput input;
        input.moveDown = !returning;
        input.moveUp = returning;
        for (int i = 0; i < 30 && world.canAccessStash() != returning; ++i)
            static_cast<void>(world.update(input, .1f));
        ASSERT_EQ(world.canAccessStash(), returning);
    }
    static void reopenAcrossBoundary(App &a, bool returning)
    {
        close(a);
        wait(a);
        ASSERT_FALSE(isOpen(a));
        a.updateFieldKitMotion(a.fieldKitReducedMotion_ ? 0.f : .28f);
        EXPECT_FLOAT_EQ(a.fieldKitOpenProgress_, 0.f);
        ASSERT_NO_FATAL_FAILURE(walkAcrossBoundary(a, returning));
        if (returning) open(a);
        else a.inventoryOverlayState_.openPlayerInventory();
    }
    static void syncAccess(App &a) { a.syncFieldKitAccess(); }
    static bool acceptsStash(App &a) { return a.profileStashInteractive(); }
    static void reduceMotion(App &a) { a.fieldKitReducedMotion_ = true; }
    static float progress(const App &a) { return a.fieldKitOpenProgress_; }
    static void advanceMotion(App &a, float dt) { a.updateFieldKitMotion(dt); }
    static const auto &projection(const App &a) { return a.fieldKitProjection_; }
    static UiFieldCanvas &canvas(App &a) { return *a.fieldKit_; }
    static void drawFieldKit(App &a, float dt)
    {
        const bool stash = a.inventoryOverlayState_.showsExternalContainer();
        a.updateFieldKitMotion(dt);
        ASSERT_TRUE(SDL_RenderClear(a.renderer_));
        a.renderProfileInventory(stash, false);
        ASSERT_TRUE(SDL_RenderPresent(a.renderer_));
        ASSERT_TRUE(a.fieldKitActive());
        EXPECT_EQ(a.fieldKitProjection_.includeStash, stash);
    }
    static void texture(App &a, SDL_Texture *texture)
    {
        a.inventoryItemTextures_[static_cast<std::size_t>(ItemId::Rifle)] =
            Texture{texture};
    }
    static void trimmedTexture(App &a,Texture texture)
    {
        a.inventoryItemTextures_[static_cast<std::size_t>(ItemId::Rifle)]=std::move(texture);
    }
    static void drawAsset(App &a, const AssetRecord &asset, Uint8 alpha = 255)
    {
        a.renderProfileAsset(asset, {100, 100, 194, 112}, 64, alpha, false);
    }
    static const auto &message(App &a) { return a.uiMessage_; }
    static void box(App &a, SDL_FRect bounds)
    {
        a.uiTextRenderer_.renderBox(a.renderer_, bounds, "SHOULD STAY CLIPPED");
    }
    static void loadInventoryArt(App &a)
    {
        const auto assets=std::filesystem::path{__FILE__}.parent_path().parent_path()/"assets";
        for(std::size_t i=0;i<itemCount();++i)
        {
            const auto &definition=publishedContentRegistry().item(legacyItemDefinitionId(static_cast<ItemId>(i)));
            a.inventoryItemTextures_[i]=loadInventoryTexture(a.renderer_,assets/definition.inventoryTexturePath);
            ASSERT_TRUE(a.inventoryItemTextures_[i].valid())<<definition.inventoryTexturePath;
        }
        a.playerAtlas_=loadPlayerAtlas(a.renderer_, assets);
        ASSERT_TRUE(a.playerAtlas_.valid());
    }
    static Texture &motionAtlas(App &a) { return a.playerAtlas_; }
    static void drawMotion(App &a, PlayerMotionFrame frame)
    {
        a.renderPlayerAvatar({100.25F, 160.25F}, {32, 32}, frame, false);
    }
    static void drawStandingPreview(App &a, const SDL_FRect &bounds)
    {
        a.renderPlayerPreview(bounds);
    }
};
namespace
{
using A = InventoryPresentationUiTestAccess;
class InventoryPresentationUiTest : public testing::Test
{
  protected:
    raidline::test::TemporaryDirectory temporary{"raidline-inventory-presentation-"};
    const std::filesystem::path &path = temporary.path();
    std::unique_ptr<App> app;
    AssetInstanceId rifle{}, bag{}, loot{};
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    auto &session() { return A::flow(*app).gameSession(); }
    const auto &profile() { return session().profile(); }
    void SetUp() override
    {
        ASSERT_TRUE(SDL_Init(SDL_INIT_EVENTS));
        const auto &c = publishedContentRegistry();
        auto p = makeNewAlphaProfile("inventory-presentation", c);
        // Keep the UI coordinates independent of starter-pack packing order.
        // These three explicit assets are the complete isolated fixture.
        p.assets = AssetRegistry{};
        rifle = p.assets.create(
            c.item(alpha_content::rifle),
            StoredAssetLocation{ProfileContainerId::stash(), {2, 3}});
        bag = p.assets.create(
            c.item(ItemDefinitionId{"item.container.backpack_expedition"}),
            EquippedAssetLocation{EquipmentSlotKind::Backpack});
        loot = p.assets.create(
            c.item(alpha_content::ammunition),
            StoredAssetLocation{ProfileContainerId::compartment(bag, 0),
                                {8, 5}},
            20);
        ASSERT_TRUE(validateProfileState(p, c).valid)
            << validateProfileState(p, c).message;
        ASSERT_TRUE(SaveRepository{path}.save(p, c.contentVersion()).succeeded);
        app = std::make_unique<App>();
        A::flow(*app).configurePersistence(path);
        ASSERT_TRUE(A::flow(*app).continueGame());
        A::frame(*app);
        A::open(*app);
    }
    void TearDown() override
    {
        if (app)
            A::detach(*app);
        raidline::test::destroySoftwareRenderTarget(surface, renderer);
        app.reset();
        SDL_Quit();
    }
    void pointer(InventoryPointerEventType type, MousePosition p)
    {
        A::event(*app, InventoryPointerEvent{type, p});
    }
    void click(MousePosition p)
    {
        pointer(InventoryPointerEventType::LeftButtonDown, p);
        pointer(InventoryPointerEventType::LeftButtonUp, p);
    }
    void page(int delta)
    {
        A::event(*app, InventoryNavigationEvent{{836.0F, 138.5F}, delta, 0, 0});
    }
    void reload(ProfileState p)
    {
        ASSERT_TRUE(SaveRepository{path}.save(
            p, publishedContentRegistry().contentVersion()).succeeded);
        app = std::make_unique<App>();
        A::flow(*app).configurePersistence(path);
        ASSERT_TRUE(A::flow(*app).continueGame());
        A::frame(*app);
        A::open(*app);
    }
    void render(int width = 1280, int height = 720)
    {
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, renderer, width, height)) << SDL_GetError();
        A::attach(*app, renderer);
        const auto v = UiViewport::fromWindow(width, height);
        SDL_SetRenderScale(renderer, v.scale, v.scale);
    }
};
TEST_F(InventoryPresentationUiTest, ReopeningFieldKitUsesCurrentAccessFromFirstFrameWithoutMovingCarriedCells)
{
    auto prepared = profile();
    static_cast<void>(prepared.assets.create(
        publishedContentRegistry().item(ItemDefinitionId{"item.container.chest_rig_assault"}),
        EquippedAssetLocation{EquipmentSlotKind::ChestRig}));
    reload(std::move(prepared));
    render();
    ASSERT_NO_FATAL_FAILURE(A::attachFieldKit(*app));
    const auto layout = [&] {
        std::vector<std::array<float, 4>> boxes;
        const auto &page = A::projection(*app);
        for (const auto &slot : page.slots)
            boxes.push_back({slot.bounds.x, slot.bounds.y, slot.bounds.w, slot.bounds.h});
        for (const auto &grid : page.grids) {
            if (!grid.carried) continue;
            boxes.push_back({grid.clip.x, grid.clip.y, grid.clip.w, grid.clip.h});
            for (const auto &item : grid.items)
                boxes.push_back({item.bounds.x, item.bounds.y, item.bounds.w, item.bounds.h});
        }
        return boxes;
    };
    A::drawFieldKit(*app, .38f);
    const auto initial = layout();
    ASSERT_EQ(initial.size(), 11u); // Eight slots, rig, backpack and one carried item.
    EXPECT_EQ(initial[8], (std::array<float, 4>{351, 229, 180, 144}));
    EXPECT_EQ(initial[9], (std::array<float, 4>{351, 440, 288, 192}));
    ASSERT_EQ(A::projection(*app).grids.size(), 3u);
    ASSERT_FLOAT_EQ(A::progress(*app), 1.f);
    for (bool returning : {false, true}) {
        ASSERT_NO_FATAL_FAILURE(A::reopenAcrossBoundary(*app, returning));
        A::drawFieldKit(*app, 1.f / 60.f);
        EXPECT_EQ(A::acceptsStash(*app), returning);
        EXPECT_EQ(A::projection(*app).grids.size(), returning ? 3u : 2u);
        EXPECT_GT(A::progress(*app), 0.f);
        EXPECT_LT(A::progress(*app), 1.f);
        EXPECT_EQ(layout(), initial);
        A::drawFieldKit(*app, .36f);
        EXPECT_FLOAT_EQ(A::progress(*app), 1.f);
        EXPECT_EQ(A::projection(*app).grids.size(), returning ? 3u : 2u);
        EXPECT_EQ(layout(), initial);
    }
}

TEST_F(InventoryPresentationUiTest, FieldKitRollKeepsSixtyPercentSpeedAcrossRefreshRates)
{
    render();
    ASSERT_NO_FATAL_FAILURE(A::attachFieldKit(*app));
    // At 0.6x, 220 ms and 160 ms span exactly 22 and 16 steps at 60 Hz.
    for (const int hz : {60, 120, 180}) {
        SCOPED_TRACE(hz);
        const float dt = 1.f / hz;
        const int opening = 22 * hz / 60;
        const int closing = 16 * hz / 60;
        A::open(*app);
        ASSERT_FLOAT_EQ(A::progress(*app), 0.f);
        for (int i = 1; i < opening; ++i) {
            A::advanceMotion(*app, dt);
            EXPECT_NEAR(A::progress(*app), float(i) / opening, 1e-5f);
        }
        A::advanceMotion(*app, dt);
        ASSERT_FLOAT_EQ(A::progress(*app), 1.f);
        A::close(*app);
        ASSERT_NO_FATAL_FAILURE(A::wait(*app));
        ASSERT_FALSE(A::isOpen(*app));
        for (int i = 1; i < closing; ++i) {
            A::advanceMotion(*app, dt);
            EXPECT_NEAR(A::progress(*app), 1.f - float(i) / closing, 1e-5f);
        }
        A::advanceMotion(*app, dt);
        ASSERT_FLOAT_EQ(A::progress(*app), 0.f);
    }
}

TEST_F(InventoryPresentationUiTest, FieldKitAdditionalSamplesPreserveSimulationAndRestorePixels)
{
    render();
    ASSERT_NO_FATAL_FAILURE(A::attachFieldKit(*app));
    ASSERT_TRUE(SDL_SetRenderLogicalPresentation(renderer,1280,720,SDL_LOGICAL_PRESENTATION_STRETCH));
    auto &canvas = A::canvas(*app);
    A::advanceMotion(*app, 11.f / 60.f);
    const float phase = A::progress(*app);
    const auto revision = profile().revision;
    const bool stash = A::acceptsStash(*app);
    SDL_Texture *target = SDL_GetRenderTarget(renderer);
    ASSERT_TRUE(canvas.beginFoldFrame());
    ASSERT_TRUE(SDL_SetRenderDrawColor(renderer,10,20,30,255));
    ASSERT_TRUE(SDL_RenderClear(renderer));
    ASSERT_TRUE(canvas.drawSheet(true,stash,phase,[] {}));
    // An opaque mark rendered after the page must survive every replay.
    const SDL_FRect marker{20,320,10,10};
    ASSERT_TRUE(SDL_SetRenderDrawColor(renderer,188,123,56,255));
    ASSERT_TRUE(SDL_RenderFillRect(renderer,&marker));
    ASSERT_TRUE(canvas.endFoldFrame(phase));
    ASSERT_EQ(SDL_GetRenderTarget(renderer),target);
    const auto frame = [&] {
        EXPECT_TRUE(SDL_FlushRenderer(renderer));
        const auto *bytes = static_cast<const Uint8 *>(surface->pixels);
        return std::vector<Uint8>(bytes,bytes + surface->pitch*surface->h);
    };
    const auto original = frame();
    ASSERT_TRUE(canvas.replayFold(fieldKitFoldProgress(phase,true,1.f/120.f)));
    const auto middle = frame();
    EXPECT_NE(middle,original);
    const auto offset = 325*surface->pitch + 25*4;
    EXPECT_EQ(middle[offset],188);
    ASSERT_TRUE(canvas.replayFold(phase));
    EXPECT_EQ(frame(),original);
    EXPECT_EQ(SDL_GetRenderTarget(renderer),target);
    EXPECT_FLOAT_EQ(A::progress(*app),phase);
    EXPECT_EQ(profile().revision,revision);
    EXPECT_EQ(A::acceptsStash(*app),stash);
}

TEST_F(InventoryPresentationUiTest, ReducedMotionFieldKitOpensImmediatelyAndRejectsStaleStashHits)
{
    render();
    ASSERT_NO_FATAL_FAILURE(A::attachFieldKit(*app));
    A::reduceMotion(*app);
    A::drawFieldKit(*app, 0);
    ASSERT_FLOAT_EQ(A::progress(*app), 1.f);
    const auto fingerprint = profileStateFingerprint(profile());
    const MousePosition stashItem{958, 338}, nextPage{1200, 589};
    A::right(*app, stashItem);
    ASSERT_TRUE(A::menu(*app));
    ASSERT_EQ(A::menu(*app)->instanceId, rifle);
    A::cancel(*app);
    click(nextPage);
    ASSERT_EQ(A::view(*app).originFor(ProfileContainerId::stash()), (GridPosition{8, 0}));
    ASSERT_NO_FATAL_FAILURE(A::reopenAcrossBoundary(*app, false));
    A::drawFieldKit(*app, 0);
    ASSERT_FLOAT_EQ(A::progress(*app), 1.f);
    EXPECT_FALSE(A::acceptsStash(*app));
    const auto &grids = A::projection(*app).grids;
    ASSERT_EQ(grids.size(), 1u);
    ASSERT_TRUE(grids.front().carried);
    ASSERT_EQ(grids.front().items.size(), 1u);
    const auto item = grids.front().items.front();
    ASSERT_EQ(item.id, loot);
    click(nextPage);
    page(1);
    EXPECT_EQ(A::view(*app).originFor(ProfileContainerId::stash()), (GridPosition{}));
    A::right(*app, stashItem);
    EXPECT_FALSE(A::menu(*app));
    pointer(InventoryPointerEventType::LeftButtonDown, {item.bounds.x + 5, item.bounds.y + 5});
    pointer(InventoryPointerEventType::Motion, {870, 201});
    ASSERT_TRUE(A::gesture(*app).activeDragVisual());
    EXPECT_FALSE(A::gesture(*app).hoveredTarget());
    pointer(InventoryPointerEventType::LeftButtonUp, {870, 201});
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}

TEST_F(InventoryPresentationUiTest, OpenFieldKitSwitchesStashImmediatelyAtBoundaryAndCancelsStaleDrag)
{
    render();
    ASSERT_NO_FATAL_FAILURE(A::attachFieldKit(*app));
    A::drawFieldKit(*app, .38f);
    const auto startingProfile = profile();
    const auto original = profileStateFingerprint(profile());
    const auto bagBox = A::projection(*app).grids.back().clip;
    pointer(InventoryPointerEventType::LeftButtonDown, {958, 338});
    pointer(InventoryPointerEventType::Motion, {966, 356});
    ASSERT_TRUE(A::gesture(*app).activeDragVisual());

    for (bool returning : {false, true}) {
        ASSERT_NO_FATAL_FAILURE(A::walkAcrossBoundary(*app, returning));
        A::syncAccess(*app);
        EXPECT_FALSE(A::gesture(*app).pointerGestureActive());
        EXPECT_FALSE(A::gesture(*app).hoveredTarget());
        A::drawFieldKit(*app, 0);
        EXPECT_FLOAT_EQ(A::progress(*app), 1.f);
        EXPECT_EQ(A::acceptsStash(*app), returning);
        ASSERT_EQ(A::projection(*app).grids.size(), returning ? 2u : 1u);
        const auto after = A::projection(*app).grids.back().clip;
        EXPECT_EQ(after.x, bagBox.x);
        EXPECT_EQ(after.y, bagBox.y);
        A::right(*app, {958, 338});
        EXPECT_EQ(A::menu(*app).has_value(), returning);
    }
    EXPECT_EQ(profileStateFingerprint(profile()), original);
    A::close(*app);
    EXPECT_FALSE(A::menu(*app));
    A::wait(*app);
    ASSERT_FALSE(A::isOpen(*app));
    A::advanceMotion(*app, .06f);
    const float closing = A::progress(*app);
    EXPECT_NEAR(closing, 1.f - .06f * .6f / .16f, 1e-5f);
    EXPECT_FALSE(A::acceptsStash(*app));
    A::open(*app);
    A::drawFieldKit(*app, .02f);
    EXPECT_NEAR(A::progress(*app), closing + .02f * .6f / .22f, 1e-5f);
    EXPECT_TRUE(A::acceptsStash(*app));
    EXPECT_FALSE(A::menu(*app));
    // Closing persists the walk. The only changes allowed in this profile
    // are the current position and facing, both from the live world.
    auto expected = startingProfile;
    ASSERT_TRUE(expected.basePlayerEffects);
    const auto &world = A::flow(*app).baseWorld();
    expected.basePlayerEffects->playerPosition = world.playerPosition();
    expected.basePlayerEffects->facingDirection = world.playerFacingDirection();
    EXPECT_EQ(profileStateFingerprint(profile()), profileStateFingerprint(expected));
}

TEST_F(InventoryPresentationUiTest, AuthoredWorldFramesMatchBothAtlasDirectionsAtTheOriginalFootAnchor)
{
    render();
    auto &atlas = A::motionAtlas(*app);
    const auto assets = std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets";
    atlas = loadPlayerAtlas(renderer, assets);
    ASSERT_TRUE(atlas.valid());
    const std::array<std::pair<PlayerMotionClip, int>, 6> clips{{
        {PlayerMotionClip::Idle, 1}, {PlayerMotionClip::Walk, 8},
        {PlayerMotionClip::Run, 6}, {PlayerMotionClip::StandToRun, 3},
        {PlayerMotionClip::WalkToRunNear, 8}, {PlayerMotionClip::WalkToRunFar, 8}}};
    // At this fractional simulation position the old standing foot ends at y=210.
    // Compare pixel-for-pixel against the file layout, including the transparent border.
    for (const bool left : {false, true})
        for (std::size_t row = 0; row < clips.size(); ++row)
            for (int column = 0; column < clips[row].second; ++column)
            {
                SCOPED_TRACE(testing::Message() << "left=" << left << " row=" << row << " column=" << column);
                ASSERT_TRUE(SDL_SetRenderDrawColor(renderer, 2, 3, 4, 255));
                ASSERT_TRUE(SDL_RenderClear(renderer));
                // Last two rows pack one pair per entry pose, in walk order.
                const auto index = static_cast<std::size_t>(row >= 4 ? column % 2 : column);
                const auto phase = static_cast<std::uint8_t>(row >= 4 ? column / 2 : 0);
                A::drawMotion(*app, {clips[row].first, index, left, phase});
                const SDL_FRect source{64.0F * column, 64.0F * (row + (left ? 6U : 0U)), 64, 64};
                const SDL_FRect expected{191, 125, 90, 90}; // 120 px right of the avatar.
                ASSERT_TRUE(SDL_RenderTexture(renderer, atlas.get(), &source, &expected));
                ASSERT_TRUE(SDL_RenderPresent(renderer));
                const auto *pixels = static_cast<const Uint8 *>(surface->pixels);
                int lowest = -1;
                for (int y = 123; y < 217; ++y)
                {
                    const auto *line = pixels + y * surface->pitch;
                    ASSERT_EQ(std::memcmp(line + 69 * 4, line + 189 * 4, 94 * 4), 0) << y;
                    for (int x = 71; x < 161; ++x)
                        if (std::memcmp(line + x * 4, pixels, 4) != 0) lowest = y;
                }
                ASSERT_GE(lowest, 125) << "empty frame";
                if (clips[row].first == PlayerMotionClip::Idle)
                    EXPECT_NEAR(lowest, 210, 1);
            }
}

TEST_F(InventoryPresentationUiTest, AuthoredPreviewFitsOneStandingPoseWithoutPaddingOrStretch)
{
    render();
    const auto assets = std::filesystem::path{__FILE__}.parent_path().parent_path() / "assets";
    auto &atlas = A::motionAtlas(*app);
    atlas = loadPlayerAtlas(renderer, assets);
    ASSERT_TRUE(atlas.valid());
    const auto pose = atlas.contentBounds();
    EXPECT_GE(pose.x, 0); EXPECT_LE(pose.x + pose.w, 64);
    EXPECT_GE(pose.y, 384); EXPECT_LE(pose.y + pose.h, 448);
    ASSERT_GT(pose.h, pose.w);
    ASSERT_TRUE(SDL_SetRenderDrawColor(renderer, 2, 3, 4, 255));
    ASSERT_TRUE(SDL_RenderClear(renderer));
    // These proportions leave spare height. A stretched or full-atlas draw
    // differs visibly from the tightly framed original standing sprite.
    const SDL_FRect bounds{60, 260, 108, 226};
    A::drawStandingPreview(*app, bounds);
    const float scale = bounds.w / pose.w;
    const SDL_FRect reference{220, bounds.y + (bounds.h - pose.h * scale) * 0.5F,
                              bounds.w, pose.h * scale};
    ASSERT_TRUE(SDL_RenderTexture(renderer, atlas.get(), &pose, &reference));
    ASSERT_TRUE(SDL_RenderPresent(renderer));
    const auto *pixels = static_cast<const Uint8 *>(surface->pixels);
    for (int y = 260; y < 486; ++y)
    {
        const auto *line = pixels + y * surface->pitch;
        ASSERT_EQ(std::memcmp(line + 60 * 4, line + 220 * 4, 108 * 4), 0) << y;
    }
}

TEST_F(InventoryPresentationUiTest,
       PageAndHeaderClicksPreserveOriginalProfileAndSavedBytes)
{
    const auto fingerprint = profileStateFingerprint(profile());
    const auto read = [&]
    {
        std::ifstream file(path / "profile.json", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const auto bytes = read();
    for (int i = 0; i < 5; ++i)
        page(1);
    EXPECT_EQ(A::view(*app).originFor(ProfileContainerId::stash()),
              (GridPosition{16, 8}));
    click({450, 110});
    EXPECT_EQ(A::view(*app).tab, ProfileInventoryTab::Equipment);
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
    EXPECT_EQ(read(), bytes);
}
TEST_F(InventoryPresentationUiTest,
       StashItemRemainsWholeAndClicksNeverEnterPanningOrReturnMode)
{
    A::right(*app, {934.0F, 310.0F});
    ASSERT_TRUE(A::menu(*app));
    EXPECT_EQ(A::menu(*app)->instanceId, rifle);
    page(1);
    EXPECT_FALSE(A::menu(*app));
    EXPECT_EQ(A::view(*app).originFor(ProfileContainerId::stash()),
              (GridPosition{8, 0}));
    page(-1);
    const auto fingerprint = profileStateFingerprint(profile());
    click({934.0F, 310.0F});
    EXPECT_FALSE(A::view(*app).returnContainer);
    EXPECT_EQ(A::view(*app).originFor(ProfileContainerId::stash()),
              (GridPosition{}));
    A::event(*app, InventoryNavigationEvent{{836.0F, 138.5F}, 0, 1, 1});
    EXPECT_EQ(A::view(*app).originFor(ProfileContainerId::stash()),
              (GridPosition{}));
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}
TEST_F(InventoryPresentationUiTest,
       PageDuringDragRetainsSourceGrabAndEscOnlyCancels)
{
    const auto fingerprint = profileStateFingerprint(profile());
    pointer(InventoryPointerEventType::LeftButtonDown, {934.0F, 310.0F});
    pointer(InventoryPointerEventType::Motion, {944.5F, 320.5F});
    const auto before = A::gesture(*app).activeDragVisual();
    ASSERT_TRUE(before);
    const auto source = A::gesture(*app).source();
    page(1);
    const auto after = A::gesture(*app).activeDragVisual();
    ASSERT_TRUE(after);
    EXPECT_EQ(after->grabOffsetInCells, before->grabOffsetInCells);
    EXPECT_EQ(A::gesture(*app).source()->instanceId, source->instanceId);
    A::cancel(*app);
    EXPECT_FALSE(A::gesture(*app).pointerGestureActive());
    EXPECT_TRUE(A::isOpen(*app));
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}
TEST_F(InventoryPresentationUiTest,
       WholeItemMovesToAnotherPageAndCommitsOnlyOnce)
{
    const auto revision = profile().revision;
    pointer(InventoryPointerEventType::LeftButtonDown, {934.0F, 310.0F});
    pointer(InventoryPointerEventType::Motion, {944.5F, 320.5F});
    page(1);
    pointer(InventoryPointerEventType::Motion, {836.0F, 138.5F});
    pointer(InventoryPointerEventType::LeftButtonUp, {836.0F, 138.5F});
    const auto location =
        std::get<StoredAssetLocation>(profile().assets.find(rifle)->location);
    EXPECT_EQ(location.origin, (GridPosition{8, 0})) << A::message(*app);
    EXPECT_EQ(profile().revision, revision + 1);
    EXPECT_TRUE(
        validateProfileState(profile(), publishedContentRegistry()).valid);
    pointer(InventoryPointerEventType::LeftButtonUp, {836.0F, 138.5F});
    EXPECT_EQ(profile().revision, revision + 1);
}
TEST(InventoryWholePageTest, OldReturnsAndRotatedLootAppearAndRespondOnExactlyOnePage)
{
    using namespace raidline::view;
    const auto &content=publishedContentRegistry();
    auto profile=makeNewAlphaProfile("whole-pages",content);
    profile.assets=AssetRegistry{};
    const auto bin=ProfileContainerId::baseIntake();
    const auto &def=content.item(alpha_content::rifle);
    const auto a=profile.assets.create(def,StoredAssetLocation{bin,{7,0}});
    const auto b=profile.assets.create(def,StoredAssetLocation{bin,{0,7}});
    profile.assets.findMutable(b)->orientation=ItemOrientation::Degrees90;
    const auto fingerprint=profileStateFingerprint(profile);
    ProfileInventoryPresentation state;
    state.returns=true;
    auto viewport=*profileGridViews(profile,true,{},&state).front().viewport;
    ASSERT_TRUE(viewport.isolatedPages);
    ASSERT_NE(viewport.window.width,8);
    ASSERT_NE(viewport.window.height,8);
    for (const auto id:{a,b}) {
        int hits=0;
        std::string pageCounts;
        const auto *asset=profile.assets.find(id);
        const auto start=std::get<StoredAssetLocation>(asset->location).origin;
        const auto shape=inventoryFootprint(def,asset->orientation);
        for (int n=0;n<viewport.pageCount();++n) {
            viewport.selectPage(n);
            state.remember(bin,viewport.origin);
            const auto grid=profileGridViews(profile,true,{},&state).front();
            const auto rect=grid.viewport->bounds(start,shape);
            const SDL_FRect body{rect.x,rect.y,rect.width,rect.height};
            if (body.x>=grid.clip->x+grid.clip->w || body.x+body.w<=grid.clip->x ||
                body.y>=grid.clip->y+grid.clip->h || body.y+body.h<=grid.clip->y) {
                pageCounts+="0,0 ";
                continue;
            }
            int count=0;
            for (int row=0;row<shape.height;++row)
                for (int col=0;col<shape.width;++col) {
                    auto hit=profileAssetHitAt(profile,{body.x+(col+.5F)*body.w/shape.width,
                        body.y+(row+.5F)*body.h/shape.height},true,{},&state);
                    if (hit && hit->asset->instanceId==id) ++count;
                }
            EXPECT_EQ(count,shape.width*shape.height);
            pageCounts+=std::to_string(shape.width*shape.height)+","+std::to_string(count)+" ";
            ++hits;
            EXPECT_GE(body.x,grid.clip->x);
            EXPECT_GE(body.y,grid.clip->y);
            EXPECT_LE(body.x+body.w,grid.clip->x+grid.clip->w);
            EXPECT_LE(body.y+body.h,grid.clip->y+grid.clip->h);
            for (const float r:{.1F,.9F}) {
                auto hit=profileAssetHitAt(profile,{body.x+r*body.w,body.y+r*body.h},true,{},&state);
                ASSERT_TRUE(hit);
                EXPECT_EQ(hit->asset->instanceId,id);
            }
        }
        RecordProperty(id==a?"horizontal":"vertical",pageCounts);
        EXPECT_EQ(hits,1);
    }
    EXPECT_EQ(fingerprint,profileStateFingerprint(profile));
}

TEST_F(InventoryPresentationUiTest, PageEdgeRejectsWholeAndRotatedFootprints)
{
    const auto fingerprint = profileStateFingerprint(profile());
    for (bool rotate : {false, true})
    {
        pointer(InventoryPointerEventType::LeftButtonDown, {934.0F, 310.0F});
        pointer(InventoryPointerEventType::Motion, {944.5F, 320.5F});
        ASSERT_TRUE(A::gesture(*app).activeDragVisual());
        if (rotate)
            A::event(*app, InventoryRotateEvent{});
        const MousePosition edge = rotate ? MousePosition{836.0F, 420.25F}
                                          : MousePosition{1158.0F, 138.5F};
        pointer(InventoryPointerEventType::Motion, edge);
        pointer(InventoryPointerEventType::LeftButtonUp, edge);
        EXPECT_EQ(profileStateFingerprint(profile()), fingerprint)
            << A::message(*app);
        EXPECT_FALSE(A::gesture(*app).pointerGestureActive());
        EXPECT_TRUE(A::isOpen(*app));
    }
}
TEST_F(InventoryPresentationUiTest,
       HeaderHoverWhileDraggingPreservesSourceWithoutSwitchingPages)
{
    const auto fingerprint = profileStateFingerprint(profile());
    pointer(InventoryPointerEventType::LeftButtonDown, {934.0F, 310.0F});
    pointer(InventoryPointerEventType::Motion, {450, 110});
    ASSERT_TRUE(A::gesture(*app).activeDragVisual());
    A::hover(*app, .34F);
    EXPECT_EQ(A::view(*app).tab, ProfileInventoryTab::Equipment);
    A::hover(*app, .02F);
    EXPECT_EQ(A::view(*app).tab, ProfileInventoryTab::Equipment);
    EXPECT_EQ(A::gesture(*app).source()->instanceId, rifle);
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}
TEST_F(InventoryPresentationUiTest,
       VisibleBackpackReceivesQuickTransferAndLocateKeepsSamePage)
{
    const auto &c = publishedContentRegistry();
    const auto id = profile().assets.find(loot)->instanceId;
    ASSERT_TRUE(session()
                    .executeProfileInventory(
                        InventoryMoveCommand{
                            id, 0, {ProfileContainerId::stash(), {1, 3}}},
                        "move-loot")
                    .succeeded);
    A::event(*app, InventoryQuickTransferEvent{MousePosition{867.5F, 299.5F}});
    const auto stored =
        std::get<StoredAssetLocation>(profile().assets.find(id)->location);
    EXPECT_EQ(stored.container.ownerAssetId, bag);
    EXPECT_EQ(A::view(*app).tab, ProfileInventoryTab::Equipment);
    EXPECT_EQ(A::view(*app).locateAsset, id);
    click({1032.0F, 615.0F});
    EXPECT_EQ(A::view(*app).tab, ProfileInventoryTab::Equipment);
}
TEST_F(InventoryPresentationUiTest,
       QuickTransferUsesOtherWarehousePagesAndCanLocateThem)
{
    const auto &c = publishedContentRegistry();
    auto p = profile();
    // Fill the first 8 columns over its entire height. Free space starts on
    // page 2.
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 8; ++x)
            if (!profileAssetAtCell(p, c, ProfileContainerId::stash(), {x, y}))
                static_cast<void>(p.assets.create(
                    c.item(alpha_content::lootCola),
                    StoredAssetLocation{ProfileContainerId::stash(), {x, y}}));
    ASSERT_TRUE(validateProfileState(p, c).valid);
    ASSERT_TRUE(SaveRepository{path}.save(p, c.contentVersion()).succeeded);
    app = std::make_unique<App>();
    A::flow(*app).configurePersistence(path);
    ASSERT_TRUE(A::flow(*app).continueGame());
    A::frame(*app);
    A::open(*app);
    A::view(*app).tab = ProfileInventoryTab::Backpack;
    A::event(*app, InventoryQuickTransferEvent{
                       MousePosition{282 + 8 * 56 + 4, 152 + 5 * 56 + 4}});
    const auto stored =
        std::get<StoredAssetLocation>(profile().assets.find(loot)->location);
    EXPECT_EQ(stored.container, ProfileContainerId::stash());
    EXPECT_GE(stored.origin.x, 8);
    EXPECT_EQ(A::view(*app).originFor(ProfileContainerId::stash()),
              (GridPosition{}));
    click({1032.0F, 615.0F});
    EXPECT_GE(A::view(*app).originFor(ProfileContainerId::stash()).x, 1);
}
TEST_F(InventoryPresentationUiTest,
       CloseResetsPageStateAndNoLongerRetainsContainerTargets)
{
    page(1);
    A::close(*app);
    EXPECT_TRUE(A::view(*app).positions.empty());
    EXPECT_FALSE(A::view(*app).lastTarget);
    EXPECT_FALSE(A::gesture(*app).source());
}
TEST_F(InventoryPresentationUiTest, SharedCarriedScrollKeepsSourceGrabAndQuantityUntilCancel)
{
    const auto &c=publishedContentRegistry();auto p=profile();
    p.assets.create(c.item(ItemDefinitionId{"item.container.chest_rig_assault"}),EquippedAssetLocation{EquipmentSlotKind::ChestRig});
    reload(std::move(p));const auto fingerprint=profileStateFingerprint(profile());
    A::event(*app,InventoryNavigationEvent{{300,300},0,0,4});
    EXPECT_EQ(A::view(*app).chestScroll,108);
    pointer(InventoryPointerEventType::LeftButtonDown,{734,580});
    pointer(InventoryPointerEventType::Motion,{746,592});
    const auto before=A::gesture(*app).activeDragVisual();ASSERT_TRUE(before);
    ASSERT_TRUE(A::gesture(*app).source());EXPECT_EQ(A::gesture(*app).source()->instanceId,loot);
    A::event(*app,InventoryNavigationEvent{{300,300},0,0,-1});
    const auto after=A::gesture(*app).activeDragVisual();ASSERT_TRUE(after);
    EXPECT_EQ(A::view(*app).chestScroll,52);EXPECT_EQ(before->grabOffsetInCells,after->grabOffsetInCells);
    EXPECT_EQ(A::gesture(*app).source()->instanceId,loot);EXPECT_EQ(profile().assets.find(loot)->quantity,20);
    A::cancel(*app);EXPECT_EQ(profileStateFingerprint(profile()),fingerprint);
}
TEST_F(InventoryPresentationUiTest, DroppingOnFarEndOfWeaponInstallsOnceAndCancelPreservesInventory)
{
    auto saved = profile();
    const auto &content = publishedContentRegistry();
    const auto part = saved.assets.create(content.item(ItemDefinitionId{"item.component.mp5_drum50"}),
        StoredAssetLocation{ProfileContainerId::stash(), {0, 0}});
    const auto incompatible = saved.assets.create(content.item(ItemDefinitionId{"item.component.pkm_belt_box"}),
        StoredAssetLocation{ProfileContainerId::stash(), {1, 0}});
    reload(std::move(saved));
    const auto revision = profile().revision;
    const MousePosition weaponEnd{1128, 384};
    const auto begin = [&](MousePosition source) {
        pointer(InventoryPointerEventType::LeftButtonDown, source);
        pointer(InventoryPointerEventType::Motion, {source.x + 13, source.y + 12});
        pointer(InventoryPointerEventType::Motion, weaponEnd);
        ASSERT_TRUE(A::gesture(*app).activeDragVisual());
    };
    begin({840, 150});
    A::cancel(*app);
    EXPECT_EQ(profile().revision, revision);
    begin({895, 150});
    pointer(InventoryPointerEventType::LeftButtonUp, weaponEnd);
    EXPECT_EQ(profile().revision, revision);
    EXPECT_TRUE(std::holds_alternative<StoredAssetLocation>(profile().assets.find(incompatible)->location));
    begin({840, 150});
    pointer(InventoryPointerEventType::LeftButtonUp, weaponEnd);
    const auto *mounted = std::get_if<InstalledWeaponComponentLocation>(&profile().assets.find(part)->location);
    ASSERT_NE(mounted, nullptr) << A::message(*app);
    EXPECT_EQ(mounted->weaponAssetId, rifle);
    EXPECT_EQ(profile().revision, revision + 1);
    pointer(InventoryPointerEventType::LeftButtonUp, weaponEnd);
    EXPECT_EQ(profile().revision, revision + 1);
    EXPECT_TRUE(validateProfileState(profile(), content).valid);
}

TEST_F(InventoryPresentationUiTest, WarehouseDragCanReachVisibleBackpackWithoutAnyTabSwitch)
{
    pointer(InventoryPointerEventType::LeftButtonDown,{934,310});
    pointer(InventoryPointerEventType::Motion,{946,322});ASSERT_TRUE(A::gesture(*app).activeDragVisual());
    pointer(InventoryPointerEventType::Motion,{296,166});
    pointer(InventoryPointerEventType::LeftButtonUp,{296,166});
    const auto stored=std::get<StoredAssetLocation>(profile().assets.find(rifle)->location);
    EXPECT_EQ(stored.container,ProfileContainerId::compartment(bag,0));EXPECT_EQ(stored.origin,(GridPosition{0,0}));
    EXPECT_EQ(A::view(*app).tab,ProfileInventoryTab::Equipment);
    EXPECT_TRUE(validateProfileState(profile(),publishedContentRegistry()).valid);
}
TEST_F(InventoryPresentationUiTest,
       QuantityAndRotationRemainLockedAcrossNavigationUntilCancelled)
{
    const auto fingerprint = profileStateFingerprint(profile());
    A::view(*app).tab = ProfileInventoryTab::Backpack;
    A::event(*app, InventoryPartialTransferEvent{{734.0F, 436.0F}, false, true});
    pointer(InventoryPointerEventType::Motion, {736.0F, 444.0F});
    ASSERT_TRUE(A::gesture(*app).activeDragVisual());
    EXPECT_EQ(A::gesture(*app).source()->quantity, 10U);
    page(1);
    EXPECT_EQ(A::gesture(*app).source()->quantity, 10U);
    A::cancel(*app);
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
    A::view(*app).tab = ProfileInventoryTab::Equipment;
    page(-1);
    pointer(InventoryPointerEventType::LeftButtonDown, {934.0F, 310.0F});
    pointer(InventoryPointerEventType::Motion, {944.5F, 320.5F});
    A::event(*app, InventoryRotateEvent{});
    ASSERT_TRUE(A::gesture(*app).activeDragVisual());
    const auto orientation = A::gesture(*app).activeDragVisual()->orientation;
    page(1);
    EXPECT_EQ(A::gesture(*app).activeDragVisual()->orientation, orientation);
    A::cancel(*app);
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}
TEST_F(InventoryPresentationUiTest,
       EscWinsOverPageKeyInSameFrameWithoutClosingInventory)
{
    pointer(InventoryPointerEventType::LeftButtonDown, {934.0F, 310.0F});
    pointer(InventoryPointerEventType::Motion, {944.5F, 320.5F});
    ASSERT_TRUE(A::gesture(*app).activeDragVisual());
    for (auto code : {SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_ESCAPE})
    {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = code;
        event.key.down = true;
        ASSERT_TRUE(SDL_PushEvent(&event));
    }
    const auto fingerprint = profileStateFingerprint(profile());
    A::frame(*app);
    EXPECT_FALSE(A::gesture(*app).pointerGestureActive());
    EXPECT_TRUE(A::isOpen(*app));
    EXPECT_EQ(A::view(*app).originFor(ProfileContainerId::stash()),
              (GridPosition{}));
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}

TEST_F(InventoryPresentationUiTest, ReturnsHoverSwitchesOnceWithoutReleasingDraggedAsset)
{
    auto p=profile();const auto &c=publishedContentRegistry();
    static_cast<void>(p.assets.create(c.item(alpha_content::ammunition),StoredAssetLocation{ProfileContainerId::baseIntake(),{12,10}},1));
    ASSERT_TRUE(validateProfileState(p,c).valid)<<validateProfileState(p,c).message;
    ASSERT_TRUE(SaveRepository{path}.save(p,c.contentVersion()).succeeded);
    app=std::make_unique<App>();A::flow(*app).configurePersistence(path);ASSERT_TRUE(A::flow(*app).continueGame());A::frame(*app);A::open(*app);
    const auto fingerprint=profileStateFingerprint(profile());
    pointer(InventoryPointerEventType::LeftButtonDown,{934.0F, 310.0F});pointer(InventoryPointerEventType::Motion,{1064.0F, 76.0F});
    A::hover(*app,.36F);EXPECT_TRUE(A::view(*app).returns);A::hover(*app,1.0F);EXPECT_TRUE(A::view(*app).returns);
    EXPECT_EQ(A::gesture(*app).source()->instanceId,rifle);EXPECT_EQ(profileStateFingerprint(profile()),fingerprint);
    A::cancel(*app);EXPECT_TRUE(A::isOpen(*app));EXPECT_EQ(profileStateFingerprint(profile()),fingerprint);
}
TEST_F(InventoryPresentationUiTest, LegacyEntryIsHiddenWhenEmptyAndUnavailableInRaid)
{
    click({1190.0F, 76.0F});
    EXPECT_FALSE(A::view(*app).legacyOverflow);
    auto p = profile();
    static_cast<void>(p.assets.create(
        publishedContentRegistry().item(alpha_content::ammunition),
        StoredAssetLocation{ProfileContainerId::legacyOverflow(), {0, 0}}, 1));
    reload(std::move(p));
    const auto fingerprint = profileStateFingerprint(profile());
    for (auto type : {InventoryPointerEventType::LeftButtonDown,
                      InventoryPointerEventType::LeftButtonUp})
        A::raidEvent(*app, InventoryPointerEvent{type, {1190.0F, 76.0F}});
    EXPECT_FALSE(A::view(*app).legacyOverflow);
    click({1190.0F, 76.0F});
    EXPECT_TRUE(A::view(*app).legacyOverflow);
    // A leftover client tab must not expose the base holding area in Raid.
    A::raidEvent(*app, InventoryQuickTransferEvent{MousePosition{836.0F, 138.5F}});
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}
TEST_F(InventoryPresentationUiTest, LegacyStorageIsWithdrawOnlyAndHidesAfterLastWithdrawal)
{
    auto p = profile();
    const auto pending = p.assets.create(
        publishedContentRegistry().item(alpha_content::ammunition),
        StoredAssetLocation{ProfileContainerId::legacyOverflow(), {0, 0}}, 1);
    reload(std::move(p));
    click({1190.0F, 76.0F});
    ASSERT_TRUE(A::view(*app).legacyOverflow);
    A::view(*app).tab = ProfileInventoryTab::Backpack;
    const auto fingerprint = profileStateFingerprint(profile());
    pointer(InventoryPointerEventType::LeftButtonDown, {734.0F, 436.0F});
    pointer(InventoryPointerEventType::Motion, {836.0F, 138.5F});
    ASSERT_TRUE(A::gesture(*app).activeDragVisual());
    pointer(InventoryPointerEventType::LeftButtonUp, {836.0F, 138.5F});
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
    EXPECT_FALSE(A::gesture(*app).pointerGestureActive());
    ASSERT_TRUE(A::isOpen(*app));
    A::event(*app, InventoryQuickTransferEvent{MousePosition{836.0F, 138.5F}});
    ASSERT_NE(profile().assets.find(pending), nullptr);
    EXPECT_EQ(std::get<StoredAssetLocation>(
                  profile().assets.find(pending)->location).container,
              ProfileContainerId::stash()) << A::message(*app);
    EXPECT_TRUE(assetsInContainer(profile(),
                                 ProfileContainerId::legacyOverflow()).empty());
    A::view(*app).legacyOverflow = false;
    click({1190.0F, 76.0F});
    EXPECT_FALSE(A::view(*app).legacyOverflow);
}
TEST_F(InventoryPresentationUiTest, LegacyHoverKeepsSourceAndOldItemsAreLocatedWholeWithoutPanning)
{
    auto p = profile();
    const auto oldRifle = p.assets.create(
        publishedContentRegistry().item(alpha_content::rifle),
        StoredAssetLocation{ProfileContainerId::legacyOverflow(), {6, 7}});
    reload(std::move(p));
    const auto fingerprint = profileStateFingerprint(profile());
    pointer(InventoryPointerEventType::LeftButtonDown, {934.0F, 310.0F});
    pointer(InventoryPointerEventType::Motion, {1190.0F, 76.0F});
    A::hover(*app, .36F);
    EXPECT_TRUE(A::view(*app).legacyOverflow);
    A::hover(*app, 1.0F);
    EXPECT_TRUE(A::view(*app).legacyOverflow);
    ASSERT_TRUE(A::gesture(*app).source());
    EXPECT_EQ(A::gesture(*app).source()->instanceId, rifle);
    A::cancel(*app);
    // The old coordinate used to open a context menu on a clipped piece.
    A::right(*app, {1159.75F, 541.0F});
    ASSERT_FALSE(A::menu(*app));
    const auto bin=ProfileContainerId::legacyOverflow();
    const auto vp=raidline::view::profileGridViews(profile(),true,{},&A::view(*app)).front().viewport;
    ASSERT_TRUE(vp);
    ASSERT_TRUE(vp->isolatedPages);
    const auto shape=inventoryFootprint(publishedContentRegistry().item(alpha_content::rifle),
                                        ItemOrientation::Degrees0);
    auto reveal=*vp;
    reveal.reveal({6,7},shape);
    ASSERT_GT(reveal.page(),0);
    page(reveal.page());
    EXPECT_EQ(A::view(*app).originFor(bin),reveal.origin);
    const auto cell=reveal.bounds({6,7},shape);
    A::right(*app,{cell.x+cell.width-1,cell.y+cell.height-1});
    ASSERT_TRUE(A::menu(*app));
    EXPECT_EQ(A::menu(*app)->instanceId,oldRifle);
    page(-1);
    EXPECT_FALSE(A::menu(*app));
    EXPECT_FALSE(A::view(*app).returnContainer);
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}
TEST_F(InventoryPresentationUiTest,
       OffscreenTextCannotDisableParentViewportClipping)
{
    render();
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    const SDL_Rect clip{668, 128, 512, 512};
    ASSERT_TRUE(SDL_SetRenderClipRect(renderer, &clip));
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    A::box(*app, {1200, 140, 100, 40});
    SDL_RenderPresent(renderer);
    SDL_Rect after{};
    SDL_GetRenderClipRect(renderer, &after);
    EXPECT_TRUE(SDL_RenderClipEnabled(renderer));
    EXPECT_EQ(after.x, clip.x);
    EXPECT_EQ(after.w, clip.w);
    int bright = 0;
    for (int y = 128; y < 190; ++y)
        for (int x = 1180; x < 1280; ++x)
        {
            Uint8 rr{}, g{}, b{}, a{};
            SDL_ReadSurfacePixel(surface, x, y, &rr, &g, &b, &a);
            if (rr || g || b)
                ++bright;
        }
    EXPECT_EQ(bright, 0);
    SDL_SetRenderClipRect(renderer, nullptr);
}
TEST_F(InventoryPresentationUiTest,
       ThreeWindowSizesAndLanguagesRenderWithoutChangingProfile)
{
    auto prepared=profile();const auto &content=publishedContentRegistry();
    static_cast<void>(prepared.assets.create(content.item(ItemDefinitionId{"item.container.chest_rig_assault"}),EquippedAssetLocation{EquipmentSlotKind::ChestRig}));
    static_cast<void>(prepared.assets.create(content.item(alpha_content::rifle),EquippedAssetLocation{EquipmentSlotKind::PrimaryWeapon}));
    static_cast<void>(prepared.assets.create(content.item(alpha_content::pistol),EquippedAssetLocation{EquipmentSlotKind::Sidearm}));
    static_cast<void>(prepared.assets.create(content.item(ItemDefinitionId{"item.weapon.rifle_5_45_service"}),EquippedAssetLocation{EquipmentSlotKind::SecondaryWeapon}));
    static_cast<void>(prepared.assets.create(content.item(alpha_content::utilityKnife),EquippedAssetLocation{EquipmentSlotKind::QuickMelee}));
    static_cast<void>(prepared.assets.create(content.item(alpha_content::helmet),EquippedAssetLocation{EquipmentSlotKind::Helmet}));
    static_cast<void>(prepared.assets.create(content.item(alpha_content::bodyArmor),EquippedAssetLocation{EquipmentSlotKind::BodyArmor}));
    const auto rig=*equippedAsset(prepared,EquipmentSlotKind::ChestRig);
    int x=0;
    for(auto id:{alpha_content::medkit,alpha_content::bandage,alpha_content::tourniquet,alpha_content::painkiller,alpha_content::noiseDecoy})
        static_cast<void>(prepared.assets.create(content.item(id),StoredAssetLocation{ProfileContainerId::compartment(rig,0),{x++,0}}));
    for(int row=0;row<3;++row)for(auto id:{alpha_content::lootCola,alpha_content::lootScrap,alpha_content::lootElectronics,alpha_content::ammunition,alpha_content::medkit,alpha_content::weaponMaintenanceKit,alpha_content::armorMaintenanceKit}) {
        const auto &d=content.item(id);const auto fit=findFirstProfileFit(prepared,content,ProfileContainerId::stash(),d,ItemOrientation::Degrees0);
        ASSERT_TRUE(fit);static_cast<void>(prepared.assets.create(d,StoredAssetLocation{ProfileContainerId::stash(),*fit}));
    }

    ASSERT_TRUE(validateProfileState(prepared,content).valid)<<validateProfileState(prepared,content).message;
    ASSERT_TRUE(SaveRepository{path}.save(prepared,content.contentVersion()).succeeded);
    app=std::make_unique<App>();A::flow(*app).configurePersistence(path);ASSERT_TRUE(A::flow(*app).continueGame());A::frame(*app);A::open(*app);
    const auto fingerprint = profileStateFingerprint(profile());
    for (const auto size : kUiWindowSizes)
    {
        render(size.width, size.height);
        A::loadInventoryArt(*app);
        for (auto language :
             {UiLanguage::English, UiLanguage::SimplifiedChinese})
            for (int tab = 0; tab < 3; ++tab)
            {
                A::view(*app).chestScroll=tab==1?maximumProfileCarriedScroll(profile(),content):0;
                A::view(*app).remember(ProfileContainerId::stash(),tab==2?GridPosition{8,0}:GridPosition{});
                SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
                ASSERT_TRUE(SDL_RenderClear(renderer));
                A::draw(*app, language);
                ASSERT_TRUE(SDL_RenderPresent(renderer));
                if (const auto *dir = std::getenv("RAIDLINE_INVENTORY_QA_DIR"))
                {
                    std::filesystem::create_directories(dir);
                    const auto name =
                        std::to_string(size.width) + "-" +
                        std::to_string(static_cast<int>(language)) + "-" +
                        std::to_string(tab) + ".bmp";
                    const auto output =
                        (std::filesystem::path(dir) / name).u8string();
                    EXPECT_TRUE(SDL_SaveBMP(surface,
                        reinterpret_cast<const char *>(output.c_str())))
                        << SDL_GetError();
                }
            }
        A::detach(*app);
        SDL_DestroyRenderer(renderer);
        renderer = nullptr;
        SDL_DestroySurface(surface);
        surface = nullptr;
    }
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}
TEST_F(InventoryPresentationUiTest,
       RealInventoryTextureIsLetterboxedAndKeepsAlphaAfterGhost)
{
    render();
    SDL_Surface *sample = SDL_CreateSurface(96, 32, SDL_PIXELFORMAT_RGBA32);
    ASSERT_NE(sample, nullptr);
    ASSERT_TRUE(SDL_FillSurfaceRect(
        sample, nullptr, SDL_MapSurfaceRGBA(sample, 255, 0, 0, 255)));
    auto *texture = SDL_CreateTextureFromSurface(renderer, sample);
    ASSERT_NE(texture, nullptr);
    A::texture(*app, texture);
    SDL_DestroySurface(sample);
    A::drawAsset(*app, *profile().assets.find(rifle), 150);
    Uint8 alpha{};
    ASSERT_TRUE(SDL_GetTextureAlphaMod(texture, &alpha));
    EXPECT_EQ(alpha, 255);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    A::drawAsset(*app, *profile().assets.find(rifle));
    SDL_RenderPresent(renderer);
    int left = 300, right = 0, top = 220, bottom = 0;
    for (int y = 100; y < 212; ++y)
        for (int x = 100; x < 294; ++x)
        {
            Uint8 rr{}, g{}, b{}, a{};
            SDL_ReadSurfacePixel(surface, x, y, &rr, &g, &b, &a);
            if (rr > 240 && g < 10 && b < 10)
            {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    ASSERT_GT(right, left);
    ASSERT_GT(bottom, top);
    EXPECT_NEAR(static_cast<float>(right - left + 1) / (bottom - top + 1), 3.0F,
                .08F);
    EXPECT_GT(top, 110);
    EXPECT_LT(bottom, 202);
}
TEST_F(InventoryPresentationUiTest, TransparentPaddingIsRemovedOnlyForDrawingAndSourceFileStaysIntact)
{
    render();auto *sample=SDL_CreateSurface(128,64,SDL_PIXELFORMAT_RGBA32);ASSERT_NE(sample,nullptr);
    ASSERT_TRUE(SDL_FillSurfaceRect(sample,nullptr,SDL_MapSurfaceRGBA(sample,0,0,0,0)));
    const SDL_Rect visible{16,20,96,24};ASSERT_TRUE(SDL_FillSurfaceRect(sample,&visible,SDL_MapSurfaceRGBA(sample,255,0,0,255)));
    const auto file=path/"padded-item.png";const auto utf8=file.u8string();
    ASSERT_TRUE(IMG_SavePNG(sample,reinterpret_cast<const char *>(utf8.c_str())));SDL_DestroySurface(sample);
    const auto bytes=[&] {std::ifstream in(file,std::ios::binary);return std::string{std::istreambuf_iterator<char>{in},{}};};
    const auto original=bytes();auto texture=loadInventoryTexture(renderer,file);ASSERT_TRUE(texture.valid());
    const auto source=texture.contentBounds();EXPECT_FLOAT_EQ(source.x,16);EXPECT_FLOAT_EQ(source.y,20);
    EXPECT_FLOAT_EQ(source.w,96);EXPECT_FLOAT_EQ(source.h,24);A::trimmedTexture(*app,std::move(texture));
    SDL_SetRenderDrawColor(renderer,0,0,0,255);SDL_RenderClear(renderer);A::drawAsset(*app,*profile().assets.find(rifle));SDL_RenderPresent(renderer);
    int left=300,right=0,top=220,bottom=0;
    for(int y=100;y<212;++y)for(int x=100;x<294;++x) {
        Uint8 r,g,b,a;SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a);
        if(r>240 && g<10 && b<10) {left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);}
    }
    ASSERT_GT(right,left);EXPECT_GE(right-left+1,190);EXPECT_NEAR(static_cast<float>(right-left+1)/(bottom-top+1),4,.1);
    EXPECT_EQ(bytes(),original);
}
TEST_F(InventoryPresentationUiTest,
       LegacyHoldingAndReturnEntriesRenderInChineseAtEveryWindowSize)
{
    auto p = profile();
    const auto &content = publishedContentRegistry();
    static_cast<void>(p.assets.create(
        content.item(alpha_content::rifle),
        StoredAssetLocation{ProfileContainerId::legacyOverflow(), {6, 7}}));
    static_cast<void>(p.assets.create(
        content.item(alpha_content::ammunition),
        StoredAssetLocation{ProfileContainerId::legacyOverflow(), {0, 0}}, 10));
    static_cast<void>(p.assets.create(
        content.item(alpha_content::ammunition),
        StoredAssetLocation{ProfileContainerId::baseIntake(), {12, 10}}, 1));
    reload(std::move(p));
    const auto fingerprint = profileStateFingerprint(profile());
    for (const auto size : kUiWindowSizes)
    {
        render(size.width, size.height);
        A::loadInventoryArt(*app);
        for (bool selected : {false, true})
        {
            A::view(*app).legacyOverflow = selected;
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            ASSERT_TRUE(SDL_RenderClear(renderer));
            A::draw(*app, UiLanguage::SimplifiedChinese);
            ASSERT_TRUE(SDL_RenderPresent(renderer));
            if (const auto *dir = std::getenv("RAIDLINE_INVENTORY_QA_DIR"))
            {
                std::filesystem::create_directories(dir);
                const auto name = "legacy-" + std::to_string(size.width) +
                    (selected ? "-selected.bmp" : "-available.bmp");
                const auto output =
                    (std::filesystem::path(dir) / name).u8string();
                EXPECT_TRUE(SDL_SaveBMP(surface,
                    reinterpret_cast<const char *>(output.c_str())))
                    << SDL_GetError();
            }
        }
        A::detach(*app);
        SDL_DestroyRenderer(renderer);
        renderer = nullptr;
        SDL_DestroySurface(surface);
        surface = nullptr;
    }
    EXPECT_EQ(profileStateFingerprint(profile()), fingerprint);
}
} // namespace

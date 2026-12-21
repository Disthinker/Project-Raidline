#include "alpha_content_ids.h"
#include "app.h"
#include "gun_catalog.h"
#include <SDL3_image/SDL_image.h>
#include "weapon_fire.h"
#include "town_needs.h"
#include "ui_field_item_info.h"
#include "weapon_component_domain.h"
#include "tactical_device_domain.h"
#include "test_software_render_target.h"
#include "test_temp_directory.h"
#include "ui_app_persistence_wait.h"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <gtest/gtest.h>

struct UiMerchantAppTestAccess {
    static void attach(App &a, SDL_Window *window, SDL_Renderer *renderer) {
        a.window_ = window;
        a.renderer_ = renderer;
        ASSERT_TRUE(a.uiTextRenderer_.initialize(renderer));
        ASSERT_TRUE(a.loadTextures()) << SDL_GetError();
        const auto icons = a.assetRoot_ / "items/town_economy_v1/inventory_r4";
        ASSERT_TRUE(std::filesystem::is_directory(icons));
        {
            int count=0;
            for (const auto &def:publishedContentRegistry().items()) {
                if (def.category==ItemCategory::Weapon || def.category==ItemCategory::WeaponComponent) continue;
                const auto *icon=a.inventoryIconFor(def.definitionId);
                ASSERT_TRUE(icon && icon->valid()) << def.definitionId.value();
                if (def.inventoryTexturePath.starts_with("gunsmith/native39/")) {
                    ASSERT_TRUE(def.magazineUse);
                    ASSERT_GT(icon->get()->w,0);
                    ASSERT_GT(icon->get()->h,0);
                    continue;
                }
                ASSERT_EQ(icon->get()->w,ui_field_item_info::inventoryCellPixels*def.inventoryWidthCells);
                ASSERT_EQ(icon->get()->h,ui_field_item_info::inventoryCellPixels*def.inventoryHeightCells);
                ++count;
            }
            EXPECT_GT(count,0);
            testing::Test::RecordProperty("inventory-icons",count);
        }
        a.merchantReady_ = a.merchant_.init(renderer, a.assetRoot_);
        ASSERT_TRUE(a.merchantReady_);
    }
    static void verifyInventoryBindings(App &app) {
        using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
        auto *renderer = app.renderer_;
        const auto root = app.assetRoot_ / "items/town_economy_v1/inventory_r4";
        for (const auto &def : publishedContentRegistry().items()) {
            if (def.category == ItemCategory::Weapon || def.category == ItemCategory::WeaponComponent)
                continue;
            const std::string id{def.definitionId.value()};
            SCOPED_TRACE(id);
            // Decode by identity independently of the runtime icon table and fallback paths.
            const auto file = (gun39::isExpansion(def.definitionId.value())
                ? app.assetRoot_ / std::filesystem::u8path(def.inventoryTexturePath) : root / (id + ".png")).u8string();
            Surface original{IMG_Load(reinterpret_cast<const char *>(file.c_str())), SDL_DestroySurface};
            ASSERT_TRUE(original) << SDL_GetError();
            const auto *bound = app.inventoryIconFor(def.definitionId);
            ASSERT_TRUE(bound && bound->valid());
            auto *texture = bound->get();
            ASSERT_EQ(texture->w, original->w);
            ASSERT_EQ(texture->h, original->h);

            // One texel per output pixel. Copy alpha too, without a background or UI overlays.
            const SDL_Rect rect{0, 0, original->w, original->h};
            const SDL_FRect cell{0, 0, float(rect.w), float(rect.h)};
            ASSERT_TRUE(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0));
            ASSERT_TRUE(SDL_RenderClear(renderer));
            SDL_BlendMode previous{};
            ASSERT_TRUE(SDL_GetTextureBlendMode(texture, &previous));
            ASSERT_TRUE(SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE));
            const bool drawn=def.inventoryTexturePath.starts_with("gunsmith/native39/")
                ? SDL_RenderTexture(renderer,texture,nullptr,&cell)
                : ui_field_item_info::drawGridIcon(renderer, texture, def, cell, 0);
            ASSERT_TRUE(SDL_SetTextureBlendMode(texture, previous));
            ASSERT_TRUE(drawn) << SDL_GetError();
            Surface rendered{SDL_RenderReadPixels(renderer, &rect), SDL_DestroySurface};
            ASSERT_TRUE(rendered) << SDL_GetError();
            ASSERT_EQ(rendered->w, rect.w);
            ASSERT_EQ(rendered->h, rect.h);
            for (int y = 0; y < rect.h; ++y) {
                for (int x = 0; x < rect.w; ++x) {
                    std::array<Uint8, 4> expected{}, actual{};
                    ASSERT_TRUE(SDL_ReadSurfacePixel(original.get(), x, y,
                        &expected[0], &expected[1], &expected[2], &expected[3]));
                    ASSERT_TRUE(SDL_ReadSurfacePixel(rendered.get(), x, y,
                        &actual[0], &actual[1], &actual[2], &actual[3]));
                    ASSERT_EQ(actual, expected) << "native pixel (" << x << ", " << y << ")";
                }
            }
        }
    }
    static void gridProof(App &a) {
        namespace info=ui_field_item_info;
        auto *renderer=a.renderer_;
        const SDL_FRect box{10,10,32,32};
        const auto cell=info::layout(a.uiTextRenderer_,box,info::Known{3u,.5f,1u});
        EXPECT_TRUE(cell.fits);
        EXPECT_EQ(cell.art.y,box.y);
        EXPECT_EQ(cell.art.h,box.h);
        EXPECT_EQ(cell.counter.y+cell.counter.h,cell.rail.y-1);
        EXPECT_EQ(cell.counter.x+cell.counter.w,box.x+box.w-2);
        EXPECT_GT(cell.badge.x,box.x+16);
        EXPECT_GT(cell.rail.y,cell.counter.y);
        bool accessed=false;
        EXPECT_EQ(info::draw(renderer,a.uiTextRenderer_,box,box,{false},
            [&] {accessed=true;return info::Known{};},[&](SDL_FRect){accessed=true;}),info::Result::Unknown);
        EXPECT_FALSE(accessed);

        // Confirm that 1-cell items have the same texel pitch as larger ones, even rotated.
        const auto &def=publishedContentRegistry().item(ItemDefinitionId{"item.loot.cleaning_supplies"});
        auto *tile=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STATIC,10,20);
        ASSERT_TRUE(tile);
        std::array<Uint32,200> pixels{};
        pixels.fill(0xffffffffu);
        ASSERT_TRUE(SDL_UpdateTexture(tile,nullptr,pixels.data(),10*4));
        for (int pitch : {32,36,45}) for (int turns : {0,1}) {
            SDL_SetRenderDrawColor(renderer,0,0,0,255);
            SDL_RenderClear(renderer);
            const SDL_FRect area{10,10,float(pitch*(1+turns)),float(pitch*(2-turns))};
            EXPECT_TRUE(info::drawGridIcon(renderer,tile,def,area,turns));
            SDL_Rect region{0,0,110,110};
            auto *result=SDL_RenderReadPixels(renderer,&region);
            ASSERT_TRUE(result);
            int lit=0;
            for (int y=0;y<result->h;++y) for(int x=0;x<result->w;++x) {
                Uint8 r,g,b,alpha;
                SDL_ReadSurfacePixel(result,x,y,&r,&g,&b,&alpha);
                if(r) ++lit;
            }
            EXPECT_EQ(lit,30*60);
            SDL_DestroySurface(result);
        }
        SDL_DestroyTexture(tile);
        const auto *qa=std::getenv("RAIDLINE_MERCHANT_QA_DIR");
        if (!qa || !std::filesystem::is_directory(a.assetRoot_ / "items/town_economy_v1/inventory_r4")) return;
        std::filesystem::create_directories(qa);
        SDL_SetRenderDrawColor(renderer,34,32,30,255);
        SDL_RenderClear(renderer);
        struct Entry {const char *id; int x,y;};
        const Entry items[]{
            {"item.loot.cleaning_supplies",1,3},{"item.loot.industrial_fasteners",3,4},
            {"item.loot.electronics",2,1},{"item.container.backpack_small",6,2},
            {"item.container.backpack_field",11,1},{"item.container.backpack_expedition",16,0},
            {"item.protective_gear.body_armor_light",22,4},{"item.protective_gear.body_armor_basic",25,3},
            {"item.protective_gear.body_armor_heavy",28,3}};
        for(const auto &item:items) {
            AssetRecord record{};
            record.definitionId=ItemDefinitionId{item.id};
            const auto &definition=publishedContentRegistry().item(record.definitionId);
            const auto *tex=a.inventoryIconFor(record.definitionId);
            ASSERT_TRUE(tex && tex->valid()) << item.id;
            const SDL_FRect r{16.f+32*item.x,16.f+32*item.y,
                              32.f*definition.inventoryWidthCells,32.f*definition.inventoryHeightCells};
            SDL_SetRenderDrawColor(renderer,56,53,48,255);
            SDL_RenderFillRect(renderer,&r);
            SDL_SetRenderDrawColor(renderer,108,100,89,255);
            SDL_RenderRect(renderer,&r);
            a.renderFieldKitItem(record,r,true,true);
        }
        SDL_Rect region{0,0,1024,224};
        auto *sheet=SDL_RenderReadPixels(renderer,&region);
        ASSERT_TRUE(sheet);
        EXPECT_TRUE(SDL_SaveBMP(sheet,(std::filesystem::path(qa)/"grid.bmp").string().c_str()));
        SDL_DestroySurface(sheet);

        // Same sampler, same 3x texel pitch, reference weapons read from the real catalog.
        SDL_SetRenderDrawColor(renderer,54,52,48,255);
        SDL_RenderClear(renderer);
        int center=104;
        for (const char *name:{"g17","mp5","akm","m4a1"}) {
            const auto *reference=a.inventoryIconFor(ItemDefinitionId{std::string("item.weapon.")+name});
            ASSERT_TRUE(reference && reference->valid());
            const auto src=reference->contentBounds();
            const SDL_FRect dst{std::floor(center-src.w*1.5f),std::floor(52-src.h*1.5f),3*src.w,3*src.h};
            SDL_ScaleMode prior{};
            SDL_GetTextureScaleMode(reference->get(),&prior);
            SDL_SetTextureScaleMode(reference->get(),SDL_SCALEMODE_NEAREST);
            ASSERT_TRUE(SDL_RenderTexture(renderer,reference->get(),&src,&dst));
            SDL_SetTextureScaleMode(reference->get(),prior);
            center+=192;
        }
        SDL_SetRenderDrawColor(renderer,90,84,74,255);
        SDL_RenderLine(renderer,24,105,760,105);
        int i=0;
        for(const auto &item:items) {
            const ItemDefinitionId id{item.id};
            const auto &def=publishedContentRegistry().item(id);
            const float width=30.f*def.inventoryWidthCells;
            const float height=30.f*def.inventoryHeightCells;
            const float mid=136.f+256*(i%3);
            const float bottom=i<3 ? 188.f : i<6 ? 394.f : 510.f;
            const SDL_FRect area{mid-width/2,bottom-height,width,height};
            ASSERT_TRUE(info::drawGridIcon(renderer,a.inventoryIconFor(id)->get(),def,area,0));
            ++i;
        }
        SDL_Rect comparison{0,0,784,536};
        auto *proof=SDL_RenderReadPixels(renderer,&comparison);
        ASSERT_TRUE(proof);
        EXPECT_TRUE(SDL_SaveBMP(proof,(std::filesystem::path(qa)/"reference.bmp").string().c_str()));
        SDL_DestroySurface(proof);
    }
    static void detach(App &a) {
        a.releaseRenderResources();
        a.renderer_ = nullptr;
        a.window_ = nullptr;
    }
    static void frame(App &a) {
        auto tick = [&] {
            a.processEvents();
            a.update(0);
            a.input_.endFrame();
        };
        tick();
        ASSERT_TRUE(raidline::test::waitForUiAppPersistence(a.gameSession_,
            [&] { return a.profileUiBusy() || static_cast<bool>(a.pendingInventoryBarrierAction_); }, tick))
            << a.gameSession_.persistenceMessage();
    }
    static auto &flow(App &a) { return a.gameFlow_; }
    static const auto &profile(App &a) { return a.gameSession_.profile(); }
    static bool dialog(App &a) { return a.merchant_.dialogOpen(); }
    static bool services(App &a) { return a.merchantServices_; }
    static void settle(App &a) { a.updateFieldKitMotion(.4F); }
    static InputSystem &buttons(App &a) { return a.input_; }
    static GameplayInput controls(App &a) { return a.makeGameplayControls(); }
    static void poll(App &a) { a.processEvents(); }
    static bool radio(App &a, const SDL_Event &e) { return a.routeTownRadio(e); }
    static bool needsOpen(App &a) { return a.needsOpen_; }
    static bool editing(App &a) { return a.needsPanel_.editing(); }
    static void render(App &a) {
        a.render();
        ASSERT_TRUE(a.merchantReady_);
        if (!a.merchantServices_ && a.gameFlow_.activeBaseFacility()==BaseFacilityKind::Supply) {
            ASSERT_TRUE(a.merchantProjection_);
            EXPECT_EQ(a.merchantProjection_->revision, profile(a).revision);
        }
    }
};

namespace {
using Access = UiMerchantAppTestAccess;
class MerchantAppTest : public testing::Test {
protected:
    raidline::test::TemporaryDirectory directory;
    const ContentRegistry &content = publishedContentRegistry();
    std::unique_ptr<App> app;
    SDL_Window *window{};
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    ProfileContainerId pack;
    float scale{};

    void open(int width, bool supplies=false, bool nested=false, bool restock=false) {
        ASSERT_TRUE(SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy"));
        ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS));
        const int height = width * 9 / 16;
        scale = width / 1280.F;
        window = SDL_CreateWindow("Merchant test", width, height, SDL_WINDOW_HIDDEN);
        ASSERT_NE(window, nullptr);
        ASSERT_TRUE(raidline::test::createSoftwareRenderTarget(surface, renderer, width, height));
        ASSERT_TRUE(SDL_SetRenderLogicalPresentation(renderer, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX));

        directory.claim("raidline-merchant-", testing::UnitTest::GetInstance()->current_test_info()->name());
        auto p = makeNewPublishedProfile("merchant-app", content);
        p.tutorial = TutorialProgress::Complete;
        p.homeFounding.hintsDismissed = true;
        p.currency = 1500;
        AssetInstanceId bag{};
        for (const auto &[id, asset] : p.assets.records())
            if (asset.definitionId == ItemDefinitionId{"item.container.backpack_expedition"}) bag = id;
        ASSERT_NE(bag, 0U);
        ASSERT_TRUE(executeInventory(p, content, InventoryEquipCommand{bag, EquipmentSlotKind::Backpack},
                                     CommandContext{p.revision, "equip-pack"}).succeeded);
        pack = ProfileContainerId::compartment(bag, 0);
        if (nested) {
            auto create=[&](const char *name) {
                const auto &def=content.item(ItemDefinitionId{name});
                auto fit=findFirstProfileFit(p,content,pack,def,ItemOrientation::Degrees0);
                return p.assets.create(def,StoredAssetLocation{pack,fit.value()},1);
            };
            const auto rifle=create("item.weapon.m14"),frame=create("item.component.m14_tactical_frame");
            const auto lamp=create("item.component.weapon_flashlight_basic"),cell=create("item.battery.universal");
            ASSERT_TRUE(executeDeviceBatteryChange(p,content,{lamp,cell},{},{p.revision,"cell-a"}).succeeded);
            ASSERT_TRUE(executeWeaponComponentChange(p,content,{rifle,WeaponComponentSlot::Special,frame},{p.revision,"frame"}).succeeded);
            ASSERT_TRUE(executeWeaponComponentChange(p,content,{rifle,WeaponComponentSlot::Tactical,lamp},{p.revision,"lamp"}).succeeded);
        }
        if (supplies) {
            for (const auto *name : {"industrial_fasteners","cleaning_supplies","electronics"}) {
                const ItemDefinitionId item{std::string("item.loot.")+name};
                const auto &def = content.item(item);
                auto fit = findFirstProfileFit(p,content,pack,def,ItemOrientation::Degrees0);
                ASSERT_TRUE(fit);
                ASSERT_NE(p.assets.create(def,StoredAssetLocation{pack,*fit},1),0U);
                p.supplyTargets[item]=name==std::string("industrial_fasteners")?5U:6U;
            }
            // Exercise multi-cell and stackable goods together, including previously retired art.
            for (const auto *name:{"item.protective_gear.body_armor_heavy","item.protective_gear.helmet_heavy",
                 "item.loot.machine_tool_set","item.loot.copper_wire_spool","item.loot.sealed_water",
                 "item.loot.cola_basic","item.loot.canned_meal","item.loot.first_aid_stock",
                 "item.medical.medkit_alpha","item.medical.bandage_basic","item.medical.painkiller_basic",
                 "item.throwable.smoke_canister","item.throwable.fire_bottle","item.throwable.frag_grenade_basic",
                 "item.battery.universal","item.loot.lockpick","item.device.night_vision_basic"}) {
                const auto &def=content.item(ItemDefinitionId{name});
                const auto fit=findFirstProfileFit(p,content,pack,def,ItemOrientation::Degrees0);
                ASSERT_TRUE(fit) << name;
                ASSERT_NE(p.assets.create(def,StoredAssetLocation{pack,*fit},1),0u);
            }
        }
        if (restock) {
            const auto id=alpha_content::ammunition;
            const auto need=projectTownNeeds(p,content)[id];
            p.supplyTargets[id]=need.base+need.carried+63;
        }
        ASSERT_TRUE(SaveRepository(directory.path()).save(p, content.contentVersion()).succeeded);
        app = std::make_unique<App>();
        ASSERT_NO_FATAL_FAILURE(Access::attach(*app, window, renderer));
        auto &flow = Access::flow(*app);
        flow.configurePersistence(directory.path());
        ASSERT_TRUE(flow.continueGame());
        Access::frame(*app);
        ASSERT_TRUE(flow.openBaseFacilityForManagement(BaseFacilityKind::Supply));
        Access::frame(*app);
    }
    void TearDown() override {
        if (app) Access::detach(*app);
        app.reset();
        raidline::test::destroySoftwareRenderTarget(surface, renderer);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        ASSERT_NO_THROW(directory.cleanup());
    }
    const ProfileState &profile() const { return Access::profile(*app); }
    void draw(const char *name) {
        const char *dir = std::getenv("RAIDLINE_MERCHANT_QA_DIR");
        if (dir) SDL_Delay(125); // Capture the settled shelf after the tab transition.
        Access::render(*app);
        if (!dir) return;
        std::filesystem::create_directories(dir);
        ASSERT_TRUE(IMG_SavePNG(surface, (std::filesystem::path(dir) / (std::string(name)+".png")).string().c_str())) << SDL_GetError();
    }
    void click(float x, float y) {
        for (bool down : {true, false}) {
            SDL_Event e{};
            e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            e.button.button = SDL_BUTTON_LEFT;
            e.button.down = down;
            e.button.x = x * scale;
            e.button.y = y * scale;
            ASSERT_TRUE(SDL_PushEvent(&e));
        }
        Access::frame(*app);
    }
    static SDL_Event modalKey(SDL_Scancode code, bool down, bool repeat=false) {
        SDL_Event e{};
        e.type=down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode=code;
        e.key.key=SDL_GetKeyFromScancode(code,SDL_KMOD_NONE,false);
        e.key.down=down;
        e.key.repeat=repeat;
        return e;
    }
    static void enqueue(SDL_Event e) { ASSERT_TRUE(SDL_PushEvent(&e)); }
    void key(SDL_Scancode code) {
        for (bool down : {true, false}) {
            SDL_Event e{};
            e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            e.key.scancode = code;
            e.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
            e.key.down = down;
            ASSERT_TRUE(SDL_PushEvent(&e));
        }
        Access::frame(*app);
    }
    unsigned units(ProfileContainerId where, const ItemDefinitionId &definition) const {
        unsigned count{};
        for (const auto *asset : assetsInContainer(profile(), where))
            if (asset->definitionId == definition) count += asset->quantity;
        return count;
    }
    void checkPersisted() const {
        const auto reload = SaveRepository(directory.path()).load(content);
        ASSERT_EQ(reload.status, SaveLoadStatus::LoadedPrimary) << reload.message;
        ASSERT_TRUE(reload.profile);
        EXPECT_EQ(profileStateFingerprint(*reload.profile), profileStateFingerprint(profile()));
    }
};

TEST_F(MerchantAppTest, RestockingAndPartialSaleRefreshKitAndChecklistOnOneSave) {
    ASSERT_NO_FATAL_FAILURE(open(1280,false,false,true));
    const auto id=alpha_content::ammunition;
    const auto initial=projectTownNeeds(profile(),content).at(id);
    const auto show=[&](const char *bag,const char *list,int missing) {
        key(SDL_SCANCODE_ESCAPE);
        ASSERT_TRUE(Access::flow(*app).openBaseFacilityForManagement(BaseFacilityKind::Storage));
        Access::frame(*app);
        Access::settle(*app);
        const auto n=projectTownNeeds(profile(),content).at(id);
        EXPECT_EQ(n.base,initial.base);
        EXPECT_EQ(n.carried,initial.carried+63-missing);
        EXPECT_EQ(n.missing(),missing);
        draw(bag);
        key(SDL_SCANCODE_N);
        ASSERT_TRUE(Access::needsOpen(*app));
        draw(list);
        if (!missing) {
            click(473,174);
            draw("reserve-filled");
        }
        key(SDL_SCANCODE_ESCAPE);
        key(SDL_SCANCODE_ESCAPE);
        ASSERT_TRUE(Access::flow(*app).openBaseFacilityForManagement(BaseFacilityKind::Supply));
        Access::frame(*app);
    };
    ASSERT_NO_FATAL_FAILURE(show("empty-kit","reserve-start",63));
    click(179,423);
    click(232,231);
    ASSERT_TRUE(Access::dialog(*app));
    key(SDL_SCANCODE_6);
    key(SDL_SCANCODE_3);
    draw("order");
    key(SDL_SCANCODE_RETURN);
    EXPECT_EQ(units(pack,id),63u);
    draw("paid");
    ASSERT_NO_FATAL_FAILURE(show("filled-kit","no-shortage",0));
    click(388,150);
    click(762,303);
    ASSERT_TRUE(Access::dialog(*app));
    key(SDL_SCANCODE_7);
    draw("sell-seven");
    click(700,470);
    EXPECT_EQ(units(pack,id),56u);
    draw("sold");
    ASSERT_NO_FATAL_FAILURE(show("returned-kit","reserve-returned",7));
    checkPersisted();
    RecordProperty("base-stock",initial.base);
    RecordProperty("reserve",initial.reserve);
}

TEST_F(MerchantAppTest, OrderAndPartialSalePersistOnceAcrossDealers) {
    ASSERT_NO_FATAL_FAILURE(open(1280));
    draw("ordinary-pack-1280");
    const auto &item = content.item(alpha_content::ammunition);
    const auto stashBefore = units(ProfileContainerId::stash(), item.definitionId);
    const auto money = profile().currency;
    const auto revision = profile().revision;
    click(179, 423); // Ammunition category, then the first loose stack.
    click(232, 231);
    ASSERT_TRUE(Access::dialog(*app));
    key(SDL_SCANCODE_6);
    key(SDL_SCANCODE_3);
    draw("quantity-1280");
    EXPECT_EQ(profile().revision, revision);
    key(SDL_SCANCODE_RETURN);
    ASSERT_FALSE(Access::dialog(*app));
    EXPECT_EQ(profile().revision, revision + 1);
    EXPECT_EQ(profile().currency, money - 63 * item.marketBuyPrice);
    EXPECT_EQ(units(pack, item.definitionId), 63U);
    EXPECT_EQ(assetsInContainer(profile(), pack).size(), 2U);
    draw("split-1280");
    click(388, 150); // Switching merchants must not change the buyback quote.
    click(179, 243);
    draw("black-market-1280");
    click(762, 303); // Top-left cell of the equipped 9 x 6 backpack.
    ASSERT_TRUE(Access::dialog(*app));
    key(SDL_SCANCODE_7);
    draw("sell-1280");
    click(700, 470);
    ASSERT_FALSE(Access::dialog(*app));
    EXPECT_EQ(profile().revision, revision + 2);
    EXPECT_EQ(profile().currency, money - 63 * item.marketBuyPrice + 7 * item.marketRecyclePrice);
    EXPECT_EQ(units(pack, item.definitionId), 56U);
    draw("black-after-sale-1280");
    EXPECT_EQ(units(ProfileContainerId::stash(), item.definitionId), stashBefore);
    checkPersisted();
}

TEST_F(MerchantAppTest, ScaledWarehouseTradeCancellationAndServicesReturn) {
    ASSERT_NO_FATAL_FAILURE(open(1920));
    draw("ordinary-pack-1920");
    click(835, 150);
    draw("ordinary-stash-1920");
    const auto &item = content.item(alpha_content::ammunition);
    const auto stash = ProfileContainerId::stash();
    const auto before = units(stash, item.definitionId);
    const auto money = profile().currency;
    click(179, 423);
    click(232, 231);
    ASSERT_TRUE(Access::dialog(*app));
    key(SDL_SCANCODE_3);
    click(700, 470);
    ASSERT_FALSE(Access::dialog(*app));
    EXPECT_EQ(units(stash, item.definitionId), before + 3);
    EXPECT_EQ(units(pack, item.definitionId), 0U);
    EXPECT_EQ(profile().currency, money - 3 * item.marketBuyPrice);
    checkPersisted();
    const auto unchanged = profileStateFingerprint(profile());
    click(179, 237); // All categories.
    click(388, 150);
    draw("black-market-stash-1920");
    click(708, 249);
    ASSERT_TRUE(Access::dialog(*app));
    draw("stash-sale-1920");
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_FALSE(Access::dialog(*app));
    click(512, 149);
    ASSERT_TRUE(Access::services(*app));
    draw("services-1920");
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_FALSE(Access::services(*app));
    EXPECT_EQ(Access::flow(*app).activeBaseFacility(), BaseFacilityKind::Supply);
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_FALSE(Access::flow(*app).activeBaseFacility());
    EXPECT_EQ(profileStateFingerprint(profile()), unchanged);
}
TEST_F(MerchantAppTest, KnownIconsUseFullCellsAndHiddenItemsNeverResolveArt) {
    ASSERT_NO_FATAL_FAILURE(open(1280,true));
    ASSERT_NO_FATAL_FAILURE(Access::verifyInventoryBindings(*app));
    Access::gridProof(*app);
}

TEST_F(MerchantAppTest, ModalReleaseClearsHeldControlsWithoutActingOnTheWorld) {
    ASSERT_NO_FATAL_FAILURE(open(1280,true));
    key(SDL_SCANCODE_ESCAPE);
    ASSERT_TRUE(Access::flow(*app).openBaseFacilityForManagement(BaseFacilityKind::Storage));
    Access::frame(*app);
    Access::settle(*app);
    auto &input=Access::buttons(*app);
    const auto held={SDL_SCANCODE_W,SDL_SCANCODE_SPACE,SDL_SCANCODE_LSHIFT,SDL_SCANCODE_LCTRL,
                     SDL_SCANCODE_LALT,SDL_SCANCODE_V,SDL_SCANCODE_R,SDL_SCANCODE_F,SDL_SCANCODE_U};
    for (auto code:held) enqueue(modalKey(code,true));
    Access::poll(*app);
    ASSERT_TRUE(Access::controls(*app).moveUp);
    ASSERT_TRUE(Access::controls(*app).firePressed);
    ASSERT_TRUE(Access::controls(*app).meleeHeavyHeld);
    ASSERT_TRUE(input.supplyKeyHeld());
    // Prime a previous pointer hold without starting an inventory drag.
    SDL_Event pointer{};
    pointer.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    for(auto button:{SDL_BUTTON_LEFT,SDL_BUTTON_RIGHT}) {
        pointer.button.button=static_cast<Uint8>(button);
        input.handleEvent(pointer);
    }
    input.endFrame();
    key(SDL_SCANCODE_N);
    ASSERT_TRUE(Access::needsOpen(*app));
    for (auto code:held) enqueue(modalKey(code,false));
    pointer.type=SDL_EVENT_MOUSE_BUTTON_UP;
    for(auto button:{SDL_BUTTON_LEFT,SDL_BUTTON_RIGHT}) {
        pointer.button.button=static_cast<Uint8>(button);
        enqueue(pointer);
    }
    Access::poll(*app);
    EXPECT_FALSE(input.isControlPressed() || input.isShiftPressed() || input.supplyKeyHeld());
    EXPECT_FALSE(input.isPrimaryPointerPhysicallyPressed() || input.isSecondaryPointerPressed());
    EXPECT_FALSE(input.heavyMeleeHeld());
    EXPECT_TRUE(input.reloadTransitions().empty());
    EXPECT_FALSE(input.wasActionJustReleased(GameAction::WeaponLight));
    EXPECT_FALSE(input.wasActionJustReleased(GameAction::QuickMelee));
    key(SDL_SCANCODE_ESCAPE);
    ASSERT_FALSE(Access::needsOpen(*app));
    key(SDL_SCANCODE_ESCAPE);
    ASSERT_FALSE(Access::flow(*app).activeBaseFacility());
    const auto controls=Access::controls(*app);
    EXPECT_FALSE(controls.moveUp || controls.sprint || controls.aimDownSights);
    EXPECT_FALSE(controls.interactPressed || controls.meleePressed || controls.lightPressed);
    EXPECT_FALSE(controls.firePressed || controls.fireJustPressed || controls.firePhysicallyPressed);
    WeaponTriggerGate trigger;
    EXPECT_FALSE(trigger.prepare(1,WeaponFireMode::Automatic,3,
                 controls.firePressed,controls.fireJustPressed,true).pressed);
    enqueue(modalKey(SDL_SCANCODE_SPACE,true));
    Access::poll(*app);
    const auto fresh=Access::controls(*app);
    EXPECT_TRUE(fresh.firePressed && fresh.fireJustPressed);
    EXPECT_TRUE(trigger.prepare(1,WeaponFireMode::Automatic,3,
                fresh.firePressed,fresh.fireJustPressed,true).justPressed);
    enqueue(modalKey(SDL_SCANCODE_SPACE,false));
    Access::poll(*app);
    EXPECT_TRUE(input.wasActionJustReleased(GameAction::Fire));
}

TEST_F(MerchantAppTest, ModalReleaseMerchantAndRadioDoNotCommitCombatGestures) {
    ASSERT_NO_FATAL_FAILURE(open(1280,true));
    auto &input=Access::buttons(*app);
    for (bool radio:{false,true}) {
        const auto keys={SDL_SCANCODE_R,SDL_SCANCODE_U,SDL_SCANCODE_4,SDL_SCANCODE_5};
        for(auto code:keys) input.handleEvent(modalKey(code,true));
        input.endFrame();
        for(auto code:keys) {
            if(radio) {
                ASSERT_TRUE(Access::radio(*app,modalKey(code,false)));
            } else enqueue(modalKey(code,false));
        }
        if(!radio) Access::poll(*app);
        EXPECT_TRUE(input.reloadTransitions().empty());
        for(auto action:{GameAction::Reload,GameAction::WeaponLight,GameAction::SelectThrowable,GameAction::Heal}) {
            EXPECT_FALSE(input.isActionPressed(action));
            EXPECT_FALSE(input.wasActionJustReleased(action));
        }
        input.endFrame();
    }
    // Releasing only one binding cannot release the other held binding.
    input.handleEvent(modalKey(SDL_SCANCODE_E,true));
    input.handleEvent(modalKey(SDL_SCANCODE_F,true));
    input.endFrame();
    enqueue(modalKey(SDL_SCANCODE_F,false));
    Access::poll(*app);
    EXPECT_FALSE(input.supplyKeyHeld());
    EXPECT_TRUE(input.isActionPressed(GameAction::Interact));
    enqueue(modalKey(SDL_SCANCODE_E,false));
    enqueue(modalKey(SDL_SCANCODE_SPACE,true));
    Access::poll(*app);
    EXPECT_FALSE(input.isActionPressed(GameAction::Interact));
    key(SDL_SCANCODE_ESCAPE);
    ASSERT_FALSE(Access::flow(*app).activeBaseFacility());
    enqueue(modalKey(SDL_SCANCODE_SPACE,true,true));
    Access::poll(*app);
    EXPECT_FALSE(Access::controls(*app).firePressed);
    enqueue(modalKey(SDL_SCANCODE_SPACE,false));
    Access::poll(*app);
}

TEST_F(MerchantAppTest, ModalReleaseFocusLossCannotReplayOrLatchAnUnfocusedPress) {
    ASSERT_NO_FATAL_FAILURE(open(1280,true));
    key(SDL_SCANCODE_ESCAPE);
    ASSERT_TRUE(Access::flow(*app).openBaseFacilityForManagement(BaseFacilityKind::Storage));
    Access::frame(*app);
    Access::settle(*app);
    key(SDL_SCANCODE_N);
    ASSERT_TRUE(Access::needsOpen(*app));
    auto &input=Access::buttons(*app);
    input.handleEvent(modalKey(SDL_SCANCODE_R,true));
    SDL_Event e{};
    e.type=SDL_EVENT_WINDOW_FOCUS_LOST;
    enqueue(e);
    enqueue(modalKey(SDL_SCANCODE_SPACE,true));
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button=SDL_BUTTON_LEFT;
    enqueue(e);
    e.type=SDL_EVENT_WINDOW_FOCUS_GAINED;
    enqueue(e);
    enqueue(modalKey(SDL_SCANCODE_R,true,true));
    Access::poll(*app);
    EXPECT_FALSE(Access::needsOpen(*app));
    EXPECT_FALSE(input.isPrimaryPointerPhysicallyPressed());
    EXPECT_FALSE(input.isActionPressed(GameAction::Reload));
    EXPECT_TRUE(input.reloadTransitions().empty());
    EXPECT_FALSE(Access::controls(*app).firePhysicallyPressed);
}

TEST_F(MerchantAppTest, NeedsAcceptsInputOnceAndReturnsToInventory) {
    ASSERT_NO_FATAL_FAILURE(open(1280,true));
    draw("merchant-loot");
    click(388,150);
    draw("merchant-special");
    click(226,150);
    click(179,303);
    draw("medical");
    click(179,243);
    click(835,150);
    click(232,390);
    ASSERT_TRUE(Access::dialog(*app));
    draw("crate");
    key(SDL_SCANCODE_ESCAPE);
    ASSERT_FALSE(Access::dialog(*app));
    key(SDL_SCANCODE_ESCAPE);
    ASSERT_TRUE(Access::flow(*app).openBaseFacilityForManagement(BaseFacilityKind::Storage));
    Access::frame(*app);
    Access::settle(*app);
    draw("bag-markers");
    key(SDL_SCANCODE_N);
    ASSERT_TRUE(Access::needsOpen(*app));
    draw("needs");
    const auto before=profile().revision;
    click(455,264);
    ASSERT_TRUE(Access::editing(*app));
    key(SDL_SCANCODE_7);
    draw("needs-edit");
    key(SDL_SCANCODE_RETURN);
    ASSERT_EQ(profile().revision,before+1);
    EXPECT_EQ(std::count_if(profile().supplyTargets.begin(),profile().supplyTargets.end(),
        [](const auto &v){return v.second==7;}),1);
    checkPersisted();
    draw("needs-updated");
    click(452,264);
    key(SDL_SCANCODE_2);
    key(SDL_SCANCODE_ESCAPE);
    ASSERT_FALSE(Access::editing(*app));
    EXPECT_EQ(profile().revision,before+1);
    click(600,174);
    draw("needs-catalog");
    click(1000,607);
    draw("needs-page-two");
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_FALSE(Access::needsOpen(*app));
    EXPECT_EQ(Access::flow(*app).activeBaseFacility(), BaseFacilityKind::Storage);
    checkPersisted();
}

TEST_F(MerchantAppTest, EquippedPartsAreVisibleAndCancellationPreservesEverything) {
    ASSERT_NO_FATAL_FAILURE(open(1280,false,true));
    draw("nested");
    const auto unchanged=profileStateFingerprint(profile());
    click(762,303);
    ASSERT_TRUE(Access::dialog(*app));
    draw("nested-sale");
    key(SDL_SCANCODE_ESCAPE);
    EXPECT_EQ(profileStateFingerprint(profile()),unchanged);
    click(762,303);
    key(SDL_SCANCODE_RETURN);
    EXPECT_EQ(profile().currency,1796U);
    EXPECT_TRUE(assetsInContainer(profile(),pack).empty());
    checkPersisted();
}

// Read the optional upgrade fixture without ever saving into its directory.
TEST(MerchantPersistenceTest, FirstOrderAndReserveRoundTripWithLegacyInventory) {
    const auto &content = publishedContentRegistry();
    auto profile = makeNewPublishedProfile("merchant-round-trip",content);
    if (const auto *fixture = std::getenv("RAIDLINE_ECONOMY_COPY")) {
        const auto result = SaveRepository(std::filesystem::u8path(fixture)).load(content);
        ASSERT_EQ(result.status,SaveLoadStatus::LoadedPrimary) << result.message;
        ASSERT_TRUE(result.profile);
        profile = *result.profile;
    }
    // The store is already open. The early save need not have visited the police station.
    const auto &item = content.item(alpha_content::ammunition);
    const auto balance = profile.currency;
    const auto fingerprint = profileStateFingerprint(profile);
    const auto oldCount = profile.assets.records().size();
    raidline::test::TemporaryDirectory tmp("raidline-order-");
    SaveRepository store(tmp.path());
    ASSERT_TRUE(store.save(profile,content.contentVersion()).succeeded);
    const auto initial = store.load(content);
    ASSERT_TRUE(initial.profile);
    ASSERT_EQ(profileStateFingerprint(*initial.profile),fingerprint);
    const MerchantTradeCommand buy{item.definitionId,0,ProfileContainerId::stash(),1,item.marketBuyPrice};
    ASSERT_TRUE(executeEconomy(profile,content,buy,{profile.revision,"upgrade-buy"}).succeeded);
    ASSERT_EQ(profile.currency,balance-item.marketBuyPrice);
    const ItemDefinitionId bolts{"item.loot.industrial_fasteners"};
    ASSERT_TRUE(executeEconomy(profile,content,SetSupplyTargetCommand{bolts,7},
        {profile.revision,"upgrade-target"}).succeeded);
    ASSERT_TRUE(store.save(profile,content.contentVersion()).succeeded);
    const auto saved = SaveRepository(tmp.path()).load(content);
    ASSERT_EQ(saved.status,SaveLoadStatus::LoadedPrimary) << saved.message;
    ASSERT_TRUE(saved.profile);
    EXPECT_EQ(saved.profile->supplyTargets.at(bolts),7);
    EXPECT_EQ(profileStateFingerprint(*saved.profile),profileStateFingerprint(profile));
    RecordProperty("original-assets",std::to_string(oldCount));
    RecordProperty("balance",std::to_string(balance));
    RecordProperty("after",std::to_string(saved.profile->currency));
}

TEST(MerchantNestedTest, QuoteEqualsProceedsForBothLightsAndInstalledBatteries) {
    const auto &content=publishedContentRegistry();
    auto p=makeNewPublishedProfile("nested",content);
    auto create=[&](const char *name) {
        const auto &def=content.item(ItemDefinitionId{name});
        auto fit=findFirstProfileFit(p,content,ProfileContainerId::stash(),def,ItemOrientation::Degrees0);
        return p.assets.create(def,StoredAssetLocation{ProfileContainerId::stash(),fit.value()},1);
    };
    const auto rifle=create("item.weapon.m14"),frame=create("item.component.m14_tactical_frame");
    const auto lamp=create("item.component.weapon_flashlight_basic"),cell=create("item.battery.universal");
    const auto spare=create("item.component.weapon_flashlight_basic"),other=create("item.battery.universal");
    ASSERT_TRUE(executeDeviceBatteryChange(p,content,{lamp,cell},{},{p.revision,"cell-a"}).succeeded);
    ASSERT_TRUE(executeDeviceBatteryChange(p,content,{spare,other},{},{p.revision,"cell-b"}).succeeded);
    ASSERT_TRUE(executeWeaponComponentChange(p,content,{rifle,WeaponComponentSlot::Special,frame},{p.revision,"frame"}).succeeded);
    ASSERT_TRUE(executeWeaponComponentChange(p,content,{rifle,WeaponComponentSlot::Tactical,lamp},{p.revision,"lamp"}).succeeded);
    for (auto id : {rifle,spare}) {
        const auto projection=projectUiMerchant(p,content,UiLanguage::SimplifiedChinese);
        const auto &items=projection.pockets[1].items;
        auto it=std::ranges::find(items,id,&UiMerchantItem::instance);
        ASSERT_NE(it,items.end());
        ASSERT_EQ(it->batteries,1U);
        EXPECT_EQ(it->attachments,id==rifle?2U:0U);
        const auto amount=it->price.value();
        const auto before=p;
        MerchantTradeCommand order{it->definition,id,ProfileContainerId::stash(),1,amount};
        ASSERT_TRUE(executeEconomy(p,content,order,{p.revision,id==rifle?"rifle":"spare"}).succeeded);
        std::uint64_t removed{};
        std::string parts;
        for (const auto &[oldId,asset]:before.assets.records()) {
            if (p.assets.find(oldId)) continue;
            const auto value = content.item(asset.definitionId).marketRecyclePrice * asset.quantity;
            removed += value;
            if (!parts.empty()) parts += ",";
            parts += std::to_string(value);
        }
        EXPECT_EQ(p.currency-before.currency,amount);
        EXPECT_EQ(amount,removed);
        EXPECT_EQ(p.assets.find(id),nullptr);
        EXPECT_EQ(p.assets.find(cell),nullptr);
        EXPECT_EQ(p.assets.find(other)!=nullptr,id==rifle);
        RecordProperty(id==rifle?"nested":"lamp",std::to_string(amount));
        RecordProperty(id==rifle?"nestedPaid":"lampPaid",std::to_string(p.currency-before.currency));
        RecordProperty(id==rifle?"nestedParts":"lampParts",parts);
    }
}
} // namespace

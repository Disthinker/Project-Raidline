#include "ui_gunsmith_art.h"
#include "ui_native_gun.h"

#include "authored_weapon_layer.h"
#include "authored_weapon_pose.h"
#include "content_registry.h"
#include "gun_catalog.h"
#include "weapon_component_domain.h"
#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <algorithm>
#include <cstdlib>
#include <memory>

namespace {
using Kind = AuthoredGunKind;
struct Reference {const char* id; std::uint64_t rgba; Kind kind;};
// FNV-1a over each independent V4.1 finished base PNG, all 128 x 56 RGBA
// texels including transparent margins. No in-game recomposition in the oracle.
constexpr Reference reference[]{
    {"item.weapon.g17",0x9cc4d54560c5a625ULL,Kind::Pistol},
    {"item.weapon.g18",0xd861441769f0f07cULL,Kind::Pistol},
    {"item.weapon.m1911",0x9c7e5c275f883f8bULL,Kind::Pistol},
    {"item.weapon.rev357",0xab2fbf1a0704071dULL,Kind::Pistol},
    {"item.weapon.desert_eagle",0x3ab205bf57410bd9ULL,Kind::Pistol},
    {"item.weapon.mp5",0xcbc5313f1fd49dd0ULL,Kind::Compact},
    {"item.weapon.uzi",0x8bc99af6f8b17764ULL,Kind::Compact},
    {"item.weapon.vector",0x1b1db665e0fa7118ULL,Kind::Compact},
    {"item.weapon.p90",0x075825f3549c896aULL,Kind::Compact},
    {"item.weapon.thompson",0xf969ab23e2282e0eULL,Kind::Compact},
    {"item.weapon.m870",0x21399522fcd0f75bULL,Kind::Rifle},
    {"item.weapon.m1014",0xd36f2a6a24403418ULL,Kind::Rifle},
    {"item.weapon.s12k",0xdf1665b876a9befdULL,Kind::Rifle},
    {"item.weapon.shotgun725",0xeccee3fecbbea9ccULL,Kind::Rifle},
    {"item.weapon.m4a1",0xd4c4f7eacd5f1730ULL,Kind::Rifle},
    {"item.weapon.car15",0x04a14e59e1898aa5ULL,Kind::Rifle},
    {"item.weapon.m16a4",0x95182c1cac14bb4cULL,Kind::Rifle},
    {"item.weapon.k416",0xc345afce4a99dd58ULL,Kind::Rifle},
    {"item.weapon.akm",0xf5f3aa80be5a1eadULL,Kind::Rifle},
    {"item.weapon.ak12",0x5148f8ea7f26875dULL,Kind::Rifle},
    {"item.weapon.aks74u",0x26a8e1c57c91bb74ULL,Kind::Rifle},
    {"item.weapon.aug",0xbf001fc927bd5794ULL,Kind::Rifle},
    {"item.weapon.qbz95",0x44bb7e6315b8a5fdULL,Kind::Rifle},
    {"item.weapon.scarh",0x141f7fd371931c2cULL,Kind::Rifle},
    {"item.weapon.m14",0x8e1134605e06eec9ULL,Kind::Rifle},
    {"item.weapon.sks",0x5256ee8c7e65f216ULL,Kind::Rifle},
    {"item.weapon.sr25",0x3fbae44b4eb33398ULL,Kind::Rifle},
    {"item.weapon.svd",0x1a6a3d831a73de1cULL,Kind::Rifle},
    {"item.weapon.vss",0x8b5ebf8b5facafc9ULL,Kind::Rifle},
    {"item.weapon.m700",0xa4962c3547f8ef50ULL,Kind::Rifle},
    {"item.weapon.awm",0x5bc854a9146b2aa5ULL,Kind::Rifle},
    {"item.weapon.sv98",0x8d64f3fd470e52c9ULL,Kind::Rifle},
    {"item.weapon.m82",0x2f32ae348d802d2dULL,Kind::Rifle},
    {"item.weapon.m249",0x1239059a4108da70ULL,Kind::Rifle},
    {"item.weapon.pkm",0x989f53868df8f1aeULL,Kind::Rifle},
    {"item.weapon.qjb201",0x065f4668c27271e0ULL,Kind::Rifle},
    {"item.weapon.93r",0x5805ddb7097d9124ULL,Kind::Pistol},
    {"item.weapon.mini14",0x587caf4d1dd199fcULL,Kind::Rifle},
    {"item.weapon.r93",0x540d83c8509123b4ULL,Kind::Rifle},
};
static_assert(std::size(reference)==39);

class UiNativeGunTest : public testing::Test {
protected:
    const std::filesystem::path root=std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
    SDL_Surface* surface{};
    SDL_Renderer* renderer{};
    UiGunsmithArt art;
    void SetUp() override {
        surface=SDL_CreateSurface(384,256,SDL_PIXELFORMAT_RGBA32);
        ASSERT_TRUE(surface);
        renderer=SDL_CreateSoftwareRenderer(surface);
        ASSERT_TRUE(renderer);
        ASSERT_TRUE(art.load(renderer,root/"gunsmith/v1"));
        ASSERT_TRUE(art.loadHeldScalePilot(renderer,root/"gunsmith/held_scale_pilot_v1"));
        ASSERT_TRUE(art.loadNative39(root/"gunsmith/native39"));
    }
    void TearDown() override {
        art={};
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
    }
    void clear() {
        ASSERT_TRUE(SDL_SetRenderDrawColor(renderer,0,0,0,0));
        ASSERT_TRUE(SDL_RenderClear(renderer));
    }
    std::uint64_t read(bool left) const {
        std::uint64_t hash=14695981039346656037ULL;
        for (int y=0; y<56; ++y) {
            const auto* row=static_cast<const Uint8*>(surface->pixels)+y*surface->pitch;
            for (int x=0; x<128; ++x) for (int c=0; c<4; ++c) {
                hash^=row[(left ? 127-x : x)*4+c];
                hash*=1099511628211ULL;
            }
        }
        return hash;
    }
    void check(const UiGunsmithArt::Sprite& image, bool left, std::uint64_t expected) {
        clear();
        const SDL_FRect box{0,0,128,56};
        ASSERT_EQ(image.texture.get()->w,128);
        ASSERT_EQ(image.texture.get()->h,56);
        ASSERT_TRUE(SDL_RenderTexture(renderer,image.texture.get(),nullptr,&box));
        ASSERT_TRUE(SDL_RenderPresent(renderer));
        EXPECT_EQ(read(left),expected);
    }
};

TEST_F(UiNativeGunTest, FinishedSheetsMatchAllModelIDsInBothDirections) {
    for (const auto& ref : reference) {
        SCOPED_TRACE(ref.id);
        const auto* right=art.preview(renderer,ref.id,{});
        const auto* left=art.preview(renderer,ref.id,{},true);
        ASSERT_TRUE(right && left && left->muzzleExit && right->muzzleExit);
        check(*right,false,ref.rgba);
        check(*left,true,ref.rgba);
        EXPECT_EQ(right,art.preview(renderer,ref.id,{}));
        EXPECT_EQ(right->content.x+right->content.w+left->content.x,128);
        EXPECT_EQ(right->muzzleExit->x+left->muzzleExit->x,128);
        EXPECT_EQ(right->muzzleExit->y,left->muzzleExit->y);
        for (const auto& [name,p] : right->anchors) {
            EXPECT_EQ(p.x+left->anchors.at(name).x,128) << name;
            EXPECT_EQ(p.y,left->anchors.at(name).y) << name;
        }
    }
    EXPECT_EQ(art.preview(renderer,"item.weapon.g17",{"item.component.native_missing"}),nullptr);
    EXPECT_EQ(art.preview(renderer,"item.weapon.not_in_catalog",{}),nullptr);
}

TEST_F(UiNativeGunTest, EachPublishedPartMountHasACompleteNativeProjection) {
    const auto& content=publishedContentRegistry();
    std::size_t verified=0;
    for (const auto& part:content.items()) {
        if (!part.weaponComponent || !part.definitionId.value().starts_with("item.component.native_")) continue;
        const auto id=part.definitionId.value();
        SCOPED_TRACE(id);
        for (const auto& rule:part.weaponComponent->mounts) {
            const auto gun=rule.weapon.value();
            SCOPED_TRACE(gun);
            std::vector<std::string> ids{std::string(id)};
            for (const auto& dep:rule.requiresAll) ids.emplace_back(dep.value());
            if (gun39::missingMount(gun,id,ids)) {
                for (const auto& host:content.items()) {
                    if (!weaponComponentSlotFor(host,rule.weapon)) continue;
                    ids.emplace_back(host.definitionId.value());
                    if (!gun39::missingMount(gun,id,ids) && gun39::conflicts(gun,ids).empty()) break;
                    ids.pop_back();
                }
            }
            ASSERT_FALSE(gun39::missingMount(gun,id,ids));
            ASSERT_TRUE(gun39::conflicts(gun,ids).empty());
            const auto* sprite=art.preview(renderer,gun,ids);
            ASSERT_TRUE(sprite && sprite->texture.valid() && sprite->muzzleExit);
            EXPECT_TRUE(sprite->anchors.contains(std::string(weaponComponentSlotKey(rule.slot))));
            EXPECT_TRUE(sprite->anchors.contains("grip_near"));
            ++verified;
        }
    }
    EXPECT_GT(verified,0U);
    RecordProperty("mounts",static_cast<int>(verified));
}

TEST_F(UiNativeGunTest, InventoryAndHeldMuzzleStayCorrectWhileTurningAndAiming) {
    const auto& registry=publishedContentRegistry();
    AuthoredWeaponLayer layer;
    ASSERT_TRUE(layer.load(renderer,root));
    constexpr int cellW=216, cellH=112;
    const auto* qa=std::getenv("RAIDLINE_NATIVE39_QA_DIR");
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> sheet{
        qa ? SDL_CreateSurface(cellW*6,cellH*13,SDL_PIXELFORMAT_RGBA32) : nullptr,SDL_DestroySurface};
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> comparison{
        qa ? SDL_CreateSurface(cellW*3,cellH*39,SDL_PIXELFORMAT_RGBA32) : nullptr,SDL_DestroySurface};
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> lift{
        qa ? SDL_CreateSurface(cellW*3,cellH*39,SDL_PIXELFORMAT_RGBA32) : nullptr,SDL_DestroySurface};
    if (qa) ASSERT_TRUE(sheet && comparison && lift);
    for (const auto& ref : reference) {
        SCOPED_TRACE(ref.id);
        auto profile=makeNewAlphaProfile("native39-qa",registry);
        const auto& item=registry.item(ItemDefinitionId{ref.id});
        ASSERT_FALSE(item.compatibleEquipmentSlots.empty());
        const auto weapon=profile.assets.create(item,EquippedAssetLocation{item.compatibleEquipmentSlots.front()});
        ASSERT_NE(weapon,0U);
        art.invalidateProfileCache();
        for (bool left : {false,true}) {
            const auto* inventory=art.sprite(renderer,profile,registry,weapon,left);
            ASSERT_TRUE(inventory);
            check(*inventory,left,ref.rgba);
            const auto ground=nativeGroundArt(item,inventory,nullptr);
            ASSERT_NE(ground.texture,nullptr);
            const auto flat=ground.size(ItemOrientation::Degrees0);
            const auto turned=ground.size(ItemOrientation::Degrees90);
            EXPECT_EQ(flat.x,2*inventory->content.w);
            EXPECT_EQ(flat.y,2*inventory->content.h);
            EXPECT_EQ(turned.x,flat.y);
            EXPECT_EQ(turned.y,flat.x);
            clear();
            ASSERT_TRUE(ground.draw(renderer,{0,0,turned.x,turned.y},ItemOrientation::Degrees90));
            ASSERT_TRUE(SDL_RenderPresent(renderer));
            const auto* held=art.sprite(renderer,profile,registry,weapon,left,true);
            ASSERT_TRUE(held && held->muzzleExit && held->anchors.contains("grip_near"));
            const std::string_view model=ref.id;
            if (model=="item.weapon.m14" || model=="item.weapon.s12k" || model=="item.weapon.m4a1") {
                ASSERT_TRUE(held->nativeWorldPixels);
                EXPECT_EQ(held->worldPixelSize,2.F);
                EXPECT_EQ(held->content.w,inventory->content.w);
                EXPECT_EQ(held->content.h,inventory->content.h);
            }
            const auto far=held->anchors.find("grip_far");
            const AuthoredGunSprite image{held->texture.get(),held->content,held->anchors.at("grip_near"),
                far==held->anchors.end() ? std::nullopt : std::optional{far->second},
                held->nativeWorldPixels,held->muzzleExit,{},held->casingLength,held->worldPixelSize};
            if (sheet) {
                const int row=static_cast<int>(&ref-reference);
                const int gray=(row%2) ? 124 : 138;
                SDL_SetRenderDrawColor(renderer,gray,gray+5,gray+7,255);
                ASSERT_TRUE(SDL_RenderClear(renderer));
                AuthoredWeaponPoseInput side;
                side.active={weapon,ref.kind};
                side.motion.left=left;
                side.aimDirection={left ? -1.F : 1.F,0};
                if (!left) {
                    AuthoredWeaponPoseClock sequence;
                    for (int stage=0; stage<3; ++stage) {
                        side.aimRequested=stage!=0;
                        side.adsProgress=stage*.5F;
                        sequence.update(side,1.F/60);
                        ASSERT_TRUE(SDL_RenderClear(renderer));
                        layer.draw(renderer,{6,11,90,90},layer.compose(sequence.frame()),&image);
                        ASSERT_TRUE(SDL_RenderPresent(renderer));
                        const SDL_Rect crop{0,0,cellW,cellH};
                        SDL_Rect tile{stage*cellW,row*cellH,cellW,cellH};
                        ASSERT_TRUE(SDL_BlitSurface(surface,&crop,lift.get(),&tile));
                    }
                    ASSERT_TRUE(SDL_RenderClear(renderer));
                }
                side.aimRequested=true;
                side.adsProgress=1.F;
                AuthoredWeaponPoseClock clock;
                clock.update(side,0);
                layer.draw(renderer,{left ? 120.F : 6.F,11,90,90},layer.compose(clock.frame()),&image);
                ASSERT_TRUE(SDL_RenderPresent(renderer));
                const SDL_Rect sample{0,0,cellW,cellH};
                SDL_Rect dest{(row%3*2+static_cast<int>(left))*cellW,row/3*cellH,cellW,cellH};
                ASSERT_TRUE(SDL_BlitSurface(surface,&sample,sheet.get(),&dest));
                if (!left) {
                    // Compare active art, 1x and 2x in the exact same authored pose.
                    dest={0,row*cellH,cellW,cellH};
                    ASSERT_TRUE(SDL_BlitSurface(surface,&sample,comparison.get(),&dest));
                    const auto support=inventory->anchors.find("grip_far");
                    for (int scale : {1,2}) {
                        const AuthoredGunSprite probe{inventory->texture.get(),inventory->content,
                            inventory->anchors.at("grip_near"),
                            support==inventory->anchors.end() ? std::nullopt : std::optional{support->second},
                            true,inventory->muzzleExit,{},inventory->casingLength,float(scale)};
                        SDL_SetRenderDrawColor(renderer,gray,gray+5,gray+7,255);
                        ASSERT_TRUE(SDL_RenderClear(renderer));
                        layer.draw(renderer,{6,11,90,90},layer.compose(clock.frame()),&probe);
                        ASSERT_TRUE(SDL_RenderPresent(renderer));
                        dest.x=scale*cellW;
                        ASSERT_TRUE(SDL_BlitSurface(surface,&sample,comparison.get(),&dest));
                    }
                }
            }
            for (float ads : {0.F,.42F,1.F}) {
                AuthoredWeaponPoseInput input;
                input.active={weapon,ref.kind};
                input.motion.left=left;
                input.aimRequested=ads>0;
                input.adsProgress=ads;
                input.aimDirection={left ? -.8F : .8F,-.6F};
                AuthoredWeaponPoseClock clock;
                clock.update(input,0);
                const auto pose=layer.compose(clock.frame());
                AuthoredWeaponComposition isolated;
                for (std::size_t i=0; i<pose.count; ++i)
                    if (pose.draws[i].part==AuthoredSpritePart::Gun)
                        isolated.draws[isolated.count++]=pose.draws[i];
                ASSERT_EQ(isolated.count,1U);
                constexpr SDL_FRect bounds{147,94,90,90};
                const auto point=layer.muzzlePoint(bounds,isolated,&image);
                ASSERT_TRUE(point);
                clear();
                layer.draw(renderer,bounds,isolated,&image);
                ASSERT_TRUE(SDL_RenderPresent(renderer));
                bool touches=false;
                for (int y=-1; y<=1; ++y) for (int x=-1; x<=1; ++x) {
                    Uint8 r{},g{},b{},a{};
                    if (SDL_ReadSurfacePixel(surface,int(point->x)+x,int(point->y)+y,&r,&g,&b,&a) && a)
                        touches=true;
                }
                EXPECT_TRUE(touches) << "left=" << left << " ads=" << ads;
            }
        }
    }
    if (sheet) {
        const auto directory=std::filesystem::u8path(qa);
        std::filesystem::create_directories(directory);
        const auto path=(directory/"held-39.bmp").u8string();
        ASSERT_TRUE(SDL_SaveBMP(sheet.get(),reinterpret_cast<const char*>(path.c_str())));
        const auto poses=(directory/"pose-39.bmp").u8string();
        ASSERT_TRUE(SDL_SaveBMP(lift.get(),reinterpret_cast<const char*>(poses.c_str())));
        const auto scales=(directory/"held-scales.bmp").u8string();
        ASSERT_TRUE(SDL_SaveBMP(comparison.get(),reinterpret_cast<const char*>(scales.c_str())));
    }
}

TEST_F(UiNativeGunTest, MuzzleFittingUsesActualInventoryAndRestoresBothViews) {
    const auto& content=publishedContentRegistry();
    const auto& item=content.item(ItemDefinitionId{"item.weapon.g17"});
    const auto gun=item.definitionId.value();
    auto profile=makeNewAlphaProfile("native39-mount",content);
    const auto weapon=profile.assets.create(item,EquippedAssetLocation{item.compatibleEquipmentSlots.front()});
    ASSERT_NE(weapon,0U);
    const auto& all=content.items();
    const auto part=std::ranges::find_if(all,[&](const auto& def) {
        return def.definitionId.value().starts_with("item.component.native_") &&
            weaponComponentSlotFor(def,item.definitionId)==WeaponComponentSlot::Muzzle &&
            gun39::resolve(gun,{std::string(def.definitionId.value())}).valid;
    });
    ASSERT_NE(part,all.end());
    const auto* before=art.sprite(renderer,profile,content,weapon,false,true);
    ASSERT_TRUE(before && before->muzzleExit);
    const auto original=*before->muzzleExit;
    EXPECT_EQ(before->worldPixelSize,1.F);
    const auto id=profile.assets.create(*part,InstalledWeaponComponentLocation{weapon});
    ASSERT_NE(id,0U);
    ++profile.revision;
    for (bool left : {false,true}) {
        const auto* draft=art.preview(renderer,gun,{std::string(part->definitionId.value())},left);
        ASSERT_TRUE(draft && draft->muzzleExit);
        EXPECT_GT(draft->content.w,21);
        for (bool held : {false,true}) {
            const auto* current=art.sprite(renderer,profile,content,weapon,left,held);
            ASSERT_TRUE(current && current->muzzleExit);
            EXPECT_EQ(current->nativeWorldPixels,held);
            EXPECT_EQ(current->worldPixelSize,2.F);
            EXPECT_EQ(current->muzzleExit->x,draft->muzzleExit->x);
            EXPECT_EQ(current->muzzleExit->y,draft->muzzleExit->y);
            EXPECT_EQ(current->anchors.at("muzzle").x,draft->anchors.at("muzzle").x);
            EXPECT_EQ(current->content.w,draft->content.w);
        }
    }
    ASSERT_TRUE(profile.assets.erase(id));
    ++profile.revision;
    const auto* restored=art.sprite(renderer,profile,content,weapon,false,true);
    ASSERT_TRUE(restored && restored->muzzleExit);
    EXPECT_EQ(restored->worldPixelSize,1.F);
    EXPECT_EQ(restored->muzzleExit->x,original.x);
    EXPECT_EQ(restored->muzzleExit->y,original.y);
    const auto* bag=art.sprite(renderer,profile,content,weapon);
    ASSERT_TRUE(bag);
    check(*bag,false,reference[0].rgba);
    const auto standard=profile.assets.create(content.item(ItemDefinitionId{"item.magazine.g17_17"}),
        InstalledMagazineLocation{weapon});
    ASSERT_NE(standard,0U);
    ++profile.revision;
    const auto* standardHeld=art.sprite(renderer,profile,content,weapon,false,true);
    ASSERT_TRUE(standardHeld && standardHeld->muzzleExit);
    EXPECT_EQ(standardHeld->worldPixelSize,1.F);
    EXPECT_EQ(standardHeld->muzzleExit->x,original.x);
    ASSERT_TRUE(profile.assets.erase(standard));
    const auto extended=profile.assets.create(content.item(ItemDefinitionId{"item.magazine.g17_33"}),
        InstalledMagazineLocation{weapon});
    ASSERT_NE(extended,0U);
    ++profile.revision;
    for (bool left : {false,true}) for (bool held : {false,true}) {
        const auto* fitted=art.sprite(renderer,profile,content,weapon,left,held);
        ASSERT_TRUE(fitted);
        check(*fitted,left,0x8a49b44b5e8ec833ULL);
    }
}
} // namespace

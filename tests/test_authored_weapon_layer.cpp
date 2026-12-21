#include "authored_weapon_layer.h"
#include "player_muzzle_vfx.h"
#include "gameplay_world.h"
#include "authored_weapon_pose.h"
#include "content_registry.h"
#include "ui_gunsmith_art.h"
#include "weapon_component_domain.h"
#include "test_temp_directory.h"
#include <SDL3_image/SDL_image.h>
#include <cstdlib>
#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace
{
using Layer = AuthoredSpritePart;
using Json = nlohmann::json;

const AuthoredSpriteDraw &findDraw(const AuthoredWeaponComposition &c, Layer part)
{
    for (std::size_t i = 0; i < c.count; ++i)
        if (c.draws[i].part == part) return c.draws[i];
    throw std::logic_error("missing rendered layer");
}

void sameRect(SDL_FRect a, SDL_FRect b)
{
    EXPECT_FLOAT_EQ(a.x, b.x);
    EXPECT_FLOAT_EQ(a.y, b.y);
    EXPECT_FLOAT_EQ(a.w, b.w);
    EXPECT_FLOAT_EQ(a.h, b.h);
}

SDL_FRect sourceRect(const Json &value)
{
    return {value[0].get<float>(), value[1].get<float>(), value[2].get<float>(), value[3].get<float>()};
}

class AuthoredWeaponLayerTest : public testing::Test
{
protected:
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    AuthoredWeaponLayer layer;
    Json atlas;

    void SetUp() override
    {
        surface = SDL_CreateSurface(256, 192, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(surface, nullptr);
        renderer = SDL_CreateSoftwareRenderer(surface);
        ASSERT_NE(renderer, nullptr) << SDL_GetError();
        const auto root = std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
        ASSERT_TRUE(layer.load(renderer, root)) << SDL_GetError();
        std::ifstream in(root / "characters/player/authored_weapon_v1/atlas.json");
        in >> atlas;
    }

    void TearDown() override
    {
        layer = {};
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
    }

    std::vector<Uint8> render(const AuthoredWeaponComposition &c)
    {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
        EXPECT_TRUE(SDL_RenderClear(renderer));
        layer.draw(renderer, {16, 16, 128, 128}, c);
        EXPECT_TRUE(SDL_RenderPresent(renderer));
        const auto *pixels = static_cast<const Uint8 *>(surface->pixels);
        return {pixels, pixels + surface->pitch * surface->h};
    }
};

TEST_F(AuthoredWeaponLayerTest, AllUnarmedSupportFootEntriesUseTheirOwnAuthoredPixels)
{
    for (const auto &entry : atlas.at("unarmedEntryVariants"))
    {
        const bool left = entry.at("facing") == "left";
        const auto source = entry.at("walkFrame").get<unsigned>();
        AuthoredWeaponPoseInput input;
        input.motion = {source >= 4 ? PlayerMotionClip::WalkToRunFar : PlayerMotionClip::WalkToRunNear,
                        0, left, static_cast<std::uint8_t>(source % 4)};
        for (const auto &frame : entry.at("frames"))
        {
            AuthoredWeaponPoseClock clock;
            clock.update(input, 0);
            const auto c = layer.compose(clock.frame());
            ASSERT_EQ(c.count, 1U);
            EXPECT_EQ(c.draws.front().part, Layer::Body);
            sameRect(c.draws.front().source, sourceRect(frame.at("body")));
            ++input.motion.index;
        }
    }
}

TEST_F(AuthoredWeaponLayerTest, PickupOrderFreeHandsAndMovingFeetFollowAuthoredFrames)
{
    for (const auto &clip : atlas.at("clips"))
    {
        const bool large = clip.at("key") == "large_draw_hip";
        if (!large && clip.at("key") != "small_draw_hip") continue;
        const bool left = clip.at("facing") == "left";
        AuthoredWeaponPoseFrame pose;
        pose.gun = large ? AuthoredGunKind::Rifle : AuthoredGunKind::Pistol;
        pose.motion = {PlayerMotionClip::Walk, 1, left};
        pose.bodyClip = left ? "modv2-held-walk-left" : "modv2-held-walk-right";
        pose.bodyIndex = 1;
        pose.aimDirection = {left ? -1.0F : 1.0F, 0};
        const auto steady = layer.compose(pose);
        pose.drawing = true;
        for (const auto &f : clip.at("frames"))
        {
            SCOPED_TRACE(pose.upperIndex);
            const auto &authored = f.at("loadouts").at(large ? "large" : "small");
            const auto c = layer.compose(pose);
            ASSERT_EQ(c.count, 6U);
            sameRect(findDraw(c, Layer::NearFoot).source, findDraw(steady, Layer::NearFoot).source);
            sameRect(findDraw(c, Layer::FarFoot).source, findDraw(steady, Layer::FarFoot).source);
            sameRect(findDraw(c, Layer::UpperBody).source, findDraw(steady, Layer::UpperBody).source);
            const auto &gun = findDraw(c, Layer::Gun);
            const auto &hand = findDraw(c, Layer::NearHand);
            const auto &far = findDraw(c, Layer::FarHand);
            if (authored.at("hands").at("near").at("attached") == true)
            {
                EXPECT_FLOAT_EQ(hand.position.x, gun.position.x);
                EXPECT_FLOAT_EQ(hand.position.y, gun.position.y);
            }
            else EXPECT_GT(std::hypot(hand.position.x - gun.position.x, hand.position.y - gun.position.y), 1.0);
            if (authored.at("hands").at("far").at("attached") == false)
            {
                const auto &at = authored.at("hands").at("far").at("at");
                EXPECT_FLOAT_EQ(far.position.x - gun.position.x, at[0].get<float>() - authored.at("weapon").at("at")[0].get<float>());
                EXPECT_FLOAT_EQ(far.position.y - gun.position.y, at[1].get<float>() - authored.at("weapon").at("at")[1].get<float>());
            }
            const auto &order = authored.at("order");
            const auto gunIndex = std::find(order.begin(), order.end(), "weapon") - order.begin();
            EXPECT_EQ(c.draws[gunIndex].part, Layer::Gun);
            EXPECT_NE(std::find(order.begin(), order.end(), "upper"), order.end());
            const auto torsoIndex = std::find(order.begin(), order.end(), "upper") - order.begin();
            EXPECT_EQ(c.draws[torsoIndex].part, Layer::UpperBody);
            ++pose.upperIndex;
        }
    }
}

TEST_F(AuthoredWeaponLayerTest, ReplacementGunKeepsDrawOrderAndMovesOnlyTheAttachedSupportHand)
{
    auto* bitmap = SDL_CreateSurface(8,4,SDL_PIXELFORMAT_RGBA32);
    ASSERT_NE(bitmap,nullptr);
    ASSERT_TRUE(SDL_FillSurfaceRect(bitmap,nullptr,SDL_MapSurfaceRGBA(bitmap,0,0,0,0)));
    const SDL_Rect marker{4,2,1,1};
    ASSERT_TRUE(SDL_FillSurfaceRect(bitmap,&marker,SDL_MapSurfaceRGBA(bitmap,255,0,255,255)));
    std::unique_ptr<SDL_Texture,decltype(&SDL_DestroyTexture)> texture{
        SDL_CreateTextureFromSurface(renderer,bitmap),SDL_DestroyTexture};
    SDL_DestroySurface(bitmap);
    ASSERT_TRUE(texture);
    AuthoredWeaponPoseInput input;
    input.active = {17,AuthoredGunKind::Rifle};
    input.aimDirection = {0.8F,-0.6F};
    AuthoredWeaponPoseClock clock;
    clock.update(input,0.0F);
    const auto full = layer.compose(clock.frame());
    ASSERT_EQ(full.count,6U);
    // Keep the actual hand/gun order, isolating their pixels from the torso which
    // intentionally occludes the support hand on this authored idle frame.
    AuthoredWeaponComposition composed;
    for (const auto& d : full.draws)
        if (d.part == Layer::FarHand || d.part == Layer::Gun) composed.draws[composed.count++]=d;
    ASSERT_EQ(composed.count,2U);
    SDL_SetTextureBlendMode(texture.get(),SDL_BLENDMODE_BLEND);
    AuthoredGunSprite art{texture.get(),{0,0,8,4},SDL_FPoint{2,2},SDL_FPoint{6,2}};
    const auto snapshot = [&] {
        SDL_SetRenderDrawColor(renderer,0,0,0,0); SDL_RenderClear(renderer);
        layer.draw(renderer,{16,16,128,128},composed,&art);
        SDL_RenderPresent(renderer);
        const auto* p=static_cast<const Uint8*>(surface->pixels);
        return std::vector<Uint8>(p,p+surface->pitch*surface->h);
    };
    auto far=std::find_if(composed.draws.begin(),composed.draws.end(),[](const auto& d){ return d.part==Layer::FarHand; });
    ASSERT_NE(far,composed.draws.end());
    far->attached = false;
    const auto reaching = snapshot();
    art.farGrip = SDL_FPoint{0,0};
    EXPECT_EQ(snapshot(),reaching);
    far->attached=true;
    const auto held=snapshot();
    art.farGrip=SDL_FPoint{6,2};
    EXPECT_NE(snapshot(),held);
    EXPECT_NE(snapshot(),render(composed));
}

TEST_F(AuthoredWeaponLayerTest, AllGunProfilesKeepBothGripsOnADiagonalAndReverseAimContinuously)
{
    for (bool left : {false, true})
        for (auto gun : {AuthoredGunKind::Rifle, AuthoredGunKind::Compact, AuthoredGunKind::Pistol})
        {
            AuthoredWeaponPoseInput input;
            input.motion.left = left;
            input.active = {17, gun};
            input.aimDirection = {left ? -0.6F : 0.6F, -0.8F};
            input.aimRequested = true;
            input.adsProgress = 0.47F;
            AuthoredWeaponPoseClock clock;
            clock.update(input, 0.0F);
            const auto rising = layer.compose(clock.frame());
            ASSERT_EQ(rising.count, 6U);
            auto pose = clock.frame();
            const auto &g = findDraw(rising, Layer::Gun);
            const auto &n = findDraw(rising, Layer::NearHand);
            const auto &f = findDraw(rising, Layer::FarHand);
            EXPECT_FLOAT_EQ(n.position.x, g.position.x);
            EXPECT_FLOAT_EQ(n.position.y, g.position.y);
            const auto key = std::string(left ? "left.weapon." : "right.weapon.") +
                             (gun == AuthoredGunKind::Pistol ? "small" : gun == AuthoredGunKind::Compact ? "compact" : "large");
            const auto &definition = atlas.at("parts").at(key);
            const auto &a = definition.at("nearGrip"), &b = definition.at("farGrip");
            const auto x = b[0].get<double>() - a[0].get<double>(), y = b[1].get<double>() - a[1].get<double>();
            const auto angle = g.angle * std::numbers::pi / 180.0;
            EXPECT_NEAR(f.position.x, g.position.x + x * std::cos(angle) - y * std::sin(angle), 0.01);
            EXPECT_NEAR(f.position.y, g.position.y + x * std::sin(angle) + y * std::cos(angle), 0.01);

            input.aimRequested = false;
            clock.update(input, 0.0F);
            const auto lowering = layer.compose(clock.frame());
            const auto &other = findDraw(lowering, Layer::Gun);
            EXPECT_NEAR(g.position.x, other.position.x, 0.01);
            EXPECT_NEAR(g.position.y, other.position.y, 0.01);
            const auto pixels = render(rising);
            EXPECT_TRUE(std::any_of(pixels.begin(), pixels.end(), [](auto v) { return v != 0; }));
            EXPECT_EQ(render(layer.compose(pose)), pixels);
            pose.aimDirection.y *= -1;
            EXPECT_NE(render(layer.compose(pose)), pixels);
        }
}
TEST_F(AuthoredWeaponLayerTest, FiveGunPilotKeepsNativePixelsAndAlignedMountsInBothDirections)
{
    const auto assets = std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
    const auto nativeRoot = assets / "gunsmith/held_scale_pilot_v1";
    UiGunsmithArt art;
    ASSERT_TRUE(art.load(renderer, assets / "gunsmith/v1"));
    ASSERT_TRUE(art.loadHeldScalePilot(renderer, nativeRoot));
    const auto &content = publishedContentRegistry();
    auto profile = makeNewAlphaProfile("held-scale-render", content);
    const auto create = [&](std::string_view definition) {
        const auto &item = content.item(ItemDefinitionId{std::string(definition)});
        const auto stash = ProfileContainerId::stash();
        const auto spot = findFirstProfileFit(profile, content, stash, item, ItemOrientation::Degrees0);
        if (!spot) {
            ADD_FAILURE() << "Test inventory is full";
            return AssetInstanceId{};
        }
        return profile.assets.create(item, StoredAssetLocation{stash, *spot});
    };
    struct GunCase {
        const char *name;
        AuthoredGunKind kind;
        const char *firstPart;
        const char *secondPart;
    };
    constexpr std::array cases{
        GunCase{"g17", AuthoredGunKind::Pistol, "g_mag25", "panoramic_red_dot"},
        GunCase{"mp5", AuthoredGunKind::Compact, "mp5_drum50", ""},
        GunCase{"akm", AuthoredGunKind::Rifle, "ak_mag40", "panoramic_red_dot"},
        GunCase{"awm", AuthoredGunKind::Rifle, "lr01_scope", "panoramic_red_dot"},
        GunCase{"pkm", AuthoredGunKind::Rifle, "pkm_belt_box", ""}
    };
    const auto writeFrame = [&](const std::string &name) {
        if (const char *directory = std::getenv("RAIDLINE_HELD_SCALE_QA_DIR")) {
            const auto root = std::filesystem::path(directory);
            std::filesystem::create_directories(root);
            ASSERT_TRUE(SDL_SaveBMP(surface, (root / (name + ".bmp")).string().c_str()));
        }
    };
    for (const auto &test : cases) {
        const auto definition = ItemDefinitionId{std::string("item.weapon.") + test.name};
        const auto weapon = create(definition.value());
        ASSERT_NE(weapon, 0U);
        std::array<AssetInstanceId,2> parts{};
        parts[0] = create(std::string("item.component.") + test.firstPart);
        if (*test.secondPart) parts[1] = create(std::string("item.component.") + test.secondPart);
        const auto change = [&](AssetInstanceId part, bool remove=false) {
            const auto &item = content.item(profile.assets.find(part)->definitionId);
            const auto slot = weaponComponentSlotFor(item, definition);
            ASSERT_TRUE(slot);
            const auto receipt = executeWeaponComponentChange(profile, content, {weapon, *slot, remove ? 0 : part},
                {profile.revision, "held-fixture-" + std::to_string(profile.revision)});
            ASSERT_TRUE(receipt.succeeded) << receipt.message;
        };
        for (bool left : {false, true}) {
            const std::string direction = left ? "left" : "right";
            SCOPED_TRACE(std::string(test.name) + "-" + direction);
            const auto *gun = art.sprite(renderer, profile, content, weapon, left, true);
            ASSERT_TRUE(gun && gun->nativeWorldPixels);
            const auto *inventory = art.sprite(renderer, profile, content, weapon, left);
            ASSERT_TRUE(inventory && !inventory->nativeWorldPixels);
            const auto near = gun->anchors.at("grip_near");
            if (definition.value() == "item.weapon.awm" || definition.value() == "item.weapon.pkm") {
                const auto far = gun->anchors.at("grip_far");
                const float forward = (far.x - near.x) * (left ? -1.0F : 1.0F);
                EXPECT_GT(forward, 20);
                EXPECT_LT(forward, 35);
            }
            const auto source = nativeRoot / test.name / (direction + ".png");
            std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> expected{
                IMG_Load(source.string().c_str()), SDL_DestroySurface};
            ASSERT_TRUE(expected);
            EXPECT_EQ(gun->content.w, expected->w - 12);
            EXPECT_EQ(gun->content.h, expected->h - 12);

            // Render through the same gun-layer path at a 90-unit avatar.
            // Check the whole bare silhouette against its frozen directional PNG.
            AuthoredWeaponComposition isolated;
            isolated.draws[0] = {Layer::Gun, {0,0,8,4}, {32,32}};
            isolated.count = 1;
            const AuthoredGunSprite reference{gun->texture.get(), gun->content, near, {}, true};
            SDL_SetRenderDrawColor(renderer, 0,0,0,0);
            ASSERT_TRUE(SDL_RenderClear(renderer));
            constexpr SDL_FRect bounds{78,37,90,90};
            layer.draw(renderer, bounds, isolated, &reference);
            ASSERT_TRUE(SDL_RenderPresent(renderer));
            const int x = static_cast<int>(std::floor(bounds.x + bounds.w/2 - near.x));
            const int y = static_cast<int>(std::floor(bounds.y + bounds.h/2 - near.y));
            int area = 0;
            for(int yy=0; yy<surface->h; ++yy) for(int xx=0; xx<surface->w; ++xx) {
                Uint8 r{},g{},b{},a{};
                ASSERT_TRUE(SDL_ReadSurfacePixel(surface,xx,yy,&r,&g,&b,&a));
                area += a != 0;
            }
            int opaque = 0;
            unsigned differences = 0;
            for(int yy=0; yy<expected->h-12; ++yy) for(int xx=0; xx<expected->w-12; ++xx) {
                Uint8 er{},eg{},eb{},ea{}, ar{},ag{},ab{},aa{};
                ASSERT_TRUE(SDL_ReadSurfacePixel(expected.get(),xx+6,yy+6,&er,&eg,&eb,&ea));
                ASSERT_TRUE(SDL_ReadSurfacePixel(surface,x+xx,y+yy,&ar,&ag,&ab,&aa));
                opaque += ea != 0;
                differences += aa != ea || (ea && (ar!=er || ag!=eg || ab!=eb));
            }
            EXPECT_EQ(area, opaque);
            EXPECT_EQ(differences, 0U);

            const auto anchors = gun->anchors;
            const auto before = profileStateFingerprint(profile);
            const auto renderPose = [&](const char *state, PlayerMotionClip motion, bool aim,
                                        const UiGunsmithArt::Sprite &sprite) {
                AuthoredWeaponPoseInput input;
                input.motion = {motion, static_cast<std::uint8_t>(motion == PlayerMotionClip::Walk ? 3 : 0), left};
                input.active = {weapon, test.kind};
                input.aimRequested = aim;
                input.adsProgress = aim ? 1.0F : 0.0F;
                input.aimDirection = {left ? -1.0F : 1.0F, aim ? -.25F : 0.0F};
                AuthoredWeaponPoseClock clock;
                clock.update(input,0);
                const auto pose = layer.compose(clock.frame());
                ASSERT_EQ(pose.count, 6U);
                const auto grip = [&](const char *handle) -> std::optional<SDL_FPoint> {
                    const auto it = sprite.anchors.find(handle);
                    return it == sprite.anchors.end() ? std::nullopt : std::optional{it->second};
                };
                const AuthoredGunSprite held{sprite.texture.get(), sprite.content, grip("grip_near"), grip("grip_far"), true};
                EXPECT_EQ(held.farGrip.has_value(), test.kind != AuthoredGunKind::Pistol);
                SDL_SetRenderDrawColor(renderer, 30,36,38,255);
                ASSERT_TRUE(SDL_RenderClear(renderer));
                layer.draw(renderer, bounds, pose, &held);
                ASSERT_TRUE(SDL_RenderPresent(renderer));
                writeFrame(std::string(test.name)+"-"+direction+"-"+state);
            };
            renderPose("bare", PlayerMotionClip::Idle, false, *gun);
            EXPECT_EQ(profileStateFingerprint(profile), before);
            change(parts[0]);
            const auto *first = art.sprite(renderer,profile,content,weapon,left,true);
            ASSERT_TRUE(first);
            renderPose("part", PlayerMotionClip::Idle, false, *first);
            if (parts[1]) change(parts[1]);
            const auto *fitted = art.sprite(renderer,profile,content,weapon,left,true);
            ASSERT_TRUE(fitted && fitted->nativeWorldPixels);
            for (const auto &[key, point] : anchors) {
                const auto current = fitted->anchors.at(key);
                const auto mountedNear = fitted->anchors.at("grip_near");
                EXPECT_NEAR(current.x - mountedNear.x, point.x - near.x, .001);
                EXPECT_NEAR(current.y - mountedNear.y, point.y - near.y, .001);
            }
            renderPose("walk", PlayerMotionClip::Walk, false, *fitted);
            renderPose("ads", PlayerMotionClip::Idle, true, *fitted);
            const auto *normal = art.sprite(renderer,profile,content,weapon,left);
            ASSERT_TRUE(normal && !normal->nativeWorldPixels);
            for (const auto part : parts)
                if (part && std::holds_alternative<InstalledWeaponComponentLocation>(profile.assets.find(part)->location))
                    change(part,true);
            const auto *restored = art.sprite(renderer,profile,content,weapon,left,true);
            ASSERT_TRUE(restored);
            sameRect(restored->content, reference.source);
        }
    }
    const auto nonPilot = create("item.weapon.m14");
    const auto *legacy = art.sprite(renderer,profile,content,nonPilot,false,true);
    ASSERT_TRUE(legacy);
    EXPECT_EQ(legacy, art.sprite(renderer,profile,content,nonPilot,false));
}

TEST_F(AuthoredWeaponLayerTest, EnlargedGunKeepsMountedPartAtNativeSizeAndPivot)
{
    raidline::test::TemporaryDirectory tmp;
    ASSERT_NO_THROW(tmp.claim("raidline-held-scale-", "calibration-test"));
    const auto root = tmp.path();
    const auto bitmap = [&](const char *name, int width, int height, bool isPart) {
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image{
            SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
        ASSERT_TRUE(image);
        ASSERT_TRUE(SDL_FillSurfaceRect(image.get(), nullptr, SDL_MapSurfaceRGBA(image.get(), 0, 0, 0, 0)));
        const SDL_Rect block = isPart ? SDL_Rect{3, 1, 6, 4} : SDL_Rect{0, 0, width, height};
        const auto color = isPart ? SDL_MapSurfaceRGBA(image.get(), 252, 6, 113, 255)
                                  : SDL_MapSurfaceRGBA(image.get(), 39, 57, 84, 255);
        ASSERT_TRUE(SDL_FillSurfaceRect(image.get(), &block, color));
        ASSERT_TRUE(SDL_SaveBMP(image.get(), (root / name).string().c_str()));
    };
    bitmap("body.bmp",21,14,false);
    bitmap("part.bmp",12,8,true);
    {
        std::ofstream catalog(root / "catalog.json");
        catalog << R"({"parts":{"item.component.g_mag25":{"image":"part.bmp","pivot":[5,3],"layer":3}},
          "guns":{"item.weapon.g17":{"body":"body.bmp","canvas":[21,14],
            "anchors":{"magazine":[8,9],"grip_near":[5,9]}}}})";
    }
    UiGunsmithArt art;
    ASSERT_TRUE(art.load(renderer, root));
    const auto pilotRoot = std::filesystem::path(__FILE__).parent_path().parent_path() / "assets/gunsmith/held_scale_pilot_v1";
    ASSERT_TRUE(art.loadHeldScalePilot(renderer, pilotRoot));
    const auto &content = publishedContentRegistry();
    auto profile = makeNewAlphaProfile("native-pivot-proof", content);
    AssetInstanceId weapon{};
    for (const auto &[id, asset] : profile.assets.records())
        if (asset.definitionId == ItemDefinitionId{"item.weapon.g17"}) weapon = id;
    ASSERT_NE(weapon, 0U);
    const auto &part = content.item(ItemDefinitionId{"item.component.g_mag25"});
    const auto stash = ProfileContainerId::stash();
    const auto fit = findFirstProfileFit(profile, content, stash, part, ItemOrientation::Degrees0);
    ASSERT_TRUE(fit);
    const auto id = profile.assets.create(part, StoredAssetLocation{stash,*fit});
    ASSERT_TRUE(executeWeaponComponentChange(profile, content, {weapon, WeaponComponentSlot::Magazine, id},
        {profile.revision, "native-pivot-proof-install"}).succeeded);
    for (bool left : {false, true}) {
        const auto *sprite = art.sprite(renderer, profile, content, weapon, left, true);
        ASSERT_TRUE(sprite && sprite->nativeWorldPixels);
        const auto mount = sprite->anchors.at("magazine");
        const SDL_FRect destination{10,10,sprite->content.w,sprite->content.h};
        SDL_SetRenderDrawColor(renderer, 0,0,0,0);
        ASSERT_TRUE(SDL_RenderClear(renderer));
        ASSERT_TRUE(SDL_RenderTexture(renderer, sprite->texture.get(), &sprite->content, &destination));
        ASSERT_TRUE(SDL_RenderPresent(renderer));
        int minX = surface->w, maxX = -1, minY = surface->h, maxY = -1;
        for (int y = 0; y < 70; ++y) for (int x = 0; x < 80; ++x) {
            Uint8 r{},g{},b{},a{};
            ASSERT_TRUE(SDL_ReadSurfacePixel(surface, x,y,&r,&g,&b,&a));
            if (r != 252 || g != 6 || b != 113 || a != 255) continue;
            minX = std::min(minX, x); maxX = std::max(maxX, x);
            minY = std::min(minY, y); maxY = std::max(maxY, y);
        }
        EXPECT_EQ(maxX-minX+1, 6);
        EXPECT_EQ(maxY-minY+1, 4);
        const float pivotX = static_cast<float>(minX-10) + (left ? 4.0F : 2.0F);
        const float pivotY = static_cast<float>(minY-10) + 2.0F;
        EXPECT_NEAR(pivotX, mount.x, .51);
        EXPECT_NEAR(pivotY, mount.y, .51);
    }
}

}


TEST_F(AuthoredWeaponLayerTest, VisualMuzzleLandsOnDrawnPixelsThroughBothFacingsAndAimTransitions)
{
    const auto root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets";
    UiGunsmithArt art;
    ASSERT_TRUE(art.load(renderer,root/"gunsmith/v1"));
    ASSERT_TRUE(art.loadNative39(root/"gunsmith/native39"));
    ASSERT_TRUE(art.loadHeldScalePilot(renderer,root/"gunsmith/held_scale_pilot_v1"));
    const auto &content=publishedContentRegistry();
    for (const auto &item : content.items()) {
        if (!item.weaponUse) continue;
        auto profile=makeNewAlphaProfile("muzzle-qa",content);
        const auto store=[&](const auto& def) {
            const auto stash=ProfileContainerId::stash();
            const auto spot=findFirstProfileFit(profile,content,stash,def,ItemOrientation::Degrees0);
            return spot ? profile.assets.create(def,StoredAssetLocation{stash,*spot}) : AssetInstanceId{};
        };
        const auto weapon=store(item);
        ASSERT_NE(weapon,0U) << item.definitionId.value();
        for (const bool fitted : {false,true}) {
            if (fitted) {
                // A declared slot alone need not accept the item on the stock
                // receiver. Exercise the first real, successful installation.
                bool platform=false, mounted=false;
                std::string reason;
                for (const auto& part:content.items()) {
                    const auto slot=weaponComponentSlotFor(part,item.definitionId);
                    if (!slot) continue;
                    platform=true;
                    if (item.definitionId.value()=="item.weapon.m14" &&
                        part.definitionId.value()!="item.component.m14_tactical_frame") continue;
                    const auto pid=store(part);
                    ASSERT_NE(pid,0U);
                    const auto receipt=executeWeaponComponentChange(profile,content,{weapon,*slot,pid},
                        {profile.revision,"muzzle-fixture"});
                    if (receipt.succeeded) { mounted=true; break; }
                    reason=receipt.message;
                    ASSERT_TRUE(profile.assets.erase(pid));
                }
                if (!platform) continue;
                ASSERT_TRUE(mounted) << item.definitionId.value() << ": " << reason;
            }
            for (bool left : {false,true}) for (float ads : {0.F,.42F,1.F}) {
                SCOPED_TRACE(std::string(item.definitionId.value())+(left?" left ":" right ")+std::to_string(ads));
                const auto kind=item.visualRecoilFamily==WeaponRecoilFamily::Pistol ? AuthoredGunKind::Pistol :
                    item.visualRecoilFamily==WeaponRecoilFamily::Compact ? AuthoredGunKind::Compact : AuthoredGunKind::Rifle;
                AuthoredWeaponPoseInput input;
                input.active={weapon,kind}; input.motion.left=left; input.adsProgress=ads; input.aimRequested=ads>0;
                input.aimDirection={left?-.8F:.8F,-.6F};
                AuthoredWeaponPoseClock clock; clock.update(input,0);
                AuthoredWeaponComposition gun;
                gun.draws[gun.count++]=findDraw(layer.compose(clock.frame()),Layer::Gun);
                std::optional<AuthoredGunSprite> replacement;
                const auto *sprite=art.sprite(renderer,profile,content,weapon,left,true);
                if (sprite) {
                    ASSERT_TRUE(sprite->muzzleExit);
                    const auto near=sprite->anchors.find("grip_near");
                    const auto grip = near==sprite->anchors.end() ? std::nullopt : std::optional{near->second};
                    replacement.emplace(AuthoredGunSprite{sprite->texture.get(),sprite->content,grip,{},
                                                           sprite->nativeWorldPixels,sprite->muzzleExit,{},sprite->casingLength,
                                                           sprite->worldPixelSize});
                } else ASSERT_TRUE(item.compatibilityOnly);
                const auto *image=replacement ? &*replacement : nullptr;
                const SDL_FRect bounds{left ? 121.F : 45.F,78,90,90};
                const auto pt=layer.muzzlePoint(bounds,gun,image);
                ASSERT_TRUE(pt);
                SDL_SetRenderDrawColor(renderer,0,0,0,0); SDL_RenderClear(renderer);
                layer.draw(renderer,bounds,gun,image);
                SDL_RenderPresent(renderer);
                bool touches=false;
                for (int y=-1;y<=1;++y) for (int x=-1;x<=1;++x) {
                    Uint8 r{},g{},b{},a{};
                    if (SDL_ReadSurfacePixel(surface,int(pt->x)+x,int(pt->y)+y,&r,&g,&b,&a) && a) touches=true;
                }
                if (!touches) {
                    float nearest=1000;
                    for (int y=0;y<surface->h;++y) for (int x=0;x<surface->w;++x) {
                        Uint8 r{},g{},b{},a{};
                        if (SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a) && a)
                            nearest=std::min(nearest,std::hypot(x+.5F-pt->x,y+.5F-pt->y));
                    }
                    ADD_FAILURE() << "fitted=" << fitted << " point=" << pt->x << "," << pt->y << " nearest=" << nearest;
                }
            }
        }
        // A different profile may reuse the same numeric asset identity and revision.
        art=UiGunsmithArt{};
        ASSERT_TRUE(art.load(renderer,root/"gunsmith/v1"));
        ASSERT_TRUE(art.loadNative39(root/"gunsmith/native39"));
        ASSERT_TRUE(art.loadHeldScalePilot(renderer,root/"gunsmith/held_scale_pilot_v1"));
    }
}

TEST_F(AuthoredWeaponLayerTest, ShotIdFreezesWorldPointAndNearWallClipsTracerAndFlash)
{
    const auto root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets/vfx/player_muzzle_v43";
    PlayerMuzzleVfx fx;
    ASSERT_TRUE(fx.load(renderer,root));
    const std::array<BallisticBlocker,1> wall{{{1,{{85,0},{8,192}}}}};
    fx.accept({1,{60,92},{1,0}},{75,92},{40,92},3,42,wall);
    fx.accept({1,{60,92},{1,0}},{126,100},{90,100},3,42,wall);
    ASSERT_TRUE(fx.last());
    EXPECT_EQ(fx.last()->muzzle.x,75.F);
    EXPECT_EQ(fx.particleCount(),6U);
    SDL_SetRenderDrawColor(renderer,0,0,0,0); SDL_RenderClear(renderer);
    fx.draw(renderer,wall);
    fx.tracer(renderer,{1,{60,92},{145,92},{1,0},TracerStyle::Weak,.42F,85,500},wall);
    SDL_RenderPresent(renderer);
    bool visible=false;
    for (int y=0;y<surface->h;++y) for (int x=0;x<surface->w;++x) {
        Uint8 r{},g{},b{},a{};
        ASSERT_TRUE(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
        if (x>85) ASSERT_EQ(a,0U);
        visible|=a!=0;
    }
    EXPECT_TRUE(visible);
    fx.accept({2,{71,92},{1,0}},{102,92},{40,92},3,42,wall);
    ASSERT_TRUE(fx.last()->blocked);
    EXPECT_EQ(fx.particleCount(),6U);
    for (ShotId id=3;id<90;++id) {
        fx.advance(.05F);
        fx.accept({id,{60,92},{1,0}},{75,92},{40,92},3,42,{});
        EXPECT_LE(fx.particleCount(),96U);
    }
    fx.advance(.6F);
    EXPECT_GT(fx.particleCount(),0U);
    fx.advance(0);
    EXPECT_GT(fx.particleCount(),0U);
    fx.clear();
    EXPECT_EQ(fx.particleCount(),0U);
    EXPECT_FALSE(fx.last());
}

TEST_F(AuthoredWeaponLayerTest, BurstSmokeRisesInWorldAndPauseAndRedrawDoNotAdvanceIt)
{
    PlayerMuzzleVfx fx;
    const auto root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets/vfx/player_muzzle_v43";
    ASSERT_TRUE(fx.load(renderer,root));
    for (ShotId id=1;id<=6;++id) {
        fx.advance(.08F);
        const Vec2 at{80.F+id*2,120};
        fx.accept({id,at,{1,0}},at,at,3,12,{});
    }
    fx.advance(.7F); // Only the suspended tail remains.
    ASSERT_GT(fx.particleCount(),0U);
    const auto paint=[&]() {
        SDL_SetRenderDrawColor(renderer,0,0,0,0);
        EXPECT_TRUE(SDL_RenderClear(renderer));
        fx.draw(renderer,{});
        SDL_RenderPresent(renderer);
        std::vector<Uint8> result;
        for (int y=0;y<surface->h;++y) for (int x=0;x<surface->w;++x) {
            Uint8 r{},g{},b{},a{};
            SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a);
            result.push_back(a);
        }
        return result;
    };
    const auto first=paint();
    unsigned visible=0,aboveMuzzle=0;
    for (int y=0;y<surface->h;++y) for (int x=0;x<surface->w;++x) {
        const auto alpha=first[y*surface->w+x];
        EXPECT_LE(alpha,93); // 36 percent cap after the jet highlight.
        if (alpha>5) {
            ++visible;
            aboveMuzzle+=y<120 ? 1U : 0U;
        }
    }
    EXPECT_GT(visible,9U);
    // Expanded edges and curls may now overlap the muzzle line.
    EXPECT_GT(aboveMuzzle,visible/2);
    RecordProperty("smoke_pixels_above_muzzle",aboveMuzzle);
    RecordProperty("visible_smoke_pixels",visible);
    fx.advance(0);
    EXPECT_EQ(paint(),first);
    fx.advance(4);
    EXPECT_EQ(fx.particleCount(),0U);
}

TEST_F(AuthoredWeaponLayerTest, DynamicMuzzleSmokeDriftsAfterFiringAndMatchesAllThreeFrameRates)
{
    const auto root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets/vfx/player_muzzle_v43";
    const auto paint=[&](PlayerMuzzleVfx &fx,std::span<const BallisticBlocker> walls) {
        SDL_SetRenderDrawColor(renderer,0,0,0,0);
        EXPECT_TRUE(SDL_RenderClear(renderer));
        fx.draw(renderer,walls);
        EXPECT_TRUE(SDL_RenderPresent(renderer));
        std::vector<Uint8> alpha;
        for (int y=0;y<surface->h;++y) for (int x=0;x<surface->w;++x) {
            Uint8 r{},g{},b{},a{};
            EXPECT_TRUE(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
            alpha.push_back(a);
        }
        return alpha;
    };
    const auto centroid=[&](const auto &pixels) {
        double xSum=0, mass=0;
        for (std::size_t index=0;index<pixels.size();++index) {
            mass+=pixels[index];
            xSum+=(index%surface->w)*pixels[index];
        }
        EXPECT_GT(mass,0);
        return mass>0 ? xSum/mass : 0.0;
    };
    const auto replay=[&](PlayerMuzzleVfx &fx,int fps,float wind) {
        constexpr Vec2 muzzle{72,128};
        const auto dt=1.F/static_cast<float>(fps);
        ShotId id=1;
        for(int i=0;i<fps*3/2;++i) {
            if(i<fps*6/10 && i%(fps/10)==0)
                fx.accept({id++,muzzle,{1,0}},muzzle,muzzle,3,12,{});
            fx.advance(dt,i<fps*6/10 ? 0.F : wind);
        }
    };
    PlayerMuzzleVfx still,wind;
    ASSERT_TRUE(still.load(renderer,root));
    ASSERT_TRUE(wind.load(renderer,root));
    replay(still,60,0);
    replay(wind,60,48);
    const auto stillPixels=paint(still,{});
    const auto windPixels=paint(wind,{});
    EXPECT_GT(centroid(windPixels)-centroid(stillPixels),22.0);
    RecordProperty("wind_centroid_shift",centroid(windPixels)-centroid(stillPixels));
    for(int fps : {30,120}) {
        PlayerMuzzleVfx same;
        ASSERT_TRUE(same.load(renderer,root));
        replay(same,fps,48);
        EXPECT_EQ(same.particleCount(),wind.particleCount());
        EXPECT_EQ(paint(same,{}),windPixels) << fps;
    }

    // Turning or walking the shooter during the pause can't move old smoke.
    wind.trackMovement({216,170},0);
    wind.advance(0.F,0.F);
    EXPECT_EQ(paint(wind,{}),windPixels);
    const std::array walls{BallisticBlocker{1,{{100,0},{8,192}}}};
    const auto clipped=paint(wind,walls);
    for (int y=0;y<surface->h;++y) for(int x=100;x<surface->w;++x)
        EXPECT_EQ(clipped[y*surface->w+x],0);
    wind.clear();
    EXPECT_EQ(wind.particleCount(),0U);
}

TEST_F(AuthoredWeaponLayerTest, OldSmokeCannotAppearBehindDoorOnTheFrameItOpens)
{
    PlayerMuzzleVfx stopped,unconstrained;
    const auto root=std::filesystem::path(__FILE__).parent_path().parent_path()/"assets/vfx/player_muzzle_v43";
    ASSERT_TRUE(stopped.load(renderer,root));
    ASSERT_TRUE(unconstrained.load(renderer,root));
    const std::array wall{BallisticBlocker{1,{{101,0},{12,192}}}};
    const auto closed=RaidSpaceBlockerIndex::build({256,192},wall);
    ASSERT_TRUE(closed);
    constexpr Vec2 at{74,130};
    for(ShotId id=1;id<=6;++id) {
        stopped.advance(.1F,48.F,&*closed);
        unconstrained.advance(.1F,48.F);
        stopped.accept({id,at,{1,0}},at,at,3,12,wall);
        unconstrained.accept({id,at,{1,0}},at,at,3,12,{});
    }
    stopped.advance(.74F,48.F,&*closed);
    unconstrained.advance(.74F,48.F);
    const auto paint=[&](PlayerMuzzleVfx &fx,std::span<const BallisticBlocker> walls) {
        SDL_SetRenderDrawColor(renderer,0,0,0,0);
        EXPECT_TRUE(SDL_RenderClear(renderer));
        fx.draw(renderer,walls);
        EXPECT_TRUE(SDL_RenderPresent(renderer));
        int visible=0;
        for(int y=0;y<surface->h;++y) for(int x=145;x<surface->w;++x) {
            Uint8 r{},g{},b{},a{};
            EXPECT_TRUE(SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a));
            visible+=a>2 ? 1 : 0;
        }
        return visible;
    };
    EXPECT_EQ(paint(stopped,wall),0);
    ASSERT_GT(paint(unconstrained,{}),25);
    EXPECT_LT(paint(stopped,{}),paint(unconstrained,{})/5);
}

TEST(PlayerMuzzleSmokeTest, RetainsCappedQuietTailAndClearsItAtEndOfLife)
{
    PlayerMuzzleVfx fx;
    constexpr Vec2 at{70,108};
    std::size_t maxTail=0;
    for(ShotId id=1;id<=1600;++id) {
        fx.advance(.032F,15.F);
        fx.accept({id,at,{1,0}},at,at,3,12,{});
        maxTail=std::max(maxTail,fx.trailingSmokeCount());
        EXPECT_LE(fx.trailingSmokeCount(),36U);
        EXPECT_LE(fx.particleCount(),96U);
    }
    EXPECT_EQ(maxTail,36U);
    fx.advance(2.74F,48.F);
    EXPECT_GT(fx.trailingSmokeCount(),0U);
    EXPECT_EQ(fx.trailingSmokeCount(),fx.particleCount());
    fx.advance(.52F,48.F);
    EXPECT_EQ(fx.particleCount(),0U);
}

TEST(PlayerShotFeedbackV44, KickPeaksAfterCaptureAndRecoversWithoutRepeatingShapes)
{
    PlayerMuzzleVfx fx;
    std::array<bool,4> seen{};
    const auto &definition = publishedContentRegistry().item(ItemDefinitionId{"item.weapon.awm"});
    const auto stroke = visualWeaponRecoil(definition.visualRecoilFamily, *definition.weaponUse);
    ASSERT_GT(stroke.backPixels, 6.F);
    unsigned previous = 4;
    for (ShotId id=1; id<=32; ++id) {
        const Vec2 muzzle{82.F, 110.F};
        fx.accept({id,muzzle,{1,0}},muzzle,{64,110},3,42,{},stroke);
        const auto *shot = fx.last();
        ASSERT_NE(shot,nullptr);
        EXPECT_NE(shot->shape,previous);
        previous = shot->shape;
        seen.at(previous) = true;
        EXPECT_EQ(fx.recoilOffset(42).backPixels,0.F);
        fx.advance(stroke.peakSeconds);
        EXPECT_NEAR(fx.recoilOffset(42).backPixels,stroke.backPixels,.01F);
        EXPECT_EQ(fx.recoilOffset(43).backPixels,0.F);
        EXPECT_EQ(fx.last()->muzzle.x,muzzle.x);
        fx.advance(stroke.returnSeconds+.001F);
        EXPECT_EQ(fx.recoilOffset(42).backPixels,0.F);
    }
    EXPECT_TRUE(std::all_of(seen.begin(),seen.end(),[](bool value){return value;}));
}

TEST(PlayerWeaponRecoilV45, BothHandsFollowTheGunWhileBodyAndFrozenMuzzleStayIndependent)
{
    const SDL_FRect bounds{20,30,128,96};
    for (const auto aim : {SDL_FPoint{1,0}, SDL_FPoint{-1,0}, SDL_FPoint{.6F,-.8F}, SDL_FPoint{0,-1}}) {
        AuthoredWeaponComposition base;
        base.count = 4;
        base.draws[0].part = Layer::Gun;
        base.draws[0].position = {32,37};
        base.draws[0].muzzleExit = SDL_FPoint{18,0};
        base.draws[1].part = Layer::NearHand;
        base.draws[1].position = {34,39};
        base.draws[2].part = Layer::FarHand;
        base.draws[2].position = {44,36};
        base.draws[3].part = Layer::Body;
        base.draws[3].position = {10,11};
        auto kicked = base;
        AuthoredWeaponLayer::applyRecoil(kicked,bounds,aim,5,7);
        const auto &gun = kicked.draws[0];
        EXPECT_NEAR(2*(gun.position.x-base.draws[0].position.x),-aim.x*5,.001F);
        EXPECT_NEAR(1.5F*(gun.position.y-base.draws[0].position.y),-aim.y*5,.001F);
        const float radians = -aim.x * 7 * std::numbers::pi_v<float> / 180;
        for (auto hand : {1,2}) {
            const float x = (base.draws[hand].position.x-base.draws[0].position.x)*2;
            const float y = (base.draws[hand].position.y-base.draws[0].position.y)*1.5F;
            EXPECT_NEAR(2*(kicked.draws[hand].position.x-gun.position.x),x*std::cos(radians)-y*std::sin(radians),.001F);
            EXPECT_NEAR(1.5F*(kicked.draws[hand].position.y-gun.position.y),x*std::sin(radians)+y*std::cos(radians),.001F);
            EXPECT_DOUBLE_EQ(kicked.draws[hand].angle,gun.angle);
        }
        EXPECT_FLOAT_EQ(kicked.draws[3].position.x,base.draws[3].position.x);
        EXPECT_FLOAT_EQ(kicked.draws[3].position.y,base.draws[3].position.y);
    }
}

TEST(PlayerWeaponRecoilV45, RecoilControlAndStabilityDriveSeparateAxesAndRapidPulsesStayBounded)
{
    const auto &definition = publishedContentRegistry().item(ItemDefinitionId{"item.weapon.mp5"});
    auto use = *definition.weaponUse;
    const auto base = visualWeaponRecoil(definition.visualRecoilFamily,use);
    use.recoilControl += 10;
    const auto controlled = visualWeaponRecoil(definition.visualRecoilFamily,use);
    EXPECT_LT(controlled.backPixels,base.backPixels);
    EXPECT_LT(controlled.liftDegrees,base.liftDegrees);
    EXPECT_FLOAT_EQ(controlled.returnSeconds,base.returnSeconds);
    use.stability += 10;
    const auto stable = visualWeaponRecoil(definition.visualRecoilFamily,use);
    EXPECT_LT(stable.returnSeconds,controlled.returnSeconds);
    EXPECT_LT(stable.overlap,controlled.overlap);
    EXPECT_FLOAT_EQ(stable.backPixels,controlled.backPixels);
    PlayerMuzzleVfx fx;
    for (ShotId id=1; id<=120; ++id) {
        fx.accept({id,{20,0},{1,0}},{20,0},{0,0},2,17,{},stable);
        fx.advance(.002F);
        EXPECT_LE(fx.recoilOffset(17).backPixels,stable.backPixels*(1+stable.overlap));
        EXPECT_LE(fx.recoilOffset(17).liftDegrees,stable.liftDegrees*(1+stable.overlap));
        EXPECT_EQ(fx.recoilOffset(18).backPixels,0.F);
    }
    fx.advance(1);
    EXPECT_EQ(fx.recoilOffset(17).backPixels,0.F);
}

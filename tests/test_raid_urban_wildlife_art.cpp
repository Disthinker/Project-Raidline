#include "raid_urban_wildlife_art.h"
#include "test_temp_directory.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace
{
using Json = nlohmann::json;

constexpr std::array<const char *, 2> speciesNames{{"crow", "sparrow"}};
constexpr std::array<const char *, 6> clipNames{{
    "peck", "alert", "hop", "takeoff", "flight", "landing"}};

class RaidUrbanWildlifeArtTest : public testing::Test
{
protected:
    raidline::test::TemporaryDirectory temporary;
    SDL_Surface *surface{};
    SDL_Renderer *renderer{};
    RaidUrbanWildlifeArt art;
    Json manifest;

    void SetUp() override
    {
        const auto *info =
            testing::UnitTest::GetInstance()->current_test_info();
        temporary.claim("raidline-urban-bird-art-", info->name());
        surface = SDL_CreateSurface(64, 64, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(surface, nullptr);
        renderer = SDL_CreateSoftwareRenderer(surface);
        ASSERT_NE(renderer, nullptr) << SDL_GetError();
        createPackage();
    }

    void TearDown() override
    {
        art.reset();
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
        temporary.cleanup();
    }

    std::filesystem::path package() const
    {
        return temporary.path() /
            "characters/wildlife/urban_birds_v1";
    }

    void writeFrame(
        std::string_view species, std::string_view clip, int index)
    {
        const auto relative = std::filesystem::path(species) /
            std::string(clip) / (std::to_string(index) + ".png");
        const auto file = package() / relative;
        std::filesystem::create_directories(file.parent_path());
        auto *frame = SDL_CreateSurface(
            6, 4, SDL_PIXELFORMAT_RGBA32);
        ASSERT_NE(frame, nullptr);
        ASSERT_TRUE(SDL_FillSurfaceRect(
            frame, nullptr, SDL_MapSurfaceRGBA(frame, 0, 0, 0, 0)));
        const SDL_Rect left{0, 0, 1, 1};
        const SDL_Rect right{5, 0, 1, 1};
        ASSERT_TRUE(SDL_FillSurfaceRect(
            frame, &left, SDL_MapSurfaceRGBA(frame, 240, 10, 10, 255)));
        ASSERT_TRUE(SDL_FillSurfaceRect(
            frame, &right, SDL_MapSurfaceRGBA(frame, 10, 220, 10, 255)));
        const auto utf8 = file.u8string();
        ASSERT_TRUE(IMG_SavePNG(
            frame, reinterpret_cast<const char *>(utf8.c_str())));
        SDL_DestroySurface(frame);
    }

    void writeManifest()
    {
        std::ofstream output(package() / "clips.json", std::ios::binary);
        ASSERT_TRUE(output.good());
        output << manifest.dump(2);
        ASSERT_TRUE(output.good());
    }

    void createPackage()
    {
        std::filesystem::create_directories(package());
        manifest = {
            {"schema_version", 1},
            {"package_id", "urban_birds_v1"},
            {"source_facing", "right"},
            {"anchor_coordinates", "zero_based_pixel_xy"},
            {"mirror_anchor_rule", "width_minus_one_minus_x"},
            {"species", Json::object()}};
        for (const auto *species : speciesNames)
        {
            Json definition{
                {"ground_canvas", Json::array({6, 4})},
                {"air_canvas", Json::array({6, 4})},
                {"ground_pivot", Json::array({2, 3})},
                {"air_pivot", Json::array({3, 2})},
                {"mirror_allowed", true},
                {"world_pixels_per_source_pixel", 1},
                {"clips", Json::object()}};
            for (std::size_t clip = 0; clip < clipNames.size(); ++clip)
            {
                const auto *name = clipNames[clip];
                writeFrame(species, name, 0);
                Json frames = Json::array({{
                    {"path", (std::filesystem::path(species) /
                        name / "0.png").generic_string()},
                    {"duration_ms", 100}}});
                if (std::string_view(species) == "crow" &&
                    std::string_view(name) == "peck")
                {
                    writeFrame(species, name, 1);
                    frames.push_back({
                        {"path", (std::filesystem::path(species) /
                            name / "1.png").generic_string()},
                        {"duration_ms", 200}});
                }
                definition["clips"][name] = {
                    {"canvas_space", clip >= 3 ? "air" : "ground"},
                    {"loop", clip == 0 || clip == 4},
                    {"frames", std::move(frames)}};
            }
            manifest["species"][species] = std::move(definition);
        }
        writeManifest();
    }

    std::array<Uint8, 4> pixel(int x, int y)
    {
        std::array<Uint8, 4> value{};
        EXPECT_TRUE(SDL_ReadSurfacePixel(
            surface, x, y, &value[0], &value[1], &value[2], &value[3]));
        return value;
    }

    void clear()
    {
        ASSERT_TRUE(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0));
        ASSERT_TRUE(SDL_RenderClear(renderer));
    }
};

TEST_F(RaidUrbanWildlifeArtTest,
       LoadsCompleteContractAndUsesAuthoredFrameDurations)
{
    ASSERT_TRUE(art.load(renderer, temporary.path())) << SDL_GetError();
    ASSERT_TRUE(art.valid());
    EXPECT_EQ(
        art.frameCount(
            RaidUrbanBirdSpecies::Crow, RaidUrbanBirdArtClip::Peck),
        2U);
    EXPECT_NEAR(
        art.clipDurationSeconds(
            RaidUrbanBirdSpecies::Crow, RaidUrbanBirdArtClip::Peck),
        0.3F, 0.0001F);
    EXPECT_EQ(
        art.frameCount(
            RaidUrbanBirdSpecies::Sparrow, RaidUrbanBirdArtClip::Flight),
        1U);

    RaidUrbanBirdProjection projection;
    projection.species = RaidUrbanBirdSpecies::Crow;
    projection.state = RaidUrbanBirdState::Pecking;
    projection.position = {20.0F, 20.0F};
    projection.stateSeconds = 0.099F;
    ASSERT_TRUE(art.project(projection));
    EXPECT_EQ(art.project(projection)->frameIndex, 0U);
    projection.stateSeconds = 0.100F;
    EXPECT_EQ(art.project(projection)->frameIndex, 1U);
    projection.stateSeconds = 0.301F;
    EXPECT_EQ(art.project(projection)->frameIndex, 0U);

    projection.state = RaidUrbanBirdState::Alert;
    projection.stateSeconds = 0.150F;
    ASSERT_TRUE(art.project(projection));
    EXPECT_EQ(art.project(projection)->clip, RaidUrbanBirdArtClip::Alert);
}

TEST_F(RaidUrbanWildlifeArtTest,
       PublishedPackageMatchesTheRuntimeContract)
{
    art.reset();
    ASSERT_TRUE(art.load(
        renderer, std::filesystem::path{RAIDLINE_SOURCE_ASSET_DIR}))
        << SDL_GetError();
    EXPECT_EQ(
        art.frameCount(
            RaidUrbanBirdSpecies::Crow, RaidUrbanBirdArtClip::Alert),
        5U);
    EXPECT_EQ(
        art.frameCount(
            RaidUrbanBirdSpecies::Sparrow, RaidUrbanBirdArtClip::Flight),
        4U);
    EXPECT_NEAR(
        art.clipDurationSeconds(
            RaidUrbanBirdSpecies::Crow, RaidUrbanBirdArtClip::Hop),
        0.36F, 0.0001F);
    EXPECT_NEAR(
        art.clipDurationSeconds(
            RaidUrbanBirdSpecies::Sparrow, RaidUrbanBirdArtClip::Landing),
        0.33F, 0.0001F);

    RaidUrbanBirdProjection projection;
    projection.species = RaidUrbanBirdSpecies::Crow;
    projection.state = RaidUrbanBirdState::Pecking;
    projection.position = {100.0F, 100.0F};
    const auto ground = art.project(projection);
    ASSERT_TRUE(ground);
    EXPECT_FLOAT_EQ(ground->destination.x, 84.0F);
    EXPECT_FLOAT_EQ(ground->destination.y, 79.0F);
    EXPECT_FLOAT_EQ(ground->destination.w, 32.0F);
    EXPECT_FLOAT_EQ(ground->destination.h, 24.0F);

    projection.facingLeft = true;
    const auto mirrored = art.project(projection);
    ASSERT_TRUE(mirrored);
    EXPECT_FLOAT_EQ(mirrored->destination.x, 85.0F);
    EXPECT_TRUE(mirrored->mirrorHorizontally);

    projection.state = RaidUrbanBirdState::Flight;
    projection.facingLeft = false;
    const auto air = art.project(projection);
    ASSERT_TRUE(air);
    EXPECT_FLOAT_EQ(air->destination.x, 76.0F);
    EXPECT_FLOAT_EQ(air->destination.y, 72.0F);
    EXPECT_FLOAT_EQ(air->destination.w, 48.0F);
    EXPECT_FLOAT_EQ(air->destination.h, 36.0F);
}

TEST_F(RaidUrbanWildlifeArtTest,
       GroundAndAirPivotsStayAnchoredWhenMirrored)
{
    ASSERT_TRUE(art.load(renderer, temporary.path())) << SDL_GetError();
    RaidUrbanBirdProjection projection;
    projection.species = RaidUrbanBirdSpecies::Crow;
    projection.state = RaidUrbanBirdState::Pecking;
    projection.position = {20.0F, 20.0F};

    const auto right = art.project(projection);
    ASSERT_TRUE(right);
    EXPECT_FLOAT_EQ(right->destination.x, 18.0F);
    EXPECT_FLOAT_EQ(right->destination.y, 17.0F);
    EXPECT_FALSE(right->mirrorHorizontally);

    clear();
    ASSERT_TRUE(art.draw(renderer, projection));
    ASSERT_TRUE(SDL_RenderPresent(renderer));
    const auto rightRed = pixel(18, 17);
    EXPECT_GT(rightRed[0], 200);
    EXPECT_LT(rightRed[1], 50);

    projection.facingLeft = true;
    const auto left = art.project(projection);
    ASSERT_TRUE(left);
    EXPECT_FLOAT_EQ(left->destination.x, 17.0F);
    EXPECT_FLOAT_EQ(left->destination.y, 17.0F);
    EXPECT_TRUE(left->mirrorHorizontally);

    clear();
    ASSERT_TRUE(art.draw(renderer, projection));
    ASSERT_TRUE(SDL_RenderPresent(renderer));
    const auto leftRed = pixel(22, 17);
    EXPECT_GT(leftRed[0], 200);
    EXPECT_LT(leftRed[1], 50);

    projection.state = RaidUrbanBirdState::Flight;
    projection.facingLeft = false;
    const auto flight = art.project(projection);
    ASSERT_TRUE(flight);
    EXPECT_FLOAT_EQ(flight->destination.x, 17.0F);
    EXPECT_FLOAT_EQ(flight->destination.y, 18.0F);
}

TEST_F(RaidUrbanWildlifeArtTest, CameraEdgesRetainOverlappingBirdPixels)
{
    ASSERT_TRUE(art.load(renderer, temporary.path()));
    RaidUrbanBirdProjection bird;
    bird.position = {20, 20};
    const Rect farAway{{1000, 900}, {64, 64}};
    clear();
    ASSERT_TRUE(art.draw(renderer, bird, &farAway));
    ASSERT_TRUE(SDL_RenderPresent(renderer));
    EXPECT_LT(pixel(18, 17)[0], 50);

    // The pivot is outside the visible area, but the upper wing is inside.
    const Rect edge{{0, 0}, {19, 18}};
    ASSERT_TRUE(art.draw(renderer, bird, &edge));
    ASSERT_TRUE(SDL_RenderPresent(renderer));
    EXPECT_GT(pixel(18, 17)[0], 200);
}

TEST_F(RaidUrbanWildlifeArtTest,
       GroundActionsUseTheirOwnAuthoredFrames)
{
    ASSERT_TRUE(art.load(renderer, temporary.path())) << SDL_GetError();
    RaidUrbanBirdProjection bird;
    bird.stateSeconds = 1.85F;
    for (auto [state, clip] : {std::pair{RaidUrbanBirdState::Pecking, RaidUrbanBirdArtClip::Peck},
                               std::pair{RaidUrbanBirdState::Hop, RaidUrbanBirdArtClip::Hop},
                               std::pair{RaidUrbanBirdState::Alert, RaidUrbanBirdArtClip::Alert}})
    {
        bird.state = state;
        const auto command = art.project(bird);
        ASSERT_TRUE(command);
        EXPECT_EQ(command->clip, clip);
    }
}

TEST_F(RaidUrbanWildlifeArtTest,
       InvalidOrMissingFramesLeaveTheWholePackageUnavailable)
{
    ASSERT_TRUE(art.load(renderer, temporary.path())) << SDL_GetError();
    ASSERT_TRUE(art.valid());
    manifest["species"]["crow"]["clips"]["peck"]["frames"][0]["path"] =
        "../outside.png";
    writeManifest();
    EXPECT_FALSE(art.load(renderer, temporary.path()));
    EXPECT_FALSE(art.valid());
    EXPECT_NE(std::string(SDL_GetError()).find("Urban bird art"),
              std::string::npos);

    createPackage();
    std::filesystem::remove(
        package() / "sparrow/landing/0.png");
    EXPECT_FALSE(art.load(renderer, temporary.path()));
    EXPECT_FALSE(art.valid());
}

TEST_F(RaidUrbanWildlifeArtTest,
       InvalidProjectionCannotIssueADrawCommand)
{
    ASSERT_TRUE(art.load(renderer, temporary.path())) << SDL_GetError();
    RaidUrbanBirdProjection projection;
    projection.position.x =
        std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(art.project(projection));
    EXPECT_FALSE(art.draw(renderer, projection));
    projection.position = {20.0F, 20.0F};
    projection.state = static_cast<RaidUrbanBirdState>(255);
    EXPECT_FALSE(art.project(projection));
}
}

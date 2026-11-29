#include "game_flow.h"
#include "raid_lifecycle.h"
#include "save_repository.h"
#include "../tests/test_temp_directory.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <iterator>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace fs = std::filesystem;

namespace
{
void verifyFrontier(GameFlow &flow)
{
    auto &session = flow.gameSession();
    const auto request = flow.requestDeploy(kFreightCrateMapId);
    if (!request.accepted) throw std::runtime_error("Frontier deployment rejected: " + request.message);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (flow.state() == GameFlowState::Base && std::chrono::steady_clock::now() < deadline)
    {
        session.updateInventoryPersistence(0);
        for (const auto &completion : session.takeProfileUiCompletions())
        {
            if (completion.requestId != request.requestId) continue;
            if (!completion.succeeded || !flow.completeDeploy(completion.requestId))
                throw std::runtime_error("Frontier deployment failed: " + completion.message);
        }
        if (flow.state() == GameFlowState::Base) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto &pending = session.profile().pendingRaid;
    if (flow.state() != GameFlowState::Raid || !pending || pending->mapDefinitionId != kFreightCrateMapId)
        throw std::runtime_error("Frontier deployment did not enter the selected raid: " + session.persistenceMessage());
    const auto &layout = pending->spatialLayout;
    const auto &world = session.world();
    const auto birds = world.urbanWildlife();
    if (!pending->outdoorSurfacesV1 || layout.terrainSpans.empty() || layout.roadNetwork.empty())
        throw std::runtime_error("Expected frontier surfaces and generated road segments.");
    std::map<std::uint64_t, unsigned> flockSizes;
    for (const auto &bird : birds)
        ++flockSizes[bird.flockId];
    if (!world.inOutdoorRaidSpace() || flockSizes.size() < 24 || flockSizes.size() > 32 ||
        flockSizes.contains(0) || std::any_of(flockSizes.begin(), flockSizes.end(),
            [](const auto &entry) { return entry.second > 2; }))
        throw std::runtime_error("Expected 24-32 distinct feeding sites with 1-2 birds each.");

    const auto &map = publishedContentRegistry().map(kFreightCrateMapId);
    const auto &player = world.player();
    const Vec2 spawn = {player.position().x + player.size() * .5F, player.position().y + player.size() * .5F};
    const auto distanceFromSpawn = [&](const RaidUrbanBirdProjection &bird) {
        return std::hypot(bird.position.x - spawn.x, bird.position.y - spawn.y);
    };
    const auto &nearest = *std::min_element(birds.begin(), birds.end(), [&](const auto &a, const auto &b) {
        return distanceFromSpawn(a) < distanceFromSpawn(b);
    });
    const auto dx = nearest.position.x - spawn.x;
    const auto dy = nearest.position.y - spawn.y;
    const auto cellX = [&](float x) { return static_cast<int>(std::floor(
        (x - map.walkableBounds.position.x) * map.proceduralOutdoor.columns / map.walkableBounds.size.x)); };
    const auto cellY = [&](float y) { return static_cast<int>(std::floor(
        (y - map.walkableBounds.position.y) * map.proceduralOutdoor.rows / map.walkableBounds.size.y)); };
    const auto landmarkDistance = [&](const RaidLandmarkPlacementSnapshot &landmark) {
        const auto &rect = landmark.bounds;
        return std::hypot(nearest.position.x - std::clamp(nearest.position.x,
                rect.position.x, rect.position.x + rect.size.x),
            nearest.position.y - std::clamp(nearest.position.y,
                rect.position.y, rect.position.y + rect.size.y));
    };
    const auto landmark = std::min_element(layout.landmarks.begin(), layout.landmarks.end(),
        [&](const auto &a, const auto &b) { return landmarkDistance(a) < landmarkDistance(b); });
    std::cout << "frontier seed=" << pending->seed << " surfaces=v1 spans=" << layout.terrainSpans.size()
              << " roads=" << layout.roadNetwork.size() << " sites=" << flockSizes.size() << " birds=" << birds.size()
              << " nearest-bird delta-from-spawn=(" << dx << ',' << dy << ") grid0=("
              << cellX(nearest.position.x) << ',' << cellY(nearest.position.y) << ')';
    if (landmark != layout.landmarks.end())
        std::cout << " nearest-landmark=" << landmark->displayName << " distance=" << landmarkDistance(*landmark);
    std::cout << '\n';
}

void verifySlot(const fs::path &source, bool backup, bool frontier = false)
{
    const char *filename = backup ? "profile.backup.json" : "profile.json";
    const auto sourceFile = source / filename;
    std::ifstream input(sourceFile, std::ios::binary);
    if (!input) throw std::runtime_error(std::string("Cannot open ") + filename);
    const std::string bytes{std::istreambuf_iterator<char>{input}, {}};
    const auto &content = publishedContentRegistry();
    const auto decoded = deserializeProfileEnvelope(bytes, content);
    if (!decoded.profile || !decoded.sourceEnvelope)
        throw std::runtime_error(std::string(filename) + ": " + decoded.message);
    auto expected = *decoded.profile;
    if (decoded.sourceEnvelope->contentVersion == content.contentVersion())
    {
        const auto original = nlohmann::json::parse(bytes).at("payload");
        const auto restored = nlohmann::json::parse(
            serializeProfileEnvelope(expected, content.contentVersion())).at("payload");
        // Compare against the raw slot as well as the decoder, so losing a
        // mounted part, grid coordinate or chambered round is detectable.
        for (const char *field : {"profile_id", "revision", "currency", "next_asset_id", "assets"})
            if (restored.at(field) != original.at(field))
                throw std::runtime_error(std::string(filename) + " changed source field " + field);
    }
    if (expected.pendingRaid)
    {
        const auto recovery = rollbackPendingRaidToBase(expected, content);
        if (!recovery.succeeded) throw std::runtime_error(recovery.message);
    }

    raidline::test::TemporaryDirectory scratch;
    scratch.claim("raidline-continuity-", backup ? "backup" : "primary");
    fs::copy_file(sourceFile, scratch.path() / filename);
    GameFlow flow;
    flow.configurePersistence(scratch.path());
    if (!flow.continueGame() || flow.state() != GameFlowState::Base)
        throw std::runtime_error(std::string("Continue failed: ") + flow.gameSession().persistenceMessage());
    const auto expectedStatus = backup ? SaveLoadStatus::RecoveredBackup : SaveLoadStatus::LoadedPrimary;
    const auto &profile = flow.gameSession().profile();
    const auto frozen = serializeProfileEnvelope(expected, content.contentVersion());
    if (flow.gameSession().lastSaveLoadStatus() != expectedStatus ||
        serializeProfileEnvelope(profile, content.contentVersion()) != frozen)
        throw std::runtime_error("Continue did not preserve the expected slot and complete profile.");

    SaveRepository copy{scratch.path() / "round-trip"};
    const auto written = copy.save(profile, content.contentVersion());
    if (!written.succeeded) throw std::runtime_error(written.message);
    const auto loaded = copy.load(content);
    if (!loaded.profile || loaded.status != SaveLoadStatus::LoadedPrimary ||
        serializeProfileEnvelope(*loaded.profile, content.contentVersion()) != frozen)
        throw std::runtime_error("Saving and reopening the private copy changed the profile.");
    std::cout << filename << " ok id=" << profile.profileId << " revision=" << profile.revision
              << " source=" << decoded.sourceEnvelope->contentVersion
              << " assets=" << profile.assets.records().size() << " funds=" << profile.currency
              << " fingerprint=" << profileStateFingerprint(profile) << '\n';
    if (frontier) verifyFrontier(flow);
}
}

int main(int argc, char **argv)
{
    bool requireBoth{}, frontier{};
    for (int index = 2; index < argc; ++index)
    {
        const std::string_view option = argv[index];
        if (option == "--require-both") requireBoth = true;
        else if (option == "--frontier") frontier = true;
        else { std::cerr << "Unknown option: " << option << '\n'; return 2; }
    }
    if (argc < 2)
    {
        std::cerr << "Usage: RaidlineContinuityProfileVerify <source-profile-directory> [--require-both] [--frontier]\n";
        return 2;
    }
    try
    {
        const fs::path source = argv[1];
        const auto selected = SaveRepository{source}.load(publishedContentRegistry());
        if (!selected.profile) throw std::runtime_error("No compatible primary or recovery backup.");
        const bool selectedBackup = selected.status == SaveLoadStatus::RecoveredBackup;
        verifySlot(source, selectedBackup, frontier);
        if (requireBoth)
            verifySlot(source, !selectedBackup);
        else
        {
            try { verifySlot(source, !selectedBackup); }
            catch (const std::exception &error)
            {
                std::cerr << "Other slot unavailable: " << error.what() << '\n';
            }
        }
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

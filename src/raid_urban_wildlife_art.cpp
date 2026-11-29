#include "raid_urban_wildlife_art.h"

#include "texture.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
using Json = nlohmann::json;

constexpr std::array<std::string_view, 2> speciesNames{{"crow", "sparrow"}};
constexpr std::array<std::string_view, 6> clipNames{{
    "peck", "alert", "hop", "takeoff", "flight", "landing"}};
constexpr std::array<bool, 6> airborneClips{{
    false, false, false, true, true, true}};
constexpr std::array<bool, 6> loopingClips{{
    true, false, false, false, true, false}};

RaidUrbanBirdArtClip clipFor(RaidUrbanBirdState state) noexcept
{
    switch (state)
    {
    case RaidUrbanBirdState::Pecking:
        return RaidUrbanBirdArtClip::Peck;
    case RaidUrbanBirdState::Alert:
        return RaidUrbanBirdArtClip::Alert;
    case RaidUrbanBirdState::Takeoff:
        return RaidUrbanBirdArtClip::Takeoff;
    case RaidUrbanBirdState::Flight:
        return RaidUrbanBirdArtClip::Flight;
    case RaidUrbanBirdState::Hop:
        return RaidUrbanBirdArtClip::Hop;
    }
    return RaidUrbanBirdArtClip::Peck;
}

Vec2 readPoint(const Json &value, std::string_view label)
{
    if (!value.is_array() || value.size() != 2 ||
        !value[0].is_number_integer() ||
        !value[1].is_number_integer())
        throw std::runtime_error(std::string(label) + " must be [x,y]");
    const Vec2 point{value[0].get<float>(), value[1].get<float>()};
    if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
        point.x < 0.0F || point.y < 0.0F)
        throw std::runtime_error(std::string(label) + " is invalid");
    return point;
}

std::array<float, 2> readCanvas(
    const Json &value, std::string_view label)
{
    if (!value.is_array() || value.size() != 2 ||
        !value[0].is_number_integer() ||
        !value[1].is_number_integer())
        throw std::runtime_error(
            std::string(label) + " must be [width,height]");
    const auto width = value[0].get<int>();
    const auto height = value[1].get<int>();
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024)
        throw std::runtime_error(std::string(label) + " is invalid");
    return {static_cast<float>(width), static_cast<float>(height)};
}

std::filesystem::path readFramePath(
    const Json &value, std::string_view species, std::string_view clip)
{
    if (!value.is_string())
        throw std::runtime_error("frame path must be a string");
    const auto relative = std::filesystem::path(value.get<std::string>());
    if (relative.empty() || relative.is_absolute() || relative.has_root_name() ||
        relative.has_root_directory() || relative.extension() != ".png")
        throw std::runtime_error("frame path must be a relative PNG");

    std::vector<std::filesystem::path> components;
    for (const auto &component : relative)
    {
        if (component.empty() || component == "." || component == "..")
            throw std::runtime_error("unsafe frame path");
        components.push_back(component);
    }
    if (components.size() < 3 ||
        components[0].generic_string() != species ||
        components[1].generic_string() != clip)
        throw std::runtime_error(
            "frame path does not match species and clip");
    return relative;
}

Texture loadFrame(SDL_Renderer *renderer, const std::filesystem::path &path)
{
    const auto utf8 = path.u8string();
    Texture texture{IMG_LoadTexture(
        renderer, reinterpret_cast<const char *>(utf8.c_str()))};
    if (!texture.valid() ||
        !SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_NEAREST) ||
        !SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND))
        throw std::runtime_error(SDL_GetError());
    return texture;
}
}

struct RaidUrbanWildlifeArt::Data
{
    struct Frame
    {
        Texture texture;
        float durationSeconds{};
        float width{};
        float height{};
        Vec2 pivot{};
    };
    struct Clip
    {
        std::vector<Frame> frames;
        float durationSeconds{};
        bool loop{};
    };

    float cullMargin{};
    std::array<std::array<Clip, clipNames.size()>, speciesNames.size()> clips;
};

RaidUrbanWildlifeArt::RaidUrbanWildlifeArt() = default;
RaidUrbanWildlifeArt::~RaidUrbanWildlifeArt() = default;
RaidUrbanWildlifeArt::RaidUrbanWildlifeArt(
    RaidUrbanWildlifeArt &&) noexcept = default;
RaidUrbanWildlifeArt &RaidUrbanWildlifeArt::operator=(
    RaidUrbanWildlifeArt &&) noexcept = default;

bool RaidUrbanWildlifeArt::load(
    SDL_Renderer *renderer, const std::filesystem::path &assetRoot)
{
    reset();
    if (renderer == nullptr)
    {
        SDL_SetError("Urban bird art: renderer is null");
        return false;
    }

    try
    {
        const auto directory =
            assetRoot / "characters/wildlife/urban_birds_v1";
        std::ifstream input(directory / "clips.json", std::ios::binary);
        if (!input)
            throw std::runtime_error("clips.json is missing");
        const auto root = Json::parse(input);
        if (!root.is_object() ||
            root.at("schema_version") != 1 ||
            root.at("package_id") != "urban_birds_v1" ||
            root.at("source_facing") != "right" ||
            root.at("anchor_coordinates") != "zero_based_pixel_xy" ||
            root.at("mirror_anchor_rule") !=
                "width_minus_one_minus_x")
            throw std::runtime_error("unsupported clips.json contract");
        const auto &allSpecies = root.at("species");
        if (!allSpecies.is_object() ||
            allSpecies.size() != speciesNames.size())
            throw std::runtime_error("incomplete species set");

        auto candidate = std::make_unique<Data>();
        for (std::size_t species = 0; species < speciesNames.size(); ++species)
        {
            const auto name = speciesNames[species];
            const auto &definition = allSpecies.at(std::string(name));
            if (!definition.is_object())
                throw std::runtime_error("invalid species definition");
            if (definition.at("mirror_allowed") != true ||
                definition.at("world_pixels_per_source_pixel") != 1)
                throw std::runtime_error(
                    "unsupported species render contract");
            const auto groundCanvas =
                readCanvas(definition.at("ground_canvas"), "ground canvas");
            const auto airCanvas =
                readCanvas(definition.at("air_canvas"), "air canvas");
            candidate->cullMargin = std::max({candidate->cullMargin, groundCanvas[0],
                groundCanvas[1], airCanvas[0], airCanvas[1]});
            const Vec2 groundPivot =
                readPoint(definition.at("ground_pivot"), "ground pivot");
            const Vec2 airPivot =
                readPoint(definition.at("air_pivot"), "air pivot");
            if (groundPivot.x >= groundCanvas[0] ||
                groundPivot.y >= groundCanvas[1] ||
                airPivot.x >= airCanvas[0] ||
                airPivot.y >= airCanvas[1])
                throw std::runtime_error(
                    "pivot is outside its authored canvas");
            const auto &clips = definition.at("clips");
            if (!clips.is_object() || clips.size() != clipNames.size())
                throw std::runtime_error("incomplete clip set");

            for (std::size_t clip = 0; clip < clipNames.size(); ++clip)
            {
                const auto clipName = clipNames[clip];
                const auto &clipDefinition =
                    clips.at(std::string(clipName));
                if (!clipDefinition.is_object() ||
                    !clipDefinition.at("canvas_space").is_string() ||
                    clipDefinition.at("canvas_space") !=
                        (airborneClips[clip] ? "air" : "ground") ||
                    !clipDefinition.at("loop").is_boolean() ||
                    clipDefinition.at("loop").get<bool>() !=
                        loopingClips[clip])
                    throw std::runtime_error("invalid clip pivot class");
                const auto &frames = clipDefinition.at("frames");
                if (!frames.is_array() || frames.empty())
                    throw std::runtime_error("empty clip");

                auto &destination = candidate->clips[species][clip];
                destination.loop =
                    clipDefinition.at("loop").get<bool>();
                destination.frames.reserve(frames.size());
                for (const auto &frameDefinition : frames)
                {
                    if (!frameDefinition.is_object() ||
                        !frameDefinition.at("duration_ms").is_number_integer())
                        throw std::runtime_error("invalid frame definition");
                    const auto durationMs =
                        frameDefinition.at("duration_ms").get<int>();
                    if (durationMs <= 0 || durationMs > 10000)
                        throw std::runtime_error(
                            "frame duration is outside supported range");
                    const auto relative = readFramePath(
                        frameDefinition.at("path"), name, clipName);
                    const auto fullPath = directory / relative;
                    if (!std::filesystem::is_regular_file(fullPath))
                        throw std::runtime_error("frame PNG is missing");

                    auto texture = loadFrame(renderer, fullPath);
                    float width{}, height{};
                    if (!SDL_GetTextureSize(texture.get(), &width, &height) ||
                        !std::isfinite(width) || !std::isfinite(height) ||
                        width <= 0.0F || height <= 0.0F)
                        throw std::runtime_error("invalid frame dimensions");
                    const auto canvas =
                        airborneClips[clip] ? airCanvas : groundCanvas;
                    if (width != canvas[0] || height != canvas[1])
                        throw std::runtime_error(
                            "frame does not match authored canvas");
                    const Vec2 pivot =
                        airborneClips[clip] ? airPivot : groundPivot;

                    const float seconds =
                        static_cast<float>(durationMs) / 1000.0F;
                    destination.durationSeconds += seconds;
                    destination.frames.push_back({
                        std::move(texture), seconds, width, height, pivot});
                }
                if (!std::isfinite(destination.durationSeconds) ||
                    destination.durationSeconds <= 0.0F)
                    throw std::runtime_error("invalid clip duration");
            }
        }
        data_ = std::move(candidate);
        return true;
    }
    catch (const std::exception &error)
    {
        reset();
        SDL_SetError("Urban bird art: %s", error.what());
        return false;
    }
}

void RaidUrbanWildlifeArt::reset() noexcept
{
    data_.reset();
}

bool RaidUrbanWildlifeArt::valid() const noexcept
{
    return static_cast<bool>(data_);
}

std::size_t RaidUrbanWildlifeArt::frameCount(
    RaidUrbanBirdSpecies species, RaidUrbanBirdArtClip clip) const noexcept
{
    if (!data_) return 0;
    const auto speciesValue = static_cast<std::size_t>(species);
    const auto clipValue = static_cast<std::size_t>(clip);
    if (speciesValue >= speciesNames.size() ||
        clipValue >= clipNames.size())
        return 0;
    return data_->clips[speciesValue][clipValue].frames.size();
}

float RaidUrbanWildlifeArt::clipDurationSeconds(
    RaidUrbanBirdSpecies species, RaidUrbanBirdArtClip clip) const noexcept
{
    if (!data_) return 0.0F;
    const auto speciesValue = static_cast<std::size_t>(species);
    const auto clipValue = static_cast<std::size_t>(clip);
    if (speciesValue >= speciesNames.size() ||
        clipValue >= clipNames.size())
        return 0.0F;
    return data_->clips[speciesValue][clipValue].durationSeconds;
}

std::optional<RaidUrbanBirdDrawCommand> RaidUrbanWildlifeArt::project(
    const RaidUrbanBirdProjection &projection) const noexcept
{
    if (!data_ || !std::isfinite(projection.position.x) ||
        !std::isfinite(projection.position.y) ||
        !std::isfinite(projection.stateSeconds))
        return std::nullopt;

    const auto species = static_cast<std::size_t>(projection.species);
    const auto state = static_cast<std::size_t>(projection.state);
    if (species >= speciesNames.size() ||
        state > static_cast<std::size_t>(RaidUrbanBirdState::Flight))
        return std::nullopt;
    float elapsed = std::max(0.0F, projection.stateSeconds);
    const auto clipKind = clipFor(projection.state);
    const auto clip = static_cast<std::size_t>(clipKind);
    const auto &definition = data_->clips[species][clip];
    if (definition.frames.empty() ||
        definition.durationSeconds <= 0.0F)
        return std::nullopt;

    if (definition.loop)
        elapsed = std::fmod(elapsed, definition.durationSeconds);
    else
        elapsed = std::min(
            elapsed, std::nextafter(
                         definition.durationSeconds, 0.0F));

    std::size_t frameIndex = 0;
    while (frameIndex + 1 < definition.frames.size() &&
           elapsed >= definition.frames[frameIndex].durationSeconds)
    {
        elapsed -= definition.frames[frameIndex].durationSeconds;
        ++frameIndex;
    }
    const auto &frame = definition.frames[frameIndex];
    const float pivotX = projection.facingLeft
        ? frame.width - 1.0F - frame.pivot.x
        : frame.pivot.x;
    RaidUrbanBirdDrawCommand command;
    command.species = projection.species;
    command.clip = clipKind;
    command.frameIndex = frameIndex;
    command.destination = {
        projection.position.x - pivotX,
        projection.position.y - frame.pivot.y,
        frame.width,
        frame.height};
    command.mirrorHorizontally = projection.facingLeft;
    return command;
}

bool RaidUrbanWildlifeArt::draw(
    SDL_Renderer *renderer,
    const RaidUrbanBirdProjection &projection, const Rect *visible) const noexcept
{
    if (!renderer || !data_) return false;
    if (visible)
    {
        // Account for off-centre pivots and both facings before selecting a frame.
        const float margin = data_->cullMargin;
        const auto point = projection.position;
        if (point.x < visible->position.x - margin || point.y < visible->position.y - margin ||
            point.x > visible->position.x + visible->size.x + margin ||
            point.y > visible->position.y + visible->size.y + margin)
            return true;
    }
    const auto command = project(projection);
    if (!command) return false;
    const auto species = static_cast<std::size_t>(command->species);
    const auto clip = static_cast<std::size_t>(command->clip);
    const auto &frame =
        data_->clips[species][clip].frames[command->frameIndex];
    return SDL_RenderTextureRotated(
        renderer, frame.texture.get(), nullptr, &command->destination,
        0.0, nullptr, command->mirrorHorizontally
            ? SDL_FLIP_HORIZONTAL
            : SDL_FLIP_NONE);
}

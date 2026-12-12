#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

struct ProfileState;
struct SaveEnvelopeMetadata;
class ContentRegistry;

namespace raidline::save
{
[[nodiscard]] constexpr bool supportedSchema(std::uint32_t schemaVersion) noexcept
{
    return schemaVersion >= 1 && schemaVersion <= 76;
}

[[nodiscard]] std::uint32_t writeSchema(const ProfileState &, std::string_view contentVersion);
[[nodiscard]] bool acceptsContent(std::uint32_t schemaVersion, std::string_view contentVersion,
                                  const ContentRegistry &content);
[[nodiscard]] std::string checksum(std::string_view text);

// The same payload flags gate both readers and writers. Individual features
// still reject incompatible fields with their original format-specific error.
struct EnvelopeFeatures
{
    bool freight, fuel, armor, illumination, backpack;
    bool scavenger, fireSupport, rendezvous, fracture, pursuit;
    bool blockade, fieldTrade, reserve, power;

    EnvelopeFeatures(std::uint32_t schemaVersion, std::string_view contentVersion) noexcept;
};

[[nodiscard]] bool usesRationPolicy(const ProfileState &);
[[nodiscard]] bool containsRaidTacticalSupplies(const ProfileState &);
[[nodiscard]] bool requiresEmergencyPowerContract(const ProfileState &);
[[nodiscard]] bool requiresMedicalReserveContract(const ProfileState &);

struct MigrationArchive
{
    std::string_view marker;
    bool onlyBackup{};
};

// A missing metadata pointer denotes a missing or invalid source. Archives
// are ordered because a failure must leave both rolling slots untouched.
[[nodiscard]] std::vector<MigrationArchive> migrationArchives(
    const ProfileState &, std::string_view contentVersion,
    const SaveEnvelopeMetadata *primary, const SaveEnvelopeMetadata *backup);
} // namespace raidline::save

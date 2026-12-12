#include "save_repository.h"
#include "save_envelope_contract.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace
{
std::optional<std::string> readText(const std::filesystem::path &path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        return std::nullopt;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (!stream.good() && !stream.eof())
    {
        return std::nullopt;
    }
    return buffer.str();
}

bool writeText(const std::filesystem::path &path, std::string_view text)
{
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream)
    {
        return false;
    }
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.flush();
    return stream.good();
}

bool atomicReplace(
    const std::filesystem::path &temporary,
    const std::filesystem::path &destination)
{
#ifdef _WIN32
    return MoveFileExW(
               temporary.c_str(),
               destination.c_str(),
               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
#else
    std::error_code error;
    std::filesystem::rename(temporary, destination, error);
    return !error;
#endif
}
} // namespace

void SaveRepository::rememberEnvelope(std::string_view bytes,
    std::optional<SaveEnvelopeMetadata> metadata) const
{
    for (auto &known : verifiedEnvelopes_)
        if (known && known->bytes == bytes) { known->metadata = std::move(metadata); return; }
    verifiedEnvelopes_[nextVerifiedEnvelope_++ % verifiedEnvelopes_.size()] =
        VerifiedEnvelope{std::string{bytes}, std::move(metadata)};
}

std::optional<SaveEnvelopeMetadata> SaveRepository::inspectEnvelope(
    std::string_view bytes, SaveWriteMetrics *metrics) const
{
    for (const auto &known : verifiedEnvelopes_)
        if (known && known->bytes == bytes)
        {
            if (metrics) ++metrics->cachedEnvelopeProofs;
            return known->metadata;
        }
    if (metrics) ++metrics->fullEnvelopeValidations;
    const auto loaded = deserializeProfileEnvelope(bytes, publishedContentRegistry());
    const auto metadata = loaded.profile ? loaded.sourceEnvelope : std::nullopt;
    rememberEnvelope(bytes, metadata);
    return metadata;
}

SaveRepository::SaveRepository(std::filesystem::path directory)
    : directory_{std::move(directory)},
      primaryPath_{directory_ / "profile.json"},
      backupPath_{directory_ / "profile.backup.json"},
      temporaryPath_{directory_ / "profile.tmp.json"},
      backupTemporaryPath_{directory_ / "profile.backup.tmp.json"}
{
}

bool SaveRepository::primaryExists() const
{
    std::error_code error;
    if (std::filesystem::is_regular_file(primaryPath_, error))
    {
        return true;
    }
    error.clear();
    return std::filesystem::is_regular_file(backupPath_, error);
}

SaveWriteResult SaveRepository::save(
    const ProfileState &profile,
    std::string_view contentVersion,
    SaveWriteMetrics *metrics) const
{
    using Clock = std::chrono::steady_clock;
    if (metrics) *metrics = {};
    struct FinishMetrics
    {
        SaveWriteMetrics *metrics;
        Clock::time_point startedAt{Clock::now()};
        ~FinishMetrics()
        {
            if (!metrics) return;
            metrics->totalMilliseconds = std::chrono::duration<double, std::milli>{
                Clock::now() - startedAt}.count();
            metrics->commitMilliseconds = std::max(
                0.0, metrics->totalMilliseconds - metrics->validationMilliseconds -
                         metrics->serializationMilliseconds);
        }
    } finishMetrics{metrics};
    const auto validationStartedAt = Clock::now();
    const ProfileValidationResult validation =
        validateProfileState(profile, publishedContentRegistry());
    if (metrics)
    {
        metrics->validationMilliseconds = std::chrono::duration<double, std::milli>{
            Clock::now() - validationStartedAt}.count();
    }
    if (!validation.valid)
    {
        return {false, validation.message};
    }

    std::error_code error;
    std::filesystem::create_directories(directory_, error);
    if (error)
    {
        return {false, "save directory could not be created"};
    }

    const auto serializationStartedAt = Clock::now();
    std::string text;
    try
    {
        text = serializeProfileEnvelope(profile, contentVersion);
    }
    catch (const std::exception &failure)
    {
        return {false, failure.what()};
    }
    if (metrics)
    {
        metrics->serializationMilliseconds = std::chrono::duration<double, std::milli>{
            Clock::now() - serializationStartedAt}.count();
    }
    // Validate the produced envelope once before disk I/O. An exact read-back
    // proves the disk contains these already validated bytes; no second parse.
    if (!inspectEnvelope(text, metrics))
        return {false, "candidate save failed envelope validation"};
    if (!writeText(temporaryPath_, text))
        return {false, "temporary save could not be written"};
    const auto readBack = readText(temporaryPath_);
    if (!readBack || *readBack != text)
    {
        std::filesystem::remove(temporaryPath_, error);
        return {false, "temporary save failed read-back validation"};
    }
    const auto primaryBytes = readText(primaryPath_);
    const auto backupBytes = readText(backupPath_);
    const auto primaryMetadata = primaryBytes ? inspectEnvelope(*primaryBytes, metrics) : std::nullopt;
    const auto backupMetadata = backupBytes ? inspectEnvelope(*backupBytes, metrics) : std::nullopt;
    const bool validPrimary = primaryMetadata.has_value();
    const bool validBackup = backupMetadata.has_value();

    // Determine all required historical copies before either rolling slot
    // changes. Invalid primaries still get preserved on backup recovery.
    for (const auto &archive : raidline::save::migrationArchives(
             profile, contentVersion, primaryMetadata ? &*primaryMetadata : nullptr,
             backupMetadata ? &*backupMetadata : nullptr))
    {
        const auto preserved = preserveLayoutMigrationSources(
            validPrimary ? SaveLoadStatus::LoadedPrimary : SaveLoadStatus::RecoveredBackup,
            archive.marker, archive.onlyBackup);
        if (!preserved.succeeded)
        {
            std::filesystem::remove(temporaryPath_, error);
            return preserved;
        }
    }

    const bool mirrorPendingRaid = profile.pendingRaid.has_value();
    bool installCandidateBackup = false;
    if (mirrorPendingRaid)
    {
        error.clear();
        std::filesystem::copy_file(
            temporaryPath_,
            backupTemporaryPath_,
            std::filesystem::copy_options::overwrite_existing,
            error);
        if (error || readText(backupTemporaryPath_) != std::optional<std::string>{text})
        {
            std::filesystem::remove(temporaryPath_, error);
            std::filesystem::remove(backupTemporaryPath_, error);
            return {false, "pending Raid recovery backup could not be prepared"};
        }
        installCandidateBackup = true;
    }
    else if (validPrimary)
    {
        std::filesystem::copy_file(
            primaryPath_,
            backupTemporaryPath_,
            std::filesystem::copy_options::overwrite_existing,
            error);
        if (error || readText(backupTemporaryPath_) != std::optional<std::string>{*primaryBytes})
        {
            std::filesystem::remove(temporaryPath_, error);
            std::filesystem::remove(backupTemporaryPath_, error);
            return {false, "safe backup could not be updated"};
        }
        if (!atomicReplace(backupTemporaryPath_, backupPath_))
        {
            std::filesystem::remove(temporaryPath_, error);
            std::filesystem::remove(backupTemporaryPath_, error);
            return {false, "safe backup could not be atomically replaced"};
        }
    }
    else if (!validBackup)
    {
        error.clear();
        std::filesystem::copy_file(
            temporaryPath_,
            backupTemporaryPath_,
            std::filesystem::copy_options::overwrite_existing,
            error);
        if (error || readText(backupTemporaryPath_) != std::optional<std::string>{text})
        {
            std::filesystem::remove(temporaryPath_, error);
            std::filesystem::remove(backupTemporaryPath_, error);
            return {false, "initial safe backup could not be created"};
        }
        installCandidateBackup = true;
    }

    if (!atomicReplace(temporaryPath_, primaryPath_))
    {
        std::filesystem::remove(temporaryPath_, error);
        std::filesystem::remove(backupTemporaryPath_, error);
        return {false, "primary save could not be atomically replaced"};
    }
    if (installCandidateBackup &&
        !atomicReplace(backupTemporaryPath_, backupPath_))
    {
        std::filesystem::remove(backupTemporaryPath_, error);
        return {true, "primary save committed; recovery backup could not be installed"};
    }
    return {true, {}};
}

SaveWriteResult SaveRepository::preserveStashMigrationSources(SaveLoadStatus status) const
{ return preserveLayoutMigrationSources(status, "stash-pages-v1"); }
SaveWriteResult SaveRepository::preserveChestRigMigrationSources(SaveLoadStatus status) const
{ return preserveLayoutMigrationSources(status, "chest-rig-v2"); }
SaveWriteResult SaveRepository::preserveLayoutMigrationSources(
    SaveLoadStatus loadedFrom, std::string_view marker, bool onlyBackup) const
{
    if (loadedFrom != SaveLoadStatus::LoadedPrimary &&
        loadedFrom != SaveLoadStatus::RecoveredBackup)
        return {false, "migration has no loaded legacy source"};

    const std::string primaryStem = "profile.pre-" + std::string{marker} + ".";
    const auto preserve = [&](const std::filesystem::path &source, std::string_view stem) -> SaveWriteResult
    {
        const auto bytes = readText(source);
        if (!bytes) return {false, "legacy migration source could not be read"};
        const std::string suffix = raidline::save::checksum(*bytes) + ".json";
        const auto snapshot = directory_ / (std::string{stem} + suffix);
        std::error_code error;
        if (onlyBackup && std::filesystem::exists(directory_ / (primaryStem + suffix), error))
        {
            const auto existing = readText(directory_ / (primaryStem + suffix));
            return existing && *existing == *bytes
                ? SaveWriteResult{true, {}}
                : SaveWriteResult{false, "immutable migration backup differs from source"};
        }
        if (error) return {false, "migration backup could not be inspected"};
        if (std::filesystem::exists(snapshot, error))
        {
            const auto existing = readText(snapshot);
            return existing && *existing == *bytes
                ? SaveWriteResult{true, {}}
                : SaveWriteResult{false, "immutable migration backup differs from source"};
        }
        if (error) return {false, "migration backup could not be inspected"};
        // No overwrite option: even a name collision/race must not replace a backup.
        if (!std::filesystem::copy_file(source, snapshot,
                std::filesystem::copy_options::none, error) || error)
            return {false, "legacy migration backup could not be created"};
        const auto copied = readText(snapshot);
        if (!copied || *copied != *bytes)
            return {false, "legacy migration backup failed byte validation"};
        return {true, {}};
    };

    std::error_code error;
    if (!onlyBackup)
    {
        if (std::filesystem::exists(primaryPath_, error))
        {
            const auto preserved = preserve(primaryPath_, primaryStem);
            if (!preserved.succeeded) return preserved;
        }
        else if (error || loadedFrom == SaveLoadStatus::LoadedPrimary)
            return {false, "primary migration source could not be inspected"};
    }
    error.clear();
    if (std::filesystem::exists(backupPath_, error))
        return preserve(backupPath_, "profile.backup.pre-" + std::string{marker} + ".");
    if (error || loadedFrom == SaveLoadStatus::RecoveredBackup)
        return {false, "recovery migration source could not be inspected"};
    return {true, {}};
}

SaveLoadResult SaveRepository::load(const ContentRegistry &content) const
{
    const auto primaryText = readText(primaryPath_);
    if (primaryText.has_value())
    {
        SaveLoadResult result = deserializeProfileEnvelope(*primaryText, content);
        if (result.profile.has_value())
        {
            result.status = SaveLoadStatus::LoadedPrimary;
            if (&content == &publishedContentRegistry()) rememberEnvelope(*primaryText, result.sourceEnvelope);
            return result;
        }
    }

    const auto backupText = readText(backupPath_);
    if (backupText.has_value())
    {
        SaveLoadResult result = deserializeProfileEnvelope(*backupText, content);
        if (result.profile.has_value())
        {
            result.status = SaveLoadStatus::RecoveredBackup;
            if (&content == &publishedContentRegistry()) rememberEnvelope(*backupText, result.sourceEnvelope);
            result.message = "primary save was invalid; recovered safe backup";
            return result;
        }
    }

    if (!primaryText.has_value() && !backupText.has_value())
    {
        return {SaveLoadStatus::NotFound, std::nullopt, {}};
    }
    return {SaveLoadStatus::Failed, std::nullopt, "no valid primary or backup save"};
}

const std::filesystem::path &SaveRepository::primaryPath() const noexcept
{
    return primaryPath_;
}

const std::filesystem::path &SaveRepository::backupPath() const noexcept
{
    return backupPath_;
}

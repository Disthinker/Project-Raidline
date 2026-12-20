#pragma once

#include "inventory_domain.h"
#include <string>
#include <variant>

// The profile UI carries commands and receipts. Its public variant must not
// pull in the power simulation, morale policy or world-clock advancement API.
struct StartBaseEmergencyPowerCommand
{
    BaseEmergencyPowerTarget target{};
    AssetInstanceId fuelAssetId{};
    BaseServiceJobId jobId{};
};

struct PauseBaseEmergencyPowerCommand {};
struct ResumeBaseEmergencyPowerCommand { BaseServiceJobId jobId{}; };

using BaseEmergencyPowerCommand = std::variant<
    StartBaseEmergencyPowerCommand,
    PauseBaseEmergencyPowerCommand,
    ResumeBaseEmergencyPowerCommand>;

struct BaseEmergencyPowerReceipt
{
    bool succeeded{};
    bool alreadyCommitted{};
    DomainErrorCode error{DomainErrorCode::None};
    std::string message;
    ProfileRevision revision{};
};

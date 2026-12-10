#pragma once

#include "dashboard.hpp"
#include "sqlite_observation_store.hpp"

namespace datarecall::dashboard {

net::Json referenceJson(const ReferenceRecord& reference);
net::Json localJson(const DatabaseObservation& row);
net::Json remoteJson(const net::RemoteCheck& row);
net::Json scopedReport(std::string_view id, std::string_view reference, VerificationPolicy policy,
                       net::Json rows, bool saved);
net::Json lineage(const net::Json& rows);

}  // namespace datarecall::dashboard

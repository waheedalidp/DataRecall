#pragma once

#include "fixture.hpp"
#include "synthetic_observation.hpp"

namespace database_test {

class Fixture {
public:
    Fixture() : temporary("database-test"), directory(temporary.root / "private")
    {
        std::filesystem::create_directory(directory);
#ifndef _WIN32
        std::filesystem::permissions(directory, std::filesystem::perms::owner_all);
#endif
    }

    verification_test::Fixture temporary;
    std::filesystem::path directory;
};

inline datarecall::ReferenceRecord reference()
{
    datarecall::ReferenceRecord ref;
    ref.id = std::string(32, 'a');
    ref.sha256 = std::string(64, 'b');
    ref.displayName = "O'Brian; \"review\"";
    ref.size = UINT64_MAX;
    ref.capturedAtMs = 123;
    ref.provenance = "guarded-local-file";
    return ref;
}

}  // namespace database_test

#include "database_fixture.hpp"
#include "sqlite_observation_store.hpp"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace {
using namespace datarecall;
using Clock = std::chrono::steady_clock;

template <class Operation>
double milliseconds(Operation operation)
{
    const auto before = Clock::now();
    operation();
    return std::chrono::duration<double, std::milli>(Clock::now() - before).count();
}

void require(bool condition)
{
    if (!condition) {
        throw std::runtime_error("Benchmark result consistency check failed");
    }
}

std::vector<Observation> generate(std::size_t size)
{
    std::vector<Observation> records;
    for (std::size_t index = 0; index < size; ++index) {
        auto record = history_test::record(static_cast<std::int64_t>((index + 1) * 4),
            index % 4 == 1 || index % 4 == 3 ? VerificationState::remaining : VerificationState::verifiedAbsent);
        if (index % 4 >= 2) {
            record.configuration += "/other";
            record.scopeId = observationDigest(record.configuration);
        }
        records.push_back(std::move(record));
    }
    return records;
}
}  // namespace

int main()
{
    const database_test::Fixture fixture;
    const auto ref = database_test::reference();
    std::cout << "SQLite " << sqlite3_libversion() << ", milliseconds, one run per size\n"
              << "size,store,create_first,append_10,full_load,filtered_20,bytes\n"
              << std::fixed << std::setprecision(3);
    for (const std::size_t size : {100U, 1000U, 4000U}) {
        const auto generated = generate(size);
        const auto end = generated.end() - 10;
        const std::vector<Observation> initial(generated.begin(), end);
        const std::vector<Observation> next(end, generated.end());
        const auto legacyPath = fixture.directory / (std::to_string(size) + ".drh");
        const auto databasePath = fixture.directory / (std::to_string(size) + ".sqlite3");
        const LocalObservationStore legacy(legacyPath);
        const SQLiteObservationStore database(databasePath);
        std::vector<EventAssessment> initialLegacy, initialDatabase, nextLegacy, nextDatabase;
        const auto legacyCreate = milliseconds([&] { initialLegacy = legacy.append(initial); });
        const auto dbCreate = milliseconds([&] {
            database.initialize();
            database.saveReference(ref);
            initialDatabase = database.append(initial);
        });
        const auto legacyAppend = milliseconds([&] { nextLegacy = legacy.append(next); });
        const auto dbAppend = milliseconds([&] { nextDatabase = database.append(next); });
        const auto same = [](const auto& left, const auto& right) {
            return left.type == right.type && left.absenceId == right.absenceId;
        };
        require(std::equal(initialLegacy.begin(), initialLegacy.end(), initialDatabase.begin(), initialDatabase.end(), same));
        require(std::equal(nextLegacy.begin(), nextLegacy.end(), nextDatabase.begin(), nextDatabase.end(), same));
        std::vector<Observation> first, second;
        const auto legacyLoad = milliseconds([&] { first = legacy.load(); });
        const auto dbLoad = milliseconds([&] { second = database.load(); });
        require(std::equal(first.begin(), first.end(), second.begin(), second.end(),
                           [](const auto& a, const auto& b) { return a.id == b.id; }));
        const auto& scope = generated.front().scopeId;
        std::vector<std::string> legacyPage;
        std::vector<DatabaseObservation> sqlitePage;
        const auto legacyQuery = milliseconds([&] {
            for (const auto& row : legacy.load()) {
                if (row.referenceId == ref.id && row.scopeId == scope) {
                    legacyPage.push_back(row.id);
                    if (legacyPage.size() == 20) {
                        break;
                    }
                }
            }
        });
        const auto dbQuery = milliseconds([&] { sqlitePage = database.history({20, 0, ref.id, scope}); });
        require(std::equal(legacyPage.begin(), legacyPage.end(), sqlitePage.begin(), sqlitePage.end(),
                           [](const auto& id, const auto& row) { return id == row.observation.id; }));
        std::cout << size << ",snapshot," << legacyCreate << ',' << legacyAppend << ',' << legacyLoad << ','
                  << legacyQuery << ',' << std::filesystem::file_size(legacyPath) << '\n'
                  << size << ",sqlite," << dbCreate << ',' << dbAppend << ',' << dbLoad << ','
                  << dbQuery << ',' << std::filesystem::file_size(databasePath) << '\n';
    }
}

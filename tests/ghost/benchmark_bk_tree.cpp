#include "bk_tree.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <random>
#include <tuple>
#include <utility>

namespace {
using datarecall::dsa::BKMatch;
using datarecall::dsa::BKTree;
using datarecall::dsa::hammingDistance;
using Clock = std::chrono::steady_clock;

double milliseconds(Clock::duration duration)
{
    return std::chrono::duration<double, std::milli>(duration).count();
}
}  // namespace

int main()
{
    std::mt19937_64 random(18429);
    constexpr std::size_t count = 15000;
    constexpr unsigned queries = 500;
    std::vector<std::pair<std::uint64_t, std::string>> entries;
    for (std::size_t index = 0; index < count; ++index) {
        entries.emplace_back(random(), std::to_string(index));
    }

    BKTree tree;
    auto start = Clock::now();
    for (const auto& entry : entries) {
        tree.insert(entry.first, entry.second);
    }
    const double build = milliseconds(Clock::now() - start);
    std::vector<std::uint64_t> targets;
    for (unsigned query = 0; query < queries; ++query) {
        targets.push_back(entries[query].first ^ (std::uint64_t{1} << (query % 64U)));
    }

    std::cout << std::fixed << std::setprecision(3)
              << "Fingerprints: " << count << ", queries per radius: " << queries
              << ", BK build: " << build << " ms\n";
    for (const unsigned radius : {1U, 8U, 16U, 24U}) {
        std::vector<std::size_t> indexed;
        std::vector<std::size_t> linear;
        start = Clock::now();
        for (const auto target : targets) {
            indexed.push_back(tree.search(target, radius).size());
        }
        const auto indexedTime = milliseconds(Clock::now() - start);

        start = Clock::now();
        std::size_t matches = 0;
        for (const auto target : targets) {
            std::vector<BKMatch> found;
            for (const auto& entry : entries) {
                const auto distance = hammingDistance(target, entry.first);
                if (distance <= radius) {
                    found.push_back({entry.first, entry.second, distance});
                }
            }
            std::sort(found.begin(), found.end(), [](const BKMatch& first, const BKMatch& second) {
                return std::tie(first.distance, first.location, first.fingerprint) <
                       std::tie(second.distance, second.location, second.fingerprint);
            });
            linear.push_back(found.size());
            matches += found.size();
        }
        const auto linearTime = milliseconds(Clock::now() - start);
        if (indexed != linear) {
            std::cerr << "Search methods disagree\n";
            return EXIT_FAILURE;
        }
        std::cout << "radius " << radius << ": BK " << indexedTime << " ms, linear "
                  << linearTime << " ms, matches " << matches << '\n';
    }
}

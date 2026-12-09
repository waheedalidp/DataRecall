#include "bk_tree.hpp"
#include "check.hpp"

#include <algorithm>
#include <random>
#include <tuple>

using datarecall::dsa::BKMatch;
using datarecall::dsa::BKTree;
using datarecall::dsa::hammingDistance;

int main()
{
    CHECK(hammingDistance(0, 0) == 0);
    CHECK(hammingDistance(0, UINT64_MAX) == 64);
    BKTree tree;
    CHECK(tree.size() == 0 && tree.search(0, 64).empty());
    CHECK(!tree.insert(3, ""));
    CHECK(tree.insert(3, "second"));
    CHECK(tree.insert(3, "first"));
    CHECK(!tree.insert(3, "second") && tree.size() == 1);
    const auto exact = tree.search(3, 0);
    CHECK(exact.size() == 2 && exact[0].location == "first" && exact[1].location == "second");

    std::vector<BKMatch> entries{{3, "first", 0}, {3, "second", 0}};
    std::mt19937_64 random(389);
    for (unsigned index = 0; index < 1200; ++index) {
        const auto key = random();
        const auto location = std::to_string(index);
        CHECK(tree.insert(key, location));
        entries.push_back({key, location, 0});
    }
    const auto less = [](const BKMatch& a, const BKMatch& b) {
        return std::tie(a.distance, a.location, a.fingerprint) <
               std::tie(b.distance, b.location, b.fingerprint);
    };
    for (unsigned sample = 0; sample < 80; ++sample) {
        const auto key = entries[sample].fingerprint ^ (std::uint64_t{1} << (sample % 64U));
        for (const unsigned radius : {0U, 1U, 5U, 8U, 16U, 32U, 64U}) {
            std::vector<BKMatch> expected;
            for (auto entry : entries) {
                entry.distance = hammingDistance(key, entry.fingerprint);
                if (entry.distance <= radius) {
                    expected.push_back(entry);
                }
            }
            std::sort(expected.begin(), expected.end(), less);
            const auto actual = tree.search(key, radius);
            CHECK(actual.size() == expected.size());
            CHECK(std::equal(actual.begin(), actual.end(), expected.begin(), [&](const auto& a, const auto& b) {
                return !less(a, b) && !less(b, a);
            }));
        }
    }
}

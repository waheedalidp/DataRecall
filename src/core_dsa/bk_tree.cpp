#include "bk_tree.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

namespace datarecall::dsa {

unsigned hammingDistance(std::uint64_t first, std::uint64_t second) noexcept
{
    auto bits = first ^ second;
    unsigned distance = 0;
    for (; bits; ++distance) {
        bits &= bits - 1;
    }
    return distance;
}

bool BKTree::insert(std::uint64_t fingerprint, std::string location)
{
    if (location.empty()) {
        return false;
    }
    if (nodes_.empty()) {
        nodes_.push_back({fingerprint, {std::move(location)}, {}});
        return true;
    }

    std::size_t current = 0;
    for (;;) {
        auto& node = nodes_[current];
        const auto distance = hammingDistance(fingerprint, node.fingerprint);
        if (distance == 0) {
            if (std::find(node.locations.begin(), node.locations.end(), location) != node.locations.end()) {
                return false;
            }
            node.locations.push_back(std::move(location));
            return true;
        }

        const auto edge = std::find_if(node.edges.begin(), node.edges.end(), [distance](const Edge& e) {
            return e.distance == distance;
        });
        if (edge != node.edges.end()) {
            current = edge->child;
            continue;
        }

        const auto child = nodes_.size();
        nodes_.push_back({fingerprint, {std::move(location)}, {}});
        try {
            nodes_[current].edges.push_back({distance, child});
        } catch (...) {
            nodes_.pop_back();
            throw;
        }
        return true;
    }
}

std::vector<BKMatch> BKTree::search(std::uint64_t target, unsigned radius) const
{
    std::vector<BKMatch> matches;
    if (nodes_.empty()) {
        return matches;
    }

    radius = std::min(radius, 64U);
    std::vector<std::size_t> pending{0};
    while (!pending.empty()) {
        const auto& node = nodes_[pending.back()];
        pending.pop_back();
        const auto distance = hammingDistance(target, node.fingerprint);
        if (distance <= radius) {
            for (const auto& location : node.locations) {
                matches.push_back({node.fingerprint, location, distance});
            }
        }
        const auto low = distance > radius ? distance - radius : 0U;
        const auto high = distance + radius;
        for (const auto& edge : node.edges) {
            if (edge.distance >= low && edge.distance <= high) {
                pending.push_back(edge.child);
            }
        }
    }
    std::sort(matches.begin(), matches.end(), [](const BKMatch& first, const BKMatch& second) {
        return std::tie(first.distance, first.location, first.fingerprint) <
               std::tie(second.distance, second.location, second.fingerprint);
    });
    return matches;
}

std::size_t BKTree::size() const noexcept
{
    return nodes_.size();
}

}  // namespace datarecall::dsa

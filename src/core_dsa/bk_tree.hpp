#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace datarecall::dsa {

unsigned hammingDistance(std::uint64_t first, std::uint64_t second) noexcept;

class BKMatch {
public:
    std::uint64_t fingerprint;
    std::string location;
    unsigned distance;
};

class BKTree {
public:
    bool insert(std::uint64_t fingerprint, std::string location);
    std::vector<BKMatch> search(std::uint64_t target, unsigned radius) const;
    std::size_t size() const noexcept;

private:
    class Edge {
    public:
        unsigned distance;
        std::size_t child;
    };

    class Node {
    public:
        std::uint64_t fingerprint;
        std::vector<std::string> locations;
        std::vector<Edge> edges;
    };

    std::vector<Node> nodes_;
};

}  // namespace datarecall::dsa

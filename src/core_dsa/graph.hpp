#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace datarecall::dsa {

class Graph {
public:
    Graph() = default;
    ~Graph();

    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;

    bool addVertex(const std::string& id);
    bool addEdge(const std::string& first, const std::string& second);
    bool removeVertex(const std::string& id);
    bool removeEdge(const std::string& first, const std::string& second);
    bool findVertex(const std::string& id) const;
    std::vector<std::string> breadthFirst(const std::string& start) const;
    std::vector<std::string> depthFirst(const std::string& start) const;
    std::vector<std::string> breadthFirstAll() const;
    std::vector<std::string> depthFirstAll() const;
    bool hasCycle() const;

private:
    class Vertex;

    class Edge {
    public:
        explicit Edge(Vertex* destination);

        Vertex* destination;
        std::unique_ptr<Edge> next;
    };

    class Vertex {
    public:
        Vertex(const std::string& id, std::size_t index);
        ~Vertex();

        std::string id;
        std::size_t index;
        std::unique_ptr<Edge> edges;
        std::unique_ptr<Vertex> next;
    };

    class DepthFrame {
    public:
        const Vertex* vertex;
        const Edge* nextEdge;
    };

    Vertex* find(const std::string& id) const;
    static std::unique_ptr<Edge>& edgeLink(Vertex& from, const Vertex* to);
    static bool unlinkEdge(Vertex& from, const Vertex* to);
    std::vector<std::string> traverseBreadth(const Vertex* start, bool all) const;
    std::vector<std::string> traverseDepth(const Vertex* start, bool all) const;
    static bool walkDepth(const Vertex* start, bool* visited, DepthFrame* stack,
                          std::vector<std::string>* order);

    std::unique_ptr<Vertex> head_;
    Vertex* tail_ = nullptr;
    std::size_t size_ = 0;
};

}  // namespace datarecall::dsa

#include "graph.hpp"

#include <utility>

namespace datarecall::dsa {

Graph::Edge::Edge(Vertex* destination) : destination(destination) {}

Graph::Vertex::Vertex(const std::string& id, std::size_t index) : id(id), index(index) {}

Graph::Vertex::~Vertex()
{
    while (edges) {
        auto edge = std::move(edges);
        edges = std::move(edge->next);
    }
}

Graph::~Graph()
{
    while (head_) {
        auto vertex = std::move(head_);
        head_ = std::move(vertex->next);
    }
}

Graph::Vertex* Graph::find(const std::string& id) const
{
    for (Vertex* vertex = head_.get(); vertex; vertex = vertex->next.get()) {
        if (vertex->id == id) {
            return vertex;
        }
    }
    return nullptr;
}

bool Graph::findVertex(const std::string& id) const
{
    return find(id) != nullptr;
}

bool Graph::addVertex(const std::string& id)
{
    if (id.empty() || findVertex(id)) {
        return false;
    }

    auto vertex = std::make_unique<Vertex>(id, size_);
    Vertex* newTail = vertex.get();
    if (tail_) {
        tail_->next = std::move(vertex);
    } else {
        head_ = std::move(vertex);
    }
    tail_ = newTail;
    ++size_;
    return true;
}

std::unique_ptr<Graph::Edge>& Graph::edgeLink(Vertex& from, const Vertex* to)
{
    auto* link = &from.edges;
    while (*link && (*link)->destination != to) {
        link = &(*link)->next;
    }
    return *link;
}

bool Graph::addEdge(const std::string& first, const std::string& second)
{
    Vertex* from = find(first);
    Vertex* to = find(second);
    if (!from || !to || from == to) {
        return false;
    }

    auto& forward = edgeLink(*from, to);
    if (forward) {
        return false;
    }
    auto& backward = edgeLink(*to, from);

    // Allocate both halves before linking either one.
    auto forwardEdge = std::make_unique<Edge>(to);
    auto backwardEdge = std::make_unique<Edge>(from);
    forward = std::move(forwardEdge);
    backward = std::move(backwardEdge);
    return true;
}

bool Graph::unlinkEdge(Vertex& from, const Vertex* to)
{
    auto& link = edgeLink(from, to);
    if (!link) {
        return false;
    }
    auto removed = std::move(link);
    link = std::move(removed->next);
    return true;
}

bool Graph::removeEdge(const std::string& first, const std::string& second)
{
    Vertex* from = find(first);
    Vertex* to = find(second);
    if (!from || !to || !unlinkEdge(*from, to)) {
        return false;
    }
    unlinkEdge(*to, from);
    return true;
}

bool Graph::removeVertex(const std::string& id)
{
    Vertex* previous = nullptr;
    auto* owner = &head_;
    while (*owner && (*owner)->id != id) {
        previous = owner->get();
        owner = &previous->next;
    }
    if (!*owner) {
        return false;
    }

    auto removed = std::move(*owner);
    *owner = std::move(removed->next);
    if (!*owner) {
        tail_ = previous;
    }
    for (const Edge* edge = removed->edges.get(); edge; edge = edge->next.get()) {
        unlinkEdge(*edge->destination, removed.get());
    }
    // Keep indices dense for the visited array.
    for (Vertex* vertex = owner->get(); vertex; vertex = vertex->next.get()) {
        --vertex->index;
    }
    --size_;
    return true;
}

std::vector<std::string> Graph::breadthFirst(const std::string& start) const
{
    return traverseBreadth(find(start), false);
}

std::vector<std::string> Graph::breadthFirstAll() const
{
    return traverseBreadth(head_.get(), true);
}

std::vector<std::string> Graph::traverseBreadth(const Vertex* start, bool all) const
{
    std::vector<std::string> order;
    if (!start) {
        return order;
    }
    auto visited = std::make_unique<bool[]>(size_);
    auto pending = std::make_unique<const Vertex*[]>(size_);
    std::size_t read = 0;
    std::size_t write = 0;

    for (const Vertex* root = start; root; root = all ? root->next.get() : nullptr) {
        if (visited[root->index]) {
            continue;
        }
        pending[write++] = root;
        visited[root->index] = true;
        while (read < write) {
            const Vertex* current = pending[read++];
            order.push_back(current->id);
            for (const Edge* edge = current->edges.get(); edge; edge = edge->next.get()) {
                const Vertex* next = edge->destination;
                if (!visited[next->index]) {
                    visited[next->index] = true;
                    pending[write++] = next;
                }
            }
        }
    }
    return order;
}

std::vector<std::string> Graph::depthFirst(const std::string& start) const
{
    return traverseDepth(find(start), false);
}

std::vector<std::string> Graph::depthFirstAll() const
{
    return traverseDepth(head_.get(), true);
}

std::vector<std::string> Graph::traverseDepth(const Vertex* start, bool all) const
{
    std::vector<std::string> order;
    if (!start) {
        return order;
    }
    auto visited = std::make_unique<bool[]>(size_);
    auto stack = std::make_unique<DepthFrame[]>(size_);
    for (const Vertex* root = start; root; root = all ? root->next.get() : nullptr) {
        if (!visited[root->index]) {
            walkDepth(root, visited.get(), stack.get(), &order);
        }
    }
    return order;
}

bool Graph::walkDepth(const Vertex* start, bool* visited, DepthFrame* stack,
                      std::vector<std::string>* order)
{
    std::size_t depth = 0;
    stack[0] = {start, start->edges.get()};
    visited[start->index] = true;
    if (order) {
        order->push_back(start->id);
    }

    for (;;) {
        auto& frame = stack[depth];
        if (!frame.nextEdge) {
            if (depth == 0) {
                return false;
            }
            --depth;
            continue;
        }

        const Vertex* next = frame.nextEdge->destination;
        frame.nextEdge = frame.nextEdge->next.get();
        if (!visited[next->index]) {
            visited[next->index] = true;
            stack[++depth] = {next, next->edges.get()};
            if (order) {
                order->push_back(next->id);
            }
        } else if (!order && (depth == 0 || stack[depth - 1].vertex != next)) {
            // The immediate parent edge is expected in an undirected graph.
            return true;
        }
    }
}

bool Graph::hasCycle() const
{
    auto visited = std::make_unique<bool[]>(size_);
    auto stack = std::make_unique<DepthFrame[]>(size_);
    for (const Vertex* root = head_.get(); root; root = root->next.get()) {
        if (!visited[root->index] && walkDepth(root, visited.get(), stack.get(), nullptr)) {
            return true;
        }
    }
    return false;
}

}  // namespace datarecall::dsa

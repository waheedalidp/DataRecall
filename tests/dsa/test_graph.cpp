#include "check.hpp"
#include "graph.hpp"

using datarecall::dsa::Graph;

int main()
{
    Graph graph;
    CHECK(!graph.findVertex("A") && !graph.hasCycle());
    CHECK(!graph.addVertex("") && !graph.addEdge("A", "B"));
    CHECK(!graph.removeVertex("A") && !graph.removeEdge("A", "B"));
    CHECK(graph.breadthFirst("A").empty() && graph.depthFirst("A").empty());
    CHECK(graph.breadthFirstAll().empty() && graph.depthFirstAll().empty());

    CHECK(graph.addVertex("A") && graph.findVertex("A"));
    CHECK(graph.breadthFirst("A") == std::vector<std::string>{"A"});
    CHECK(graph.depthFirstAll() == std::vector<std::string>{"A"});
    CHECK(!graph.addVertex("A") && !graph.addEdge("A", "A") && !graph.hasCycle());
    CHECK(!graph.removeEdge("A", "A"));

    for (const auto* id : {"B", "C", "D", "E", "F", "G"}) {
        CHECK(graph.addVertex(id));
    }
    CHECK(graph.addEdge("A", "B") && graph.addEdge("A", "C"));
    CHECK(graph.addEdge("B", "D") && graph.addEdge("E", "F"));
    CHECK(!graph.addEdge("B", "A") && !graph.addEdge("A", "missing"));
    CHECK(graph.breadthFirst("A") == std::vector<std::string>{"A", "B", "C", "D"});
    CHECK(graph.depthFirst("A") == std::vector<std::string>{"A", "B", "D", "C"});
    CHECK(graph.breadthFirstAll() == std::vector<std::string>{"A", "B", "C", "D", "E", "F", "G"});
    CHECK(graph.depthFirstAll() == std::vector<std::string>{"A", "B", "D", "C", "E", "F", "G"});
    CHECK(!graph.hasCycle());

    CHECK(graph.addEdge("F", "G") && graph.addEdge("G", "E"));
    CHECK(graph.hasCycle());
    CHECK(graph.removeEdge("E", "G") && !graph.removeEdge("G", "E") && !graph.hasCycle());
    CHECK(graph.addEdge("C", "D") && graph.hasCycle());
    CHECK(graph.removeVertex("B") && !graph.findVertex("B") && !graph.hasCycle());
    CHECK(graph.breadthFirst("A") == std::vector<std::string>{"A", "C", "D"});
    CHECK(graph.removeVertex("G") && graph.removeVertex("A"));
    CHECK(graph.addVertex("H") && graph.addEdge("F", "H"));
    CHECK(graph.depthFirstAll() == std::vector<std::string>{"C", "D", "E", "F", "H"});
    for (int step = 0; step < 100; ++step) {
        CHECK(graph.addVertex("temp") && graph.addEdge("H", "temp"));
        CHECK(graph.removeVertex("temp") && !graph.hasCycle());
    }
    for (const auto* id : {"H", "D", "C", "E", "F"}) {
        CHECK(graph.removeVertex(id));
    }
    CHECK(graph.depthFirstAll().empty());
    CHECK(graph.addVertex("new") && graph.depthFirst("new") == std::vector<std::string>{"new"});

    // Long component and wide adjacency list also exercise iterative destruction.
    Graph large;
    CHECK(large.addVertex("start"));
    std::string previous = "start";
    for (int step = 0; step < 400; ++step) {
        const std::string id = std::to_string(step);
        CHECK(large.addVertex(id) && large.addEdge(previous, id));
        previous = id;
    }
    CHECK(!large.hasCycle() && large.depthFirstAll().size() == 401);
    for (int step = 1; step < 400; ++step) {
        CHECK(large.addEdge("start", std::to_string(step)));
    }
    CHECK(large.hasCycle() && large.breadthFirstAll().size() == 401);
}

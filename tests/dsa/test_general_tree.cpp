#include "check.hpp"
#include "general_tree.hpp"

#include <sstream>

using datarecall::dsa::GeneralTree;

int main()
{
    GeneralTree tree;
    CHECK(tree.findNode("root") == nullptr);
    CHECK(tree.depthFirst().empty() && tree.breadthFirst().empty());
    CHECK(!tree.addChild("root", "A", "branch") && !tree.setRoot("", "root"));
    CHECK(!tree.setRoot("root", ""));
    std::ostringstream emptyDisplay;
    tree.displayHierarchy(emptyDisplay);
    CHECK(emptyDisplay.str().empty());
    tree.clear();

    CHECK(tree.setRoot("root", "Root") && !tree.setRoot("other", "Other"));
    CHECK(tree.depthFirst() == std::vector<std::string>{"root"});
    CHECK(tree.breadthFirst() == std::vector<std::string>{"root"});
    const auto* root = tree.findNode("root");
    CHECK(root && root->id() == "root" && root->name() == "Root");

    CHECK(tree.addChild("root", "A", "Branch A") && tree.addChild("root", "B", "Branch B"));
    CHECK(tree.addChild("A", "leaf-A", "Leaf") && tree.addChild("B", "leaf-B", "Leaf"));
    CHECK(!tree.addChild("A", "leaf-B", "Duplicate ID"));
    CHECK(!tree.addChild("A", "other", "Leaf"));
    CHECK(!tree.addChild("unknown", "other", "Unknown parent"));
    CHECK(!tree.addChild("B", "", "Missing ID") && !tree.addChild("B", "empty", ""));
    CHECK(tree.findNode("root") == root && tree.findNode("unknown") == nullptr);
    CHECK(tree.findNode("leaf-B") && tree.findNode("leaf-B")->name() == "Leaf");
    CHECK(tree.depthFirst() == std::vector<std::string>{"root", "A", "leaf-A", "B", "leaf-B"});
    CHECK(tree.breadthFirst() == std::vector<std::string>{"root", "A", "B", "leaf-A", "leaf-B"});

    std::ostringstream output;
    tree.displayHierarchy(output);
    CHECK(output.str() == "Root\n  Branch A\n    Leaf\n  Branch B\n    Leaf\n");
    tree.clear();
    tree.clear();
    CHECK(tree.depthFirst().empty() && !tree.findNode("root"));

    CHECK(tree.setRoot("start", "Root"));
    std::string parent = "start";
    for (int step = 0; step < 1000; ++step) {
        const std::string id = std::to_string(step);
        CHECK(tree.addChild(parent, id, "Node"));
        parent = id;
    }
    CHECK(tree.depthFirst().size() == 1001 && tree.breadthFirst().back() == "999");
}

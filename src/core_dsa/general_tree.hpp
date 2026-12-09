#pragma once

#include <cstddef>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

namespace datarecall::dsa {

class GeneralTree {
public:
    class Node {
    public:
        const std::string& id() const noexcept;
        const std::string& name() const noexcept;

    private:
        friend class GeneralTree;
        Node(const std::string& id, const std::string& name, Node* parent);

        std::string id_;
        std::string name_;
        Node* parent_;
        std::size_t depth_;
        Node* firstChild_ = nullptr;
        Node* lastChild_ = nullptr;
        Node* nextSibling_ = nullptr;
        std::unique_ptr<Node> nextOwned_;
    };

    GeneralTree() = default;
    ~GeneralTree();

    GeneralTree(const GeneralTree&) = delete;
    GeneralTree& operator=(const GeneralTree&) = delete;

    bool setRoot(const std::string& id, const std::string& name);
    bool addChild(const std::string& parentId, const std::string& id, const std::string& name);
    const Node* findNode(const std::string& id) const;
    std::vector<std::string> depthFirst() const;
    std::vector<std::string> breadthFirst() const;
    void displayHierarchy(std::ostream& output) const;
    void clear() noexcept;

private:
    Node* find(const std::string& id) const;
    static const Node* nextDepthFirst(const Node* node);
    Node* createNode(const std::string& id, const std::string& name, Node* parent);

    // Ownership is independent of the tree links so cleanup is iterative.
    std::unique_ptr<Node> owned_;
    Node* root_ = nullptr;
    std::size_t size_ = 0;
};

}  // namespace datarecall::dsa

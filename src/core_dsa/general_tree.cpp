#include "general_tree.hpp"

#include <ostream>
#include <utility>

namespace datarecall::dsa {

GeneralTree::Node::Node(const std::string& id, const std::string& name, Node* parent)
    : id_(id), name_(name), parent_(parent), depth_(parent ? parent->depth_ + 1 : 0)
{
}

const std::string& GeneralTree::Node::id() const noexcept
{
    return id_;
}

const std::string& GeneralTree::Node::name() const noexcept
{
    return name_;
}

GeneralTree::~GeneralTree()
{
    clear();
}

GeneralTree::Node* GeneralTree::createNode(const std::string& id, const std::string& name, Node* parent)
{
    std::unique_ptr<Node> node(new Node(id, name, parent));
    Node* created = node.get();
    node->nextOwned_ = std::move(owned_);
    owned_ = std::move(node);
    ++size_;
    return created;
}

bool GeneralTree::setRoot(const std::string& id, const std::string& name)
{
    if (root_ || id.empty() || name.empty()) {
        return false;
    }
    root_ = createNode(id, name, nullptr);
    return true;
}

bool GeneralTree::addChild(const std::string& parentId, const std::string& id,
                           const std::string& name)
{
    Node* parent = find(parentId);
    if (!parent || id.empty() || name.empty() || find(id)) {
        return false;
    }
    for (const Node* child = parent->firstChild_; child; child = child->nextSibling_) {
        if (child->name_ == name) {
            return false;
        }
    }

    Node* child = createNode(id, name, parent);
    if (parent->lastChild_) {
        parent->lastChild_->nextSibling_ = child;
    } else {
        parent->firstChild_ = child;
    }
    parent->lastChild_ = child;
    return true;
}

GeneralTree::Node* GeneralTree::find(const std::string& id) const
{
    for (Node* node = owned_.get(); node; node = node->nextOwned_.get()) {
        if (node->id_ == id) {
            return node;
        }
    }
    return nullptr;
}

const GeneralTree::Node* GeneralTree::findNode(const std::string& id) const
{
    return find(id);
}

const GeneralTree::Node* GeneralTree::nextDepthFirst(const Node* node)
{
    if (node->firstChild_) {
        return node->firstChild_;
    }
    // A finished branch advances to the nearest ancestor with a sibling.
    while (node && !node->nextSibling_) {
        node = node->parent_;
    }
    return node ? node->nextSibling_ : nullptr;
}

std::vector<std::string> GeneralTree::depthFirst() const
{
    std::vector<std::string> order;
    order.reserve(size_);
    for (const Node* node = root_; node; node = nextDepthFirst(node)) {
        order.push_back(node->id_);
    }
    return order;
}

std::vector<std::string> GeneralTree::breadthFirst() const
{
    std::vector<std::string> order;
    if (!root_) {
        return order;
    }
    order.reserve(size_);
    auto pending = std::make_unique<const Node*[]>(size_);
    pending[0] = root_;
    std::size_t write = 1;
    for (std::size_t read = 0; read < write; ++read) {
        const Node* node = pending[read];
        order.push_back(node->id_);
        for (const Node* child = node->firstChild_; child; child = child->nextSibling_) {
            pending[write++] = child;
        }
    }
    return order;
}

void GeneralTree::displayHierarchy(std::ostream& output) const
{
    for (const Node* node = root_; node; node = nextDepthFirst(node)) {
        for (std::size_t level = 0; level < node->depth_; ++level) {
            output << "  ";
        }
        output << node->name_ << '\n';
    }
}

void GeneralTree::clear() noexcept
{
    while (owned_) {
        auto node = std::move(owned_);
        owned_ = std::move(node->nextOwned_);
    }
    root_ = nullptr;
    size_ = 0;
}

}  // namespace datarecall::dsa

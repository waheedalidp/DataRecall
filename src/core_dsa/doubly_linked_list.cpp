#include "doubly_linked_list.hpp"

#include <utility>

namespace datarecall::dsa {

DoublyLinkedList::Node::Node(std::string value) : value(std::move(value)) {}

DoublyLinkedList::~DoublyLinkedList()
{
    clear();
}

void DoublyLinkedList::insertBeginning(std::string value)
{
    auto node = std::make_unique<Node>(std::move(value));
    if (head_) {
        head_->previous = node.get();
    } else {
        tail_ = node.get();
    }
    node->next = std::move(head_);
    head_ = std::move(node);
}

void DoublyLinkedList::insertEnd(std::string value)
{
    auto node = std::make_unique<Node>(std::move(value));
    Node* newTail = node.get();
    node->previous = tail_;
    if (tail_) {
        tail_->next = std::move(node);
    } else {
        head_ = std::move(node);
    }
    tail_ = newTail;
}

bool DoublyLinkedList::remove(const std::string& value)
{
    const Node* found = find(value);
    if (!found) {
        return false;
    }

    Node* previous = found->previous;
    auto& owner = previous ? previous->next : head_;
    auto removed = std::move(owner);
    owner = std::move(removed->next);
    if (owner) {
        owner->previous = previous;
    } else {
        tail_ = previous;
    }
    return true;
}

const DoublyLinkedList::Node* DoublyLinkedList::find(const std::string& value) const
{
    for (const Node* node = head_.get(); node; node = node->next.get()) {
        if (node->value == value) {
            return node;
        }
    }
    return nullptr;
}

bool DoublyLinkedList::search(const std::string& value) const
{
    return find(value) != nullptr;
}

bool DoublyLinkedList::isEmpty() const noexcept
{
    return !head_;
}

std::vector<std::string> DoublyLinkedList::forward() const
{
    std::vector<std::string> values;
    for (const Node* node = head_.get(); node; node = node->next.get()) {
        values.push_back(node->value);
    }
    return values;
}

std::vector<std::string> DoublyLinkedList::backward() const
{
    std::vector<std::string> values;
    for (const Node* node = tail_; node; node = node->previous) {
        values.push_back(node->value);
    }
    return values;
}

void DoublyLinkedList::clear() noexcept
{
    while (head_) {
        auto first = std::move(head_);
        head_ = std::move(first->next);
    }
    tail_ = nullptr;
}

}  // namespace datarecall::dsa

#include "queue.hpp"

#include <utility>

namespace datarecall::dsa {

Queue::Node::Node(std::string value) : value(std::move(value)) {}

Queue::~Queue()
{
    clear();
}

void Queue::enqueue(std::string value)
{
    auto node = std::make_unique<Node>(std::move(value));
    Node* newTail = node.get();
    if (tail_) {
        tail_->next = std::move(node);
    } else {
        head_ = std::move(node);
    }
    tail_ = newTail;
    ++size_;
}

std::optional<std::string> Queue::dequeue()
{
    if (isEmpty()) {
        return std::nullopt;
    }

    auto first = std::move(head_);
    head_ = std::move(first->next);
    if (!head_) {
        tail_ = nullptr;
    }
    --size_;
    return std::move(first->value);
}

const std::string* Queue::front() const noexcept
{
    return head_ ? &head_->value : nullptr;
}

bool Queue::isEmpty() const noexcept
{
    return !head_;
}

std::size_t Queue::size() const noexcept
{
    return size_;
}

void Queue::clear() noexcept
{
    while (head_) {
        auto first = std::move(head_);
        head_ = std::move(first->next);
    }
    tail_ = nullptr;
    size_ = 0;
}

}  // namespace datarecall::dsa

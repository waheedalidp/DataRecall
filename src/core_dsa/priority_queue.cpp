#include "priority_queue.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace datarecall::dsa {

bool PriorityQueue::outranks(const Item& first, const Item& second) noexcept
{
    if (first.priority != second.priority) {
        return first.priority > second.priority;
    }
    return first.order < second.order;
}

void PriorityQueue::grow()
{
    if (capacity_ > std::numeric_limits<std::size_t>::max() / 2) {
        throw std::length_error("PriorityQueue cannot double its capacity");
    }
    const std::size_t newCapacity = capacity_ == 0 ? 1 : capacity_ * 2;
    auto expanded = std::make_unique<Item[]>(newCapacity);
    for (std::size_t index = 0; index < size_; ++index) {
        expanded[index] = std::move(items_[index]);
    }
    items_ = std::move(expanded);
    capacity_ = newCapacity;
}

void PriorityQueue::insert(std::string value, int priority)
{
    if (nextOrder_ == std::numeric_limits<std::size_t>::max()) {
        throw std::length_error("PriorityQueue exhausted its insertion sequence");
    }
    if (size_ == capacity_) {
        grow();
    }
    items_[size_] = {std::move(value), priority, nextOrder_++};
    ++size_;
    siftUp(size_ - 1);
}

const std::string* PriorityQueue::peek() const noexcept
{
    return isEmpty() ? nullptr : &items_[0].value;
}

std::optional<std::string> PriorityQueue::removeHighest()
{
    if (isEmpty()) {
        return std::nullopt;
    }
    std::string result = std::move(items_[0].value);
    --size_;
    if (size_ == 0) {
        nextOrder_ = 0;
    } else {
        items_[0] = std::move(items_[size_]);
        siftDown(0);
    }
    return result;
}

bool PriorityQueue::isEmpty() const noexcept
{
    return size_ == 0;
}

std::size_t PriorityQueue::size() const noexcept
{
    return size_;
}

void PriorityQueue::siftUp(std::size_t index)
{
    while (index > 0) {
        const std::size_t parent = (index - 1) / 2;
        if (!outranks(items_[index], items_[parent])) {
            break;
        }
        std::swap(items_[index], items_[parent]);
        index = parent;
    }
}

void PriorityQueue::siftDown(std::size_t index)
{
    // Only the first half of the heap can have children.
    while (index < size_ / 2) {
        const std::size_t left = index * 2 + 1;
        const std::size_t right = left + 1;
        std::size_t higher = left;
        if (right < size_ && outranks(items_[right], items_[left])) {
            higher = right;
        }
        if (!outranks(items_[higher], items_[index])) {
            break;
        }
        std::swap(items_[index], items_[higher]);
        index = higher;
    }
}

}  // namespace datarecall::dsa

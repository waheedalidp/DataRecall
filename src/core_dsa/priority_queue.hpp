#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

namespace datarecall::dsa {

class PriorityQueue {
public:
    PriorityQueue() = default;

    PriorityQueue(const PriorityQueue&) = delete;
    PriorityQueue& operator=(const PriorityQueue&) = delete;

    void insert(std::string value, int priority);
    const std::string* peek() const noexcept;
    std::optional<std::string> removeHighest();
    bool isEmpty() const noexcept;
    std::size_t size() const noexcept;

private:
    class Item {
    public:
        std::string value;
        int priority = 0;
        std::size_t order = 0;
    };

    static bool outranks(const Item& first, const Item& second) noexcept;
    void grow();
    void siftUp(std::size_t index);
    void siftDown(std::size_t index);

    std::unique_ptr<Item[]> items_;
    std::size_t capacity_ = 0;
    std::size_t size_ = 0;
    std::size_t nextOrder_ = 0;
};

}  // namespace datarecall::dsa

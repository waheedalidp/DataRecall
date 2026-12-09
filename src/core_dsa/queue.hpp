#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

namespace datarecall::dsa {

class Queue {
public:
    Queue() = default;
    ~Queue();

    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;

    void enqueue(std::string value);
    std::optional<std::string> dequeue();
    const std::string* front() const noexcept;
    bool isEmpty() const noexcept;
    std::size_t size() const noexcept;
    void clear() noexcept;

private:
    class Node {
    public:
        explicit Node(std::string value);

        std::string value;
        std::unique_ptr<Node> next;
    };

    std::unique_ptr<Node> head_;
    Node* tail_ = nullptr;
    std::size_t size_ = 0;
};

}  // namespace datarecall::dsa

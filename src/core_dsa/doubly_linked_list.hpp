#pragma once

#include <memory>
#include <string>
#include <vector>

namespace datarecall::dsa {

class DoublyLinkedList {
public:
    DoublyLinkedList() = default;
    ~DoublyLinkedList();

    DoublyLinkedList(const DoublyLinkedList&) = delete;
    DoublyLinkedList& operator=(const DoublyLinkedList&) = delete;

    void insertBeginning(std::string value);
    void insertEnd(std::string value);
    bool remove(const std::string& value);
    bool search(const std::string& value) const;
    bool isEmpty() const noexcept;
    std::vector<std::string> forward() const;
    std::vector<std::string> backward() const;
    void clear() noexcept;

private:
    class Node {
    public:
        explicit Node(std::string value);

        std::string value;
        std::unique_ptr<Node> next;
        Node* previous = nullptr;
    };

    const Node* find(const std::string& value) const;

    std::unique_ptr<Node> head_;
    Node* tail_ = nullptr;
};

}  // namespace datarecall::dsa

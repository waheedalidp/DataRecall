#include "check.hpp"
#include "doubly_linked_list.hpp"

using datarecall::dsa::DoublyLinkedList;

int main()
{
    DoublyLinkedList list;
    CHECK(list.isEmpty() && list.forward().empty() && list.backward().empty());
    CHECK(!list.remove("missing") && !list.search("missing"));
    list.clear();

    list.insertBeginning("A");
    CHECK(list.forward() == std::vector<std::string>{"A"});
    CHECK(list.backward() == std::vector<std::string>{"A"});
    CHECK(list.remove("A") && list.isEmpty());

    list.insertEnd("B");
    list.insertBeginning("A");
    list.insertEnd("C");
    list.insertEnd("B");
    CHECK(list.search("B") && !list.search("missing"));
    CHECK(list.forward() == std::vector<std::string>{"A", "B", "C", "B"});
    CHECK(list.backward() == std::vector<std::string>{"B", "C", "B", "A"});
    CHECK(list.remove("B"));
    CHECK(list.forward() == std::vector<std::string>{"A", "C", "B"});
    CHECK(list.remove("A"));
    CHECK(list.remove("B"));
    CHECK(list.backward() == std::vector<std::string>{"C"});
    CHECK(list.remove("C") && list.isEmpty());

    for (int value = 0; value < 10000; ++value) {
        list.insertEnd(std::to_string(value));
    }
    CHECK(list.forward().front() == "0" && list.backward().front() == "9999");
    list.clear();
    list.clear();
    CHECK(list.isEmpty() && list.backward().empty());
    for (int value = 0; value < 10000; ++value) {
        list.insertBeginning(std::to_string(value));
    }
}

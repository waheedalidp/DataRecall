#include "check.hpp"
#include "priority_queue.hpp"

#include <limits>

using datarecall::dsa::PriorityQueue;

int main()
{
    PriorityQueue queue;
    CHECK(queue.isEmpty() && queue.size() == 0 && !queue.peek() && !queue.removeHighest());

    queue.insert("alone", -5);
    CHECK(queue.size() == 1 && queue.peek() && *queue.peek() == "alone");
    CHECK(queue.removeHighest() == "alone" && queue.isEmpty() && !queue.peek());

    queue.insert("low", std::numeric_limits<int>::min());
    queue.insert("high-first", std::numeric_limits<int>::max());
    queue.insert("high-second", std::numeric_limits<int>::max());
    queue.insert("medium", 0);
    queue.insert("medium", 0);
    CHECK(queue.size() == 5);
    CHECK(queue.removeHighest() == "high-first");
    CHECK(queue.removeHighest() == "high-second");
    CHECK(queue.removeHighest() == "medium");
    CHECK(queue.removeHighest() == "medium");
    CHECK(queue.removeHighest() == "low");
    CHECK(!queue.removeHighest());

    for (int pass = 0; pass < 3; ++pass) {
        for (int index = 0; index < 1000; ++index) {
            queue.insert(std::to_string(index), index % 5);
        }
        CHECK(queue.size() == 1000 && queue.peek() && *queue.peek() == "4");
        for (int priority = 4; priority >= 0; --priority) {
            for (int index = priority; index < 1000; index += 5) {
                CHECK(queue.removeHighest() == std::to_string(index));
            }
        }
        CHECK(queue.isEmpty() && !queue.peek());
    }
    queue.insert("left in heap", 1);
}

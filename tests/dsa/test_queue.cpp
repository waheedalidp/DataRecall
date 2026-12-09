#include "check.hpp"
#include "queue.hpp"

using datarecall::dsa::Queue;

int main()
{
    Queue queue;
    CHECK(queue.isEmpty() && queue.size() == 0);
    CHECK(queue.front() == nullptr && !queue.dequeue());
    queue.clear();

    queue.enqueue("job-A");
    CHECK(queue.front() && *queue.front() == "job-A");
    CHECK(queue.size() == 1 && queue.dequeue() == "job-A");
    CHECK(queue.front() == nullptr && queue.isEmpty());

    queue.enqueue("job-B");
    queue.enqueue("job-B");
    queue.enqueue("job-C");
    CHECK(queue.size() == 3);
    CHECK(queue.dequeue() == "job-B");
    CHECK(queue.dequeue() == "job-B");
    CHECK(queue.dequeue() == "job-C");

    for (int value = 0; value < 10000; ++value) {
        queue.enqueue(std::to_string(value));
    }
    for (int value = 0; value < 10000; ++value) {
        CHECK(queue.dequeue() == std::to_string(value));
    }
    for (int value = 0; value < 10000; ++value) {
        queue.enqueue(std::to_string(value));
    }
    queue.clear();
    queue.clear();
    CHECK(queue.isEmpty() && queue.size() == 0 && !queue.dequeue());
    queue.enqueue("job-D");
    CHECK(queue.dequeue() == "job-D");
    for (int value = 0; value < 10000; ++value) {
        queue.enqueue(std::to_string(value));
    }
}

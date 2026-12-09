#include "check.hpp"
#include "hash_table.hpp"

#include <functional>
#include <stdexcept>

using datarecall::dsa::HashTable;

int main()
{
    bool rejectedZero = false;
    try {
        HashTable invalid(0);
    } catch (const std::invalid_argument&) {
        rejectedZero = true;
    }
    CHECK(rejectedZero);

    HashTable table(4);
    CHECK(table.size() == 0 && table.bucketCount() == 4);
    CHECK(!table.search("missing") && !table.contains("missing"));
    CHECK(!table.remove("missing") && !table.removeLocation("missing", "A"));
    CHECK(!table.update("missing", "A", "B"));
    CHECK(!table.insert("", "A") && !table.insert("fingerprint", ""));

    const std::string first = "fingerprint";
    std::string colliding;
    // Five distinct keys in four buckets guarantee some collision.
    std::string priorKeys[4];
    std::string collisionPartner;
    for (int index = 0; index < 5; ++index) {
        const std::string key = "collision-" + std::to_string(index);
        const auto bucket = std::hash<std::string>{}(key) % 4;
        if (!priorKeys[bucket].empty()) {
            collisionPartner = priorKeys[bucket];
            colliding = key;
            break;
        }
        priorKeys[bucket] = key;
    }
    CHECK(!collisionPartner.empty() && collisionPartner != colliding);
    CHECK(table.insert(first, "storage-A") && table.size() == 1);
    const auto* locations = table.search(first);
    CHECK(locations && locations->forward() == std::vector<std::string>{"storage-A"});
    CHECK(!table.insert(first, "storage-A"));
    CHECK(table.insert(first, "storage-B") && table.size() == 1);
    CHECK(!table.update(first, "storage-A", "storage-B"));
    CHECK(!table.update(first, "missing", "storage-C"));
    CHECK(!table.update(first, "storage-A", ""));
    CHECK(table.update(first, "storage-A", "storage-A"));
    CHECK(table.update(first, "storage-A", "storage-C"));
    CHECK(locations->forward() == std::vector<std::string>{"storage-B", "storage-C"});

    CHECK(table.insert(collisionPartner, "collision-site-1"));
    CHECK(table.insert(colliding, "collision-site-2"));
    CHECK(table.bucketCount() == 4);
    CHECK(table.search(collisionPartner) && table.search(collisionPartner)->search("collision-site-1"));
    CHECK(table.search(colliding) && table.search(colliding)->search("collision-site-2"));
    CHECK(table.remove(collisionPartner) && table.contains(colliding));

    for (int index = 0; index < 100; ++index) {
        CHECK(table.insert("key-" + std::to_string(index), "site-" + std::to_string(index)));
    }
    CHECK(table.bucketCount() > 4 && table.size() == 102);
    CHECK(table.search(first) == locations && table.contains(colliding));
    for (int index = 0; index < 100; ++index) {
        const std::string key = "key-" + std::to_string(index);
        CHECK(table.search(key) && table.search(key)->search("site-" + std::to_string(index)));
        CHECK(table.remove(key) && !table.remove(key));
    }
    CHECK(!table.removeLocation(first, "missing"));
    CHECK(table.removeLocation(first, "storage-B") && table.contains(first));
    CHECK(table.removeLocation(first, "storage-C") && !table.contains(first));
    CHECK(table.size() == 1 && table.remove(colliding) && table.size() == 0);
    CHECK(table.insert(first, "storage-A"));
}

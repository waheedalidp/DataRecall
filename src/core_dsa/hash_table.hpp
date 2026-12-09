#pragma once

#include "doubly_linked_list.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace datarecall::dsa {

class HashTable {
public:
    explicit HashTable(std::size_t initialBuckets = 8);
    ~HashTable();

    HashTable(const HashTable&) = delete;
    HashTable& operator=(const HashTable&) = delete;

    bool insert(const std::string& fingerprint, const std::string& location);
    const DoublyLinkedList* search(const std::string& fingerprint) const;
    bool update(const std::string& fingerprint, const std::string& oldLocation,
                const std::string& newLocation);
    bool remove(const std::string& fingerprint);
    bool removeLocation(const std::string& fingerprint, const std::string& location);
    bool contains(const std::string& fingerprint) const;
    std::size_t size() const noexcept;
    std::size_t bucketCount() const noexcept;

private:
    class Entry {
    public:
        explicit Entry(const std::string& fingerprint);

        std::string fingerprint;
        DoublyLinkedList locations;
        std::unique_ptr<Entry> next;
    };

    static std::size_t bucketFor(const std::string& fingerprint, std::size_t count);
    Entry* findEntry(const std::string& fingerprint) const;
    void grow();

    std::size_t bucketCount_;
    std::unique_ptr<std::unique_ptr<Entry>[]> buckets_;
    std::size_t size_ = 0;
};

}  // namespace datarecall::dsa

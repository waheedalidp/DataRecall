#include "hash_table.hpp"

#include <functional>
#include <limits>
#include <stdexcept>
#include <utility>

namespace datarecall::dsa {

HashTable::Entry::Entry(const std::string& fingerprint) : fingerprint(fingerprint) {}

HashTable::HashTable(std::size_t initialBuckets) : bucketCount_(initialBuckets)
{
    if (initialBuckets == 0) {
        throw std::invalid_argument("HashTable requires at least one bucket");
    }
    buckets_ = std::make_unique<std::unique_ptr<Entry>[]>(initialBuckets);
}

HashTable::~HashTable()
{
    for (std::size_t index = 0; index < bucketCount_; ++index) {
        auto& bucket = buckets_[index];
        while (bucket) {
            auto entry = std::move(bucket);
            bucket = std::move(entry->next);
        }
    }
}

std::size_t HashTable::bucketFor(const std::string& fingerprint, std::size_t count)
{
    return std::hash<std::string>{}(fingerprint) % count;
}

HashTable::Entry* HashTable::findEntry(const std::string& fingerprint) const
{
    const auto index = bucketFor(fingerprint, bucketCount_);
    for (Entry* entry = buckets_[index].get(); entry; entry = entry->next.get()) {
        if (entry->fingerprint == fingerprint) {
            return entry;
        }
    }
    return nullptr;
}

bool HashTable::insert(const std::string& fingerprint, const std::string& location)
{
    if (fingerprint.empty() || location.empty()) {
        return false;
    }
    if (Entry* entry = findEntry(fingerprint)) {
        if (entry->locations.search(location)) {
            return false;
        }
        entry->locations.insertEnd(location);
        return true;
    }

    auto entry = std::make_unique<Entry>(fingerprint);
    entry->locations.insertEnd(location);
    if (size_ >= bucketCount_ - bucketCount_ / 4) {
        grow();
    }
    auto& bucket = buckets_[bucketFor(fingerprint, bucketCount_)];
    entry->next = std::move(bucket);
    bucket = std::move(entry);
    ++size_;
    return true;
}

const DoublyLinkedList* HashTable::search(const std::string& fingerprint) const
{
    const Entry* entry = findEntry(fingerprint);
    return entry ? &entry->locations : nullptr;
}

bool HashTable::update(const std::string& fingerprint, const std::string& oldLocation,
                       const std::string& newLocation)
{
    Entry* entry = findEntry(fingerprint);
    if (!entry || newLocation.empty() || !entry->locations.search(oldLocation)) {
        return false;
    }
    if (oldLocation == newLocation) {
        return true;
    }
    if (entry->locations.search(newLocation)) {
        return false;
    }

    entry->locations.insertEnd(newLocation);
    entry->locations.remove(oldLocation);
    return true;
}

bool HashTable::remove(const std::string& fingerprint)
{
    auto* owner = &buckets_[bucketFor(fingerprint, bucketCount_)];
    while (*owner) {
        if ((*owner)->fingerprint == fingerprint) {
            auto removed = std::move(*owner);
            *owner = std::move(removed->next);
            --size_;
            return true;
        }
        owner = &(*owner)->next;
    }
    return false;
}

bool HashTable::removeLocation(const std::string& fingerprint, const std::string& location)
{
    Entry* entry = findEntry(fingerprint);
    if (!entry || !entry->locations.remove(location)) {
        return false;
    }
    if (entry->locations.isEmpty()) {
        remove(fingerprint);
    }
    return true;
}

bool HashTable::contains(const std::string& fingerprint) const
{
    return search(fingerprint) != nullptr;
}

std::size_t HashTable::size() const noexcept
{
    return size_;
}

std::size_t HashTable::bucketCount() const noexcept
{
    return bucketCount_;
}

void HashTable::grow()
{
    if (bucketCount_ > std::numeric_limits<std::size_t>::max() / 2) {
        throw std::length_error("HashTable cannot double its bucket count");
    }
    const auto newCount = bucketCount_ * 2;
    auto newBuckets = std::make_unique<std::unique_ptr<Entry>[]>(newCount);
    for (std::size_t index = 0; index < bucketCount_; ++index) {
        while (buckets_[index]) {
            auto entry = std::move(buckets_[index]);
            buckets_[index] = std::move(entry->next);
            auto& destination = newBuckets[bucketFor(entry->fingerprint, newCount)];
            entry->next = std::move(destination);
            destination = std::move(entry);
        }
    }
    buckets_ = std::move(newBuckets);
    bucketCount_ = newCount;
}

}  // namespace datarecall::dsa

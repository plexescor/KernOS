#pragma once
#include <cstdint>
#include "Type/KVector.hpp"
#include "Type/Result.hpp"
#include "Utility/Utility.hpp"

template<typename K, typename V>
class KMap
{
    public:
        struct Entry
        {
            K key;
            V value;
        };

    public:
        KMap() 
        {
            entries = KVector<Entry>();
        }

        KMap(KMap<K, V>&& other) noexcept
        {   
            this->entries = Utility::kmove(other.entries);
        }

        KMap(const KMap<K, V>& other)
        {
            if (other.getSize() == 0) return;

            this->entries = other.entries;
        }

        KMap<K, V>& operator=(const KMap<K, V>& other)
        {
            if (this == &other) return *this;

            this->entries = other.entries;
            return *this;
        }

        KMap<K, V>& operator=(KMap<K, V>&& other) noexcept
        {
            if (this == &other) return *this;
            this->entries = Utility::kmove(other.entries);
            return *this;
        }

        ~KMap() = default;

        V& operator[](const K& key)
        {
            for (uint64_t i = 0; i < entries.getSize(); i++)
            {
                if (entries[i].key == key)
                {
                    return entries[i].value;
                }
            }
            // key not found, insert default
            entries.push(Entry{ key, V{} });
            return entries[entries.getSize() - 1].value;
        }

        Result<V&> get(const K& key)
        {
            for (uint64_t i = 0; i < entries.getSize(); i++)
            {
                if (entries[i].key == key)
                {
                    return entries[i].value;
                }
            }
            return Error::OBJECT_NOT_FOUND;
        }

        Result<Entry&> getEntry(const K& key)
        {
            for (uint64_t i = 0; i < entries.getSize(); i++)
            {
                if (entries[i].key == key)
                    return entries[i];
            }
            return Error::OBJECT_NOT_FOUND;
        }

        // return a const ref so it doesnt modify it
        Result<const KVector<Entry>&> getEntries() const
        {
            if (entries.isEmpty()) return Error::DATA_STRUCTURE_EMPTY;
            return entries;
        }

        bool contains(const K& key)
        {
            if (get(key)) return true;
            return false;
        }

        Result<V&> insert(const K& key, const V& value)
        {
            if (contains(key)) return Error::OBJECT_ALREADY_EXISTS;
            entries.push(Entry { key, value });
            return entries[entries.getSize() - 1].value;
        }

        Result<bool> pop()
        {
            if (entries.isEmpty()) return Error::DATA_STRUCTURE_EMPTY;
            entries.pop();
            return true;
        }

        Result<V> remove(const K& key)
        {
            for (uint64_t i = 0; i < entries.getSize(); i++)
            {
                if (entries[i].key == key)
                {
                    V value = Utility::kmove(entries[i].value);
                    uint64_t lastIndex = entries.getSize() - 1;
                    if (i != lastIndex)
                    {
                        entries[i] = Utility::kmove(entries[lastIndex]);
                    }
                    entries.pop();
                    return Utility::kmove(value);
                }
            }
            return Error::OBJECT_NOT_FOUND;
        }
        
        uint64_t getSize() const
        {
            return entries.getSize();
        }
    private:
        KVector<Entry> entries;
};
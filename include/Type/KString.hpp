#pragma once
// Stands for Kernel string
#include "Type/Result.hpp"
class KString
{
    public:
        bool operator==(const char* other) const;
        bool operator==(const KString& other) const;
        KString& operator+=(char other);
        KString& operator=(const char* other);
        KString& operator=(const KString& other);
        KString& operator=(KString&& other) noexcept;
        KString operator+(char other) const; // KString + "char"
        KString operator+(const char* other) const; // KString + "const char*"
        KString operator+(const KString& other) const; // KString + KString
        char operator[](uint64_t index) const;
        KString();
        KString(const char* string);
        KString(const KString& other);
        KString(KString&& other) noexcept;
        ~KString();

    public:
        uint64_t getLength() const;
        uint64_t getAllocatedCapacity() const;
        Result<char> at(uint64_t index) const;
        bool isEmpty() const;
        char* toCString() const;
    private:
        bool increaseCapacity(uint64_t requiredCapacity);
    private:
        char* characterBuffer = nullptr;
        uint64_t length = 0;
        uint64_t totalAllocatedCapacity = 1; // In bytes
};
KString operator+(const char* lhs, const KString& rhs); // "const char*" + KString
#pragma once
#include <cstdint>

#include <cstdint>

namespace Libc::String 
{
    // Stands for Kernel string
    class KString
    {
        public:
            bool operator==(const char* other) const;
            Libc::String::KString& operator=(const char* other);
            Libc::String::KString& operator=(const KString& other);
            Libc::String::KString operator+(char other) const; // KString + "char"
            Libc::String::KString operator+(const char* other) const; // KString + "const char*"
            Libc::String::KString operator+(const KString& other) const; // KString + KString
            KString(const char* string);
            KString(const KString& other);
            ~KString();

        public:
            uint64_t getLength() const;
            uint64_t getAllocatedCapacity() const;
            char* toCString() const;
        private:
            bool increaseCapacity(uint64_t requiredCapacity);
        private:
            char* characterBuffer = nullptr;
            // length and capcity are techincally same as they just measure count of bytes for now
            uint64_t length = 1; // Null terminator
            uint64_t totalAllocatedCapacity = 1; // In bytes
    };
    Libc::String::KString operator+(const char* lhs, const KString& rhs); // "const char*" + KString
    int64_t kstrcmp(const char* str1, const char* str2);
    uint64_t kstrlen(const char* str);
}
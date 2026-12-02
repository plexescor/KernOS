#include "Libc/String.hpp"
#include "Libc/Memory.hpp"

// How does our KString work?

bool Libc::String::KString::operator==(const char* other) const
{
    return Libc::String::kstrcmp(toCString(), other) == 0;
}

Libc::String::KString& Libc::String::KString::operator=(const char* other)
{
    if (this->characterBuffer == other) return *this;

    uint64_t newLength = kstrlen(other);
    uint64_t requiredCapacity = newLength + 1;

    if (requiredCapacity > this->totalAllocatedCapacity)
    {
        if (!increaseCapacity(requiredCapacity)) return *this;
    }
    Libc::Memory::kmemcpy64((void*)(this->characterBuffer), (void*)other, requiredCapacity);
    this->length = requiredCapacity;
    return *this;
}

Libc::String::KString::KString(const char* string)
{
    char* buffer = reinterpret_cast<char*>(Libc::Memory::kmalloc(1));
    this->characterBuffer = buffer;
    uint64_t stringLength = kstrlen(string);
    if (stringLength == 0) buffer[0] = '\0';
    // Now allocate the amount of bytes we need
    if (stringLength != 0)
    {
        Libc::Memory::kfree((void*)(this->characterBuffer));
        this->characterBuffer = nullptr;
        uint64_t totalCapacityToAllocate = stringLength + 1;
        char* newBuffer = reinterpret_cast<char*>(Libc::Memory::kmalloc(totalCapacityToAllocate)); // include null terminator
        this->characterBuffer = newBuffer;
        this->totalAllocatedCapacity = totalCapacityToAllocate;
        this->length = stringLength + 1;
        Libc::Memory::kmemcpy64((void*)(this->characterBuffer), (void*)string, stringLength);
    }
}

Libc::String::KString::~KString()
{
    Libc::Memory::kfree((void*)(this->characterBuffer));
    this->characterBuffer = nullptr;
}

// Return the length of the string including the null terminator
uint64_t Libc::String::KString::getLength() const
{
    return this->length;
}

// Will only be valid for as long as the KString object lives
char* Libc::String::KString::toCString() const
{
    return characterBuffer;
}

// TODO, maybe overload "="?

// Null terminator will be accounted by the caller (make sure to pass +1 also)
bool Libc::String::KString::increaseCapacity(uint64_t requiredCapacity)
{
    uint64_t currentCapacity = this->totalAllocatedCapacity;
    while (currentCapacity < requiredCapacity) 
    {
        currentCapacity = (currentCapacity * 3) / 2 + 1; // just to be safe
    }
    char* newBuffer = reinterpret_cast<char*>(Libc::Memory::kmalloc(currentCapacity));
    if (!newBuffer) return false;
    this->totalAllocatedCapacity = currentCapacity;
    Libc::Memory::kmemcpy64((void*)newBuffer, (void*)(this->characterBuffer), this->length);
    Libc::Memory::kfree((void*)(this->characterBuffer));
    this->characterBuffer = newBuffer;
    this->length = requiredCapacity;
    return true;
}

int64_t Libc::String::kstrcmp(const char* str1, const char* str2)
{
    while (*str1 != '\0' && *str1 == *str2)
    {
        str1++;
        str2++;
    }

    return *(const uint8_t*)str1 - *(const uint8_t*)str2;
}

uint64_t Libc::String::kstrlen(const char* str)
{
    uint64_t length = 0;
    while (*str != '\0')
    {
        str++;
        length++;
    }
    return length;
}
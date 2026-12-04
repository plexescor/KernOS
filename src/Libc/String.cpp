#include "Libc/String.hpp"
#include "Kernel/Prelude.hpp"
#include "Libc/Memory.hpp"
#include "Libc/Result.hpp"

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

Libc::String::KString::KString(const char* string): characterBuffer(nullptr), length(0), totalAllocatedCapacity(0)
{
    // TODO, remove dual allocation because it fragments heap
    Result<void*> allocationResult = Libc::Memory::kmalloc(1);
    if (!allocationResult && allocationResult.error() == Error::OUT_OF_MEMORY)
    {
        kpanic("OOM in KString construction!");
    }
    else if (!allocationResult)
    {
        kpanic("Unknown error in KString construction!");
    }
    char* buffer = reinterpret_cast<char*>(allocationResult.value());
    this->characterBuffer = buffer;
    uint64_t stringLength = kstrlen(string);
    if (stringLength == 0)
    {
        buffer[0] = '\0';
        this->length = 1;
        this->totalAllocatedCapacity = 1;
    }
    // Now allocate the amount of bytes we need
    if (stringLength != 0)
    {
        Libc::Memory::kfree((void*)(this->characterBuffer));
        this->characterBuffer = nullptr;
        uint64_t totalCapacityToAllocate = stringLength + 1;
        Result<void*> allocationResult2nd = Libc::Memory::kmalloc(totalCapacityToAllocate);
        if (!allocationResult2nd && allocationResult2nd.error() == Error::OUT_OF_MEMORY)
        {
            kpanic("OOM in KString construction!");
        }
        else if (!allocationResult2nd)
        {
            kpanic("Unknown error in KString construction!");
        }
        char* newBuffer = reinterpret_cast<char*>(allocationResult2nd.value()); // include null terminator
        this->characterBuffer = newBuffer;
        this->totalAllocatedCapacity = totalCapacityToAllocate;
        this->length = stringLength + 1;
        Libc::Memory::kmemcpy64((void*)(this->characterBuffer), (void*)string, stringLength);
        this->characterBuffer[stringLength] = '\0';
    }
}
Libc::String::KString::KString(const KString& other)
{
    Result<void*> result = Libc::Memory::kmalloc(other.getAllocatedCapacity());
    if (!result && result.error() == Error::OUT_OF_MEMORY)
    {
        kpanic("OOM while copying KString!");
    }
    else if (!result)
    {
        kpanic("Unknown error while copying KString");
    }

    char* newBuffer = reinterpret_cast<char*>(result.value());
    this->characterBuffer = newBuffer;
    this->length = other.getLength();
    this->totalAllocatedCapacity = other.getAllocatedCapacity();
    // toCString because it returns the characterBuffer anyway
    Libc::Memory::kmemcpy64((void*)(this->characterBuffer), (void*)other.toCString(), other.getLength());
}

Libc::String::KString& Libc::String::KString::operator=(const KString& other)
{
    if (this == &other) return *this;
    return *this = other.toCString();
}

Libc::String::KString Libc::String::KString::operator+(const char* other) const// KString + "const char*"
{
    uint64_t leftChars = this->getLength() - 1; // null terminator supplies by 'other'
    uint64_t rightChars = other ? kstrlen(other) : 0;
    uint64_t newTotalBytes = leftChars + rightChars + 1;

    // Allocate a buffer needed for new chars
    Result<void*> result = Libc::Memory::kmalloc(newTotalBytes);
    if (!result && result.error() == Error::OUT_OF_MEMORY)
    {
        kpanic("OOM while copying KString!");
    }
    else if (!result)
    {
        kpanic("Unknown error while copying KString");
    }
    char* newBuffer = reinterpret_cast<char*>(result.value());

    // copy left and right chars into the new buffer seperately (spelling is wrong ig)
    Libc::Memory::kmemcpy64((void*)newBuffer, (void*)(this->characterBuffer), leftChars);
    if (rightChars > 0)
    {
        Libc::Memory::kmemcpy64((void*)(newBuffer + leftChars), (void*)(other), rightChars);
    }
    newBuffer[leftChars + rightChars] = '\0';
    // Now construct and return a KString object
    KString string = "";
    Libc::Memory::kfree(string.characterBuffer);
    string.characterBuffer = newBuffer;
    string.length = newTotalBytes;
    string.totalAllocatedCapacity = newTotalBytes;
    return string;
}

Libc::String::KString Libc::String::KString::operator+(const KString& other) const // KString + KString
{
    return *this + other.toCString();
}

Libc::String::KString Libc::String::operator+(const char* lhs, const KString& rhs) // "const char*" + KString
{
    return KString(lhs) + rhs;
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
    return this->characterBuffer;
}

uint64_t Libc::String::KString::getAllocatedCapacity() const
{
    return this->totalAllocatedCapacity;
}


// Null terminator will be accounted by the caller (make sure to pass +1 also)
bool Libc::String::KString::increaseCapacity(uint64_t requiredCapacity)
{
    uint64_t currentCapacity = this->totalAllocatedCapacity;
    while (currentCapacity < requiredCapacity) 
    {
        currentCapacity = (currentCapacity * 3) / 2 + 1; // just to be safe
    }
    Result<void*> allocationResult = Libc::Memory::kmalloc(currentCapacity);
    if (!allocationResult && allocationResult.error() == Error::OUT_OF_MEMORY)
    {
        kpanic("OOM in KString construction!");
    }
    else if (!allocationResult)
    {
        kpanic("Unknown error in KString construction!");
    }
    char* newBuffer = reinterpret_cast<char*>(allocationResult.value());
    if (!newBuffer) return false;
    this->totalAllocatedCapacity = currentCapacity;
    Libc::Memory::kmemcpy64((void*)newBuffer, (void*)(this->characterBuffer), this->length);
    Libc::Memory::kfree((void*)(this->characterBuffer));
    this->characterBuffer = newBuffer;
    this->length = requiredCapacity;
    return true;
}

Libc::String::KString Libc::String::KString::operator+(char other) const // KString + "char"
{
    char text[] = {other, '\0'};
    const char* p = text;
    return *this + p;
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
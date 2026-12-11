#include "Type/KString.hpp"
#include "Type/Result.hpp"

#include "Libc/Memory.hpp"
#include "Libc/String.hpp"

// IMPORTANT/DANGER/BEWARE
// DONT KMOVE A KString INTO ANY OTHER DATA STRUCTURE AS IT FUCKS SHIT UP


bool KString::operator==(const char* other) const
{
    return Libc::String::kstrcmp(toCString(), other) == 0;
}

bool KString::operator==(const KString& other) const
{
    return *this == other.toCString();
}

KString& KString::operator=(const char* other)
{
    if (this->characterBuffer == other) return *this;

    uint64_t newLength = Libc::String::kstrlen(other);
    uint64_t requiredCapacity = newLength + 1;

    if (requiredCapacity > this->totalAllocatedCapacity)
    {
        if (!increaseCapacity(requiredCapacity)) return *this;
    }
    Libc::Memory::kmemcpy64((void*)(this->characterBuffer), (void*)other, requiredCapacity);
    this->length = newLength;
    return *this;
}

KString& KString::operator=(KString&& other) noexcept
{
    if (this == &other) return *this;
    Libc::Memory::kfree((void*)(this->characterBuffer));

    this->characterBuffer = other.characterBuffer;
    this->length = other.length;
    this->totalAllocatedCapacity = other.totalAllocatedCapacity;

    other.characterBuffer = nullptr;
    other.length = 0;
    other.totalAllocatedCapacity = 0;
    return *this;
}

KString::KString(): characterBuffer(nullptr), length(0), totalAllocatedCapacity(0)
{}

KString::KString(const char* string): characterBuffer(nullptr), length(0), totalAllocatedCapacity(0)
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
    uint64_t stringLength = Libc::String::kstrlen(string);
    if (stringLength == 0)
    {
        buffer[0] = '\0';
        this->length = 0;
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
        this->length = stringLength;
        Libc::Memory::kmemcpy64((void*)(this->characterBuffer), (void*)string, stringLength);
        this->characterBuffer[stringLength] = '\0';
    }
}
KString::KString(const KString& other)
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
    Libc::Memory::kmemcpy64((void*)(this->characterBuffer), (void*)other.toCString(), other.getLength() + 1);
}

KString& KString::operator=(const KString& other)
{
    if (this == &other) return *this;
    return *this = other.toCString();
}

KString::KString(KString&& other) noexcept
{
    this->characterBuffer = other.characterBuffer;
    this->length = other.length;
    this->totalAllocatedCapacity = other.totalAllocatedCapacity;

    other.characterBuffer = nullptr;
    other.length = 0;
    other.totalAllocatedCapacity = 0;
}

KString KString::operator+(const char* other) const// KString + "const char*"
{
    uint64_t leftChars = this->getLength();
    uint64_t rightChars = other ? Libc::String::kstrlen(other) : 0;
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
    KString string;
    string.characterBuffer = newBuffer;
    string.length = leftChars + rightChars;
    string.totalAllocatedCapacity = newTotalBytes;
    return string;
}

KString KString::operator+(const KString& other) const // KString + KString
{
    return *this + other.toCString();
}

KString operator+(const char* lhs, const KString& rhs) // "const char*" + KString
{
    return KString(lhs) + rhs;
}

char KString::operator[](uint64_t index) const
{
    if (index >= this->length)
    {
        kpanic("Index out of bounds in KString[]");
    }
    return this->characterBuffer[index];
}

// ONLY USE THIS OPERATOR WITH CHAR's, a const char* isnt allowed
KString& KString::operator+=(char other)
{
    uint64_t requiredCapacity = this->length + 2; // one char and one null
    if (requiredCapacity > this->totalAllocatedCapacity)
    {
        if (!increaseCapacity(requiredCapacity)) return *this;
    }
    this->characterBuffer[this->length] = other;
    this->length++;
    this->characterBuffer[this->length] = '\0';
    return *this;
}

Result<char> KString::at(uint64_t index) const
{
    if (index >= this->length)
    {
        return Error::OUT_OF_RANGE;
    }
    return this->characterBuffer[index];
}

KString::~KString()
{
    Libc::Memory::kfree((void*)(this->characterBuffer));
    this->characterBuffer = nullptr;
}

// Return the length of the string excluding the null terminator
uint64_t KString::getLength() const
{
    return this->length;
}

// Will only be valid for as long as the KString object lives
char* KString::toCString() const
{
    return this->characterBuffer;
}

uint64_t KString::getAllocatedCapacity() const
{
    return this->totalAllocatedCapacity;
}

bool KString::isEmpty() const
{
    return this->length == 0;
}

// Null terminator will be accounted by the caller (make sure to pass +1 also)
bool KString::increaseCapacity(uint64_t requiredCapacity)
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
    Libc::Memory::kmemcpy64((void*)newBuffer, (void*)(this->characterBuffer), this->length + 1);
    Libc::Memory::kfree((void*)(this->characterBuffer));
    this->characterBuffer = newBuffer;
    return true;
}

KString KString::operator+(char other) const // KString + "char"
{
    char text[] = {other, '\0'};
    const char* p = text;
    return *this + p;
}

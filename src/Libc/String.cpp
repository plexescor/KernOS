#include "Libc/String.hpp"
#include "Kernel/Prelude.hpp"
#include "Libc/Memory.hpp"
#include "Type/Result.hpp"
#include "Kernel/Prelude.hpp"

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
#pragma once
#include "Kernel/Prelude.hpp"
#include <cstdint>
// Global scope is fine for these objects etc

//vision: Result<T, error> , result.isOk() and result.value and result.error and if (!result)
[[noreturn]] void kpanic(const char* msg);
// TODO, do move or some other way when someone does Result.value()
enum class Error : uint64_t
{
    NONE = 0,
    NULL_POINTER = 1,
    FILE_NOT_FOUND = 2,
    OUT_OF_MEMORY = 3,
    OUT_OF_RANGE = 4,
    OBJECT_NOT_FOUND = 5,
    OBJECT_ALREADY_EXISTS = 6,
    DATA_STRUCTURE_EMPTY = 7,
    DATA_STRUCTURE_FULL = 8,
    DISK_WRITE_ERROR = 9,
    DISK_READ_ERROR = 10,
    DISK_UNKNOWN_ERROR = 11,
    NO_MATCH = 12, // when two things dont match
    FOLDER_EXPECTED = 13,
    DISK_FREE_REGION_FULL = 14,
    DATA_STRUCTURE_MAX_LENGTH_EXCEEDED = 15,
    UNKNOWN_ERROR = 67
};

template <typename T>
struct [[nodiscard]] Result
{
    // The names for these are like these because i wanted my functions to be value() and error()
    private: 
        Error error_Internal;
        T value_Internal;
        bool isValueValid = false;

    public:
        Result(T val) : error_Internal(Error::NONE), value_Internal(val), isValueValid(true) {}; // happy case (success)
        Result(Error err): error_Internal(err), value_Internal{}, isValueValid(false) {}; // if theres an error

        bool isOk() const { return error_Internal == Error::NONE; }
        T& value()
        {
            if (!isValueValid) kpanic("value() called on a Result<Error>"); 
            return value_Internal; 
        }
        const T& value() const 
        {
            if (!isValueValid) kpanic("value() called on a Result<Error>"); 
            return value_Internal; 
        }
        Error error() const { return error_Internal; }
        explicit operator bool() const { return isOk(); } // use explicit so it doesnt auto convert to bool out of context
};

template <>
struct [[nodiscard]] Result<void>
{
    private:
        Error error_Internal;
        bool isValueValid = false;

    public:
        Result(void) : error_Internal(Error::NONE), isValueValid(true) {};
        Result(Error err): error_Internal(err), isValueValid(false) {};

        bool isOk() const { return isValueValid; }
        Error error() const { return error_Internal; }
        explicit operator bool() const { return isOk(); }
};

template <typename T>
struct [[nodiscard]] Result<T&>
{
    private:
        Error error_Internal;
        T* value_Internal;
        bool isValueValid = false;

    public:
        Result(T& val) : error_Internal(Error::NONE), value_Internal(&val), isValueValid(true) {};
        Result(Error err): error_Internal(err), value_Internal(nullptr), isValueValid(false) {};

        bool isOk() const { return error_Internal == Error::NONE; }
        T& value() const 
        {
            if (!isValueValid) kpanic("value() called on a Result<Error>"); 
            return *value_Internal; 
        }
        Error error() const { return error_Internal; }
        explicit operator bool() const { return isOk(); }
};

// TODO we need special case for void

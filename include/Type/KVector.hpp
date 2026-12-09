#pragma once
#include <cstddef>
#include <cstdint>
#include "Kernel/Prelude.hpp"
#include "Libc/Memory.hpp"
#include "Type/Result.hpp"
#include "Utility/Utility.hpp"

template<typename T>
class KVector
{
    public:
        KVector()
        {
            buffer = nullptr;
            size = 0;
            capacity = 0;
        }
        KVector(KVector<T>&& other) noexcept
        {   
            this->buffer = other.buffer;
            this->size = other.size;
            this->capacity = other.capacity;

            other.buffer = nullptr;
            other.size = 0;
            other.capacity = 0;
        }
        KVector(const KVector<T>& other)
        {
            if (other.getCapacity() == 0) return;

            Result<void*> result = Libc::Memory::kmalloc(other.getCapacity() * sizeof(T));
            if (!result && result.error() == Error::OUT_OF_MEMORY)
            {
                kpanic("OOM while copying KVector!");
            }
            else if (!result)
            {
                kpanic("Unknown error while copying KVector");
            }

            T* newBuffer = reinterpret_cast<T*>(result.value());
            this->buffer = newBuffer;
            this->size = other.getSize();
            this->capacity = other.getCapacity();
            for (uint64_t i = 0; i < size; ++i)
            {
                // we dont want new to allocate new mem, use the existing one
                new (&buffer[i]) T(other.buffer[i]);
            }
        }
        KVector<T>& operator=(const KVector<T>& other)
        {
            if (this == &other) return *this;

            // "delete" our current object
            if (buffer)
            {
                for (uint64_t i = 0; i < this->size; i++)
                {
                    // Call the destructor of every object in the vector
                    this->buffer[i].~T();
                }
                Libc::Memory::kfree((void*)buffer);
            }
            this->buffer = nullptr;
            this->capacity = 0;
            this->size = 0;

            if (!(other.getBuffer())) return *this;

            Result<void*> result = Libc::Memory::kmalloc(other.getSize() * sizeof(T));
            if (!result && result.error() == Error::OUT_OF_MEMORY)
            {
                kpanic("OOM while copying KVector!");
            }
            else if (!result)
            {
                kpanic("Unknown error while copying KVector");
            }
            T* newBuffer = reinterpret_cast<T*>(result.value());
            this->buffer = newBuffer;
            this->size = other.getSize();
            this->capacity = other.getCapacity();
            // construct each object
            for (uint64_t i = 0; i < size; ++i)
            {
                // we dont want new to allocate new mem, use the existing one
                new (&buffer[i]) T(other.buffer[i]);
            }
            return *this;
        }
        ~KVector()
        {
            if (buffer)
            {
                for (uint64_t i = 0; i < this->size; i++)
                    this->buffer[i].~T();
                Libc::Memory::kfree((void*)buffer);
            }
        }

        void push(const T& value)
        {
            // if size is 1, then we place object at 1, and icnrease size to 2
            uint64_t finalSize = this->size + 1;
            if (finalSize > this->capacity && !grow(finalSize))
            {
                kpanic("Failed to grow the KVector capacity due to unknown error!");
            }

            new (&this->buffer[this->size]) T(value);
            this->size++;
        }
        void push(T&& value)
        {
            // if size is 1, then we place object at 1, and icnrease size to 2
            uint64_t finalSize = this->size + 1;
            if (finalSize > this->capacity && !grow(finalSize))
            {
                kpanic("Failed to grow the KVector capacity due to unknown error!");
            }

            new (&this->buffer[this->size]) T(Utility::kmove(value));
            this->size++;
        }
        void pop()
        {
            if (this->size == 0) kpanic("Pop called on an empty vector!");
            this->buffer[this->size - 1].~T();
            this->size--;
        }
        void reverse()
        {
            if (this->size <= 1) return;

            uint64_t left = 0;
            uint64_t right = this->size - 1;

            while (left < right)
            {
                T temp = this->buffer[right];
                this->buffer[right] = this->buffer[left];
                this->buffer[left] = temp;

                left++;
                right--;
            }
        }
        T& operator[](uint64_t index)
        {
            if (index >= this->size)
            {
                kpanic("Index out of bounds in KVector[]");
            }
            return this->buffer[index];
        }
        const T& operator[](uint64_t index) const
        {
            if (index >= this->size)
            {
                kpanic("Index out of bounds in KVector[]");
            }
            return this->buffer[index];
        }

        Result<T&> at(uint64_t index)
        {
            if (index >= this->size)
            {
                return Error::OUT_OF_RANGE;
            }
            return this->buffer[index];
        }

        Result<const T&> at(uint64_t index) const
        {
            if (index >= this->size)
            {
                return Error::OUT_OF_RANGE;
            }
            return this->buffer[index];
        }

        Result<T&> last()
        {
            if (this->size == 0) return Error::DATA_STRUCTURE_EMPTY;
            return this->buffer[this->size - 1];
        }

        Result<const T&> last() const
        {
            if (this->size == 0) return Error::DATA_STRUCTURE_EMPTY;
            return this->buffer[this->size - 1];
        }

        T* getBuffer() const
        {
            return this->buffer;
        }
        uint64_t getSize() const
        {
            return this->size;
        }
        uint64_t getCapacity() const
        {
            return this->capacity;
        }
        bool isEmpty() const
        {
            return this->size == 0;
        }

    private:
        bool grow(uint64_t requiredCapacity)
        {
            uint64_t currentCapacity = this->capacity;
            while (currentCapacity < requiredCapacity) 
            {
                currentCapacity = (currentCapacity * 3) / 2 + 1; // just to be safe
            }

            Result<void*> allocationResult = Libc::Memory::kmalloc(currentCapacity * sizeof(T));
            if (!allocationResult && allocationResult.error() == Error::OUT_OF_MEMORY)
            {
                kpanic("OOM in KVector construction!");
                return false; //stfu compiler
            }
            else if (!allocationResult)
            {
                kpanic("Unknown error in KVector construction!");
                return false;
            }
            T* newBuffer = reinterpret_cast<T*>(allocationResult.value());
            this->capacity = currentCapacity;
            for (uint64_t i = 0; i < this->size; i++)
                new (&newBuffer[i]) T(this->buffer[i]);
            for (uint64_t i = 0; i < this->size; i++)
                this->buffer[i].~T();
            Libc::Memory::kfree((void*)(this->buffer));
            this->buffer = newBuffer;
            return true;
        }

    private:
        T* buffer = nullptr;
        uint64_t size = 0;
        uint64_t capacity = 0;
};

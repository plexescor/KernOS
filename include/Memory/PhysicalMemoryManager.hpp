#pragma once
#include <cstdint>
#include "limine.h"
#include "Type/Result.hpp"
class PhysicalMemoryManager
{
    public:
        PhysicalMemoryManager();
        ~PhysicalMemoryManager() = default;
        Result<uint64_t> allocFrame();
        Result<uint64_t> allocFrames(uint64_t count);
        void freeFrame(uint64_t address);
        void freeFrames(uint64_t address, uint64_t count);
        struct limine_hhdm_response* getHDDM();
        struct limine_memmap_response* getMemoryMap_Limine();
    private:
        void findMaxAndUsableMemory();
        bool initialiseBitmap();

    public:
        uint64_t highestAddress;
        uint64_t totalUsable;

        uint8_t* bitmap;
        uint64_t totalPages;
        uint64_t bitmapBytes;
        uint64_t usedPages;
        uint64_t freePages;
        uint64_t kernelUsedPages;
};

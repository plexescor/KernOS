#include "Drivers/Filesystem/KoreFS.hpp"
#include "Filesystem/VirtualFilesystem.hpp"
#include "Libc/Result.hpp"
#include "Memory/VirtualMemoryManager.hpp"
#include "TTY/TTY.hpp"
#include "Memory/PhysicalMemoryManager.hpp"
#include "Libc/Memory.hpp"
#include "Libc/String.hpp"

#include "Drivers/IO/NVMe.hpp" // May need to make an abstraction
#include <cstdint>
#include <optional>

// TODO maybe keep sectorSize in mind to write data, its 512 on qemu so i guess we will do it later

// BEWARE all space usage, free space have the unit 'bytes';

// FUTURE may need to update the starting LBA of our header to be compliant with the one 
// told by the GPT header

using namespace Libc::String;

extern PhysicalMemoryManager* pmm_G;
extern VirtualMemoryManager* vmm_G;
extern KString uint64ToHex(uint64_t value);
extern KString uint64ToString(uint64_t value);

VirtualFileSystem::VirtualFileSystemDriver KoreFSDriver = 
{
    .name = "KoreFS",
    .initialise = Drivers::Filesystem::KoreFS::initialise,
    .readFile = Drivers::Filesystem::KoreFS::readFile,
    .writeFile = Drivers::Filesystem::KoreFS::writeFile,
    .deleteFile = Drivers::Filesystem::KoreFS::deleteFile,
    .fileExists = Drivers::Filesystem::KoreFS::fileExists,
    .createDirectory = Drivers::Filesystem::KoreFS::createDirectory,
    .deleteDirectory = Drivers::Filesystem::KoreFS::deleteDirectory,
    .directoryExists = Drivers::Filesystem::KoreFS::directoryExists
};

VirtualFileSystem::VirtualFileSystemDriver* Drivers::Filesystem::KoreFS::getVFSDriver()
{
    return &KoreFSDriver;
}

bool Drivers::Filesystem::KoreFS::driveHeaderExists()
{
    std::optional<DriveHeader> header = readDriveheader();
    if (!header.has_value())
    {
        ::TTY::putString("[KOREFS] Failed to read DriveHeader.\n", ::TTY::Color::RED);
        return false;
    }

    // Verify magic matches "KOREFS  " before confirming the header exists
    const char expectedMagic[8] = {'K', 'O', 'R', 'E', 'F', 'S', ' ', ' '};
    for (size_t i = 0; i < 8; i++)
    {
        if (header->magic[i] != expectedMagic[i]) return false;
    }
    return true;
}

void Drivers::Filesystem::KoreFS::printDriveHeader()
{
    std::optional<DriveHeader> header = readDriveheader();
    if (!header.has_value())
    {
        ::TTY::putString("[KOREFS] Failed to read DriveHeader.\n", ::TTY::Color::RED);
        return;
    }

    // Safely null-terminate the 8-byte magic array before printing
    char magicStr[9];
    Libc::Memory::kmemcpy(magicStr, header->magic, 8);
    magicStr[8] = '\0';

    ::TTY::putString("[KOREFS] Magic:      \"", ::TTY::Color::WHITE);
    ::TTY::putString(magicStr, ::TTY::Color::GREEN);
    ::TTY::putString("\"\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] SectorSize: ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->sectorSize), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] DriveSize:  ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->driveSize), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] UsedSpace:  ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->usedSpace), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] FreeSpace:  ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->freeSpace), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] RootFolderHeaderSector: ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->rootFolderHeaderSector), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] FreeRegionCount:        ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->freeRegionCount), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] MaxEntries:             ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->maxEntries), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] ReservedRegionsBytes:   ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->reservedRegionsBytes), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] ReservedRegionSpan:     ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header->reservedRegionSpan), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

}


bool Drivers::Filesystem::KoreFS::initialise()
{
    if (!driveHeaderExists())
    {
        if (!writeDriveHeader()) return false;
        return true;
    }
    TTY::putString("[INFO] ", TTY::Color::CYAN);
    TTY::putString("Drive header exists. Continuing...\n", TTY::Color::WHITE);
    return true;
}

bool Drivers::Filesystem::KoreFS::writeDriveHeader()
{
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Drive header doesnt exist, writing it...\n", TTY::Color::WHITE);

    uint64_t totalSectors = Driver::IO::NVMe::API::getTotalSectors();
    uint64_t sectorSize = Driver::IO::NVMe::API::getSectorSize();

    // Reserve some sectors for our freeRegion tracking
    // Worst case is totalSectors / 2 + 1 entries to be stored (extreme fragmentation that is)
    // Each entry is 16 bytes, so for example, on a 512GiB 4096 sectorSize byte, 
    // The maximum entries needed for that would be (134217728/2) + 1 entries
    // So max entries would be: 67108865
    // So size needed in MB: ((67108865 * 16)/1024*1024) + 32MiB fixed reservation for some shit which idk, where 16 == sizeof(FreeRegion)
    
    uint64_t maxEntries = (totalSectors / 2) + 1; // In the worst case free: [USED][FREE][USED][FREE][USED] and so on.
    uint64_t reservedRegionsBytes = (maxEntries * sizeof(FreeRegion)) + (32ULL * 1024 * 1024);
    uint64_t reservedRegionSpan = (reservedRegionsBytes + sectorSize - 1) / sectorSize;
    uint64_t rootFolderHeaderStart = 2049 + reservedRegionSpan;

    uint64_t freeRegionStart = rootFolderHeaderStart + 1;
    uint64_t freeRegionSectorCount = totalSectors - freeRegionStart;

    FreeRegion freeRegion = 
    { 
        .startSector = freeRegionStart, 
        .sectorSpan = freeRegionSectorCount 
    };

    DriveHeader header = 
    {
        // FUTURE may need to bump shit to accomodate for an EFI partition as boootloaders are heavy....
        // FUTURE may need to keep in account usableSectors as some maybe reserved for the gpt header i guess..
        .magic = {'K', 'O', 'R', 'E', 'F', 'S', ' ', ' '},
        .sectorSize = sectorSize,
        .driveSize = totalSectors * sectorSize,
        .usedSpace = freeRegionStart * sectorSize,
        .freeSpace = freeRegionSectorCount * sectorSize, 
        .rootFolderHeaderSector = rootFolderHeaderStart,
        .freeRegionCount = 1,
        .maxEntries = maxEntries,
        .reservedRegionsBytes = reservedRegionsBytes,
        .reservedRegionSpan = reservedRegionSpan
        // Free region starts just after this struct
    };

    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer && buffer.error() == Error::OUT_OF_MEMORY)
    {
        ::TTY::putString("[FAIL] ", ::TTY::Color::RED);
        ::TTY::putString("Could not allocate a free frame due to OOM!\n", TTY::Color::WHITE);
        return false;
    }
    else if (!buffer)
    {
        ::TTY::putString("[FAIL] ", ::TTY::Color::RED);
        ::TTY::putString("Could not allocate a free frame due to unknown error!\n", TTY::Color::WHITE);
        return false;
    }

    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);
    Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);

    Libc::Memory::kmemcpy((void*)bufferVirtual, (void*)&header, sizeof(header));

    Driver::IO::NVMe::API::writeSectors(2048, 1, buffer.value());
    
    Drivers::Filesystem::KoreFS::writeFreeRegion(&freeRegion, 2048);
    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return true;
}

bool Drivers::Filesystem::KoreFS::writeFreeRegion(FreeRegion *freeRegion, uint64_t driveHeaderStart)
{
    uint64_t offset = driveHeaderStart + 1;
    uint64_t sectorSize = Driver::IO::NVMe::API::getSectorSize();
    uint64_t entriesPerSector = sectorSize / sizeof(FreeRegion);

    std::optional<DriveHeader> driveHeader = readDriveheader();
    if (!driveHeader.has_value())
    {
        ::TTY::putString("[FAIL] ", TTY::Color::RED);
        ::TTY::putString("DriveHeader does not exist on drive!\n", TTY::Color::WHITE);
        return false;
    }


    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer && buffer.error() == Error::OUT_OF_MEMORY)
    {
        ::TTY::putString("[FAIL] ", ::TTY::Color::RED);
        ::TTY::putString("Could not allocate a free frame due to OOM!\n", TTY::Color::WHITE);
        return false;
    }
    else if (!buffer)
    {
        ::TTY::putString("[FAIL] ", ::TTY::Color::RED);
        ::TTY::putString("Could not allocate a free frame due to unknown error!\n", TTY::Color::WHITE);
        return false;
    }
    
    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);

    for (uint64_t currentSector = 0; currentSector < driveHeader.value().reservedRegionSpan; currentSector++)
    {
        Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);
        if (!Driver::IO::NVMe::API::readSectors(offset + currentSector, 1, buffer.value()))
        {
            ::TTY::putString("[FAIL] ", TTY::Color::RED);
            ::TTY::putString("Unknown error while reading sectors from disk!\n", TTY::Color::WHITE);
            pmm_G->freeFrame(buffer.value());
            vmm_G->unMapPage(bufferVirtual);
            return false;
        }

        FreeRegion* regions = reinterpret_cast<FreeRegion*>(bufferVirtual);
        for (uint64_t i = 0; i < entriesPerSector; i++)
        {
            // When we allocate something and erase from freeRegion, we need to clear both to 0
            if (regions[i].startSector == 0 && regions[i].sectorSpan == 0) // We found empty slot
            {
                regions[i] = *freeRegion;

                if (!Driver::IO::NVMe::API::writeSectors(offset + currentSector, 1, buffer.value()))
                {
                    ::TTY::putString("[FAIL] ", TTY::Color::RED);
                    ::TTY::putString("Unknown error while writing sectors to disk!\n", TTY::Color::WHITE);
                    pmm_G->freeFrame(buffer.value());
                    vmm_G->unMapPage(bufferVirtual);
                    return false;
                }
                pmm_G->freeFrame(buffer.value());
                vmm_G->unMapPage(bufferVirtual);
                return true;
            }
        }
    }

    ::TTY::putString("[FAIL] FreeRegion table full!\n", TTY::Color::RED);
    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return false;
}

// TODO change to Result<T>
std::optional<Drivers::Filesystem::KoreFS::DriveHeader> Drivers::Filesystem::KoreFS::readDriveheader()
{
    
    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer && buffer.error() == Error::OUT_OF_MEMORY)
    {
        ::TTY::putString("[FAIL] ", ::TTY::Color::RED);
        ::TTY::putString("Could not allocate a free frame due to OOM!\n", TTY::Color::WHITE);
        return std::nullopt;
    }
    else if (!buffer)
    {
        ::TTY::putString("[FAIL] ", ::TTY::Color::RED);
        ::TTY::putString("Could not allocate a free frame due to unknown error!\n", TTY::Color::WHITE);
        return std::nullopt;
    }

    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);
    Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);

    // Now read the sectors from the drive
    if (!Driver::IO::NVMe::API::readSectors(2048, 1, buffer.value()))
    {
        ::TTY::putString("[FAIL] ", TTY::Color::RED);
        ::TTY::putString("Unknown error while reading sectors from disk!\n", TTY::Color::WHITE);
        pmm_G->freeFrame(buffer.value());
        vmm_G->unMapPage(bufferVirtual);
        return std::nullopt;
    }

    Drivers::Filesystem::KoreFS::DriveHeader header = {};

    Libc::Memory::kmemcpy((void*)&header, (void*)bufferVirtual, sizeof(header));

    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return header;
}
// INFO, currently, all operations are not cached, they read from the disk each time

bool Drivers::Filesystem::KoreFS::readFile(KString path, void* out, uint64_t size)
{
    return false;
}

bool Drivers::Filesystem::KoreFS::writeFile(KString path, const void* in, uint64_t size)
{
    return false;
}

bool Drivers::Filesystem::KoreFS::deleteFile(KString path)
{
    return false;
}

bool Drivers::Filesystem::KoreFS::fileExists(KString path)
{
    return false;
}

bool Drivers::Filesystem::KoreFS::createDirectory(KString path)
{
    return false;
}

bool Drivers::Filesystem::KoreFS::deleteDirectory(KString path)
{
    return false;
}

bool Drivers::Filesystem::KoreFS::directoryExists(KString path)
{
    return false;
}
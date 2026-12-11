#include "Drivers/Filesystem/KoreFS.hpp"
#include "Filesystem/VirtualFilesystem.hpp"
#include "Kernel/Prelude.hpp"
#include "Type/KMap.hpp"
#include "Type/KVector.hpp"
#include "Type/Result.hpp"
#include "Memory/VirtualMemoryManager.hpp"
#include "TTY/TTY.hpp"
#include "Memory/PhysicalMemoryManager.hpp"
#include "Libc/Memory.hpp"
#include "Type/KString.hpp"
#include "Utility/Utility.hpp"

#include "Drivers/IO/NVMe.hpp" // May need to make an abstraction
#include <cstdint>

// TODO maybe keep sectorSize in mind to write data, its 512 on qemu so i guess we will do it later

// BEWARE all space usage, free space have the unit 'bytes';

// FUTURE may need to update the starting LBA of our header to be compliant with the one 
// told by the GPT header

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

Result<void> Drivers::Filesystem::KoreFS::driveHeaderExists()
{
    Result<DriveHeader> header = readDriveheader();
    if (!header)
    {
        return header.error();
    }

    // Verify magic matches "KOREFS  " before confirming the header exists
    const char expectedMagic[8] = {'K', 'O', 'R', 'E', 'F', 'S', ' ', ' '};
    for (size_t i = 0; i < 8; i++)
    {
        if (header.value().magic[i] != expectedMagic[i]) return Error::NO_MATCH;
    }
    return {};
}

Result<void> Drivers::Filesystem::KoreFS::initialise()
{
    if (!driveHeaderExists())
    {
        Result<void> result = writeDriveHeader();
        if (!result) return result.error();
        return {};
    }
    TTY::putString("[INFO] ", TTY::Color::CYAN);
    TTY::putString("Drive header exists. Continuing...\n", TTY::Color::WHITE);
    return {};
}

Result<void> Drivers::Filesystem::KoreFS::writeDriveHeader()
{
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Drive header doesnt exist, writing it...\n", TTY::Color::WHITE);

    uint64_t totalSectors = Drivers::IO::NVMe::API::getTotalSectors();
    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();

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

    uint64_t rootDataSectors = (4096 + sectorSize - 1) / sectorSize;
    uint64_t freeRegionStart = rootFolderHeaderStart + 1 + rootDataSectors;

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
    if (!buffer)
    {
        return buffer.error();
    }

    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);
    Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);

    Libc::Memory::kmemcpy((void*)bufferVirtual, (void*)&header, sizeof(header));

    Result<void> writeResult = Drivers::IO::NVMe::API::writeSectors(2048, 1, buffer.value());
    if (!writeResult) return writeResult.error();
    
    Result<void> result = Drivers::Filesystem::KoreFS::writeFreeRegion(&freeRegion, 2048);
    if (!result) return result.error();

    Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);

    // Now write FileMetadataHeader of root folder "/"
    FileMetadataHeader metadataHeader = 
    {
        .magic = { 'K', 'O', 'R', 'E', 'F', 'I', 'L', 'E'},
        .name = { '/' },
        .sizeBytes = 0, // for folders
        .sectorSpan = 0, // for folders,
        .type = 1,
        .flags = 0,
        .dataOffset = 177,
        .chunkCount = 0,
        .chunkSectorStart = {},
        .chunkSectorSpan = {}
    };

    Result<uint64_t> result2 = serializeFileMetadataHeader(metadataHeader, rootFolderHeaderStart);
    if (!result)
    {
        return result2.error();
    }
    
    FolderDataHeader rootFolderData = {};
    rootFolderData.childCount = 0;

    Result<uint64_t> rootDataResult = serializeFolderDataHeader(rootFolderData, rootFolderHeaderStart + 1);
    if (!rootDataResult)
    {
        return rootDataResult.error();
    }

    TTY::putString("[ OK ] ", TTY::Color::GREEN);
    TTY::putString("FileMetadataHeader of root foler \"/\" written successfully to disk!\n", TTY::Color::WHITE);
    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return {};
}

Result<void> Drivers::Filesystem::KoreFS::writeFreeRegion(FreeRegion *freeRegion, uint64_t driveHeaderStart)
{
    uint64_t offset = driveHeaderStart + 1;
    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t entriesPerSector = sectorSize / sizeof(FreeRegion);

    Result<DriveHeader> driveHeader = readDriveheader();
    if (!driveHeader)
    {
        return driveHeader.error();
    }

    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer)
    {
        return buffer.error();
    }

    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);

    for (uint64_t currentSector = 0; currentSector < driveHeader.value().reservedRegionSpan; currentSector++)
    {
        Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);
        Result<void> result = Drivers::IO::NVMe::API::readSectors(offset + currentSector, 1, buffer.value());
        if (!result)
        {
            pmm_G->freeFrame(buffer.value());
            vmm_G->unMapPage(bufferVirtual);
            return result.error();
        }

        FreeRegion* regions = reinterpret_cast<FreeRegion*>(bufferVirtual);
        for (uint64_t i = 0; i < entriesPerSector; i++)
        {
            // When we allocate something and erase from freeRegion, we need to clear both to 0
            if (regions[i].startSector == 0 && regions[i].sectorSpan == 0) // We found empty slot
            {
                regions[i] = *freeRegion;

                Result<void> result2 = Drivers::IO::NVMe::API::writeSectors(offset + currentSector, 1, buffer.value());
                if (!result2)
                {
                    pmm_G->freeFrame(buffer.value());
                    vmm_G->unMapPage(bufferVirtual);
                    return result2.error();
                }
                pmm_G->freeFrame(buffer.value());
                vmm_G->unMapPage(bufferVirtual);
                return {};
            }
        }
    }

    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return Error::DATA_STRUCTURE_FULL;
}

Result<Drivers::Filesystem::KoreFS::DriveHeader> Drivers::Filesystem::KoreFS::readDriveheader()
{
    
    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer)
    {
        return buffer.error();
    }

    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);
    Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);

    // Now read the sectors from the drive
    Result<void> result = Drivers::IO::NVMe::API::readSectors(2048, 1, buffer.value());
    if (!result)
    {
        pmm_G->freeFrame(buffer.value());
        vmm_G->unMapPage(bufferVirtual);
        return result.error();
    }

    Drivers::Filesystem::KoreFS::DriveHeader header = {};

    Libc::Memory::kmemcpy((void*)&header, (void*)bufferVirtual, sizeof(header));

    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return header;
}

Result<Drivers::Filesystem::KoreFS::FileMetadataHeader> Drivers::Filesystem::KoreFS::readRootFileMetadataHeader()
{
    Result<DriveHeader> header = readDriveheader();
    if (!header) return header.error();

    uint64_t rootFolderLBA = header.value().rootFolderHeaderSector;

    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer)
    {
        return buffer.error();
    }

    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);
    Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);

    // Now read the sectors from the drive
    Result<void> result = Drivers::IO::NVMe::API::readSectors(rootFolderLBA, 1, buffer.value());
    if (!result)
    {
        pmm_G->freeFrame(buffer.value());
        vmm_G->unMapPage(bufferVirtual);
        return result.error();
    }

    Drivers::Filesystem::KoreFS::FileMetadataHeader rootHeader = {};

    Libc::Memory::kmemcpy((void*)&rootHeader, (void*)bufferVirtual, sizeof(rootHeader));

    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return Utility::kmove(rootHeader);
}

// INFO, currently, all operations are not cached, they read from the disk each time


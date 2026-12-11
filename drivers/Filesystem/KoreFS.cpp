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

void Drivers::Filesystem::KoreFS::printDriveHeader()
{
    Result<DriveHeader> header = readDriveheader();
    if (!header)
    {
        ::TTY::putString("[KOREFS] Failed to read DriveHeader.\n", ::TTY::Color::RED);
        return;
    }

    // Safely null-terminate the 8-byte magic array before printing
    char magicStr[9];
    Libc::Memory::kmemcpy(magicStr, header.value().magic, 8);
    magicStr[8] = '\0';

    ::TTY::putString("[KOREFS] Magic:      \"", ::TTY::Color::WHITE);
    ::TTY::putString(magicStr, ::TTY::Color::GREEN);
    ::TTY::putString("\"\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] SectorSize: ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().sectorSize), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] DriveSize:  ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().driveSize), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] UsedSpace:  ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().usedSpace), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] FreeSpace:  ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().freeSpace), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] RootFolderHeaderSector: ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().rootFolderHeaderSector), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] FreeRegionCount:        ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().freeRegionCount), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] MaxEntries:             ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().maxEntries), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] ReservedRegionsBytes:   ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().reservedRegionsBytes), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

    ::TTY::putString("[KOREFS] ReservedRegionSpan:     ", ::TTY::Color::WHITE);
    ::TTY::putString(uint64ToString(header.value().reservedRegionSpan), ::TTY::Color::WHITE);
    ::TTY::putString("\n", ::TTY::Color::WHITE);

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

// TODO, add functions overloads for delimeter variants (such as KString, const char*)
// single char delim is fine for now
KVector<KString> Drivers::Filesystem::KoreFS::splitPath(const KString& path, char delimeter) 
{
    KVector<KString> entries;
    KString wordBuffer = "";
    for (uint64_t i = 0; i < path.getLength(); i++)
    {
        if (path[i] == delimeter)
        {
            if (!wordBuffer.isEmpty())
                entries.push(wordBuffer);
            wordBuffer = "";
        }
        else 
        {
            wordBuffer += path[i];
        }
    }
    if (!wordBuffer.isEmpty())
        entries.push(wordBuffer);
    return entries;
}

Result<uint64_t> Drivers::Filesystem::KoreFS::serializeFolderDataHeader(const FolderDataHeader& header, uint64_t targetLBA)
{
    uint64_t totalSizeBytes = sizeof(header.childCount);
    // Look at this monstrosity
    Result<const KVector<KMap<KString, uint64_t>::Entry>&> entriesResult = header.children.getEntries();

    if (!entriesResult)
    {
        // no children to serialise, then just serialise only the childrenCount and bail out early
        Result<uint64_t> buffer = pmm_G->allocFrame();
        if (!buffer)
        {
            return buffer.error();
        }

        uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
        vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);
        Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);

        Libc::Memory::kmemcpy((void*)bufferVirtual, (void*)&header.childCount, sizeof(header.childCount));

        uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
        uint64_t sectorsNeeded = (4096 + sectorSize - 1) / sectorSize;        
        if (!Drivers::IO::NVMe::API::writeSectors(targetLBA, sectorsNeeded, buffer.value()))
        {
            vmm_G->unMapPage(bufferVirtual);
            pmm_G->freeFrame(buffer.value());
            return Error::DISK_WRITE_ERROR;
        }
        vmm_G->unMapPage(bufferVirtual);
        pmm_G->freeFrame(buffer.value());
        return targetLBA;
    }

    // assuming it has children
    for (uint64_t i = 0; i < header.children.getSize(); i++)
    {
        // get the length of the underlying string
        totalSizeBytes += entriesResult.value()[i].key.getLength() + 1; // because null terminator is also there
        totalSizeBytes += sizeof(entriesResult.value()[i].value);
    }

    uint64_t totalPagesNeeded = (totalSizeBytes + 4095) / 4096;

    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t sectorsNeeded = (totalPagesNeeded * 4096 + sectorSize - 1) / sectorSize;

    Result<uint64_t> buffer = pmm_G->allocFrames(totalPagesNeeded);
    if (!buffer)
    {
        // propagate
        return buffer.error();
    }

    uint64_t physicalAddress = buffer.value();
    uint64_t virtualAddress = vmm_G->physicalToVirtual(physicalAddress);
    // map all pages
    for (uint64_t i = 0; i < totalPagesNeeded; i++)
    {
        vmm_G->mapPage(virtualAddress + i * 4096, physicalAddress + i * 4096, PAGE_PRESENT | PAGE_NX | PAGE_WRITABLE);
    }
    Libc::Memory::kmemset((void*)virtualAddress, 0, 4096 * totalPagesNeeded);

    // Now we get enough contigous pages
    uint8_t* cursor = reinterpret_cast<uint8_t*>(virtualAddress);
    Libc::Memory::kmemcpy((void*)cursor, (void*)&header.childCount, sizeof(header.childCount));
    cursor += sizeof(header.childCount);

    for (uint64_t i = 0; i < header.children.getSize(); i++)
    {
        const KString& name = entriesResult.value()[i].key;
        uint64_t LBA = entriesResult.value()[i].value;

        Libc::Memory::kmemcpy((void*)cursor, (void*)(name.toCString()), name.getLength() + 1); // null terminator
        cursor += name.getLength() + 1;
        Libc::Memory::kmemcpy((void*)cursor, (void*)&LBA, sizeof(LBA));
        cursor += sizeof(LBA);
    }

    if (!Drivers::IO::NVMe::API::writeSectors(targetLBA, sectorsNeeded, buffer.value()))
    {
        pmm_G->freeFrames(buffer.value(), totalPagesNeeded);
        for (uint64_t i = 0; i < totalPagesNeeded; i++)
        {
            vmm_G->unMapPage(virtualAddress + i * 4096);
        }
        return Error::DISK_WRITE_ERROR;
    }
    pmm_G->freeFrames(buffer.value(), totalPagesNeeded);
    for (uint64_t i = 0; i < totalPagesNeeded; i++)
    {
        vmm_G->unMapPage(virtualAddress + i * 4096);
    }
    return targetLBA;
}

Result<Drivers::Filesystem::KoreFS::FolderDataHeader> Drivers::Filesystem::KoreFS::deserializeFolderDataHeader(uint64_t targetLBA)
{
    // TODO validate childcount and everything else in case of corrupt data in all serializers and deserialsizers
    uint64_t childCount;
    // just put this shit in a scope because i want the name "buffer" to be fully fucking free
    {
        // first we will get childcount
        Result<uint64_t> buffer = pmm_G->allocFrame();
        if (!buffer)
        {
            return buffer.error();
        }
        uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
        vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);
        Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);

        uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
        uint64_t sectorsNeeded = (4096 + sectorSize - 1) / sectorSize;        
        if (!Drivers::IO::NVMe::API::readSectors(targetLBA, sectorsNeeded, buffer.value()))
        {
            vmm_G->unMapPage(bufferVirtual);
            pmm_G->freeFrame(buffer.value());
            return Error::DISK_READ_ERROR;
        }
        childCount = *reinterpret_cast<uint64_t*>(bufferVirtual);
        vmm_G->unMapPage(bufferVirtual);
        pmm_G->freeFrame(buffer.value());
    }

    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t worstCaseSize = sizeof(childCount) + ((128 + 1) + sizeof(childCount)) * childCount;
    uint64_t totalPagesNeeded = (worstCaseSize + 4095) / 4096;
    uint64_t sectorsNeeded = (totalPagesNeeded * 4096 + sectorSize - 1) / sectorSize;

    // now allocate pages
    Result<uint64_t> buffer = pmm_G->allocFrames(totalPagesNeeded);
    if (!buffer)
    {
        // propagate
        return buffer.error();
    }

    uint64_t physicalAddress = buffer.value();
    uint64_t virtualAddress = vmm_G->physicalToVirtual(physicalAddress);
    // map all pages
    for (uint64_t i = 0; i < totalPagesNeeded; i++)
    {
        vmm_G->mapPage(virtualAddress + i * 4096, physicalAddress + i * 4096, PAGE_PRESENT | PAGE_NX | PAGE_WRITABLE);
    }
    Libc::Memory::kmemset((void*)virtualAddress, 0, 4096 * totalPagesNeeded);

    if (!Drivers::IO::NVMe::API::readSectors(targetLBA, sectorsNeeded, buffer.value()))
    {
        pmm_G->freeFrames(buffer.value(), totalPagesNeeded);
        for (uint64_t i = 0; i < totalPagesNeeded; i++)
        {
            vmm_G->unMapPage(virtualAddress + i * 4096);
        }
        return Error::DISK_READ_ERROR;
    }

    FolderDataHeader header;
    header.childCount = childCount; // we already computed
    uint8_t* cursor = reinterpret_cast<uint8_t*>(virtualAddress);
    cursor += sizeof(childCount); // already computed

    for (uint64_t i = 0; i < childCount; i++)
    {
        KString name = KString(reinterpret_cast<const char*>(cursor));
        cursor += name.getLength() + 1;

        uint64_t LBA = *reinterpret_cast<uint64_t*>(cursor);
        cursor += sizeof(LBA);

        Result<uint64_t&> result = header.children.insert(Utility::kmove(name), LBA);
        if (!result)
        {
            // if our value already exists then just quit but make sure to do cleanup and propogate error
            for (uint64_t i = 0; i < totalPagesNeeded; i++)
                vmm_G->unMapPage(virtualAddress + i * 4096);
            pmm_G->freeFrames(physicalAddress, totalPagesNeeded);
            return result.error();
        }
    }

    for (uint64_t i = 0; i < totalPagesNeeded; i++)
        vmm_G->unMapPage(virtualAddress + i * 4096);
    pmm_G->freeFrames(physicalAddress, totalPagesNeeded);
    return Utility::kmove(header);
}

// doubt: line 534 can be problematic as what if reinterpret cast reads infinitly if theres no '\0'?
Result<uint64_t> Drivers::Filesystem::KoreFS::serializeFileMetadataHeader(const FileMetadataHeader& header, uint64_t targetLBA)
{
    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer)
    {
        return buffer.error();
    }
    uint64_t physicalAddress = buffer.value();
    uint64_t virtualAddress = vmm_G->physicalToVirtual(physicalAddress);
    vmm_G->mapPage(virtualAddress, physicalAddress, PAGE_PRESENT | PAGE_NX | PAGE_WRITABLE);
    Libc::Memory::kmemset((void*)virtualAddress, 0, 4096);

    uint8_t* cursor = reinterpret_cast<uint8_t*>(virtualAddress);

    Libc::Memory::kmemcpy((void*)cursor, (void*)header.magic, sizeof(header.magic));
    cursor += sizeof(header.magic);
    Libc::Memory::kmemcpy((void*)cursor, (void*)header.name, sizeof(header.name));
    cursor += sizeof(header.name);
    Libc::Memory::kmemcpy((void*)cursor, (void*)&header.sizeBytes, sizeof(header.sizeBytes));
    cursor += sizeof(header.sizeBytes);
    Libc::Memory::kmemcpy((void*)cursor, (void*)&header.sectorSpan, sizeof(header.sectorSpan));
    cursor += sizeof(header.sectorSpan);
    Libc::Memory::kmemcpy((void*)cursor, (void*)&header.type, sizeof(header.type));
    cursor += sizeof(header.type);
    Libc::Memory::kmemcpy((void*)cursor, (void*)&header.flags, sizeof(header.flags));
    cursor += sizeof(header.flags);
    Libc::Memory::kmemcpy((void*)cursor, (void*)&header.dataOffset, sizeof(header.dataOffset));
    cursor += sizeof(header.dataOffset);
    Libc::Memory::kmemcpy((void*)cursor, (void*)&header.chunkCount, sizeof(header.chunkCount));
    cursor += sizeof(header.chunkCount);

    for (uint64_t i = 0; i < header.chunkCount; i++)
    {
        Libc::Memory::kmemcpy((void*)cursor, (void*)&header.chunkSectorStart[i], sizeof(uint64_t));
        cursor += sizeof(uint64_t);
        Libc::Memory::kmemcpy((void*)cursor, (void*)&header.chunkSectorSpan[i], sizeof(uint64_t));
        cursor += sizeof(uint64_t);
    }

    uint64_t serializedSize = 177 + (header.chunkCount * 16);
    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t sectorsNeeded = (serializedSize + sectorSize - 1) / sectorSize;

    if (!Drivers::IO::NVMe::API::writeSectors(targetLBA, sectorsNeeded, physicalAddress))
    {
        pmm_G->freeFrame(physicalAddress);
        vmm_G->unMapPage(virtualAddress);
        return Error::UNKNOWN_ERROR;
    }

    pmm_G->freeFrame(physicalAddress);
    vmm_G->unMapPage(virtualAddress);
    return targetLBA;
}

Result<Drivers::Filesystem::KoreFS::FileMetadataHeader> Drivers::Filesystem::KoreFS::deserializeFileMetadataHeader(uint64_t targetLBA)
{
    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer && buffer.error() == Error::OUT_OF_MEMORY)
    {
        kpanic("OOM during allocating frame!");
    }
    else if (!buffer)
    {
        kpanic("Unknown error during allocating frame!");
    }
    uint64_t physicalAddress = buffer.value();
    uint64_t virtualAddress = vmm_G->physicalToVirtual(physicalAddress);
    vmm_G->mapPage(virtualAddress, physicalAddress, PAGE_PRESENT | PAGE_NX | PAGE_WRITABLE);
    Libc::Memory::kmemset((void*)virtualAddress, 0, 4096);

    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t worstCaseSectors = (2225 + sectorSize - 1) / sectorSize;

    if (!Drivers::IO::NVMe::API::readSectors(targetLBA, worstCaseSectors, physicalAddress))
    {
        pmm_G->freeFrame(physicalAddress);
        vmm_G->unMapPage(virtualAddress);
        return Error::UNKNOWN_ERROR;
    }

    FileMetadataHeader header = {};
    uint8_t* cursor = (uint8_t*)virtualAddress;

    Libc::Memory::kmemcpy(header.magic,          cursor, 8);   cursor += 8;
    Libc::Memory::kmemcpy(header.name,           cursor, 128); cursor += 128;
    Libc::Memory::kmemcpy(&header.sizeBytes,     cursor, 8);   cursor += 8;
    Libc::Memory::kmemcpy(&header.sectorSpan,    cursor, 8);   cursor += 8;
    Libc::Memory::kmemcpy(&header.type,          cursor, 1);   cursor += 1;
    Libc::Memory::kmemcpy(&header.flags,         cursor, 8);   cursor += 8;
    Libc::Memory::kmemcpy(&header.dataOffset,    cursor, 8);   cursor += 8;
    Libc::Memory::kmemcpy(&header.chunkCount,    cursor, 8);   cursor += 8;

    if (header.chunkCount > MAX_CHUNKS)
        kpanic("Corrupt FileMetadataHeader: chunkCount exceeds MAX_CHUNKS!");

    for (uint64_t i = 0; i < header.chunkCount; i++)
    {
        Libc::Memory::kmemcpy(&header.chunkSectorStart[i], cursor, 8); cursor += 8;
        Libc::Memory::kmemcpy(&header.chunkSectorSpan[i],  cursor, 8); cursor += 8;
    }

    pmm_G->freeFrame(physicalAddress);
    vmm_G->unMapPage(virtualAddress);
    return header;
}

Result<uint64_t> Drivers::Filesystem::KoreFS::traversePath(const KString& path)
{

    KVector<KString> subPaths = splitPath(path, '/');

    Result<DriveHeader> header = readDriveheader();
    if (!header) return header.error();

    uint64_t rootFolderLBA = header.value().rootFolderHeaderSector;

    Result<Drivers::Filesystem::KoreFS::FileMetadataHeader> rootFileHeader = readRootFileMetadataHeader();
    if (!rootFileHeader) return rootFileHeader.error();

    // dataOffset is stored in bytes; convert to whole sectors before adding to an LBA
    // uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    // uint64_t dataOffsetSectors = (rootFileHeader.value().dataOffset + sectorSize - 1) / sectorSize;

    if (subPaths.getSize() == 0 || (subPaths.getSize() == 1 && subPaths[0] == ""))
    {
        // it essentially returns the start LBA of FileMetadataHeader of the root folder
        return rootFolderLBA;
    }

    // reverse the vector 
    // TODO remove this reversing to improve performance
    subPaths.reverse();

    uint64_t finalLBA = rootFolderLBA;

    // how will this work: goto root folder header, and in the KMap (after deserializing)
    // find what matches the LBA of subPaths.last();, store its LBA and then pop subPaths
    while (!subPaths.isEmpty())
    {
        Result<KString&> nameToFind = subPaths.last();
        if (!nameToFind) return nameToFind.error();

        Result<FileMetadataHeader> currentMetaHeader = deserializeFileMetadataHeader(finalLBA);
        if (!currentMetaHeader) return currentMetaHeader.error();

        uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
        uint64_t dataOffsetSectors = (currentMetaHeader.value().dataOffset + sectorSize - 1) / sectorSize;

        Result<FolderDataHeader> folderDataHeader = deserializeFolderDataHeader(finalLBA + dataOffsetSectors);
        if (!folderDataHeader) return folderDataHeader.error();

        // Get the value of the LBA of the specified nameToFind
        Result<uint64_t&> targetLBA = folderDataHeader.value().children.get(nameToFind.value());
        if (!targetLBA) return Error::DATA_STRUCTURE_EMPTY;
        finalLBA = targetLBA.value();
        subPaths.pop();
    }
    return finalLBA;
}

Result<uint64_t> Drivers::Filesystem::KoreFS::allocateSectors(uint64_t sizeBytes)
{
    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t sectorsNeeded = (sizeBytes + sectorSize - 1) / sectorSize;

    Result<DriveHeader> header = readDriveheader();
    if (!header) return header.error();

    uint64_t entriesPerSector = sectorSize / sizeof(FreeRegion);
    uint64_t freeRegionLBA = 2048 + 1;

    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer) return buffer.error();
    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);

    for (uint64_t currentSector = 0; currentSector < header.value().reservedRegionSpan; currentSector++)
    {
        Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);
        Result<void> readResult = Drivers::IO::NVMe::API::readSectors(freeRegionLBA + currentSector, 1, buffer.value());
        if (!readResult)
        {
            pmm_G->freeFrame(buffer.value());
            vmm_G->unMapPage(bufferVirtual);
            return readResult.error();
        }

        FreeRegion* regions = reinterpret_cast<FreeRegion*>(bufferVirtual);
        for (uint64_t i = 0; i < entriesPerSector; i++)
        {
            if (regions[i].startSector == 0 && regions[i].sectorSpan == 0)
                continue; // empty slot, skip

            if (regions[i].sectorSpan >= sectorsNeeded)
            {
                uint64_t allocatedStart = regions[i].startSector;

                if (regions[i].sectorSpan == sectorsNeeded)
                {
                    regions[i].startSector = 0;
                    regions[i].sectorSpan = 0;
                }
                else
                {
                    regions[i].startSector += sectorsNeeded;
                    regions[i].sectorSpan -= sectorsNeeded;
                }

                Result<void> writeResult = Drivers::IO::NVMe::API::writeSectors(freeRegionLBA + currentSector, 1, buffer.value());
                if (!writeResult)
                {
                    pmm_G->freeFrame(buffer.value());
                    vmm_G->unMapPage(bufferVirtual);
                    return writeResult.error();
                }

                header.value().usedSpace += sizeBytes;
                header.value().freeSpace -= sizeBytes;

                Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);
                Libc::Memory::kmemcpy((void*)bufferVirtual, (void*)&header.value(), sizeof(DriveHeader));

                Result<void> headerWriteResult = Drivers::IO::NVMe::API::writeSectors(2048, 1, buffer.value());
                if (!headerWriteResult)
                {
                    pmm_G->freeFrame(buffer.value());
                    vmm_G->unMapPage(bufferVirtual);
                    return headerWriteResult.error();
                }

                pmm_G->freeFrame(buffer.value());
                vmm_G->unMapPage(bufferVirtual);
                return allocatedStart;
            }
        }
    }

    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return Error::DISK_FREE_REGION_FULL; 
}

Result<void> Drivers::Filesystem::KoreFS::freeSectors(uint64_t sectorStart, uint64_t sectorSpan)
{
    Result<DriveHeader> header = readDriveheader();
    if (!header) return header.error();

    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t entriesPerSector = sectorSize / sizeof(FreeRegion);
    uint64_t freeRegionLBA = 2048 + 1;

    Result<uint64_t> buffer = pmm_G->allocFrame();
    if (!buffer) return buffer.error();
    uint64_t bufferVirtual = vmm_G->physicalToVirtual(buffer.value());
    vmm_G->mapPage(bufferVirtual, buffer.value(), PAGE_NX | PAGE_PRESENT | PAGE_WRITABLE);

    for (uint64_t currentSector = 0; currentSector < header.value().reservedRegionSpan; currentSector++)
    {
        Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);
        Result<void> readResult = Drivers::IO::NVMe::API::readSectors(freeRegionLBA + currentSector, 1, buffer.value());
        if (!readResult)
        {
            pmm_G->freeFrame(buffer.value());
            vmm_G->unMapPage(bufferVirtual);
            return readResult.error();
        }

        FreeRegion* regions = reinterpret_cast<FreeRegion*>(bufferVirtual);
        for (uint64_t i = 0; i < entriesPerSector; i++)
        {
            if (regions[i].startSector == 0 && regions[i].sectorSpan == 0)
            {
                regions[i].startSector = sectorStart;
                regions[i].sectorSpan = sectorSpan;

                Result<void> writeResult = Drivers::IO::NVMe::API::writeSectors(freeRegionLBA + currentSector, 1, buffer.value());
                if (!writeResult)
                {
                    pmm_G->freeFrame(buffer.value());
                    vmm_G->unMapPage(bufferVirtual);
                    return writeResult.error();
                }

                header.value().usedSpace -= sectorSpan * sectorSize;
                header.value().freeSpace += sectorSpan * sectorSize;
                header.value().freeRegionCount++;

                Libc::Memory::kmemset((void*)bufferVirtual, 0, 4096);
                Libc::Memory::kmemcpy((void*)bufferVirtual, (void*)&header.value(), sizeof(DriveHeader));

                Result<void> headerWriteResult = Drivers::IO::NVMe::API::writeSectors(2048, 1, buffer.value());
                if (!headerWriteResult)
                {
                    pmm_G->freeFrame(buffer.value());
                    vmm_G->unMapPage(bufferVirtual);
                    return headerWriteResult.error();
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

Result<void> Drivers::Filesystem::KoreFS::readFile(const KString& path, const KString& fileName, void* out, uint64_t size)
{
    return {};
}

Result<void> Drivers::Filesystem::KoreFS::writeFile(const KString& path, const KString& fileName, const void* in, uint64_t size)
{
    return {};
}

Result<void> Drivers::Filesystem::KoreFS::deleteFile(const KString& path, const KString& fileName)
{
    return {};
}

Result<void> Drivers::Filesystem::KoreFS::fileExists(const KString& path, const KString& fileName)
{
    return {};
}

Result<void> Drivers::Filesystem::KoreFS::createDirectory(const KString& path, const KString& folderName)
{
    // get the LBA of the folder(also called target folder) which will contain our new folder
    Result<uint64_t> targetFolderMetadataHeaderLBA = traversePath(path);
    if (!targetFolderMetadataHeaderLBA) return targetFolderMetadataHeaderLBA.error();

    Result<FileMetadataHeader> targetFolderMetadataHeader = deserializeFileMetadataHeader(targetFolderMetadataHeaderLBA.value());
    if (!targetFolderMetadataHeader) return targetFolderMetadataHeader.error();

    if (targetFolderMetadataHeader.value().type != 1) return Error::FOLDER_EXPECTED;

    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t dataOffsetSectors = (targetFolderMetadataHeader.value().dataOffset + sectorSize - 1) / sectorSize;

    Result<FolderDataHeader> targetFolderDataHeader = deserializeFolderDataHeader(targetFolderMetadataHeaderLBA.value() + dataOffsetSectors);
    if (!targetFolderDataHeader) return targetFolderDataHeader.error();

    KMap<KString, uint64_t>& children = targetFolderDataHeader.value().children; 

    if (children.get(folderName))
    {
        return Error::OBJECT_ALREADY_EXISTS;
    }

    if (folderName.getLength() + 1 > sizeof(FileMetadataHeader::name))
    {
        return Error::DATA_STRUCTURE_MAX_LENGTH_EXCEEDED;
    }
    // allocate a single sector for this new FileMetadataHeader and (FolderDataHeader)
    Result<uint64_t> newFolderMetadataLBA = allocateSectors(sectorSize * 2);
    if (!newFolderMetadataLBA) return newFolderMetadataLBA.error();

    FileMetadataHeader header = {};
    Libc::Memory::kmemset(header.name, 0, sizeof(header.name));
    Libc::Memory::kmemcpy(header.name, folderName.toCString(), folderName.getLength() + 1);

    header.magic[0] = 'K'; header.magic[1] = 'O'; header.magic[2] = 'R'; header.magic[3] = 'E';
    header.magic[4] = 'F'; header.magic[5] = 'I'; header.magic[6] = 'L'; header.magic[7] = 'E';
    header.sizeBytes = 0;
    header.sectorSpan = 0;
    header.type = 1; // folder
    header.flags = 0;
    header.dataOffset = sectorSize; // FolderDataHeader lives exactly 1 sector after this 
    header.chunkCount = 0;

    Result<uint64_t> metadataResult = serializeFileMetadataHeader(header, newFolderMetadataLBA.value());
    if (!metadataResult) return metadataResult.error();

    FolderDataHeader newFolderData = {};
    newFolderData.childCount = 0;

    Result<uint64_t> dataResult = serializeFolderDataHeader(newFolderData, newFolderMetadataLBA.value() + 1);
    if (!dataResult) return dataResult.error();

    Result<uint64_t&> insertResult = children.insert(folderName, newFolderMetadataLBA.value());
    if (!insertResult) return insertResult.error();
    targetFolderDataHeader.value().childCount++;
    // Serialize the target folder also as its children also changed
    Result<uint64_t> result2 = serializeFolderDataHeader(targetFolderDataHeader.value(), targetFolderMetadataHeaderLBA.value() + dataOffsetSectors);
    if (!result2) return result2.error();

    return {};
}

Result<void> Drivers::Filesystem::KoreFS::deleteDirectoryRecursive(uint64_t folderLBA)
{
    Result<FileMetadataHeader> metaHeader = deserializeFileMetadataHeader(folderLBA);
    if (!metaHeader) return metaHeader.error();

    if (metaHeader.value().type == 0)
    {
        return freeSectors(folderLBA, metaHeader.value().sectorSpan);
    }

    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t dataOffsetSectors = (metaHeader.value().dataOffset + sectorSize - 1) / sectorSize;

    Result<FolderDataHeader> dataHeader = deserializeFolderDataHeader(folderLBA + dataOffsetSectors);
    if (!dataHeader) return dataHeader.error();

    Result<const KVector<KMap<KString, uint64_t>::Entry>&> entriesResult = dataHeader.value().children.getEntries();
    if (entriesResult)
    {
        KVector<uint64_t> childLBAs;
        for (uint64_t i = 0; i < dataHeader.value().children.getSize(); i++)
        {
            childLBAs.push(entriesResult.value()[i].value);
        }

        for (uint64_t i = 0; i < childLBAs.getSize(); i++)
        {
            Result<void> childResult = deleteDirectoryRecursive(childLBAs[i]);
            if (!childResult) return childResult.error();
        }
    }

    return freeSectors(folderLBA, 2);
}

// Recurses and auto deletes files also
Result<void> Drivers::Filesystem::KoreFS::deleteDirectory(const KString& path, const KString& folderName)
{
    // get the LBA of the folder(also called target folder) which contains our folderName
    Result<uint64_t> targetFolderMetadataHeaderLBA = traversePath(path);
    if (!targetFolderMetadataHeaderLBA) return targetFolderMetadataHeaderLBA.error();

    Result<FileMetadataHeader> targetFolderMetadataHeader = deserializeFileMetadataHeader(targetFolderMetadataHeaderLBA.value());
    if (!targetFolderMetadataHeader) return targetFolderMetadataHeader.error();

    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t dataOffsetSectors = (targetFolderMetadataHeader.value().dataOffset + sectorSize - 1) / sectorSize;

    Result<FolderDataHeader> targetFolderDataHeader = deserializeFolderDataHeader(targetFolderMetadataHeaderLBA.value() + dataOffsetSectors);
    if (!targetFolderDataHeader) return targetFolderDataHeader.error();

    if (targetFolderDataHeader.value().childCount == 0) return Error::DATA_STRUCTURE_EMPTY;

    // Now remove the desired folderName from our FolderDataHeader
    KMap<KString, uint64_t>& children = targetFolderDataHeader.value().children;
    Result<uint64_t&> folderNameGetResult = children.get(folderName);
    if (!folderNameGetResult) return folderNameGetResult.error();

    uint64_t folderNameLBA = folderNameGetResult.value();

    // It auto frees the the current one itself, recursively
    Result<void> destroyResult = deleteDirectoryRecursive(folderNameLBA);
    if (!destroyResult) return destroyResult.error();

    Result<uint64_t> removeResult = children.remove(folderName);
    if (!removeResult) return removeResult.error();

    targetFolderDataHeader.value().childCount--;
    Result<uint64_t> result2 = serializeFolderDataHeader(targetFolderDataHeader.value(), targetFolderMetadataHeaderLBA.value() + dataOffsetSectors);
    if (!result2) return result2.error();
    return {};
}

Result<void> Drivers::Filesystem::KoreFS::directoryExists(const KString& path, const KString& folderName)
{
    // get the LBA of the folder which should contain folderName
    Result<uint64_t> targetFolderMetadataHeaderLBA = traversePath(path);
    if (!targetFolderMetadataHeaderLBA) return targetFolderMetadataHeaderLBA.error();

    Result<FileMetadataHeader> targetFolderMetadataHeader = deserializeFileMetadataHeader(targetFolderMetadataHeaderLBA.value());
    if (!targetFolderMetadataHeader) return targetFolderMetadataHeader.error();

    if (targetFolderMetadataHeader.value().type != 1) return Error::FOLDER_EXPECTED;

    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t dataOffsetSectors = (targetFolderMetadataHeader.value().dataOffset + sectorSize - 1) / sectorSize;

    Result<FolderDataHeader> targetFolderDataHeader = deserializeFolderDataHeader(targetFolderMetadataHeaderLBA.value() + dataOffsetSectors);
    if (!targetFolderDataHeader) return targetFolderDataHeader.error();
    KMap<KString, uint64_t>& children = targetFolderDataHeader.value().children;

    for (uint64_t i = 0; i < children.getSize(); i++)
    {
        // this chain is fucking unsafe as we ignore all the Result<T> for debugging sanity, erbg34gggrtfd
        TTY::putString(children.getEntries().value().at(i).value().key, TTY::Color::MAGENTA);
    }
    TTY::putString("\n", TTY::Color::WHITE);
    Result<uint64_t&> found = children.get(folderName);
    if (!found) return Error::OBJECT_NOT_FOUND;

    return {};
}
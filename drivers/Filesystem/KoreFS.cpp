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

bool Drivers::Filesystem::KoreFS::driveHeaderExists()
{
    Result<DriveHeader> header = readDriveheader();
    if (!header)
    {
        ::TTY::putString("[KOREFS] Failed to read DriveHeader.\n", ::TTY::Color::RED);
        return false;
    }

    // Verify magic matches "KOREFS  " before confirming the header exists
    const char expectedMagic[8] = {'K', 'O', 'R', 'E', 'F', 'S', ' ', ' '};
    for (size_t i = 0; i < 8; i++)
    {
        if (header.value().magic[i] != expectedMagic[i]) return false;
    }
    return true;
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

    Drivers::IO::NVMe::API::writeSectors(2048, 1, buffer.value());
    
    Drivers::Filesystem::KoreFS::writeFreeRegion(&freeRegion, 2048);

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

    Result<uint64_t> result = serializeFileMetadataHeader(metadataHeader, rootFolderHeaderStart);
    if (!result)
    {
        TTY::putString("[FAIL] ", TTY::Color::RED);
        TTY::putString("Unknown error while writing FileMetadataHeader of root folder to disk!\n", TTY::Color::WHITE);
        return false;
    }
    TTY::putString("[ OK ] ", TTY::Color::GREEN);
    TTY::putString("FileMetadataHeader of root foler \"/\" written successfully to disk!\n", TTY::Color::WHITE);
    pmm_G->freeFrame(buffer.value());
    vmm_G->unMapPage(bufferVirtual);
    return true;
}

bool Drivers::Filesystem::KoreFS::writeFreeRegion(FreeRegion *freeRegion, uint64_t driveHeaderStart)
{
    uint64_t offset = driveHeaderStart + 1;
    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t entriesPerSector = sectorSize / sizeof(FreeRegion);

    Result<DriveHeader> driveHeader = readDriveheader();
    if (!driveHeader)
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
        if (!Drivers::IO::NVMe::API::readSectors(offset + currentSector, 1, buffer.value()))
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

                if (!Drivers::IO::NVMe::API::writeSectors(offset + currentSector, 1, buffer.value()))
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
    if (!Drivers::IO::NVMe::API::readSectors(2048, 1, buffer.value()))
    {
        ::TTY::putString("[FAIL] ", TTY::Color::RED);
        ::TTY::putString("Unknown error while reading sectors from disk!\n", TTY::Color::WHITE);
        pmm_G->freeFrame(buffer.value());
        vmm_G->unMapPage(bufferVirtual);
        return Error::UNKNOWN_ERROR;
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
    if (!Drivers::IO::NVMe::API::readSectors(rootFolderLBA, 1, buffer.value()))
    {
        ::TTY::putString("[FAIL] ", TTY::Color::RED);
        ::TTY::putString("Unknown error while reading sectors from disk!\n", TTY::Color::WHITE);
        pmm_G->freeFrame(buffer.value());
        vmm_G->unMapPage(bufferVirtual);
        return Error::DISK_READ_ERROR;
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
    uint64_t sectorSize = Drivers::IO::NVMe::API::getSectorSize();
    uint64_t dataOffsetSectors = (rootFileHeader.value().dataOffset + sectorSize - 1) / sectorSize;

    if (subPaths.getSize() == 0 || (subPaths.getSize() == 1 && subPaths[0] == ""))
    {
        // it essentially returns the start LBA of FolderDataHeader of the root folder
        return rootFolderLBA + dataOffsetSectors;
    }

    // reverse the vector 
    // TODO remove this reversing to improve performance
    subPaths.reverse();

    uint64_t finalLBA = rootFolderLBA + dataOffsetSectors;

    // how will this work: goto root folder header, and in the KMap (after deserializing)
    // find what matches the LBA of subPaths.last();, store its LBA and then pop subPaths
    while (!subPaths.isEmpty())
    {
        Result<KString&> nameToFind = subPaths.last();
        if (!nameToFind) return nameToFind.error();

        // if (nameToFind.value() == "")
        // {
        //     subPaths.pop();
        //     continue;
        // }
        // we now know what name to find, serialise that now
        Result<FolderDataHeader> folderDataHeader = deserializeFolderDataHeader(finalLBA);
        if (!folderDataHeader) return folderDataHeader.error();

        // Get the value of the LBA of the specified nameToFind
        Result<uint64_t&> targetLBA = folderDataHeader.value().children.get(nameToFind.value());
        if (!targetLBA) return Error::DATA_STRUCTURE_EMPTY;
        finalLBA = targetLBA.value();
        subPaths.pop();
    }
    return finalLBA;
}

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
#include "Drivers/Filesystem/KoreFS.hpp"
#include "Type/KMap.hpp"
#include "Type/KVector.hpp"
#include "Type/Result.hpp"
#include "TTY/TTY.hpp"
#include "Libc/Memory.hpp"
#include "Type/KString.hpp"

#include "Drivers/IO/NVMe.hpp" // May need to make an abstraction
#include <cstdint>

extern PhysicalMemoryManager* pmm_G;
extern VirtualMemoryManager* vmm_G;
extern KString uint64ToHex(uint64_t value);
extern KString uint64ToString(uint64_t value);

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

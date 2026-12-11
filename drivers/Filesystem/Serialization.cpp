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

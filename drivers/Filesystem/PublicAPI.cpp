#include "Drivers/Filesystem/KoreFS.hpp"
#include "Type/KMap.hpp"
#include "Type/KVector.hpp"
#include "Type/Result.hpp"
#include "TTY/TTY.hpp"
#include "Libc/Memory.hpp"
#include "Type/KString.hpp"

#include "Drivers/IO/NVMe.hpp" // May need to make an abstraction
#include <cstdint>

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
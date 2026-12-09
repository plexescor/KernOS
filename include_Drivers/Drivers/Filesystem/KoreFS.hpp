#pragma once

#include "Filesystem/VirtualFilesystem.hpp"
#include "Type/KString.hpp"
#include "Type/Result.hpp"
#include "Type/KVector.hpp"
#include "Type/KMap.hpp"
#include <cstdint>
#include <optional>

namespace Drivers::Filesystem
{
    namespace KoreFS
    {
        #define MAX_CHUNKS 128 // Hardcoded for now
        struct __attribute__((packed)) FreeRegion
        {
            uint64_t startSector;
            uint64_t sectorSpan;
        };
        // This is a Block header that resides in LBA 2048 (512 or 4096 Bytes sector size, plenty in both cases)
        // It has a magic byte ("KOREFS ") to identify itself
        // It stores the size of each sector
        // It stores the total size of the drive (or partition? but entire drive for now) in bytes, does not account for usableSectors
        // It stores the used space in number of bytes
        // It stores the free space in number of bytes
        // It stores the LBA of the FileMetadataHeader after which will come FolderDataHeader
        // It stores freeSectorCount
        struct __attribute__((packed)) DriveHeader
        {
            char magic[8];
            uint64_t sectorSize;
            uint64_t driveSize;
            uint64_t usedSpace;
            uint64_t freeSpace;
            uint64_t rootFolderHeaderSector;
            uint64_t freeRegionCount;

            // Some info about the reserved FreeRegion storage itself
            uint64_t maxEntries;
            uint64_t reservedRegionsBytes;
            uint64_t reservedRegionSpan;
        };

        // BEWARE not written as is to disk, explained on KoreFS.md
        struct __attribute__((packed)) FileMetadataHeader
        {
            char magic[8];
            char name[128];
            uint64_t sizeBytes;
            uint64_t sectorSpan; //rounded
            uint8_t type; // 0 = file, 1 = folder
            uint64_t flags;
            uint64_t dataOffset;
            uint64_t chunkCount;
            uint64_t chunkSectorStart[MAX_CHUNKS];
            uint64_t chunkSectorSpan[MAX_CHUNKS];
        };

        struct __attribute__((packed)) FolderDataHeader
        {
            uint64_t childCount; // Read the name of the variable
            KMap<KString, uint64_t> children; // Contains many LBAs to "FileMetadataHeader"s
        };

        // constexpr char MAGIC_BYTE[8] = {'K', 'O', 'R', 'E', 'F', 'S', ' ', ' '};
        VirtualFileSystem::VirtualFileSystemDriver* getVFSDriver();
        bool writeFreeRegion(FreeRegion* freeRegion, uint64_t driveHeaderStart);
        bool driveHeaderExists();
        void printDriveHeader();
        bool initialise();
        bool writeDriveHeader();
        Result<DriveHeader> readDriveheader();
        Result<FileMetadataHeader> readRootFileMetadataHeader();

        // some utility
        KVector<KString> splitPath(const KString& path, char delimeter); // single char delim is fine for now
        Result<uint64_t> serializeFolderDataHeader(const FolderDataHeader& header, uint64_t targetLBA);
        Result<uint64_t> serializeFileMetadataHeader(const FileMetadataHeader& header, uint64_t targetLBA);
        Result<FolderDataHeader> deserializeFolderDataHeader(uint64_t targetLBA);
        Result<FileMetadataHeader> deserializeFileMetadataHeader(uint64_t targetLBA);
        Result<uint64_t> traversePath(const KString& path);
        // actual io
        bool readFile(KString path, void* out, uint64_t size);
        bool writeFile(KString path, const void* in, uint64_t size);
        bool deleteFile(KString path);
        bool fileExists(KString path);
        bool createDirectory(KString path);
        bool deleteDirectory(KString path);
        bool directoryExists(KString path);
    }
}
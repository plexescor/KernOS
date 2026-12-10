#pragma once
#include "Type/KString.hpp"
#include "Type/Result.hpp"
#include <cstdint>


// TODO, make this capable of registering multiple drivers, and a some sort of priority index to choose best driver
// but that is to be done when we have <vector> equivalent

// TODO add actual error reporting such as <T, error>
namespace VirtualFileSystem 
{
    struct VirtualFileSystemDriver
    {
        const char* name; // TODO, change it to KString once we have global constructor support
        Result<void> (*initialise)();
        Result<void> (*readFile)(const KString& path, const KString& fileName, void* out, uint64_t size);
        Result<void> (*writeFile)(const KString& path, const KString& fileName, const void* in, uint64_t size);
        Result<void> (*deleteFile)(const KString& path, const KString& fileName);
        Result<void> (*fileExists)(const KString& path, const KString& fileName);
        Result<void> (*createDirectory)(const KString& path, const KString& folderName);
        Result<void> (*deleteDirectory)(const KString& path, const KString& folderName);
        Result<void> (*directoryExists)(const KString& path, const KString& folderName);
    };

    class VirtualFileSystemManager
    {
        public:
            VirtualFileSystemManager(VirtualFileSystemDriver* driver);
            ~VirtualFileSystemManager();
        public:
            Result<void> initialise();
            Result<void> readFile(const KString& path, const KString& fileName, void* out, uint64_t size);
            Result<void> writeFile(const KString& path, const KString& fileName, const void* in, uint64_t size);
            Result<void> deleteFile(const KString& path, const KString& fileName);
            Result<void> fileExists(const KString& path, const KString& fileName);
            Result<void> createDirectory(const KString& path, const KString& folderName);
            Result<void> deleteDirectory(const KString& path, const KString& folderName);
            Result<void> directoryExists(const KString& path, const KString& folderName);
        private:
            VirtualFileSystemDriver* activeDriver = nullptr;
    };
} // VirtualFileSystem
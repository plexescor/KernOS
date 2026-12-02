#pragma once
#include "Libc/String.hpp"
#include <cstdint>

using namespace Libc::String;

// TODO, make this capable of registering multiple drivers, and a some sort of priority index to choose best driver
// but that is to be done when we have <vector> equivalent

// TODO add actual error reporting such as <T, error>
namespace VirtualFileSystem 
{
    struct VirtualFileSystemDriver
    {
        const char* name; // TODO, change it to KString once we have global constructor support
        bool (*initialise)();
        bool (*readFile)(KString path, void* out, uint64_t size);
        bool (*writeFile)(KString path, const void* in, uint64_t size);
        bool (*deleteFile)(KString path);
        bool (*fileExists)(KString path);
        bool (*createDirectory)(KString path); // This path will also include the name of the directory to be created
        bool (*deleteDirectory)(KString path);
        bool (*directoryExists)(KString path);
    };

    class VirtualFileSystemManager
    {
        public:
            VirtualFileSystemManager(VirtualFileSystemDriver* driver);
            ~VirtualFileSystemManager();
        public:
            bool initialise();
            bool readFile(KString path, void* out, uint64_t size);
            bool writeFile(KString path, const void* in, uint64_t size);
            bool deleteFile(KString path);
            bool fileExists(KString path);
            bool createDirectory(KString path);
            bool deleteDirectory(KString path);
            bool directoryExists(KString path);
        private:
            VirtualFileSystemDriver* activeDriver = nullptr;
    };
} // VirtualFileSystem
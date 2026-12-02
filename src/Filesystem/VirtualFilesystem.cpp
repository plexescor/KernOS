#include "Filesystem/VirtualFilesystem.hpp"

#include "Libc/String.hpp"
#include "TTY/TTY.hpp"

using namespace Libc::String;
using namespace VirtualFileSystem;

VirtualFileSystemManager::VirtualFileSystemManager(VirtualFileSystemDriver* driver)
{
    if (driver) this->activeDriver = driver;
}

bool VirtualFileSystemManager::initialise()
{
    if (!activeDriver) return false;
    return this->activeDriver->initialise();
}

bool VirtualFileSystemManager::readFile(KString path, void *out, uint64_t size)
{
    if (!activeDriver) return false;
    return this->activeDriver->readFile(path, out, size);
}

bool VirtualFileSystemManager::writeFile(KString path, const void *in, uint64_t size)
{
    if (!activeDriver) return false;
    return this->activeDriver->writeFile(path, in, size);
}

bool VirtualFileSystemManager::deleteFile(KString path)
{
    if (!activeDriver) return false;
    return this->activeDriver->deleteFile(path);
}

bool VirtualFileSystemManager::fileExists(KString path)
{
    if (!activeDriver) return false;
    return this->activeDriver->fileExists(path);
}

bool VirtualFileSystemManager::createDirectory(KString path)
{
    if (!activeDriver) return false;
    return this->activeDriver->createDirectory(path);
}

bool VirtualFileSystemManager::deleteDirectory(KString path)
{
    if (!activeDriver) return false;
    return this->activeDriver->deleteDirectory(path);
}

bool VirtualFileSystemManager::directoryExists(KString path)
{
    if (!activeDriver) return false;
    return this->activeDriver->directoryExists(path);
}
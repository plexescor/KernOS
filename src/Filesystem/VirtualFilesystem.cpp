#include "Filesystem/VirtualFilesystem.hpp"

#include "Type/KString.hpp"
#include "TTY/TTY.hpp"

using namespace VirtualFileSystem;

VirtualFileSystemManager::VirtualFileSystemManager(VirtualFileSystemDriver* driver)
{
    if (driver) this->activeDriver = driver;
}

Result<void> VirtualFileSystemManager::initialise()
{
    if (!activeDriver) return Error::NULL_POINTER;
    return this->activeDriver->initialise();
}

Result<void> VirtualFileSystemManager::readFile(const KString& path, const KString& fileName, void *out, uint64_t size)
{
    if (!activeDriver) return Error::NULL_POINTER;
    return this->activeDriver->readFile(path, fileName, out, size);
}

Result<void> VirtualFileSystemManager::writeFile(const KString& path, const KString& fileName, const void *in, uint64_t size)
{
    if (!activeDriver) return Error::NULL_POINTER;
    return this->activeDriver->writeFile(path, fileName, in, size);
}

Result<void> VirtualFileSystemManager::deleteFile(const KString& path, const KString& fileName)
{
    if (!activeDriver) return Error::NULL_POINTER;
    return this->activeDriver->deleteFile(path, fileName);
}

Result<void> VirtualFileSystemManager::fileExists(const KString& path, const KString& fileName)
{
    if (!activeDriver) return Error::NULL_POINTER;
    return this->activeDriver->fileExists(path, fileName);
}

Result<void> VirtualFileSystemManager::createDirectory(const KString& path, const KString& folderName)
{
    if (!activeDriver) return Error::NULL_POINTER;
    return this->activeDriver->createDirectory(path, folderName);
}

Result<void> VirtualFileSystemManager::deleteDirectory(const KString& path, const KString& folderName)
{
    if (!activeDriver) return Error::NULL_POINTER;
    return this->activeDriver->deleteDirectory(path, folderName);
}

Result<void> VirtualFileSystemManager::directoryExists(const KString& path, const KString& folderName)
{
    if (!activeDriver) return Error::NULL_POINTER;
    return this->activeDriver->directoryExists(path, folderName);
}
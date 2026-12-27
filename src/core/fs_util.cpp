#include "core/fs_util.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/vfs.h>
#include <unistd.h>

namespace radiolog {

namespace {

    Status systemFailure(const char* what, const std::string& path) {
        int error = errno;
        return Status::failure(std::string(what) + " " + path + ": " + std::strerror(error));
    }

    std::string parentOf(const std::string& path) {
        size_t slash = path.find_last_of('/');
        if (slash == std::string::npos) { return "."; }
        return slash == 0 ? "/" : path.substr(0, slash);
    }

    bool isDirectory(const std::string& path) {
        struct stat info;
        return ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
    }

    bool writeAll(int fd, const char* data, size_t size) {
        while (size > 0) {
            ssize_t written = ::write(fd, data, size);
            if (written < 0 && errno == EINTR) { continue; }
            if (written <= 0) {
                if (written == 0) { errno = EIO; }
                return false;
            }
            data += written;
            size -= (size_t)written;
        }
        return true;
    }

    std::string environment(const char* name) {
        const char* value = std::getenv(name);
        return value ? value : "";
    }

}

Opt<FileStat> statFile(const std::string& path) {
    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) { return std::nullopt; }
    FileStat out;
    out.size = (uint64_t)info.st_size;
    out.mtimeNs = (int64_t)info.st_mtim.tv_sec * 1000000000 + (int64_t)info.st_mtim.tv_nsec;
    out.inode = (uint64_t)info.st_ino;
    out.device = (uint64_t)info.st_dev;
    out.regular = S_ISREG(info.st_mode);
    return out;
}

Opt<std::string> readFile(const std::string& path, size_t maxBytes) {
    // O_NONBLOCK: um FIFO com nome .json nao pode travar a varredura.
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) { return std::nullopt; }
    struct stat info;
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || (uint64_t)info.st_size > (uint64_t)maxBytes) {
        ::close(fd);
        return std::nullopt;
    }
    std::string out;
    out.reserve((size_t)info.st_size);
    char buffer[16384];
    for (;;) {
        ssize_t got = ::read(fd, buffer, sizeof(buffer));
        if (got < 0 && errno == EINTR) { continue; }
        if (got < 0 || (size_t)got > maxBytes - out.size()) {
            ::close(fd);
            return std::nullopt;
        }
        if (got == 0) { break; }
        out.append(buffer, (size_t)got);
    }
    ::close(fd);
    return out;
}

Status writeFileAtomic(const std::string& path, const std::string& bytes) {
    // Sufixo aleatorio: nunca termina em .json nem colide com o ".tmp" do SDR++.
    std::string temporary = path + ".XXXXXX";
    int fd = ::mkstemp(&temporary[0]);
    if (fd < 0) { return systemFailure("Não foi possível criar", path); }

    struct stat previous;
    mode_t mode = ::stat(path.c_str(), &previous) == 0 ? (previous.st_mode & 0777) : 0644;
    // FAT e exFAT nao tem permissoes; a falha nao importa.
    if (::fchmod(fd, mode) != 0) { errno = 0; }

    bool ok = writeAll(fd, bytes.data(), bytes.size()) && ::fsync(fd) == 0;
    int error = errno;
    if (::close(fd) != 0 && ok) {
        ok = false;
        error = errno;
    }
    if (ok && ::rename(temporary.c_str(), path.c_str()) != 0) {
        ok = false;
        error = errno;
    }
    if (!ok) {
        ::unlink(temporary.c_str());
        errno = error;
        return systemFailure("Não foi possível gravar", path);
    }
    return syncDirectory(parentOf(path));
}

Status syncDirectory(const std::string& path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) { return systemFailure("Não foi possível abrir a pasta", path); }
    // Alguns sistemas de arquivos nao aceitam fsync de pasta.
    bool ok = ::fsync(fd) == 0 || errno == EINVAL || errno == ENOTSUP || errno == EBADF;
    int error = errno;
    ::close(fd);
    if (!ok) {
        errno = error;
        return systemFailure("Não foi possível sincronizar a pasta", path);
    }
    return Status::success();
}

bool hasStableInodes(const std::string& path) {
    struct statfs info;
    if (::statfs(path.c_str(), &info) != 0) { return false; }
    switch ((uint32_t)info.f_type) {
    case 0x4d44u:           // vfat
    case 0x2011bab0u:       // exfat
    case 0x65735546u:       // fuse (exfat/ntfs em espaco de usuario)
        return false;
    default:
        return true;
    }
}

Status makeDirectories(const std::string& path) {
    if (path.empty()) { return Status::failure("Caminho de pasta vazio"); }
    for (size_t at = 1; at <= path.size(); ++at) {
        if (at != path.size() && path[at] != '/') { continue; }
        std::string prefix = path.substr(0, at);
        if (::mkdir(prefix.c_str(), 0755) != 0) {
            int error = errno;
            if (!isDirectory(prefix)) {
                errno = error;
                return systemFailure("Não foi possível criar a pasta", prefix);
            }
        }
    }
    return Status::success();
}

std::vector<std::string> listDirectories(const std::string& path) {
    std::vector<std::string> out;
    DIR* directory = ::opendir(path.c_str());
    if (!directory) { return out; }
    while (struct dirent* entry = ::readdir(directory)) {
        std::string name = entry->d_name;
        if (name.empty() || name[0] == '.') { continue; }
        if (entry->d_type == DT_DIR
            || ((entry->d_type == DT_UNKNOWN || entry->d_type == DT_LNK) && isDirectory(joinPath(path, name)))) {
            out.push_back(std::move(name));
        }
    }
    ::closedir(directory);
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        auto lower = [](char c) { return (unsigned char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); };
        bool less = std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
            [&](char x, char y) { return lower(x) < lower(y); });
        bool greater = std::lexicographical_compare(b.begin(), b.end(), a.begin(), a.end(),
            [&](char x, char y) { return lower(x) < lower(y); });
        return less || (!greater && a < b);
    });
    return out;
}

bool isPlainFileName(const std::string& name) {
    if (name.empty() || name == "." || name == "..") { return false; }
    return name.find_first_of(std::string("/\\\0", 3)) == std::string::npos;
}

std::string joinPath(const std::string& directory, const std::string& name) {
    if (directory.empty()) { return name; }
    return directory.back() == '/' ? directory + name : directory + "/" + name;
}

AppPaths resolveAppPaths(const std::string& executableDir) {
    bool rocknix = isDirectory("/storage");
    std::string home = environment("HOME");
    if (home.empty()) { home = "/tmp"; }

    auto choose = [&](const char* override, const char* onDevice, const char* xdg, const char* fallback) {
        std::string value = environment(override);
        if (!value.empty()) { return value; }
        if (rocknix) { return std::string(onDevice); }
        std::string base = environment(xdg);
        if (base.empty()) { base = joinPath(home, fallback); }
        return joinPath(base, "radiolog");
    };

    AppPaths paths;
    paths.dataDir = choose("RADIOLOG_DATA_DIR", "/storage/.config/radiolog", "XDG_CONFIG_HOME", ".config");
    paths.cacheDir = choose("RADIOLOG_CACHE_DIR", "/storage/.cache/radiolog", "XDG_CACHE_HOME", ".cache");
    paths.resourceDir = joinPath(executableDir.empty() ? "." : executableDir, "res");
    return paths;
}

}

#include "core/folder_watch.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

namespace radiolog {

struct FolderWatch::Impl {
    int fd = -1;
    bool pending = false;
    bool reported = false;
    bool stale = false;             // o kernel soltou a observacao
    std::string folder;
    dev_t device = 0;
    ino_t inode = 0;
    std::chrono::steady_clock::time_point last;

    void detach() {
        if (fd >= 0) { ::close(fd); }
        fd = -1;
        stale = false;
    }

    // Descritor novo: eventos da pasta anterior nao sobram.
    bool attach() {
        detach();
        struct stat info;
        if (::stat(folder.c_str(), &info) != 0) { return false; }
        fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (fd < 0) { return false; }
        uint32_t mask = IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE | IN_CLOSE_WRITE | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR;
        if (::inotify_add_watch(fd, folder.c_str(), mask) < 0) {
            detach();
            return false;
        }
        device = info.st_dev;
        inode = info.st_ino;
        return true;
    }
};

namespace {

    // Metadados ou audio (o audio pode terminar de ser copiado depois do JSON).
    bool relevant(const char* name, size_t length) {
        static const char* const extensions[] = { ".json", ".wav", ".mp3", ".flac" };
        for (const char* extension : extensions) {
            size_t n = std::strlen(extension);
            if (length > n && ::strncasecmp(name + length - n, extension, n) == 0) { return true; }
        }
        return false;
    }

}

FolderWatch::FolderWatch() : impl(new Impl) {}

FolderWatch::~FolderWatch() { impl->detach(); }

bool FolderWatch::watch(const std::string& folder) {
    impl->folder = folder;
    impl->pending = false;
    return impl->attach();
}

bool FolderWatch::changed() {
    if (impl->fd >= 0) {
        alignas(inotify_event) char buffer[4096];
        for (;;) {
            ssize_t got = ::read(impl->fd, buffer, sizeof(buffer));
            if (got < 0 && errno == EINTR) { continue; }
            if (got <= 0) { break; }
            for (ssize_t at = 0; at + (ssize_t)sizeof(inotify_event) <= got;) {
                inotify_event event;
                std::memcpy(&event, buffer + at, sizeof(event));
                const char* name = buffer + at + sizeof(event);
                size_t length = event.len ? ::strnlen(name, event.len) : 0;
                if (event.mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT | IN_IGNORED)) { impl->stale = true; }
                if (event.mask & IN_Q_OVERFLOW) { impl->pending = true; }
                else if (relevant(name, length)) { impl->pending = true; }
                at += (ssize_t)(sizeof(event) + event.len);
            }
        }
    }
    // Pasta que sumiu, voltou, ou outro cartao montado no mesmo caminho.
    if (!impl->folder.empty()) {
        struct stat info;
        bool present = ::stat(impl->folder.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
        if (impl->fd >= 0 && (impl->stale || !present || info.st_dev != impl->device || info.st_ino != impl->inode)) {
            impl->detach();
            impl->pending = true;
        }
        if (impl->fd < 0 && present && impl->attach()) { impl->pending = true; }
    }
    if (!impl->pending) { return false; }
    auto now = std::chrono::steady_clock::now();
    if (impl->reported && now - impl->last < std::chrono::seconds(2)) { return false; }
    impl->pending = false;
    impl->reported = true;
    impl->last = now;
    return true;
}

}

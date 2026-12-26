#include "core/folder_watch.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <sys/inotify.h>
#include <unistd.h>

namespace radiolog {

struct FolderWatch::Impl {
    int fd = -1;
    bool pending = false;
    bool reported = false;
    std::chrono::steady_clock::time_point last;
};

FolderWatch::FolderWatch() : impl(new Impl) {}

FolderWatch::~FolderWatch() {
    if (impl->fd >= 0) { ::close(impl->fd); }
}

bool FolderWatch::watch(const std::string& folder) {
    // Descritor novo: eventos da pasta anterior nao sobram.
    if (impl->fd >= 0) { ::close(impl->fd); }
    impl->pending = false;
    impl->fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (impl->fd < 0) { return false; }
    uint32_t mask = IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE | IN_CLOSE_WRITE | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR;
    if (::inotify_add_watch(impl->fd, folder.c_str(), mask) < 0) {
        ::close(impl->fd);
        impl->fd = -1;
        return false;
    }
    return true;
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
                if (event.mask & (IN_Q_OVERFLOW | IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT)) { impl->pending = true; }
                else if (length >= 5 && std::memcmp(name + length - 5, ".json", 5) == 0) { impl->pending = true; }
                at += (ssize_t)(sizeof(event) + event.len);
            }
        }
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

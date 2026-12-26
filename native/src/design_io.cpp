#include "design_io.hpp"
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <memory>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace shipyard::design_io {
namespace fs=std::filesystem;
namespace {
bool valid(const fs::path& path) {
    return path.has_filename() && path.native().find(fs::path::value_type{})==fs::path::string_type::npos;
}

// Inspect the open file itself. A directory entry can change between the
// library scan and a click, and a dropped pipe must never stall the game.
std::FILE* openRegular(const fs::path& path,uintmax_t& size) {
#ifdef _WIN32
    HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (h==INVALID_HANDLE_VALUE) return nullptr;
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(h)!=FILE_TYPE_DISK || !GetFileInformationByHandle(h,&info) ||
        (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) {
        CloseHandle(h);
        return nullptr;
    }
    size=(uintmax_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    const int fd=_open_osfhandle(reinterpret_cast<intptr_t>(h),_O_RDONLY|_O_BINARY);
    if (fd<0) { CloseHandle(h); return nullptr; }
    auto* in=_fdopen(fd,"rb");
    if (!in) _close(fd);
#else
    const int fd=::open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if (fd<0) return nullptr;
    struct stat info{};
    if (fstat(fd,&info)!=0 || !S_ISREG(info.st_mode)) {
        ::close(fd);
        return nullptr;
    }
    size=uintmax_t(info.st_size);
    auto* in=fdopen(fd,"rb");
    if (!in) ::close(fd);
#endif
    return in;
}

bool flush(std::FILE* out) {
    if (std::fflush(out)!=0) return false;
#ifdef _WIN32
    return FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(out))))!=0;
#else
    return fsync(fileno(out))==0;
#endif
}

#ifndef _WIN32
// Publish only complete files, without overwriting a concurrent export.
bool publishNew(const fs::path& stage,const fs::path& path) {
#if defined(__linux__) && defined(RENAME_NOREPLACE)
    if (renameat2(AT_FDCWD,stage.c_str(),AT_FDCWD,path.c_str(),RENAME_NOREPLACE)==0) return true;
    if (errno!=ENOSYS && errno!=EINVAL && errno!=EOPNOTSUPP) return false;
#endif
    if (::link(stage.c_str(),path.c_str())!=0) return false;
    ::unlink(stage.c_str());
    return true;
}
#endif

bool publish(const fs::path& stage,const fs::path& path,bool replace,bool durable) {
#ifdef _WIN32
    DWORD flags=replace ? MOVEFILE_REPLACE_EXISTING : 0;
    if (durable) flags|=MOVEFILE_WRITE_THROUGH;
    return MoveFileExW(stage.c_str(),path.c_str(),flags)!=0;
#else
    if (replace) {
        if (std::rename(stage.c_str(),path.c_str())!=0) return false;
    } else if (!publishNew(stage,path)) return false;
    if (!durable) return true;
    const auto dir=path.parent_path();
    const int fd=::open(dir.empty() ? "." : dir.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if (fd<0) return false;
    // Some filesystems do not implement directory sync.
    const bool synced=fsync(fd)==0 || errno==EINVAL || errno==ENOTSUP;
    ::close(fd);
    return synced;
#endif
}
} // namespace

bool readPrefix(const fs::path& path,std::string& bytes,std::size_t length,std::size_t limit) {
    if (!valid(path) || !length) return false;
    uintmax_t size=0;
    auto closeFile=[](std::FILE* f){std::fclose(f);};
    std::unique_ptr<std::FILE,decltype(closeFile)> in(openRegular(path,size),closeFile);
    if (!in || !size || size>limit) return false;
    std::string copy(std::min(size_t(size),length),'\0');
    if (std::fread(copy.data(),1,copy.size(),in.get())!=copy.size() ||
        (size<=length && std::fgetc(in.get())!=EOF) || std::ferror(in.get())) return false;
    bytes.swap(copy);
    return true;
}

bool read(const fs::path& path,std::string& bytes,std::size_t limit) {
    return readPrefix(path,bytes,limit,limit);
}

bool write(const fs::path& path,std::string_view bytes,bool replace,std::size_t limit,bool durable) {
    if (!valid(path) || bytes.empty() || bytes.size()>limit) return false;
    std::error_code ec;
    const auto status=fs::symlink_status(path,ec);
    if (status.type()==fs::file_type::not_found) replace=false;
    else if (ec || !replace || !fs::is_regular_file(status)) return false;
#ifdef _WIN32
    if (replace && (GetFileAttributesW(path.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
#endif

    // The staging file shares the destination filesystem and is created
    // exclusively, so even concurrent exports cannot reuse another writer's data.
    static std::atomic<uint64_t> next{uint64_t(std::chrono::steady_clock::now().time_since_epoch().count())};
    fs::path stage;
    std::FILE* out=nullptr;
    for (int i=0;i<8 && !out;++i) {
        stage=path.parent_path()/(".design-"+std::to_string(next++)+".tmp");
#ifdef _WIN32
        out=_wfopen(stage.c_str(),L"wbx");
#else
        out=std::fopen(stage.c_str(),"wbx");
#endif
        if (!out && errno!=EEXIST) return false;
    }
    if (!out) return false;
    const bool complete=std::fwrite(bytes.data(),1,bytes.size(),out)==bytes.size() &&
                        !std::ferror(out) && (!durable || flush(out));
    if (std::fclose(out)==0 && complete && publish(stage,path,replace,durable)) return true;
    fs::remove(stage,ec);
    return false;
}
} // namespace shipyard::design_io

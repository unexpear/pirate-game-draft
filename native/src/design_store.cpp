#include "design_store.hpp"
#include "design_io.hpp"

#include <algorithm>
#include <utility>

namespace shipyard {
namespace {
namespace fs=std::filesystem;
constexpr size_t maxName=32;
constexpr std::string_view prefix="design-";
constexpr std::string_view suffix=".saildesign";

// Hex makes even slashes and platform-reserved names ordinary filename
// characters. Encode in one case so case-insensitive disks keep A and a.
std::string filename(std::string_view name) {
    constexpr char hex[]="0123456789abcdef";
    std::string file(prefix);
    for (unsigned char c:name) {
        file+=hex[c>>4];
        file+=hex[c&15];
    }
    file+=suffix;
    return file;
}

std::string displayName(const fs::path& path) {
    // Inspect native characters directly so unrelated non-ASCII paths do
    // not require a conversion through the current Windows code page.
    const auto file=path.filename().native();
    constexpr size_t fixed=prefix.size()+suffix.size();
    if (file.size()<=fixed || file.size()>fixed+2*maxName || (file.size()-fixed)%2 ||
        !std::equal(prefix.begin(),prefix.end(),file.begin()) ||
        !std::equal(suffix.rbegin(),suffix.rend(),file.rbegin())) return {};
    auto digit=[](fs::path::value_type c) {
        if (c>='0' && c<='9') return int(c-'0');
        if (c>='a' && c<='f') return int(c-'a'+10);
        return -1;
    };
    std::string name;
    for (size_t i=prefix.size();i<file.size()-suffix.size();i+=2) {
        const int high=digit(file[i]),low=digit(file[i+1]);
        if (high<0 || low<0) return {};
        name+=char(high*16+low);
    }
    return DesignStore::validName(name) ? name : std::string{};
}

fs::file_type typeOf(const fs::path& path) {
    if (path.empty() || path.native().find(fs::path::value_type{})!=fs::path::string_type::npos)
        return fs::file_type::none;
    std::error_code error;
    const auto status=fs::symlink_status(path,error);
    if (error==std::errc::no_such_file_or_directory) return fs::file_type::not_found;
    return error ? fs::file_type::none : status.type();
}
} // namespace

DesignStore::DesignStore(fs::path directory):directory_(std::move(directory)) {
    // A trailing separator would make symlink_status follow a directory link.
    while (directory_.has_relative_path() && directory_!="." &&
           (!directory_.has_filename() || directory_.filename()=="."))
        directory_=directory_.parent_path();
}

bool DesignStore::validName(std::string_view name) {
    return !name.empty() && name.size()<=maxName && name.front()!=' ' && name.back()!=' ' &&
        std::all_of(name.begin(),name.end(),[](unsigned char c){return c>=32 && c<=126;});
}

bool DesignStore::list(std::vector<std::string>& names) const {
    const auto type=typeOf(directory_);
    if (type==fs::file_type::not_found) {
        names.clear();
        return true;
    }
    if (type!=fs::file_type::directory) return false;
    std::vector<std::string> found;
    std::error_code error;
    for (fs::directory_iterator it(directory_,error),end;!error && it!=end;it.increment(error)) {
        auto name=displayName(it->path());
        if (name.empty()) continue;
        const auto entry=typeOf(it->path());
        if (entry==fs::file_type::none) return false;
        if (entry==fs::file_type::regular) found.push_back(std::move(name));
    }
    if (error) return false;
    std::sort(found.begin(),found.end());
    names.swap(found);
    return true;
}

bool DesignStore::read(std::string_view name,std::string& bytes) const {
    return validName(name) && typeOf(directory_)==fs::file_type::directory &&
           design_io::read(directory_/filename(name),bytes);
}

bool DesignStore::save(std::string_view name,std::string_view bytes,bool replace) const {
    if (!validName(name) || bytes.empty() || bytes.size()>design_io::maxBytes) return false;
    auto type=typeOf(directory_);
    if (type==fs::file_type::not_found) {
        std::error_code error;
        fs::create_directories(directory_,error);
        if (error) return false;
        type=typeOf(directory_);
    }
    return type==fs::file_type::directory &&
           design_io::write(directory_/filename(name),bytes,replace,design_io::maxBytes,true);
}

bool DesignStore::erase(std::string_view name) const {
    if (!validName(name) || typeOf(directory_)!=fs::file_type::directory) return false;
    const auto file=directory_/filename(name);
    if (typeOf(file)!=fs::file_type::regular) return false;
    std::error_code error;
    return fs::remove(file,error);
}

} // namespace shipyard

#include "save_slots.hpp"
#include "design_io.hpp"

#include <algorithm>
#include <chrono>
#include <limits>
#include <mutex>
#include <utility>

namespace shipyard {
namespace {
namespace fs=std::filesystem;
using Entry=SaveSlots::Entry;

// Fixed-size, independently checksummed header. Integers are little-endian
// on disk, with no compiler padding or host-specific time_t layout.
constexpr std::string_view magic="SEADRFT1";
constexpr size_t maxLabel=128;
constexpr size_t headerSize=magic.size()+6*8+maxLabel+8;
constexpr size_t maxPayload=SaveSlots::maxPayload;
constexpr size_t maxFile=headerSize+maxPayload;

bool validLabel(std::string_view text) {
    return text.size()<=maxLabel && std::none_of(text.begin(),text.end(),
        [](unsigned char c){return c<32 || c==127;});
}

// FNV-1a detects accidental corruption, including same-length damage.
uint64_t checksum(std::string_view bytes) {
    uint64_t sum=14695981039346656037ull;
    for (unsigned char c:bytes) sum=(sum^c)*1099511628211ull;
    return sum;
}

void appendNumber(std::string& bytes,uint64_t n) {
    for (int i=0;i<8;++i,n>>=8) bytes+=char(n&255);
}

std::string pack(const Entry& entry,std::string_view payload) {
    std::string bytes;
    bytes.reserve(headerSize+payload.size());
    bytes+=magic;
    appendNumber(bytes,entry.slot);
    appendNumber(bytes,entry.generation);
    appendNumber(bytes,entry.timestamp);
    appendNumber(bytes,payload.size());
    appendNumber(bytes,checksum(payload));
    appendNumber(bytes,entry.label.size());
    bytes+=entry.label;
    bytes.resize(headerSize-8,'\0');
    appendNumber(bytes,checksum(bytes));
    bytes+=payload;
    return bytes;
}

struct Header {
    Entry entry;
    uint64_t payloadHash=0;

    bool parse(std::string_view bytes,uintmax_t fileSize) {
        if (bytes.size()!=headerSize || !bytes.starts_with(magic)) return false;
        const auto expected=checksum(bytes.substr(0,headerSize-8));
        bytes.remove_prefix(magic.size());
        auto number=[&] {
            uint64_t n=0;
            for (int i=0;i<8;++i) n|=uint64_t(uint8_t(bytes[i]))<<(8*i);
            bytes.remove_prefix(8);
            return n;
        };
        const auto slot=number(),generation=number(),timestamp=number(),size=number();
        payloadHash=number();
        const auto length=number();
        if (slot>SaveSlots::manualCount || !generation || generation>std::numeric_limits<int>::max() ||
            timestamp>uint64_t(std::numeric_limits<int64_t>::max()) || length>maxLabel ||
            !size || size>maxPayload || fileSize!=headerSize+size) return false;
        const auto label=bytes.substr(0,length);
        bytes.remove_prefix(maxLabel);
        if (number()!=expected || !validLabel(label)) return false;
        entry={int(slot),int(generation),std::string(label),int64_t(timestamp)};
        return true;
    }
};

fs::path filename(const Entry& entry) {
    return "draft-"+std::to_string(entry.slot)+"-"+std::to_string(entry.generation)+".save";
}

fs::file_type fileType(const fs::path& path) {
    if (path.empty() || path.native().find(fs::path::value_type{})!=fs::path::string_type::npos)
        return fs::file_type::none;
    std::error_code ec;
    const auto status=fs::symlink_status(path,ec);
    if (ec==std::errc::no_such_file_or_directory) return fs::file_type::not_found;
    return ec ? fs::file_type::none : status.type();
}

enum class State { Good, Damaged, Unavailable };

State verify(const fs::path& path,const Entry& entry,std::string& bytes) {
    Header header;
    if (!design_io::read(path,bytes,maxFile) ||
        !header.parse(std::string_view(bytes).substr(0,headerSize),bytes.size()) ||
        header.entry!=entry) return State::Unavailable;
    return checksum(std::string_view(bytes).substr(headerSize))==header.payloadHash ?
           State::Good : State::Damaged;
}
} // namespace

SaveSlots::SaveSlots(fs::path directory):directory_(std::move(directory)) {
    while (directory_.has_relative_path() && directory_!="." &&
           (!directory_.has_filename() || directory_.filename()=="."))
        directory_=directory_.parent_path();
}

bool SaveSlots::list(std::vector<Entry>& entries) const {
    const auto type=fileType(directory_);
    if (type==fs::file_type::not_found) {
        entries.clear();
        return true;
    }
    if (type!=fs::file_type::directory) return false;
    std::vector<Entry> found;
    std::error_code ec;
    for (fs::directory_iterator it(directory_,ec),end;!ec && it!=end;it.increment(ec)) {
        const auto& path=it->path();
        if (path.extension()!=".save" || fileType(path)!=fs::file_type::regular) continue;
        Header header;
        std::string bytes;
        std::error_code sizeError;
        const auto size=fs::file_size(path,sizeError);
        if (!sizeError && design_io::readPrefix(path,bytes,headerSize,maxFile) &&
            header.parse(bytes,size) && path.filename()==filename(header.entry))
            found.push_back(std::move(header.entry));
    }
    if (ec) return false;
    // Generations increase across all slots, even if several saves share
    // one timestamp or the user changes the system clock.
    std::sort(found.begin(),found.end(),[](const Entry& a,const Entry& b) {
        if (a.generation!=b.generation) return a.generation>b.generation;
        if (a.timestamp!=b.timestamp) return a.timestamp>b.timestamp;
        return a.slot<b.slot;
    });
    entries.swap(found);
    return true;
}

bool SaveSlots::read(const Entry& entry,std::string& payload) const {
    if (entry.slot<0 || entry.slot>manualCount || entry.generation<=0 ||
        fileType(directory_)!=fs::file_type::directory) return false;
    std::string bytes;
    if (verify(directory_/filename(entry),entry,bytes)!=State::Good) return false;
    bytes.erase(0,headerSize);
    payload.swap(bytes);
    return true;
}

bool SaveSlots::write(int slot,std::string_view label,std::string_view payload) {
    if (slot<0 || slot>manualCount || !validLabel(label) ||
        payload.empty() || payload.size()>maxPayload) return false;
    static std::mutex writers;
    std::lock_guard guard(writers);
    std::error_code ec;
    if (fileType(directory_)==fs::file_type::not_found) {
        fs::create_directories(directory_,ec);
        if (ec) return false;
    }
    std::vector<Entry> previous;
    if (!list(previous)) return false;
    using namespace std::chrono;
    Entry next{slot,previous.empty() ? 0 : previous.front().generation,std::string(label),
               duration_cast<seconds>(system_clock::now().time_since_epoch()).count()};
    // Never reuse a damaged file's name. A concurrent writer from another
    // process also cannot overwrite a slot that has already been committed.
    fs::path path;
    for (;;) {
        if (next.generation==std::numeric_limits<int>::max()) return false;
        ++next.generation;
        path=directory_/filename(next);
        const auto type=fileType(path);
        if (type==fs::file_type::none) return false;
        if (type==fs::file_type::not_found) break;
    }
    if (!design_io::write(path,pack(next,payload),false,maxFile,true)) return false;

    // Prune only after durable publication. A broken newer payload must
    // not displace the last known-good backup. Leave I/O failures alone.
    int backups=slot==0 ? 2 : 1;
    for (const auto& entry:previous) {
        if (entry.slot!=slot) continue;
        const auto old=directory_/filename(entry);
        if (backups>0) {
            std::string bytes;
            const auto state=verify(old,entry,bytes);
            if (state==State::Unavailable) continue;
            if (state==State::Good) {
                --backups;
                continue;
            }
        }
        if (fileType(old)==fs::file_type::regular) fs::remove(old,ec);
    }
    return true;
}

} // namespace shipyard

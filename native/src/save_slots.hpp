#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace shipyard {

// Editor drafts only. Slot 0 is autosave, 1..manualCount are manual.
class SaveSlots {
public:
    explicit SaveSlots(std::filesystem::path directory);
    static constexpr int manualCount=3;
    static constexpr size_t maxPayload=256*1024*1024; // Includes the entire editor history.
    struct Entry {
        int slot=0;
        int generation=0;
        std::string label;
        std::int64_t timestamp=0; // Unix seconds
        bool operator==(const Entry&) const=default;
    };

    // Listing checks the header and file length. Reading also verifies
    // the payload, so recovery can try earlier entries in the same slot.
    bool list(std::vector<Entry>& entries) const;
    bool write(int slot,std::string_view label,std::string_view payload);
    bool read(const Entry& entry,std::string& payload) const;

private:
    std::filesystem::path directory_;
};

} // namespace shipyard

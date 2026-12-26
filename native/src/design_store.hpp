#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace shipyard {

// A local library of reusable designs. Display names are case-sensitive
// and independent of the host filesystem's filename rules.
struct DesignStore {
    explicit DesignStore(std::filesystem::path directory);
    static bool validName(std::string_view name);
    bool list(std::vector<std::string>& names) const;
    bool read(std::string_view name,std::string& bytes) const;
    bool save(std::string_view name,std::string_view bytes,bool replace=false) const;
    bool erase(std::string_view name) const;

private:
    std::filesystem::path directory_;
};

} // namespace shipyard

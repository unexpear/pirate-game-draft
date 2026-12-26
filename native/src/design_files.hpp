#pragma once
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace shipyard {
struct DesignRequest;

// One pending operation at a time. Only poll() reads or writes the chosen
// file. The caller validates imported bytes before adding a library item.
struct DesignFiles {
    struct Result {
        enum class Kind { Imported, Exported, Error, Cancelled };
        Kind kind;
        std::string name,bytes,message;
    };

    bool busy() const { return bool(request); }
    static bool matches(const char* path);
    void open();
    void save(std::string_view name,std::string bytes);
    // A manually entered path has no native overwrite confirmation.
    void saveNew(const char* path,std::string bytes);
    void drop(const char* path);
    std::optional<Result> poll();
private:
    std::shared_ptr<DesignRequest> request;
};
} // namespace shipyard

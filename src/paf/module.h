#pragma once

#include "paf/export.h"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace platform {
class Library;
class PathResolver;
}  // namespace platform

namespace paf {

// One loaded .sprx. Its module_start receives a pointer to this object and
// registers interfaces on it. vsh.elf: SetInterface 0x3687B4.
class PAF_API Module {
public:
    ~Module();
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;

    const std::string& path() const { return path_; }
    void SetInterface(int id, void* table);
    void* GetInterface(int id) const;  // null if not registered

    // For plugins: loads through the shell's table. See ModuleTable::Load.
    static std::shared_ptr<Module> Load(std::string_view path);

private:
    friend class ModuleTable;
    explicit Module(std::string path);

    std::string path_;
    std::map<int, void*> interfaces_;
    std::unique_ptr<platform::Library> library_;
};

// Modules keyed by firmware path. Loading a path twice shares one module, and
// the last owner to let go stops and unloads it. vsh.elf: 0x369678.
class PAF_API ModuleTable {
public:
    explicit ModuleTable(const platform::PathResolver& resolver);
    ~ModuleTable();
    ModuleTable(const ModuleTable&) = delete;
    ModuleTable& operator=(const ModuleTable&) = delete;

    // Null if the module is missing or refuses to start; the reason is logged.
    std::shared_ptr<Module> Load(std::string_view path);

private:
    const platform::PathResolver& resolver_;
    std::mutex mutex_;
    std::map<std::string, std::weak_ptr<Module>, std::less<>> modules_;
};

// Every plugin exports these two, as on the console. `argp` points to a
// paf::Module*.
using ModuleStart = int (*)(std::size_t args, void* argp);
using ModuleStop = int (*)();

}  // namespace paf

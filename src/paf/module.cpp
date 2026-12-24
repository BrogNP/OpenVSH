#include "paf/module.h"

#include "paf/log.h"
#include "platform/library.h"
#include "platform/path_resolver.h"

#include <filesystem>

namespace paf {
namespace {

ModuleTable* g_modules = nullptr;

}  // namespace

Module::Module(std::string path) : path_(std::move(path)) {}

Module::~Module() {
    if (!library_) return;
    if (const auto stop = reinterpret_cast<ModuleStop>(library_->Symbol("module_stop"))) stop();
}

void Module::SetInterface(int id, void* table) { interfaces_[id] = table; }

void* Module::GetInterface(int id) const {
    const auto found = interfaces_.find(id);
    return found == interfaces_.end() ? nullptr : found->second;
}

std::shared_ptr<Module> Module::Load(std::string_view path) {
    return g_modules ? g_modules->Load(path) : nullptr;
}

ModuleTable::ModuleTable(const platform::PathResolver& resolver) : resolver_(resolver) {
    g_modules = this;
}

ModuleTable::~ModuleTable() { g_modules = nullptr; }

std::shared_ptr<Module> ModuleTable::Load(std::string_view path) {
    const std::lock_guard lock(mutex_);
    if (const auto found = modules_.find(path); found != modules_.end()) {
        if (auto module = found->second.lock()) return module;
    }

    const auto native = resolver_.Module(path);
    if (!native) {
        Log("load {} failed: not a firmware module path", path);
        return nullptr;
    }
    if (!std::filesystem::exists(*native)) {
        Log("load {} failed: not implemented yet ({} is missing)", path, native->string());
        return nullptr;
    }
    auto library = platform::Library::Open(*native);
    if (!library) {
        Log("load {} failed: {}", path, library.error());
        return nullptr;
    }
    const auto start = reinterpret_cast<ModuleStart>(library->Symbol("module_start"));
    if (!start) {
        Log("load {} failed: no module_start", path);
        return nullptr;
    }

    std::shared_ptr<Module> module(new Module(std::string(path)));
    Module* argument = module.get();
    if (const int result = start(sizeof(argument), &argument); result != 0) {
        Log("load {} failed: module_start returned {}", path, result);
        return nullptr;
    }
    // Only a module that started gets a library, so only it is ever stopped.
    module->library_ = std::make_unique<platform::Library>(std::move(*library));
    modules_[std::string(path)] = module;
    return module;
}

}  // namespace paf

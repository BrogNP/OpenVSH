#pragma once

#include <memory>
#include <string_view>

namespace paf_ext {

// A sound file that is playing, once and at full volume. Destroying it cuts it
// off. Stands in for the PhMicon widget, which can also show video.
class Micon {
public:
    virtual ~Micon() = default;
};

// What paf_ext.sprx offers other modules, as interface 1 of the module. The
// firmware exports the classes instead.
inline constexpr int kInterface = 1;
struct Interface {
    // Null, with the reason logged, if the file cannot be played. AC-3 only.
    std::unique_ptr<Micon> (*play)(std::string_view firmware_path);
};

}  // namespace paf_ext

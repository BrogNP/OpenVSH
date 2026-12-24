#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xmbml {

// One <Item> or <Query> of a view, in document order.
struct Entry {
    enum class Kind { Item, Query } kind;
    std::string type;  // the class attribute without its "type:" prefix
    std::string key;
    std::string attr;
    std::string src;  // queries only: "#view" in the same file, or a provider's URL
};

struct View {
    std::string id;
    // <Table key> of <Pair key><String>.
    std::map<std::string, std::map<std::string, std::string>, std::less<>> attributes;
    std::vector<Entry> entries;
};

// The files in /dev_flash/vsh/resource/explore/xmb, which describe categories.
class Document {
public:
    // Like the firmware, ignores text between elements: category_sysconf.xml
    // has some by mistake.
    static std::expected<Document, std::string> Parse(std::span<const std::uint8_t> file);

    const View* Find(std::string_view id) const;  // or null
    const std::vector<View>& views() const { return views_; }

private:
    std::vector<View> views_;
};

}  // namespace xmbml

#include "xmbml/xmbml.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace xmbml {
namespace {

constexpr std::string_view kSpace = " \t\r\n";

struct Tag {
    std::string_view name;  // without the slash
    bool closes = false;    // </name>
    bool empty = false;     // <name/>
    std::map<std::string, std::string, std::less<>> attributes;

    std::string Get(std::string_view key) const {
        const auto found = attributes.find(key);
        return found == attributes.end() ? std::string() : found->second;
    }
};

std::string Unescape(std::string_view text) {
    static constexpr std::pair<std::string_view, char> kEntities[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
    std::string out;
    while (!text.empty()) {
        const auto entity = std::ranges::find_if(
            kEntities, [&](const auto& e) { return text.starts_with(e.first); });
        if (entity == std::end(kEntities)) {
            // Provider URLs in these files contain bare ampersands.
            out += text.front();
            text.remove_prefix(1);
        } else {
            out += entity->second;
            text.remove_prefix(entity->first.size());
        }
    }
    return out;
}

// Enough XML for these files: elements, attributes, comments and text.
class Reader {
public:
    explicit Reader(std::string_view text) : rest_(text) {}

    // The next element tag; false at the end. `text` gets what came before it.
    bool Next(Tag& tag, std::string& text) {
        text.clear();
        for (;;) {
            const std::size_t open = rest_.find('<');
            text += Unescape(rest_.substr(0, open));
            if (open == std::string_view::npos) return false;
            rest_.remove_prefix(open);
            if (rest_.starts_with("<!--")) {
                Skip("-->");
            } else if (rest_.starts_with("<?")) {
                Skip("?>");
            } else if (rest_.starts_with("<!")) {
                Skip(">");
            } else {
                break;
            }
        }
        rest_.remove_prefix(1);
        tag = {};
        if (rest_.starts_with('/')) {
            tag.closes = true;
            rest_.remove_prefix(1);
        }
        tag.name = Take(rest_.find_first_of(" \t\r\n/>"));
        for (;;) {
            SkipSpace();
            if (rest_.starts_with("/>")) {
                tag.empty = true;
                rest_.remove_prefix(2);
                return true;
            }
            if (rest_.starts_with('>')) {
                rest_.remove_prefix(1);
                return true;
            }
            const std::string_view name = Take(rest_.find_first_of(" \t\r\n=/>"));
            SkipSpace();
            if (name.empty() || !rest_.starts_with('=')) throw std::runtime_error("bad attribute");
            rest_.remove_prefix(1);
            SkipSpace();
            if (rest_.empty() || (rest_[0] != '"' && rest_[0] != '\'')) {
                throw std::runtime_error("bad attribute value");
            }
            const char quote = rest_[0];
            rest_.remove_prefix(1);
            tag.attributes[std::string(name)] = Unescape(Take(rest_.find(quote)));
            rest_.remove_prefix(1);
        }
    }

private:
    std::string_view Take(std::size_t length) {
        if (length == std::string_view::npos) throw std::runtime_error("unexpected end");
        const std::string_view taken = rest_.substr(0, length);
        rest_.remove_prefix(length);
        return taken;
    }
    void Skip(std::string_view end) {
        Take(rest_.find(end));
        rest_.remove_prefix(end.size());
    }
    void SkipSpace() {
        const std::size_t next = rest_.find_first_not_of(kSpace);
        rest_.remove_prefix(next == std::string_view::npos ? rest_.size() : next);
    }

    std::string_view rest_;
};

}  // namespace

std::expected<Document, std::string> Document::Parse(std::span<const std::uint8_t> file) try {
    Document document;
    Reader reader({reinterpret_cast<const char*>(file.data()), file.size()});
    std::vector<std::string> open;
    View* view = nullptr;
    std::map<std::string, std::string>* table = nullptr;
    std::string pair;
    Tag tag;
    std::string text;
    while (reader.Next(tag, text)) {
        if (tag.closes) {
            if (open.empty() || open.back() != tag.name) {
                return std::unexpected(std::format("unexpected </{}>", tag.name));
            }
            if (tag.name == "String" && table && !pair.empty()) (*table)[pair] = text;
            if (tag.name == "Pair") pair.clear();
            if (tag.name == "Table") table = nullptr;
            if (tag.name == "View") view = nullptr;
            open.pop_back();
            continue;
        }
        const bool item = tag.name == "Item";
        if (tag.name == "View") {
            document.views_.emplace_back().id = tag.Get("id");
            view = tag.empty ? nullptr : &document.views_.back();
        } else if (view && tag.name == "Table" && !tag.empty) {
            table = &view->attributes[tag.Get("key")];
        } else if (table && tag.name == "Pair") {
            pair = tag.Get("key");
        } else if (view && (item || tag.name == "Query")) {
            std::string type = tag.Get("class");
            if (type.starts_with("type:")) type.erase(0, 5);
            view->entries.push_back({item ? Entry::Kind::Item : Entry::Kind::Query,
                                     std::move(type), tag.Get("key"), tag.Get("attr"),
                                     tag.Get("src")});
        }
        if (!tag.empty) open.emplace_back(tag.name);
    }
    if (!open.empty()) return std::unexpected(std::format("<{}> is never closed", open.back()));
    return document;
} catch (const std::runtime_error& error) {
    return std::unexpected(std::string(error.what()));
}

const View* Document::Find(std::string_view id) const {
    const auto found = std::ranges::find(views_, id, &View::id);
    return found == views_.end() ? nullptr : &*found;
}

}  // namespace xmbml

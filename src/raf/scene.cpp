#include "raf/scene.h"

#include <zlib.h>

#include <algorithm>
#include <bit>
#include <format>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace raf {
namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr std::size_t kMaxInflated = 256u << 20;
constexpr std::size_t kPlaneSize = 708;  // plane.edge, the one model there is

[[noreturn]] void Fail(std::string_view why) { throw std::runtime_error(std::string(why)); }

Bytes Slice(Bytes data, std::size_t offset, std::size_t size) {
    if (offset > data.size() || data.size() - offset < size) Fail("the scene is cut short");
    return data.subspan(offset, size);
}

std::uint32_t Be32(Bytes data, std::size_t offset) {
    const Bytes b = Slice(data, offset, 4);
    return std::uint32_t{b[0]} << 24 | b[1] << 16 | b[2] << 8 | b[3];
}

std::uint32_t Le32(Bytes data, std::size_t offset) {
    const Bytes b = Slice(data, offset, 4);
    return b[0] | b[1] << 8 | b[2] << 16 | std::uint32_t{b[3]} << 24;
}

std::string_view String(Bytes table, std::size_t offset) {
    if (offset > table.size()) Fail("the scene is cut short");
    const Bytes rest = table.subspan(offset);
    const auto end = std::ranges::find(rest, std::uint8_t{0});
    return {reinterpret_cast<const char*>(rest.data()),
            static_cast<std::size_t>(end - rest.begin())};
}

struct Element {
    enum Type { Int = 1, Float = 2, Text = 3, Floats = 5, File = 6, Id = 7, Reference = 8 };
    struct Attribute {
        std::string_view name;
        std::uint32_t type = 0;
        std::uint32_t word = 0;
        std::string_view text;       // Text, Id and Reference
        std::vector<float> numbers;  // Floats
        Bytes file;
    };
    std::string_view name;
    std::vector<Attribute> attributes;
    std::int32_t next = -1, first = -1;

    const Attribute* Get(std::string_view key, std::uint32_t type) const {
        const auto found = std::ranges::find(attributes, key, &Attribute::name);
        return found != attributes.end() && found->type == type ? &*found : nullptr;
    }
    std::string_view id() const {
        const Attribute* const id = Get("id", Id);
        return id ? id->text : std::string_view{};
    }
    std::string_view ReferenceTo(std::string_view key) const {
        const Attribute* const reference = Get(key, Reference);
        if (!reference) Fail(std::format("a {} has no {}", name, key));
        return reference->text;
    }
    template <std::size_t N>
    void Read(std::string_view key, std::array<float, N>& out) const {
        const Attribute* const value = Get(key, Floats);
        if (!value) return;
        if (value->numbers.size() != N) Fail(std::format("a {} has an odd {}", name, key));
        std::ranges::copy(value->numbers, out.begin());
    }
    void Read(std::string_view key, float& out) const {
        if (const Attribute* const value = Get(key, Float)) out = std::bit_cast<float>(value->word);
    }
};

// The document inside: seven-word elements, each followed by its attributes.
class Document {
public:
    explicit Document(Bytes data) {
        if (String(Slice(data, 0, 4), 0) != "RAFO") Fail("not a RAF document");
        const auto section = [&](std::size_t index) {
            return Slice(data, Be32(data, 8 + index * 8), Be32(data, 12 + index * 8));
        };
        tree_ = section(0);
        ids_ = section(1);
        strings_ = section(2);
        floats_ = section(4);
        files_ = section(5);
    }

    Element At(std::size_t at) const {
        Element element;
        element.name = String(strings_, Be32(tree_, at));
        const std::uint32_t count = Be32(tree_, at + 4);
        element.next = static_cast<std::int32_t>(Be32(tree_, at + 16));
        element.first = static_cast<std::int32_t>(Be32(tree_, at + 20));
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::size_t a = at + 28 + std::size_t{16} * i;
            Element::Attribute attribute;
            attribute.name = String(strings_, Be32(tree_, a));
            attribute.type = Be32(tree_, a + 4);
            attribute.word = Be32(tree_, a + 8);
            const std::uint32_t size = Be32(tree_, a + 12);
            switch (attribute.type) {
                case Element::Text: attribute.text = String(strings_, attribute.word); break;
                case Element::Floats:
                    for (std::uint32_t k = 0; k < size; ++k) {
                        attribute.numbers.push_back(std::bit_cast<float>(
                            Be32(floats_, (std::size_t{attribute.word} + k) * 4)));
                    }
                    break;
                case Element::File: attribute.file = Slice(files_, attribute.word, size); break;
                case Element::Id:
                case Element::Reference:
                    attribute.text = String(ids_, std::size_t{attribute.word} + 4);
                    break;
                default: break;
            }
            element.attributes.push_back(std::move(attribute));
        }
        return element;
    }

    std::vector<Element> Children(const Element& parent) const {
        std::vector<Element> children;
        for (std::int32_t at = parent.first;
             at >= 0 && static_cast<std::size_t>(at) < tree_.size(); at = children.back().next) {
            if (children.size() == 4096) Fail("the scene's tree loops");
            children.push_back(At(static_cast<std::size_t>(at)));
        }
        return children;
    }

private:
    Bytes tree_, ids_, strings_, floats_, files_;
};

const Element& ById(const std::vector<Element>& elements, std::string_view id) {
    const auto found = std::ranges::find_if(elements, [&](const Element& e) { return e.id() == id; });
    if (found == elements.end()) Fail(std::format("the scene has no {}", id));
    return *found;
}

const Element& ByName(const std::vector<Element>& elements, std::string_view name) {
    const auto found = std::ranges::find(elements, name, &Element::name);
    if (found == elements.end()) Fail(std::format("the scene has no {}", name));
    return *found;
}

// A GTF with one uncompressed 8-bit texture. Every level has the same pitch.
Texture ReadGtf(Bytes file) {
    const std::uint32_t offset = Be32(file, 16);
    const Bytes data = Slice(file, offset, Be32(file, 20));
    const Bytes info = Slice(file, 24, 24);
    if (Be32(file, 8) != 1 || info[0] != 0xA1) Fail("unexpected texture format");
    const int levels = std::max<int>(info[1], 1);
    std::uint32_t width = Be32(info, 8) >> 16;
    std::uint32_t height = Be32(info, 8) & 0xFFFF;
    const std::uint32_t pitch = Be32(info, 16);
    if (width == 0 || height == 0 || width > 4096 || height > 4096 || pitch < width || levels > 13) {
        Fail("unreasonable texture size");
    }
    Texture texture;
    std::size_t at = 0;
    for (int i = 0; i < levels; ++i) {
        const Bytes rows = Slice(data, at, std::size_t{pitch} * height);
        Level level{width, height, {}};
        for (std::uint32_t y = 0; y < height; ++y) {
            const Bytes row = rows.subspan(std::size_t{pitch} * y, width);
            level.texels.insert(level.texels.end(), row.begin(), row.end());
        }
        texture.push_back(std::move(level));
        at += std::size_t{pitch} * height;
        width = std::max(width / 2, 1u);
        height = std::max(height / 2, 1u);
    }
    return texture;
}

// `count` names. Some tables are UTF-16 and some are single bytes; the reading
// that gives the right number of names is the right one.
std::vector<std::string> ReadNames(Bytes table, std::size_t count) {
    for (const std::size_t unit : {2, 1}) {
        std::vector<std::string> names;
        std::string name;
        for (std::size_t i = 0; i + unit <= table.size() && names.size() < count; i += unit) {
            const unsigned c = unit == 2 ? table[i] | table[i + 1] << 8 : table[i];
            if (c == 0) {
                names.push_back(std::exchange(name, {}));
            } else {
                name.push_back(c < 0x80 ? static_cast<char>(c) : '?');
            }
        }
        if (names.size() == count && std::ranges::none_of(names, &std::string::empty)) return names;
    }
    Fail("the script's names cannot be read");
}

Script ReadScript(Bytes file) {
    if (String(Slice(file, 0, 4), 0) != "VSMX") Fail("unknown script format");
    const auto word = [&](std::size_t index) { return Le32(file, 8 + index * 4); };
    const Bytes code = Slice(file, word(0), word(1));
    Script script;
    for (std::size_t at = 0; at + 8 <= code.size(); at += 8) {
        script.code.push_back({Le32(code, at), Le32(code, at + 4)});
    }
    script.text = ReadNames(Slice(file, word(2), word(3)), word(4));
    script.attributes = ReadNames(Slice(file, word(5), word(6)), word(7));
    script.globals = ReadNames(Slice(file, word(8), word(9)), word(10));
    return script;
}

}  // namespace

Scene Scene::Read(std::span<const std::uint8_t> file) {
    if (String(Slice(file, 0, 4), 0) != "_RAF") Fail("not a RAF file");
    const std::size_t size = Be32(file, 4);
    if (size > kMaxInflated) Fail("unreasonable scene size");
    std::vector<std::uint8_t> data(size);
    uLongf written = static_cast<uLongf>(size);
    if (uncompress(data.data(), &written, file.data() + 8, static_cast<uLong>(file.size() - 8)) !=
            Z_OK || written != size) {
        Fail("the scene does not unpack");
    }

    const Document document(data);
    const std::vector<Element> tables = document.Children(document.At(0));
    const auto table = [&](std::string_view name) { return document.Children(ByName(tables, name)); };
    const auto files = table("file-table"), models = table("model-table"),
               materials = table("material-table"), textures = table("texture-table");
    const auto contents = [&](std::string_view id) {
        const auto* const source = ById(files, id).Get("src", Element::File);
        if (!source) Fail(std::format("{} holds no file", id));
        return source->file;
    };

    Scene scene;
    std::vector<std::string_view> texture_ids;
    std::optional<Camera> camera;
    for (const Element& e : table("scene")) {
        if (e.name == "actor") {
            Actor actor{.id = std::string(e.id())};
            const Element& model = ById(models, e.ReferenceTo("model"));
            const auto parts = document.Children(model);
            if (model.id() != "plane" ||
                contents(ByName(parts, "geometry").ReferenceTo("fileref")).size() != kPlaneSize) {
                Fail(std::format("{} is not a plane", actor.id));
            }
            const Element& material = ById(materials, e.ReferenceTo("material"));
            const auto* const effect = material.Get("effect", Element::Text);
            if (!effect || effect->text != "sce01") {
                Fail(std::format("{} has an unknown effect", actor.id));
            }
            const auto settings = document.Children(material);
            const std::string_view texture = ByName(settings, "_texture").ReferenceTo("texref");
            const auto known = std::ranges::find(texture_ids, texture);
            actor.texture = static_cast<std::size_t>(known - texture_ids.begin());
            if (known == texture_ids.end()) {
                scene.textures.push_back(
                    ReadGtf(contents(ById(textures, texture).ReferenceTo("fileref"))));
                texture_ids.push_back(texture);
            }
            e.Read("position", actor.position);
            e.Read("scale", actor.scale);
            e.Read("rotation", actor.rotation);
            e.Read("color", actor.color);
            e.Read("uv_scale", actor.uv_scale);
            e.Read("uv_offset", actor.uv_offset);
            scene.actors.push_back(std::move(actor));
        } else if (e.name == "camera") {
            camera.emplace();
            e.Read("position", camera->position);
            e.Read("direction", camera->direction);
            e.Read("up", camera->up);
            e.Read("yfov", camera->yfov);
            e.Read("znear", camera->znear);
            e.Read("zfar", camera->zfar);
        } else if (e.name == "light") {
            Light light{.id = std::string(e.id())};
            if (const auto* const type = e.Get("type", Element::Int)) {
                light.kind = static_cast<int>(type->word);
            }
            e.Read("color", light.color);
            e.Read("position", light.position);
            e.Read("attenuation", light.attenuation);
            scene.lights.push_back(std::move(light));
        } else if (e.name == "script") {
            scene.script = ReadScript(contents(e.ReferenceTo("fileref")));
        }
    }
    if (!camera || scene.script.code.empty()) Fail("the scene has no camera or no script");
    scene.camera = *camera;
    return scene;
}

}  // namespace raf

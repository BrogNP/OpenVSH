#pragma once

#include "custom_render_plugin/icon_settings.h"
#include "gfx/renderer.h"
#include "paf/custom_render.h"
#include "paf/widget.h"

#include <array>
#include <expected>
#include <map>
#include <string>
#include <vector>

namespace custom_render {

// A tightly packed BGRA image and its smaller copies.
struct Image {
    std::uint32_t width = 0, height = 0, levels = 0;
    std::vector<std::uint8_t> pixels;
};

// Everything the icon renderer reads from the firmware.
struct IconAssets {
    static constexpr int kIconCount = 70;

    std::array<Image, kIconCount + 1> icons;  // by icon number; some are unused
    Image diffuse;
    Image environment;
    Image time_colours;  // one level, top row first
    std::map<std::string, IconSettings, std::less<>> settings;  // night, yoake, day and higure

    // Any thread. Files 0x1A97C and 0x44CAC.
    static std::expected<IconAssets, std::string> Load();
};

// Draws the glass icons. qgl class with vtable 0x9D5B8.
class IconRenderer {
public:
    // Main thread. Throws std::runtime_error if the GPU refuses something.
    IconRenderer(gfx::Renderer& renderer, IconAssets assets);

    bool HasIcon(int number) const;
    // Once a frame: the clock and the environment's rotation. 0x3FB40.
    void BeginFrame();
    void Draw(paf::DrawContext& context, int number, const paf::Vec3& centre,
              const paf::Vec3& size, float alpha) const;  // 0x122C0 and 0x40CE8

private:
    gfx::PipelineId pipeline_;
    std::array<gfx::TextureId, IconAssets::kIconCount + 1> icons_{};
    std::array<bool, IconAssets::kIconCount + 1> has_icon_{};
    gfx::TextureId diffuse_{};
    gfx::TextureId environment_{};
    gfx::TextureId background_{};
    Image time_colours_;
    std::map<std::string, IconSettings, std::less<>> settings_;

    IconSettings current_;
    std::array<float, 3> time_colour_{};
    int frame_ = 0;  // 0xA0F24
};

}  // namespace custom_render

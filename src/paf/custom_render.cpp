#include "paf/custom_render.h"

namespace paf {
namespace {
CustomRender g_render = nullptr;
}

void SetCustomRender(CustomRender render) { g_render = render; }
CustomRender GetCustomRender() { return g_render; }

}  // namespace paf

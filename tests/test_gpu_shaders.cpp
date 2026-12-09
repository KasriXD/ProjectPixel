// The GPU renderer's shaders (docs/gpu-renderer.md): the compiled forms in
// engine/platform_sdl/src/shaders are made from the GLSL sources by
// tools/build_shaders.py and checked in. This fails when a source changed
// without running it.

#include "px/crypto/Crypto.hpp"
#include "px/crypto/Encoding.hpp"

#include "px/shading/Shader.hpp"

#include "shaders/GpuShaders.inc"

#include "doctest.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

std::string sourceText(const char* name) {
    std::ifstream in(std::filesystem::path(PX_SOURCE_DIR) / "engine" / "platform_sdl" / "shaders" / name,
                     std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    std::string text = s.str();
    // Line endings as git stores them, whatever a checkout made of them.
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        out.push_back(text[i]);
    }
    return out;
}

} // namespace

TEST_CASE("The GPU renderer's compiled shaders are up to date with their GLSL sources") {
    px::crypto::Hasher hasher;
    for (const char* name :
         {"sprite.vert.glsl", "sprite.frag.glsl", "pixelart.frag.glsl", "material.frag.glsl", "halve.frag.glsl"}) {
        const std::string text = sourceText(name);
        REQUIRE_MESSAGE(!text.empty(), name);
        hasher.update({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
        const std::uint8_t nul = 0;
        hasher.update({&nul, 1});
    }
    const auto hash = hasher.finish();
    INFO("a shader changed: run tools/build_shaders.py (docs/gpu-renderer.md)");
    CHECK(px::crypto::toHex(hash) == std::string(px::platform::shaders::kSourceHash));
    // Every form is there: SPIR-V starts with its magic number, MSL is text.
    CHECK(sizeof(px::platform::shaders::kSpriteVertSpirv) > 20);
    CHECK(px::platform::shaders::kSpriteVertSpirv[0] == 0x03);
    CHECK(px::platform::shaders::kSpriteVertSpirv[3] == 0x07);
    CHECK(std::string(px::platform::shaders::kSpriteFragMsl).find("fragment main0_out main0") != std::string::npos);
    CHECK(std::string(px::platform::shaders::kPixelArtFragMsl).find("fragment main0_out main0") != std::string::npos);
    CHECK(sizeof(px::platform::shaders::kPixelArtFragSpirv) > 20);
    CHECK(sizeof(px::platform::shaders::kMaterialFragSpirv) > 20);
    CHECK(sizeof(px::platform::shaders::kHalveFragSpirv) > 20);
    CHECK(std::string(px::platform::shaders::kMaterialFragMsl).find("fragment main0_out main0") != std::string::npos);
}

TEST_CASE("The GPU's shader machine knows every step of the shader language, by the same numbers") {
    // material.frag.glsl runs the steps px::shading compiles (docs/shaders.md):
    // each "case N: // Name" there must be step N here.
    const std::string text = sourceText("material.frag.glsl");
    int found = 0;
    for (std::size_t at = text.find("case "); at != std::string::npos; at = text.find("case ", at + 1)) {
        const std::size_t u = text.find("u: // ", at);
        if (u == std::string::npos || u > at + 10) continue;
        const int number = std::stoi(text.substr(at + 5, u - at - 5));
        const std::size_t end = text.find_first_of("\r\n", u + 6);
        const std::string name = text.substr(u + 6, end - u - 6);
        INFO("case ", number, ": ", name);
        REQUIRE(number < static_cast<int>(px::shading::Op::Count));
        CHECK(name == px::shading::opName(static_cast<px::shading::Op>(number)));
        CHECK(number == found);
        ++found;
    }
    // Every step, in order.
    CHECK(found == static_cast<int>(px::shading::Op::Count));
}

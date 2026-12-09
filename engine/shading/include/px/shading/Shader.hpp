#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Project Pixel's shader language (docs/shaders.md, ADR 0068): a small
// language for changing how a sprite's picture looks (outlines, flashes,
// waves, colour swaps). A shader is turned into a short list of steps for a
// tiny machine. The GPU renderer runs that machine in one shader of its own
// on every graphics interface (Vulkan, Direct3D 12, Metal); the classic
// renderer and the browser run the same machine here, on the computer's
// processor. Both work the picture out once per picture pixel.
//
// Safe by design for shaders from anyone: no loops but `for` loops with
// fixed numbers (unrolled while compiling), at most kMaxSteps steps, values
// kept between -kLargest and kLargest, no division by zero, and sample()
// reads only the sprite's own frame (transparent outside it).
namespace px::shading {

inline constexpr int kMaxSteps = 256;    // steps in a compiled shader
inline constexpr int kMaxConstants = 64; // groups of four fixed numbers
inline constexpr int kRegisters = 32;    // the machine's values (four numbers each)
inline constexpr int kFirstFreeRegister = 4;
inline constexpr int kParamSlots = 8; // groups of four numbers a sprite can set
inline constexpr int kParamFloats = kParamSlots * 4;
inline constexpr int kMaxParams = 16;
inline constexpr int kMaxMargin = 32; // picture pixels added around the frame
inline constexpr int kMaxLoopRounds = 64;
inline constexpr std::size_t kMaxSourceBytes = 64 * 1024;
inline constexpr int kMaxNameLength = 32;
// Where an operand comes from (its low 8 bits): registers 0-31, then the
// fixed numbers, then the sprite's params.
inline constexpr std::uint32_t kConstantBase = kRegisters;
inline constexpr std::uint32_t kParamBase = kConstantBase + kMaxConstants;
// Every value the machine keeps is between -kLargest and kLargest, and tiny
// values become 0, so no step ever makes "not a number" or infinity, on any
// graphics chip.
inline constexpr float kLargest = 1e18f;
inline constexpr float kSmallest = 1.17549435e-38f;

// The machine's steps. The numbers are shared with the GPU renderer's
// material shader (engine/platform_sdl/shaders/material.frag.glsl), which a
// test compares with these names.
enum class Op : std::uint8_t {
    Mov = 0,
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Pow,
    Min,
    Max,
    Atan2,
    Step,
    Less,
    LessEqual,
    Equal,
    NotEqual,
    And,
    Or,
    Not,
    Neg,
    Abs,
    Floor,
    Ceil,
    Fract,
    Round,
    Sign,
    Sqrt,
    Exp,
    Log,
    Sin,
    Cos,
    Tan,
    Asin,
    Acos,
    Atan,
    Mix,
    Clamp,
    Smoothstep,
    Select,
    Dot2,
    Dot3,
    Dot4,
    Sample,
    Random,
    Noise,
    Count
};
[[nodiscard]] std::string_view opName(Op op);

// One step: [op | destination << 8 | write mask << 16, operand, operand,
// operand]; an operand is its source (register, fixed number or param) |
// swizzle << 8 (two bits per lane: which of the source's four numbers).
using Instruction = std::array<std::uint32_t, 4>;

// A value a sprite can set (docs/shaders.md#params).
struct Param {
    std::string name;
    int width = 1;                // 1: a number; 2, 3: a vector; 4: a colour
    std::array<float, 4> value{}; // the starting value
    int slot = 0;                 // where its numbers are: params[slot * 4 + lane ...]
    int lane = 0;
    bool ranged = false; // "from A to B": Studio shows a slider
    float from = 0.0f;
    float to = 1.0f;
    int line = 0;
};

struct Program {
    std::vector<Instruction> code;
    std::vector<std::array<float, 4>> constants;
    std::vector<Param> params;
    int margin = 0;         // picture pixels added on every side (outlines, glows)
    bool usesTime = false;  // worked out again whenever the time changes
    std::uint64_t hash = 0; // the same for the same steps, numbers and margin

    [[nodiscard]] const Param* findParam(std::string_view name) const;
};

struct CompileError {
    int line = 0;
    int column = 0;
    std::string message;
    // "line 3: ..." (or just the message when there is no line).
    [[nodiscard]] std::string describe() const;
};

struct CompileResult {
    std::optional<Program> program;
    CompileError error;
    [[nodiscard]] bool ok() const { return program.has_value(); }
};

// Compiles a shader's text. On failure, the first problem with its line.
[[nodiscard]] CompileResult compile(std::string_view source);

// The shader that changes nothing (a sprite with only a blend mode uses it).
[[nodiscard]] const Program& plainProgram();

// --- Running the machine on the processor (the classic renderer, browsers, tests) ---

struct Picture {
    const std::uint8_t* rgba = nullptr; // rows top to bottom, 4 bytes a pixel
    int width = 0;
    int height = 0;
};

// Whole picture pixels of a sprite's frame.
struct Frame {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool operator==(const Frame&) const = default;
};

struct BakeSettings {
    Frame frame;
    bool smooth = false; // sample() mixes the four nearest pixels (smooth pictures)
    float time = 0.0f;
    std::array<float, kParamFloats> params{};
    // Colours multiplied by their see-through-ness at the end (pictures laid
    // over with the multiply blend mode, docs/shaders.md#blend-modes).
    bool premultiply = false;
};

// The picture the shader makes: (frame.w + 2 * margin) x (frame.h + 2 *
// margin) pixels, 4 bytes each, into `out`.
void bake(const Program& program, const Picture& picture, const BakeSettings& settings, std::vector<std::uint8_t>& out);
// Steps the machine takes for a frame of that size (how long a bake takes).
[[nodiscard]] std::uint64_t bakeCost(const Program& program, int frameWidth, int frameHeight);

// One step on four numbers, the same arithmetic as the GPU's (Sample is not
// handled here). Used by bake() and to work fixed numbers out while compiling.
void applyOp(Op op, const float* a, const float* b, const float* c, float* out);

// --- A sprite's param settings: "name=0.5", "name=1,0.5,0,1", "name=#ff8800" ---

struct ParamSetting {
    std::string_view name;
    std::string_view value;
};
[[nodiscard]] std::optional<ParamSetting> splitSetting(std::string_view text);
// One to four numbers ("0.5", "1, 0.5, 0") or a colour ("#rrggbb", "#rrggbbaa").
// With `width`, a single number fills every lane and a colour needs width 4;
// fewer numbers than the width are an error.
[[nodiscard]] std::optional<std::array<float, 4>> parseValue(std::string_view text, int width = 0);
[[nodiscard]] std::string formatSetting(std::string_view name, std::span<const float> values);
// "" when the setting is well formed, else what is wrong with it.
[[nodiscard]] std::string checkSetting(std::string_view text);
// The shader's params: starting values, changed by the settings that name them.
[[nodiscard]] std::array<float, kParamFloats> paramValues(const Program& program,
                                                          std::span<const std::string> settings);
// The setting for `name` in `settings`, if there is one.
[[nodiscard]] std::optional<std::string_view> findSetting(std::span<const std::string> settings, std::string_view name);
// `settings` with `name` set to `values` (added or replaced).
void setSetting(std::vector<std::string>& settings, std::string_view name, std::span<const float> values);

// --- The language's names, for Studio's editor and the docs ---

struct NameInfo {
    std::string_view name;
    std::string_view signature;   // "mix(a, b, amount)"
    std::string_view description; // one plain sentence
};
[[nodiscard]] std::span<const NameInfo> builtInFunctions();
[[nodiscard]] std::span<const NameInfo> builtInValues();
[[nodiscard]] std::span<const std::string_view> keywords();

} // namespace px::shading

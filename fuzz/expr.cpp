// libFuzzer target: game-logic expressions and HUD templates from untrusted text.
#include "expr.hpp"
#include "hud.hpp"
#include <cstdint>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static const rylvo::World world = rylvo::World::parse(
      rylvo::Json::parse(
          R"({"camera": [0, 3, 12], "vars": {"a": 1, "b": 2.5, "s": "text", "f": false},
        "entities": {"hero": {"kind": "box", "position": [1, 0, 2], "tags": ["t"],
                              "meta": {"hp": 3, "bag": {"gold": 2}}},
                     "rock": {"kind": "rock", "position": [0, 0, 0]}}})"),
      ".");
  std::string text(reinterpret_cast<const char *>(data), size);
  try {
    auto value = rylvo::evaluate(text, world);
    if (!value.is_primitive() && !value.is_array() && !value.is_object())
      __builtin_trap();
    rylvo::display(value);
  } catch (const rylvo::Error &error) {
    if (error.code != "invalid_expression")
      __builtin_trap(); // Every failure is a reported expression error
  }
  rylvo::resolveText(world, "{" + text + "|x}");
  return 0;
}

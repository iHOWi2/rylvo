#pragma once
#include "world.hpp"

namespace rylvo {
// JSON Schema for scenes ("scene") and, per protocol op, a description, whether it
// only reads, and a self-contained schema of its input fields ("ops").
const Json &schema();
} // namespace rylvo

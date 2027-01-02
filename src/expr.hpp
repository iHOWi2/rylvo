#pragma once
#include "world.hpp"
#include <memory>
#include <optional>
#include <string>

namespace rylvo {
// Expressions of the game logic (docs/logic.md): numbers, 'text', true/false/null, scene
// variables, tick and time, entity fields (id.position.x, id.meta.key...), operators
// + - * / % == != < <= > >= && || ! ?: and functions.
struct ExprNode;
using Expr = std::shared_ptr<const ExprNode>;
// Compiles (and caches) an expression; throws Error("invalid_expression") on syntax errors.
Expr compileExpr(const std::string &text);
// Checks an expression of a trigger at parse time: syntax, and that bare names are declared
// variables. $entity, $trigger and $n are allowed. Errors are "invalid_field" with the path.
void checkExpr(const std::string &text, const World &world, const std::string &path);
Json evalExpr(const ExprNode &expr, const World &world);
// compileExpr then evalExpr; errors are "invalid_expression".
Json evaluate(const std::string &text, const World &world);
bool truthyValue(const Json &value);
// A value as text: strings as they are, numbers without trailing zeros, true/false, null.
std::string display(const Json &value);
// A dotted name: a variable, tick, time, or an entity field (id.position.x, id.meta.key...).
// nullopt when no variable or entity matches; null for a missing meta key.
std::optional<Json> lookupPath(const World &world, const std::string &path);
// Variable names: a letter or _ then letters, digits and _, not a reserved word.
bool varName(const std::string &name);
} // namespace rylvo

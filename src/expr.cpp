#include "expr.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <locale>
#include <mutex>
#include <sstream>
#include <unordered_map>

namespace rylvo {
struct ExprNode {
  enum Kind { Literal, Var, Ref, Unary, Binary, And, Or, Ternary, Call } kind = Literal;
  Json value;       // Literal
  std::string name; // Var name, Ref path, operator or function
  std::vector<Expr> args;
};

namespace {
[[noreturn]] void fail(const std::string &message) { throw Error("invalid_expression", message); }

struct Token {
  enum Type { End, Number, String, Name, Op } type = End;
  std::string text;
  double number = 0;
  size_t at = 0;
};

bool nameStart(char c) {
  return std::isalpha((unsigned char)c) || c == '_' || c == '$' || (unsigned char)c >= 0x80;
}
bool namePart(char c) { return nameStart(c) || std::isdigit((unsigned char)c); }

std::optional<double> parseNumber(const std::string &text) {
  std::istringstream in(text);
  in.imbue(std::locale::classic());
  double d;
  in >> d;
  if (in.fail())
    return std::nullopt;
  in >> std::ws;
  if (!in.eof())
    return std::nullopt;
  return d;
}

std::string where(size_t at) { return " at position " + std::to_string(at + 1); }

std::vector<Token> lex(const std::string &s) {
  if (s.size() > 2048)
    fail("expression longer than 2048 bytes");
  std::vector<Token> out;
  size_t i = 0;
  while (true) {
    while (i < s.size() && std::isspace((unsigned char)s[i]))
      i++;
    Token t;
    t.at = i;
    if (i >= s.size()) {
      out.push_back(t);
      return out;
    }
    char c = s[i];
    if (std::isdigit((unsigned char)c) ||
        (c == '.' && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1]))) {
      size_t end = i;
      while (end < s.size() && (std::isdigit((unsigned char)s[end]) || s[end] == '.'))
        end++;
      if (end < s.size() && (s[end] == 'e' || s[end] == 'E')) {
        size_t e = end + 1;
        if (e < s.size() && (s[e] == '+' || s[e] == '-'))
          e++;
        if (e < s.size() && std::isdigit((unsigned char)s[e])) {
          end = e;
          while (end < s.size() && std::isdigit((unsigned char)s[end]))
            end++;
        }
      }
      auto number = parseNumber(s.substr(i, end - i));
      if (!number || (end < s.size() && namePart(s[end])))
        fail("malformed number" + where(i));
      t.type = Token::Number;
      t.number = *number;
      i = end;
    } else if (c == '\'' || c == '"') {
      t.type = Token::String;
      size_t j = i + 1;
      for (;; j++) {
        if (j >= s.size())
          fail("unterminated text" + where(i));
        if (s[j] == c)
          break;
        if (s[j] == '\\' && j + 1 < s.size()) {
          char n = s[++j];
          t.text += n == 'n' ? '\n' : n == 't' ? '\t' : n;
        } else
          t.text += s[j];
      }
      i = j + 1;
    } else if (nameStart(c)) {
      size_t end = i;
      while (true) {
        while (end < s.size() && namePart(s[end]))
          end++;
        if (end + 1 < s.size() && s[end] == '.' && namePart(s[end + 1])) {
          end++;
          continue;
        }
        break;
      }
      t.type = Token::Name;
      t.text = s.substr(i, end - i);
      i = end;
    } else {
      t.type = Token::Op;
      static const char *two[] = {"&&", "||", "==", "!=", "<=", ">="};
      for (auto op : two)
        if (s.compare(i, 2, op) == 0)
          t.text = op;
      if (t.text.empty()) {
        if (std::string("+-*/%(),?:!<>").find(c) == std::string::npos)
          fail(std::string("unexpected character '") + c + "'" + where(i));
        t.text = std::string(1, c);
      }
      i += t.text.size();
    }
    out.push_back(t);
  }
}

struct Function {
  const char *name;
  int min, max; // max -1: any number
  bool names;   // A bare name as an argument is taken as text (an id, tag or action)
};
const Function functions[] = {
    {"min", 1, -1, false},   {"max", 1, -1, false},   {"abs", 1, 1, false},
    {"floor", 1, 1, false},  {"ceil", 1, 1, false},   {"round", 1, 2, false},
    {"sqrt", 1, 1, false},   {"pow", 2, 2, false},    {"sign", 1, 1, false},
    {"clamp", 3, 3, false},  {"random", 0, 2, false}, {"distance", 2, 2, true},
    {"count", 1, 1, true},   {"exists", 1, 1, true},  {"has", 2, 2, true},
    {"pressed", 1, 1, true}, {"held", 1, 1, true},    {"str", 1, 1, false},
    {"num", 1, 1, false},    {"len", 1, 1, false},    {"value", 1, 1, true},
    {"saved", 1, 1, true}};

const Function *function(const std::string &name) {
  for (const auto &f : functions)
    if (name == f.name)
      return &f;
  return nullptr;
}

int power(const std::string &op) {
  if (op == "?")
    return 1;
  if (op == "||")
    return 2;
  if (op == "&&")
    return 3;
  if (op == "==" || op == "!=")
    return 4;
  if (op == "<" || op == "<=" || op == ">" || op == ">=")
    return 5;
  if (op == "+" || op == "-")
    return 6;
  if (op == "*" || op == "/" || op == "%")
    return 7;
  return 0;
}

Json numberValue(double d) {
  if (!std::isfinite(d))
    fail("the result is not a finite number");
  if (d == std::floor(d) && std::abs(d) < 9007199254740992.0)
    return Json(int64_t(d));
  return Json(d);
}

struct Parser {
  std::vector<Token> tokens;
  size_t pos = 0;
  int depth = 0;
  const Token &peek() const { return tokens[pos]; }
  bool isOp(const char *op) const { return peek().type == Token::Op && peek().text == op; }
  std::string found() const {
    const auto &t = peek();
    if (t.type == Token::End)
      return "the end";
    if (t.type == Token::String)
      return "text" + where(t.at);
    if (t.type == Token::Number)
      return "a number" + where(t.at);
    return "'" + t.text + "'" + where(t.at);
  }
  void expect(const char *op) {
    if (!isOp(op))
      fail(std::string("expected '") + op + "' but found " + found());
    pos++;
  }
  Expr node(ExprNode::Kind kind, std::string name, std::vector<Expr> args) {
    auto n = std::make_shared<ExprNode>();
    n->kind = kind, n->name = std::move(name), n->args = std::move(args);
    return n;
  }
  Expr literal(Json value) {
    auto n = std::make_shared<ExprNode>();
    n->value = std::move(value);
    return n;
  }
  Expr parse(int min) {
    if (++depth > 64)
      fail("expression nested too deeply");
    Expr left = prefix();
    while (peek().type == Token::Op) {
      auto op = peek().text;
      int p = power(op);
      if (p == 0 || p <= min)
        break;
      pos++;
      if (op == "?") {
        auto a = parse(0);
        expect(":");
        auto b = parse(0);
        left = node(ExprNode::Ternary, op, {left, a, b});
      } else
        left = node(op == "&&"   ? ExprNode::And
                    : op == "||" ? ExprNode::Or
                                 : ExprNode::Binary,
                    op, {left, parse(p)});
    }
    depth--;
    return left;
  }
  Expr prefix() {
    const Token t = peek();
    if (t.type == Token::End)
      fail("expression ended early");
    pos++;
    if (t.type == Token::Number)
      return literal(numberValue(t.number));
    if (t.type == Token::String)
      return literal(t.text);
    if (t.type == Token::Op) {
      if (t.text == "(") {
        auto e = parse(0);
        expect(")");
        return e;
      }
      if (t.text == "!" || t.text == "-" || t.text == "+")
        return node(ExprNode::Unary, t.text, {parse(7)});
      pos--;
      fail("unexpected " + found());
    }
    if (t.text == "true" || t.text == "false")
      return literal(t.text == "true");
    if (t.text == "null")
      return literal(nullptr);
    if (isOp("(")) {
      auto f = function(t.text);
      if (!f)
        fail("unknown function '" + t.text + "'" + where(t.at));
      pos++;
      std::vector<Expr> args;
      if (!isOp(")"))
        while (true) {
          const auto &a = peek();
          if (f->names && a.type == Token::Name && a.text != "true" && a.text != "false" &&
              a.text != "null" && pos + 1 < tokens.size() && tokens[pos + 1].type == Token::Op &&
              (tokens[pos + 1].text == "," || tokens[pos + 1].text == ")")) {
            args.push_back(literal(a.text));
            pos++;
          } else
            args.push_back(parse(0));
          if (!isOp(","))
            break;
          pos++;
        }
      expect(")");
      if (int(args.size()) < f->min || (f->max >= 0 && int(args.size()) > f->max))
        fail(t.text + "() takes " +
             (f->max < 0         ? "at least " + std::to_string(f->min)
              : f->min == f->max ? std::to_string(f->min)
                                 : std::to_string(f->min) + " to " + std::to_string(f->max)) +
             " argument" + (f->max == 1 ? "" : "s") + where(t.at));
      return node(ExprNode::Call, t.text, std::move(args));
    }
    return node(t.text.find('.') == std::string::npos ? ExprNode::Var : ExprNode::Ref, t.text, {});
  }
};

std::string describe(const Json &v) {
  if (v.is_string()) {
    auto s = v.get<std::string>();
    return "text '" + (s.size() > 40 ? s.substr(0, 40) + "..." : s) + "'";
  }
  return v.is_null() ? "null" : v.dump();
}

double number(const Json &v, const std::string &what) {
  if (v.is_number())
    return v.get<double>();
  if (v.is_boolean())
    return v.get<bool>() ? 1 : 0;
  fail(what + ": expected a number, got " + describe(v));
}

std::string text(const Json &v, const std::string &what) {
  if (!v.is_string())
    fail(what + ": expected text (an id, tag or action), got " + describe(v));
  return v.get<std::string>();
}

std::string limited(std::string s) {
  if (s.size() > 4096)
    fail("text longer than 4096 bytes");
  return s;
}

uint64_t mix(uint64_t x) { // splitmix64
  x += 0x9e3779b97f4a7c15ull;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
}

const Entity &entity(const World &w, const Json &id, const std::string &what) {
  auto name = text(id, what);
  auto it = w.entities.find(name);
  if (it == w.entities.end())
    fail(what + ": unknown entity " + name);
  return it->second;
}

Json field(const std::string &id, const Entity &e, const std::string &rest) {
  auto vec = [&](Vec v, const std::string &axis) -> Json {
    if (axis.empty())
      return Json::array({numberValue(v.x), numberValue(v.y), numberValue(v.z)});
    if (axis == ".x")
      return numberValue(v.x);
    if (axis == ".y")
      return numberValue(v.y);
    if (axis == ".z")
      return numberValue(v.z);
    fail(id + "." + rest + ": expected x, y or z");
  };
  auto starts = [&](const char *name) {
    auto n = std::string(name);
    return rest.compare(0, n.size(), n) == 0 && (rest.size() == n.size() || rest[n.size()] == '.');
  };
  if (starts("position"))
    return vec(e.position, rest.substr(8));
  if (starts("velocity"))
    return vec(e.velocity, rest.substr(8));
  if (rest == "speed")
    return numberValue(std::sqrt(e.velocity.x * e.velocity.x + e.velocity.y * e.velocity.y +
                                 e.velocity.z * e.velocity.z));
  if (rest == "scale")
    return numberValue(e.scale);
  if (rest == "kind")
    return e.kind;
  if (rest == "tags")
    return e.tags;
  if (starts("meta")) {
    const Json *node = &e.meta;
    size_t start = 5;
    while (start <= rest.size() && rest.size() > 4) {
      auto next = rest.find('.', start);
      auto part = rest.substr(start, next == std::string::npos ? std::string::npos : next - start);
      if (!node->is_object())
        return nullptr;
      auto found = node->find(part);
      if (found == node->end())
        return nullptr;
      node = &*found;
      if (next == std::string::npos)
        break;
      start = next + 1;
    }
    return *node;
  }
  fail(id + "." + rest + ": unknown field; expected position, velocity, speed, scale, kind, tags " +
       "or meta");
}

Json call(const ExprNode &n, const World &w) {
  const auto &f = n.name;
  std::vector<Json> a;
  for (const auto &arg : n.args)
    a.push_back(evalExpr(*arg, w));
  auto num = [&](size_t i) { return number(a[i], f + "()"); };
  if (f == "min" || f == "max") {
    double r = num(0);
    for (size_t i = 1; i < a.size(); i++)
      r = f == "min" ? std::min(r, num(i)) : std::max(r, num(i));
    return numberValue(r);
  }
  if (f == "abs")
    return numberValue(std::abs(num(0)));
  if (f == "floor")
    return numberValue(std::floor(num(0)));
  if (f == "ceil")
    return numberValue(std::ceil(num(0)));
  if (f == "round") {
    double digits = a.size() > 1 ? num(1) : 0;
    if (digits < 0 || digits > 6 || digits != std::floor(digits))
      fail("round(): digits must be a whole number from 0 to 6");
    double scale = std::pow(10.0, digits);
    return numberValue(std::round(num(0) * scale) / scale);
  }
  if (f == "sqrt") {
    if (num(0) < 0)
      fail("sqrt(): negative number");
    return numberValue(std::sqrt(num(0)));
  }
  if (f == "pow")
    return numberValue(std::pow(num(0), num(1)));
  if (f == "sign")
    return numberValue(num(0) > 0 ? 1 : num(0) < 0 ? -1 : 0);
  if (f == "clamp") {
    if (num(1) > num(2))
      fail("clamp(): the low limit is above the high limit");
    return numberValue(std::clamp(num(0), num(1), num(2)));
  }
  if (f == "random") { // Deterministic: the scene seed, the tick and the draws this tick
    uint64_t r = mix(mix(uint64_t(w.seed) * 0x100000001b3ull ^ uint64_t(w.tick)) ^ w.draws++);
    double u = double(r >> 11) * 0x1.0p-53;
    if (a.empty())
      return numberValue(u);
    double lo = a.size() == 2 ? std::floor(num(0)) : 0;
    double hi = a.size() == 2 ? std::floor(num(1)) : std::floor(num(0)) - 1;
    if (hi < lo)
      fail(a.size() == 2 ? "random(a, b): b is below a" : "random(n): n must be at least 1");
    return numberValue(std::min(hi, lo + std::floor(u * (hi - lo + 1))));
  }
  if (f == "distance") {
    auto p = entity(w, a[0], "distance()").position - entity(w, a[1], "distance()").position;
    return numberValue(std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z));
  }
  if (f == "count") {
    auto tag = text(a[0], "count()");
    return std::count_if(w.entities.begin(), w.entities.end(), [&](const auto &item) {
      const auto &tags = item.second.tags;
      return std::find(tags.begin(), tags.end(), tag) != tags.end();
    });
  }
  if (f == "exists")
    return w.entities.contains(text(a[0], "exists()"));
  if (f == "has") {
    auto it = w.entities.find(text(a[0], "has()"));
    auto tag = text(a[1], "has()");
    return it != w.entities.end() &&
           std::find(it->second.tags.begin(), it->second.tags.end(), tag) != it->second.tags.end();
  }
  if (f == "pressed")
    return w.controls.pressed.contains(text(a[0], "pressed()"));
  if (f == "held")
    return numberValue(w.controls.value(text(a[0], "held()")));
  if (f == "str")
    return limited(display(a[0]));
  if (f == "num") {
    if (!a[0].is_string())
      return numberValue(num(0));
    auto parsed = parseNumber(a[0].get<std::string>());
    if (!parsed)
      fail("num(): " + describe(a[0]) + " is not a number");
    return numberValue(*parsed);
  }
  if (f == "len") {
    auto s = display(a[0]);
    return std::count_if(s.begin(), s.end(), [](char c) { return (c & 0xC0) != 0x80; });
  }
  if (f == "saved") { // Whether a saved game exists in that slot
    auto slot = text(a[0], "saved()");
    if (w.saves.empty() || slot.empty() || slot.size() > 32 ||
        !std::all_of(slot.begin(), slot.end(),
                     [](char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '-'; }))
      return false;
    std::error_code ignore;
    return std::filesystem::is_regular_file(w.saves / (slot + ".json"), ignore);
  }
  if (f == "value")
    return lookupPath(w, text(a[0], "value()")).value_or(nullptr);
  fail("unknown function " + f);
}

bool equal(const Json &a, const Json &b) {
  if (a.is_number() && b.is_number())
    return a.get<double>() == b.get<double>();
  return a == b;
}

// $entity, $trigger and $n as a trigger substitutes them, with stand-ins for checking.
std::string standIns(const std::string &s) {
  std::string out;
  for (size_t i = 0; i < s.size();) {
    bool replaced = false;
    for (auto [key, with] : {std::pair<std::string, std::string>{"$entity", "__entity"},
                             {"$trigger", "__trigger"},
                             {"$n", "1"}})
      if (s.compare(i, key.size(), key) == 0) {
        out += with;
        i += key.size();
        replaced = true;
        break;
      }
    if (!replaced)
      out += s[i++];
  }
  return out;
}

const char *reserved[] = {"tick", "time", "true", "false", "null"};
} // namespace

bool varName(const std::string &name) {
  if (name.empty() || name.size() > 64 || !(std::isalpha((unsigned char)name[0]) || name[0] == '_'))
    return false;
  for (char c : name)
    if (!std::isalnum((unsigned char)c) && c != '_')
      return false;
  return std::none_of(std::begin(reserved), std::end(reserved),
                      [&](const char *word) { return name == word; });
}

Expr compileExpr(const std::string &text) {
  static std::mutex mutex;
  static std::unordered_map<std::string, Expr> cache;
  {
    std::lock_guard lock(mutex);
    if (auto it = cache.find(text); it != cache.end())
      return it->second;
  }
  Parser p;
  p.tokens = lex(text);
  auto e = p.parse(0);
  if (p.peek().type != Token::End)
    fail("unexpected " + p.found());
  std::lock_guard lock(mutex);
  if (cache.size() >= 4096)
    cache.clear();
  cache.emplace(text, e);
  return e;
}

void checkExpr(const std::string &text, const World &w, const std::string &path) {
  Expr e;
  try {
    e = compileExpr(standIns(text));
  } catch (const Error &error) {
    throw Error("invalid_field", path + ": " + error.what());
  }
  std::function<void(const ExprNode &)> walk = [&](const ExprNode &n) {
    if (n.kind == ExprNode::Var && n.name != "tick" && n.name != "time" &&
        !w.vars.contains(n.name)) {
      if (n.name.rfind("__", 0) == 0)
        throw Error("invalid_field", path +
                                         ": write '$entity' (in quotes) for the id as text, or " +
                                         "$entity.field for one of its fields");
      throw Error("invalid_field",
                  path + ": unknown variable '" + n.name + "'; declare it in vars first");
    }
    for (const auto &arg : n.args)
      walk(*arg);
  };
  walk(*e);
}

Json evalExpr(const ExprNode &n, const World &w) {
  switch (n.kind) {
  case ExprNode::Literal:
    return n.value;
  case ExprNode::Var: {
    if (auto it = w.vars.find(n.name); it != w.vars.end())
      return it->second;
    if (n.name == "tick")
      return w.tick;
    if (n.name == "time")
      return numberValue(w.tick / 60.0);
    fail("unknown variable '" + n.name + "'");
  }
  case ExprNode::Ref:
    return lookupPath(w, n.name).value_or(nullptr);
  case ExprNode::Unary: {
    auto v = evalExpr(*n.args[0], w);
    if (n.name == "!")
      return !truthyValue(v);
    return numberValue(n.name == "-" ? -number(v, "-") : number(v, "+"));
  }
  case ExprNode::And:
    return truthyValue(evalExpr(*n.args[0], w)) && truthyValue(evalExpr(*n.args[1], w));
  case ExprNode::Or:
    return truthyValue(evalExpr(*n.args[0], w)) || truthyValue(evalExpr(*n.args[1], w));
  case ExprNode::Ternary:
    return evalExpr(*n.args[truthyValue(evalExpr(*n.args[0], w)) ? 1 : 2], w);
  case ExprNode::Call:
    return call(n, w);
  case ExprNode::Binary:
    break;
  }
  auto a = evalExpr(*n.args[0], w), b = evalExpr(*n.args[1], w);
  const auto &op = n.name;
  if (op == "==")
    return equal(a, b);
  if (op == "!=")
    return !equal(a, b);
  if (op == "+" && (a.is_string() || b.is_string()))
    return limited(display(a) + display(b));
  if ((op == "<" || op == "<=" || op == ">" || op == ">=") && a.is_string() && b.is_string()) {
    auto c = a.get<std::string>().compare(b.get<std::string>());
    return op == "<" ? c < 0 : op == "<=" ? c <= 0 : op == ">" ? c > 0 : c >= 0;
  }
  double x = number(a, "'" + op + "'"), y = number(b, "'" + op + "'");
  if (op == "<")
    return x < y;
  if (op == "<=")
    return x <= y;
  if (op == ">")
    return x > y;
  if (op == ">=")
    return x >= y;
  if (op == "+")
    return numberValue(x + y);
  if (op == "-")
    return numberValue(x - y);
  if (op == "*")
    return numberValue(x * y);
  if ((op == "/" || op == "%") && y == 0)
    fail("division by zero");
  if (op == "/")
    return numberValue(x / y);
  return numberValue(x - y * std::floor(x / y)); // %: the sign of the divisor, like Python
}

Json evaluate(const std::string &text, const World &w) { return evalExpr(*compileExpr(text), w); }

bool truthyValue(const Json &v) {
  if (v.is_boolean())
    return v.get<bool>();
  if (v.is_number())
    return v.get<double>() != 0;
  if (v.is_string() || v.is_array() || v.is_object())
    return !v.empty();
  return false;
}

std::string display(const Json &v) {
  if (v.is_string())
    return v.get<std::string>();
  if (v.is_boolean())
    return v.get<bool>() ? "true" : "false";
  if (v.is_null())
    return "null";
  if (v.is_number_integer())
    return std::to_string(v.get<int64_t>());
  if (v.is_number()) {
    double d = v.get<double>();
    if (d == std::floor(d) && std::abs(d) < 1e15)
      return std::to_string((long long)d);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.setf(std::ios::fixed);
    out.precision(6);
    out << d;
    auto s = out.str();
    while (s.back() == '0')
      s.pop_back();
    if (s.back() == '.')
      s.pop_back();
    return s;
  }
  return v.dump();
}

std::optional<Json> lookupPath(const World &w, const std::string &path) {
  if (auto it = w.vars.find(path); it != w.vars.end())
    return it->second;
  if (path == "tick")
    return Json(w.tick);
  if (path == "time")
    return numberValue(w.tick / 60.0);
  // The longest id that exists: parts are OWNER.PART (torch.flame.position.y).
  for (auto dot = path.rfind('.'); dot != std::string::npos && dot > 0;
       dot = path.rfind('.', dot - 1)) {
    auto it = w.entities.find(path.substr(0, dot));
    if (it != w.entities.end())
      return field(it->first, it->second, path.substr(dot + 1));
  }
  return std::nullopt;
}
} // namespace rylvo

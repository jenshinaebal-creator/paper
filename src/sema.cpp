#include "sema.h"

#include "cffi.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace paper {

using namespace types;

namespace {
bool decodeHexBytes(const std::string &text, std::string &bytes);
}

Sema::Sema(std::shared_ptr<Program> program, std::string filename,
           LibraryMap libraries, bool libraryMode, std::string cPrefix,
           bool runtimeSymbols)
    : program_(std::move(program)), file_(std::move(filename)),
      libraries_(std::move(libraries)), libraryMode_(libraryMode),
      cPrefix_(std::move(cPrefix)), runtimeSymbols_(runtimeSymbols) {}

void Sema::error(int line, int col, const std::string &message) const {
    throw CompileError(line, col, message);
}

void Sema::pushScope() {
    scopes_.emplace_back();
}

void Sema::popScope() {
    if (scopes_.empty()) return;
    scopes_.pop_back();
}

std::shared_ptr<VarSym> Sema::lookupVar(const std::string &name, int line, int col) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) return found->second;
    }
    error(line, col, "unknown variable '" + name + "'");
}

bool Sema::hasVar(const std::string &name) const {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        if (it->find(name) != it->end()) return true;
    }
    return false;
}

std::shared_ptr<VarSym> Sema::declareVar(const std::string &name, TypePtr type,
                                         int line, int col) {
    if (scopes_.empty()) pushScope();
    auto &scope = scopes_.back();
    if (scope.find(name) != scope.end())
        error(line, col, "variable '" + name + "' is already declared in this scope");
    auto sym = std::make_shared<VarSym>();
    sym->name = name;
    sym->type = std::move(type);
    scope[name] = sym;
    return sym;
}

void Sema::installBuiltins() {
    // Runtime-mode objects define the runtime symbols themselves; installing
    // the normal builtin table would collide with their own functions.
    if (runtimeSymbols_) return;
    if (hasMainLib_) installMainLib();
    if (hasStdFile_) installStdFile();
    if (hasRnd_) installRnd();
    if (hasSys_) installSys();
}

void Sema::installMainLib() {
    auto add = [&](const std::string &name, TypePtr ret,
                   std::vector<Param> params, const std::string &asmName) {
        auto fn = std::make_shared<FunctionInfo>();
        fn->name = name;
        fn->ret = std::move(ret);
        fn->params = std::move(params);
        fn->asmName = asmName;
        fn->isBuiltin = true;
        fn->line = 1;
        fn->col = 1;
        functions_[name] = fn.get();
        program_->functions.push_back(fn);
    };

    // MainLib. These are implemented by the runtime object linked into every
    // program; the import only makes their names visible.
    add("print", dynamicType(),
        {Param{dynamicType(), "text", nullptr}}, "paper_print");
    add("eprint", dynamicType(),
        {Param{dynamicType(), "text", nullptr}}, "paper_eprint");
    add("input", voidType(),
        {Param{pointerTo(stringType()), "buffer", nullptr}}, "paper_input");
    add("getch", voidType(),
        {Param{pointerTo(charType()), "buffer", nullptr}}, "paper_getch");
    add("alloc", stringType(),
        {Param{int64Type(), "bytes", nullptr}}, "paper_alloc");
    add("strlen", int64Type(),
        {Param{stringType(), "text", nullptr}}, "paper_strlen");
    add("parse_int", int64Type(),
        {Param{stringType(), "text", nullptr}, Param{int64Type(), "base", nullptr}},
        "paper_parse_int");
    add("parse_float", float64Type(),
        {Param{stringType(), "text", nullptr}}, "paper_parse_float");

    // `bytes` is a builtin growable binary buffer. The constructor functions
    // live in MainLib; the methods are lowered through the same function table
    // with the receiver prepended, exactly like the file methods.
    add("bytes_alloc", bytesType(),
        {Param{int64Type(), "length", nullptr}}, "paper_bytes_alloc");
    add("bytes_from_string", bytesType(),
        {Param{stringType(), "text", nullptr}}, "paper_bytes_from_string");
    add("bytes.length", int64Type(),
        {Param{bytesType(), "handle", nullptr}}, "paper_bytes_length");
    add("bytes.append_char", bytesType(),
        {Param{bytesType(), "handle", nullptr},
         Param{charType(), "value", nullptr}},
        "paper_bytes_append_char");
    add("bytes.append_string", bytesType(),
        {Param{bytesType(), "handle", nullptr},
         Param{stringType(), "text", nullptr}},
        "paper_bytes_append_string");
    add("bytes.append_bytes", bytesType(),
        {Param{bytesType(), "handle", nullptr},
         Param{bytesType(), "other", nullptr}},
        "paper_bytes_append_bytes");
    add("bytes.append_int", bytesType(),
        {Param{bytesType(), "handle", nullptr},
         Param{int64Type(), "value", nullptr},
         Param{int64Type(), "base", nullptr}},
        "paper_bytes_append_int");
    add("bytes.to_string", stringType(),
        {Param{bytesType(), "handle", nullptr}}, "paper_bytes_to_string");
    add("bytes.equals", boolType(),
        {Param{bytesType(), "handle", nullptr},
         Param{stringType(), "text", nullptr}},
        "paper_bytes_equals");
}

void Sema::installStdFile() {
    auto add = [&](const std::string &name, TypePtr ret,
                   std::vector<Param> params, const std::string &asmName) {
        auto fn = std::make_shared<FunctionInfo>();
        fn->name = name;
        fn->ret = std::move(ret);
        fn->params = std::move(params);
        fn->asmName = asmName;
        fn->isBuiltin = true;
        fn->line = 1;
        fn->col = 1;
        functions_[name] = fn.get();
        program_->functions.push_back(fn);
    };

    // StdFileIO: `file.open` is a static constructor, the rest are methods on
    // file handles. Sema lowers `handle.method(x)` to these calls with the
    // receiver prepended as the first argument.
    add("file.open", fileType(),
        {Param{stringType(), "name", nullptr}}, "paper_file_open");
    add("file.append", fileType(),
        {Param{fileType(), "handle", nullptr},
         Param{dynamicType(), "text", nullptr}},
        "paper_file_append");
    add("file.write", fileType(),
        {Param{fileType(), "handle", nullptr},
         Param{dynamicType(), "text", nullptr}},
        "paper_file_write");
    add("file.read", int64Type(),
        {Param{fileType(), "handle", nullptr},
         Param{pointerTo(dynamicType()), "buffer", nullptr}},
        "paper_file_read");
    add("file.size", int64Type(),
        {Param{fileType(), "handle", nullptr}}, "paper_file_size");
    add("file.read_at", bytesType(),
        {Param{fileType(), "handle", nullptr},
         Param{int64Type(), "offset", nullptr},
         Param{int64Type(), "length", nullptr}},
        "paper_file_read_at");
    add("file.write_bytes", fileType(),
        {Param{fileType(), "handle", nullptr},
         Param{bytesType(), "data", nullptr}},
        "paper_file_write_bytes");
    add("file.append_bytes", fileType(),
        {Param{fileType(), "handle", nullptr},
         Param{bytesType(), "data", nullptr}},
        "paper_file_append_bytes");
}

void Sema::installSys() {
    auto add = [&](const std::string &name, TypePtr ret,
                   std::vector<Param> params, const std::string &asmName) {
        auto fn = std::make_shared<FunctionInfo>();
        fn->name = name;
        fn->ret = std::move(ret);
        fn->params = std::move(params);
        fn->asmName = asmName;
        fn->isBuiltin = true;
        fn->line = 1;
        fn->col = 1;
        functions_[name] = fn.get();
        program_->functions.push_back(fn);
    };

    add("sys.run", int64Type(),
        {Param{stringType(), "command", nullptr}}, "paper_sys_run");
    add("sys.run_capture", int64Type(),
        {Param{stringType(), "command", nullptr},
         Param{bytesType(), "output", nullptr}},
        "paper_sys_run_capture");
    add("sys.env", stringType(),
        {Param{stringType(), "name", nullptr}}, "paper_sys_env");
}

void Sema::installRnd() {
    auto fn = std::make_shared<FunctionInfo>();
    fn->name = "rnd";
    fn->ret = dynamicType();
    fn->params = {Param{dynamicType(), "min", nullptr},
                  Param{dynamicType(), "max", nullptr},
                  Param{pointerTo(dynamicType()), "buffer", nullptr}};
    fn->asmName = "paper_rnd";
    fn->isBuiltin = true;
    fn->line = 1;
    fn->col = 1;
    functions_["rnd"] = fn.get();
    program_->functions.push_back(fn);
}

void Sema::installLibrary(const LibraryInfo &library, int line, int col) {
    for (const LibraryFunction &imported : library.functions) {
        auto existing = functions_.find(imported.name);
        if (existing != functions_.end()) {
            std::string message =
                "function '" + imported.name + "' from library '" +
                library.name + "' conflicts with an existing function";
            error(line, col, message);
        }

        auto fn = std::make_shared<FunctionInfo>();
        fn->name = imported.name;
        fn->ret = imported.ret;
        fn->asmName = "paper_fn_" + imported.name;
        fn->isBuiltin = true; // imported: declared here, emitted in the .o
        fn->line = line;
        fn->col = col;
        for (std::size_t i = 0; i < imported.params.size(); ++i)
            fn->params.push_back(Param{imported.params[i],
                                       "arg" + std::to_string(i + 1), nullptr});
        functions_[fn->name] = fn.get();
        program_->functions.push_back(fn);
    }

    // Library structs are installed before registerStructs, so validateTypeUse
    // and resolveMember already see them. Their layout comes from the object's
    // metadata: recomputing it would silently drift from the producer.
    for (const LibraryStruct &imported : library.structs) {
        if (findStruct(imported.name)) {
            error(line, col,
                  "struct '" + imported.name + "' from library '" + library.name +
                      "' conflicts with an existing struct");
        }
        for (const auto &declared : program_->structs) {
            if (!declared->isImported && declared->name == imported.name) {
                error(line, col,
                      "struct '" + imported.name + "' from library '" +
                          library.name +
                          "' conflicts with a struct declared in this file");
            }
        }

        auto info = std::make_shared<StructInfo>();
        info->name = imported.name;
        info->isClass = imported.isClass;
        info->isImported = true;
        info->size = imported.size;
        info->line = line;
        info->col = col;
        for (const auto &field : imported.fields) {
            FieldInfo entry;
            entry.name = std::get<0>(field);
            entry.type = types::parseTypeName(std::get<1>(field));
            entry.offset = std::get<2>(field);
            entry.isPrivate = std::get<3>(field);
            entry.line = line;
            entry.col = col;
            info->fields.push_back(entry);
        }

        // Interned type: the size and class-ness must be visible through every
        // `Name` reference in the consumer, and codegen allocates from it.
        TypePtr type = structType(imported.name);
        type->structSize = imported.size;
        type->isClass = imported.isClass;
        structs_[imported.name] = info;
        program_->structs.push_back(info);
    }

    // Methods are owner-scoped. They are not added to the global function
    // table; the call path finds them through StructInfo::methods, and codegen
    // calls the producer's `paper_m_<Owner>_<name>` symbol.
    for (const LibraryMethod &imported : library.methods) {
        StructInfo *owner = findStruct(imported.owner);
        if (!owner) {
            error(line, col,
                  "method '" + imported.owner + "." + imported.name +
                      "' from library '" + library.name +
                      "' has no exported struct");
        }
        for (FunctionInfo *existing : owner->methods) {
            if (existing->name == imported.name) {
                error(line, col,
                      "method '" + imported.owner + "." + imported.name +
                          "' from library '" + library.name + "' is duplicated");
            }
        }

        auto fn = std::make_shared<FunctionInfo>();
        fn->name = imported.name;
        fn->owner = imported.owner;
        fn->isMethod = true;
        fn->isBuiltin = true;
        fn->asmName = "paper_m_" + imported.owner + "_" + imported.name;
        fn->ret = types::parseTypeName(imported.returnType);
        fn->line = line;
        fn->col = col;
        Param self;
        self.type = pointerTo(structType(imported.owner));
        self.name = "this";
        fn->params.push_back(self);
        for (std::size_t i = 0; i < imported.params.size(); ++i) {
            fn->params.push_back(Param{types::parseTypeName(imported.params[i]),
                                       "arg" + std::to_string(i + 1), nullptr});
        }
        owner->methods.push_back(fn.get());
        program_->functions.push_back(fn);
    }

    // Compile-time constants are inlined into the consumer, so they need no
    // symbol in the object: the metadata carries the canonical value text.
    for (const LibraryConstant &imported : library.constants) {
        if (constants_.count(imported.name) || functions_.count(imported.name))
            error(line, col,
                  "constant '" + imported.name + "' from library '" +
                      library.name + "' conflicts with an existing name");
        TypePtr type = types::parseTypeName(imported.typeName);
        TypeKind kind = type ? type->kind : TypeKind::Void;
        bool allowed = kind == TypeKind::Bool || kind == TypeKind::Char ||
                       kind == TypeKind::Int8 || kind == TypeKind::Int16 ||
                       kind == TypeKind::Int32 || kind == TypeKind::Int64 ||
                       kind == TypeKind::Float64 || kind == TypeKind::String;
        if (!type || !allowed)
            error(line, col,
                  "constant '" + imported.name + "' from library '" +
                      library.name + "' has unsupported type '" +
                      imported.typeName + "'");
        ConstValue raw;
        if (kind == TypeKind::String) {
            raw.kind = ConstValue::Kind::String;
            if (!decodeHexBytes(imported.valueText, raw.s))
                error(line, col,
                      "constant '" + imported.name + "' from library '" +
                          library.name + "' has a malformed string value");
        } else if (kind == TypeKind::Float64) {
            std::string text = imported.valueText;
            if (text.empty() || text.compare(0, 2, "0x") != 0)
                error(line, col,
                      "constant '" + imported.name + "' from library '" +
                          library.name + "' has a malformed double value");
            unsigned long long bits = 0;
            try {
                bits = std::stoull(text, nullptr, 16);
            } catch (...) {
                error(line, col,
                      "constant '" + imported.name + "' from library '" +
                          library.name + "' has a malformed double value");
            }
            raw.kind = ConstValue::Kind::Double;
            std::memcpy(&raw.d, &bits, sizeof(bits));
        } else {
            raw.kind = kind == TypeKind::Bool ? ConstValue::Kind::Bool
                                              : ConstValue::Kind::Int;
            try {
                raw.i = std::stoll(imported.valueText, nullptr, 10);
            } catch (...) {
                error(line, col,
                      "constant '" + imported.name + "' from library '" +
                          library.name + "' has a malformed numeric value");
            }
        }
        ConstValue converted =
            convertConst(raw, type, line, col, imported.name);
        constants_[imported.name] = ConstInfo{type, converted};
    }
}

namespace {

long long wrapInt(long long value, int bits) {
    if (bits >= 64) return value;
    unsigned long long mask = (1ULL << bits) - 1;
    unsigned long long raw = static_cast<unsigned long long>(value) & mask;
    unsigned long long sign = 1ULL << (bits - 1);
    if (raw & sign) raw |= ~mask;
    return static_cast<long long>(raw);
}

std::string hexBytes(const std::string &bytes) {
    if (bytes.empty()) return "-";
    static const char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (unsigned char byte : bytes) {
        text.push_back(digits[byte >> 4]);
        text.push_back(digits[byte & 0xF]);
    }
    return text;
}

bool decodeHexBytes(const std::string &text, std::string &bytes) {
    bytes.clear();
    if (text.empty() || text == "-") return true;
    if (text.size() % 2 != 0) return false;
    auto value = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < text.size(); i += 2) {
        int high = value(text[i]);
        int low = value(text[i + 1]);
        if (high < 0 || low < 0) return false;
        bytes.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

std::string hexU64(unsigned long long value) {
    static const char digits[] = "0123456789abcdef";
    std::string text = "0x";
    for (int i = 60; i >= 0; i -= 4) text.push_back(digits[(value >> i) & 0xF]);
    return text;
}

} // namespace

void Sema::resolveConstants() {
    if (program_->consts.empty()) return;
    std::set<std::string> seen;
    for (auto &decl : program_->consts) {
        if (!decl->type)
            error(decl->line, decl->col, "constant has no type");
        TypeKind kind = decl->type->kind;
        bool allowed = kind == TypeKind::Bool || kind == TypeKind::Char ||
                       kind == TypeKind::Int8 || kind == TypeKind::Int16 ||
                       kind == TypeKind::Int32 || kind == TypeKind::Int64 ||
                       kind == TypeKind::Float64 ||
                       kind == TypeKind::String;
        if (!allowed)
            error(decl->line, decl->col,
                  "constant '" + decl->name + "' cannot have type '" +
                      nameOf(decl->type) + "'");
        if (!seen.insert(decl->name).second)
            error(decl->line, decl->col,
                  "duplicate constant '" + decl->name + "'");
        if (constants_.count(decl->name))
            error(decl->line, decl->col,
                  "constant '" + decl->name +
                      "' conflicts with an existing constant");
        if (functions_.count(decl->name))
            error(decl->line, decl->col,
                  "constant '" + decl->name +
                      "' conflicts with a function");
        for (const auto &fn : program_->functions) {
            if (!fn->isMethod && fn->name == decl->name)
                error(decl->line, decl->col,
                      "constant '" + decl->name +
                          "' conflicts with a function");
        }

        ConstValue value = evaluateConst(decl->init);
        ConstValue converted =
            convertConst(value, decl->type, decl->line, decl->col, decl->name);
        if (decl->type->kind == TypeKind::String) {
            decl->valueText = hexBytes(converted.s);
        } else if (decl->type->kind == TypeKind::Float64) {
            unsigned long long bits = 0;
            std::memcpy(&bits, &converted.d, sizeof(bits));
            decl->valueText = hexU64(bits);
        } else {
            decl->valueText = std::to_string(converted.i);
        }
        constants_[decl->name] = ConstInfo{decl->type, converted};
    }
}

Sema::ConstValue Sema::evaluateConst(const ExprPtr &expr) {
    auto fail = [&](const std::string &message) -> ConstValue {
        error(expr->line, expr->col, message);
    };
    switch (expr->kind) {
        case Expr::Kind::IntLit: {
            ConstValue value;
            value.kind = ConstValue::Kind::Int;
            value.i = expr->ival;
            return value;
        }
        case Expr::Kind::FloatLit: {
            ConstValue value;
            value.kind = ConstValue::Kind::Double;
            value.d = expr->fval;
            return value;
        }
        case Expr::Kind::BoolLit: {
            ConstValue value;
            value.kind = ConstValue::Kind::Bool;
            value.i = expr->bval ? 1 : 0;
            return value;
        }
        case Expr::Kind::CharLit: {
            ConstValue value;
            value.kind = ConstValue::Kind::Int;
            value.i = expr->ival;
            return value;
        }
        case Expr::Kind::StringLit: {
            ConstValue value;
            value.kind = ConstValue::Kind::String;
            value.s = expr->sval;
            return value;
        }
        case Expr::Kind::Var: {
            auto found = constants_.find(expr->name);
            if (found == constants_.end())
                return fail("unknown constant '" + expr->name +
                            "' (constants are evaluated in declaration order)");
            return found->second.value;
        }
        case Expr::Kind::Unary: {
            ConstValue operand = evaluateConst(expr->a);
            if (expr->op == "+") return operand;
            if (expr->op == "-") {
                if (operand.kind == ConstValue::Kind::Double) {
                    operand.d = -operand.d;
                    return operand;
                }
                if (operand.kind == ConstValue::Kind::Int ||
                    operand.kind == ConstValue::Kind::Bool) {
                    operand.kind = ConstValue::Kind::Int;
                    operand.i = -operand.i;
                    return operand;
                }
                return fail("operator '-' requires a numeric constant");
            }
            if (expr->op == "~") {
                if (operand.kind != ConstValue::Kind::Int)
                    return fail("operator '~' requires an integer constant");
                operand.i = ~operand.i;
                return operand;
            }
            if (expr->op == "!") {
                if (operand.kind != ConstValue::Kind::Bool)
                    return fail("operator '!' requires a bool constant");
                operand.i = operand.i ? 0 : 1;
                return operand;
            }
            return fail("unknown unary operator in constant expression");
        }
        case Expr::Kind::Binary: {
            ConstValue a = evaluateConst(expr->a);
            ConstValue b = evaluateConst(expr->b);
            const std::string &op = expr->op;
            auto boolResult = [&](bool result) {
                ConstValue value;
                value.kind = ConstValue::Kind::Bool;
                value.i = result ? 1 : 0;
                return value;
            };
            if (op == "&&" || op == "||") {
                if (a.kind != ConstValue::Kind::Bool ||
                    b.kind != ConstValue::Kind::Bool)
                    return fail("operator '" + op + "' requires bool constants");
                return boolResult(op == "&&" ? (a.i && b.i) : (a.i || b.i));
            }
            bool numericA = a.kind == ConstValue::Kind::Int ||
                            a.kind == ConstValue::Kind::Double ||
                            a.kind == ConstValue::Kind::Bool;
            bool numericB = b.kind == ConstValue::Kind::Int ||
                            b.kind == ConstValue::Kind::Double ||
                            b.kind == ConstValue::Kind::Bool;
            bool bothDouble = a.kind == ConstValue::Kind::Double ||
                              b.kind == ConstValue::Kind::Double;
            if (op == "==" || op == "!=" || op == "<" || op == ">" ||
                op == "<=" || op == ">=") {
                int comparison = 0;
                if (numericA && numericB) {
                    double left = a.kind == ConstValue::Kind::Double
                                      ? a.d
                                      : static_cast<double>(a.i);
                    double right = b.kind == ConstValue::Kind::Double
                                       ? b.d
                                       : static_cast<double>(b.i);
                    comparison = left < right ? -1 : (left > right ? 1 : 0);
                } else if (a.kind == ConstValue::Kind::String &&
                           b.kind == ConstValue::Kind::String) {
                    comparison = a.s.compare(b.s);
                    comparison = comparison < 0 ? -1 : (comparison > 0 ? 1 : 0);
                } else {
                    return fail("comparison needs matching constant types");
                }
                if (op == "==") return boolResult(comparison == 0);
                if (op == "!=") return boolResult(comparison != 0);
                if (op == "<") return boolResult(comparison < 0);
                if (op == ">") return boolResult(comparison > 0);
                if (op == "<=") return boolResult(comparison <= 0);
                return boolResult(comparison >= 0);
            }
            if (op == "+" && a.kind == ConstValue::Kind::String &&
                b.kind == ConstValue::Kind::String) {
                ConstValue value;
                value.kind = ConstValue::Kind::String;
                value.s = a.s + b.s;
                return value;
            }
            if (!numericA || !numericB)
                return fail("operator '" + op +
                            "' requires numeric constants");
            if (bothDouble) {
                double left = a.kind == ConstValue::Kind::Double
                                  ? a.d
                                  : static_cast<double>(a.i);
                double right = b.kind == ConstValue::Kind::Double
                                   ? b.d
                                   : static_cast<double>(b.i);
                ConstValue value;
                value.kind = ConstValue::Kind::Double;
                if (op == "+") value.d = left + right;
                else if (op == "-") value.d = left - right;
                else if (op == "*") value.d = left * right;
                else if (op == "/") {
                    if (right == 0.0) return fail("division by zero");
                    value.d = left / right;
                } else {
                    return fail("operator '" + op +
                                "' is not defined for double constants");
                }
                return value;
            }
            ConstValue value;
            value.kind = ConstValue::Kind::Int;
            if (op == "+") value.i = a.i + b.i;
            else if (op == "-") value.i = a.i - b.i;
            else if (op == "*") value.i = a.i * b.i;
            else if (op == "/") {
                if (b.i == 0) return fail("division by zero");
                value.i = a.i / b.i;
            } else if (op == "%") {
                if (b.i == 0) return fail("division by zero");
                value.i = a.i % b.i;
            } else {
                return fail("operator '" + op +
                            "' is not defined for integer constants");
            }
            return value;
        }
        case Expr::Kind::Cast: {
            ConstValue operand = evaluateConst(expr->a);
            TypePtr target = expr->castType;
            if (target->kind == TypeKind::Bool) {
                if (operand.kind == ConstValue::Kind::Double) {
                    ConstValue value;
                    value.kind = ConstValue::Kind::Bool;
                    value.i = operand.d != 0.0 ? 1 : 0;
                    return value;
                }
                ConstValue value;
                value.kind = ConstValue::Kind::Bool;
                value.i = operand.i != 0 ? 1 : 0;
                return value;
            }
            if (target->isInteger()) {
                long long number = operand.kind == ConstValue::Kind::Double
                                       ? static_cast<long long>(operand.d)
                                       : operand.i;
                ConstValue value;
                value.kind = ConstValue::Kind::Int;
                if (target->kind == TypeKind::Char)
                    value.i = static_cast<signed char>(number & 0xFF);
                else
                    value.i = wrapInt(number, target->byteSize() * 8);
                return value;
            }
            if (target->kind == TypeKind::Float32 ||
                target->kind == TypeKind::Float64) {
                ConstValue value;
                value.kind = ConstValue::Kind::Double;
                value.d = operand.kind == ConstValue::Kind::Double
                              ? operand.d
                              : static_cast<double>(operand.i);
                return value;
            }
            return fail("cannot cast a constant expression to '" +
                        nameOf(target) + "'");
        }
        default:
            return fail(
                "constant initializer must be a literal or constant expression");
    }
}

Sema::ConstValue Sema::convertConst(const ConstValue &value, const TypePtr &target,
                                    int line, int col, const std::string &name) {
    auto fail = [&](const std::string &message) -> ConstValue {
        error(line, col, "constant '" + name + "': " + message);
    };
    switch (target->kind) {
        case TypeKind::Bool:
            if (value.kind != ConstValue::Kind::Bool)
                return fail("initializer must be a bool constant");
            return value;
        case TypeKind::Char: {
            if (value.kind != ConstValue::Kind::Int)
                return fail("initializer must be an integer constant");
            if (value.i < -128 || value.i > 255)
                return fail("value does not fit in char");
            ConstValue result;
            result.kind = ConstValue::Kind::Int;
            result.i = value.i;
            return result;
        }
        case TypeKind::Int8:
        case TypeKind::Int16:
        case TypeKind::Int32:
        case TypeKind::Int64: {
            if (value.kind != ConstValue::Kind::Int)
                return fail("initializer must be an integer constant");
            int bits = target->byteSize() * 8;
            if (bits < 64) {
                long long minimum = -(1LL << (bits - 1));
                long long maximum = (1LL << (bits - 1)) - 1;
                if (value.i < minimum || value.i > maximum)
                    return fail("value does not fit in " + nameOf(target));
            }
            return value;
        }
        case TypeKind::Float64:
            if (value.kind == ConstValue::Kind::Int) {
                ConstValue result;
                result.kind = ConstValue::Kind::Double;
                result.d = static_cast<double>(value.i);
                return result;
            }
            if (value.kind != ConstValue::Kind::Double)
                return fail("initializer must be numeric");
            return value;
        case TypeKind::String:
            if (value.kind != ConstValue::Kind::String)
                return fail("initializer must be a string literal");
            return value;
        default:
            return fail("unsupported constant type '" + nameOf(target) + "'");
    }
}

ExprPtr Sema::constantExpr(const ConstInfo &constant, int line, int col) {
    const ConstValue &value = constant.value;
    ExprPtr expr;
    if (constant.type->kind == TypeKind::Bool) {
        auto literal = std::make_shared<Expr>(Expr::Kind::BoolLit);
        literal->bval = value.i != 0;
        expr = literal;
    } else if (constant.type->kind == TypeKind::String) {
        auto literal = std::make_shared<Expr>(Expr::Kind::StringLit);
        literal->sval = value.s;
        expr = literal;
    } else if (constant.type->kind == TypeKind::Float64) {
        auto literal = std::make_shared<Expr>(Expr::Kind::FloatLit);
        literal->fval = value.d;
        expr = literal;
    } else if (constant.type->kind == TypeKind::Char) {
        auto literal = std::make_shared<Expr>(Expr::Kind::CharLit);
        literal->ival = value.i;
        expr = literal;
    } else {
        auto literal = std::make_shared<Expr>(Expr::Kind::IntLit);
        literal->ival = value.i;
        expr = literal;
    }
    expr->line = line;
    expr->col = col;
    expr->type = constant.type;
    return expr;
}

void Sema::validateTypeUse(const TypePtr &type, int line, int col) {
    if (!type) return;
    if (type->kind == TypeKind::File && !hasStdFile_)
        error(line, col,
              "type 'file' requires <IMPORT>StdFileIO<IMPORT>");
    if (type->kind == TypeKind::Bytes && !hasMainLib_)
        error(line, col,
              "type 'bytes' requires <IMPORT>MainLib<IMPORT>");
    if (type->kind == TypeKind::Vector) {
        if (!hasVector_)
            error(line, col,
                  "type 'Vector' requires <IMPORT>Vector<IMPORT>");
        if (!type->element || type->element->kind == TypeKind::Void)
            error(line, col, "Vector element type cannot be void");
        int elementSize = type->element->byteSize();
        if (elementSize < 1 || elementSize > 16)
            error(line, col,
                  "Vector element type '" + nameOf(type->element) +
                      "' must occupy 1 to 16 bytes");
        validateTypeUse(type->element, line, col);
    }
    if (type->kind == TypeKind::Pointer) validateTypeUse(type->pointee, line, col);
    if (type->kind == TypeKind::Struct) {
        if (!findStruct(type->structName))
            error(line, col, "unknown type '" + type->structName + "'");
    }
}

StructInfo *Sema::findStruct(const std::string &name) const {
    auto it = structs_.find(name);
    return it == structs_.end() ? nullptr : it->second.get();
}

// True when the enclosing function is a method of `owner`, which is the only
// place a private member may be named.
bool Sema::insideOwner(const std::string &owner) const {
    return current_ && current_->isMethod && current_->owner == owner;
}

void Sema::registerStructs() {
    for (const auto &info : program_->structs) {
        if (info->isImported) continue; // installed and laid out by the library
        if (structs_.count(info->name))
            error(info->line, info->col,
                  "duplicate struct '" + info->name + "'");
        // Interned type: every `Mouse` reference in the program shares this
        // object, so the size written during layout is visible everywhere.
        TypePtr type = structType(info->name);
        type->isClass = info->isClass;
        structs_[info->name] = info;
    }

    for (const auto &info : program_->structs) {
        if (info->isImported) continue;
        layoutStruct(info, info->line, info->col);
    }

    for (const auto &fn : program_->functions) {
        if (!fn->isMethod) continue;
        if (fn->isBuiltin) continue; // imported methods keep their metadata
        StructInfo *owner = findStruct(fn->owner);
        if (!owner)
            error(fn->line, fn->col,
                  "method '" + fn->name + "' has no enclosing struct '" +
                      fn->owner + "'");
        if (!fn->body && !fn->isC)
            error(fn->line, fn->col,
                  "method '" + fn->name + "' needs a body");
        if (fn->name == "main")
            error(fn->line, fn->col, "'main' cannot be a method");
        if (fn->isC)
            error(fn->line, fn->col,
                  "methods cannot be C functions in the current version");
        for (FunctionInfo *existing : owner->methods) {
            if (existing->name == fn->name)
                error(fn->line, fn->col,
                      "duplicate method '" + fn->name + "' in '" + fn->owner + "'");
        }
        // `this` is an ordinary hidden first parameter. Callers pass the
        // receiver as argument 1, so every existing call path (register
        // allocation, stack arguments, metadata) keeps working untouched.
        Param self;
        self.type = pointerTo(structType(fn->owner));
        self.name = "this";
        fn->params.insert(fn->params.begin(), self);
        owner->methods.push_back(fn.get());
    }
}

// Field defaults are ordinary constant expressions: they are type-checked once
// here, in a scope with no locals, and every declaration of the struct re-emits
// the already-coerced expression.
void Sema::resolveFieldDefaults() {
    current_ = nullptr;
    scopes_.clear();
    for (const auto &info : program_->structs) {
        for (auto &field : info->fields) {
            if (!field.init) continue;
            resolveExpr(field.init);
            field.init = coerce(field.init, field.type, false,
                                "default value of field '" + field.name + "'");
        }
    }
}

void Sema::layoutStruct(const std::shared_ptr<StructInfo> &info, int line,
                        int col) {
    (void)line;
    (void)col;
    auto state = layoutState_.find(info->name);
    if (state != layoutState_.end()) {
        // Already laid out, or currently being laid out as part of a cycle.
        // A struct-typed field is only an 8-byte handle, so a cycle never
        // needs the pointee's size to finish this layout.
        return;
    }
    layoutState_[info->name] = 1;

    int offset = 0;
    for (auto &field : info->fields) {
        TypePtr type = field.type;
        if (!type || type->kind == TypeKind::Void)
            error(field.line, field.col,
                  "field '" + field.name + "' cannot have type void");
        if (type->kind == TypeKind::Struct) {
            auto nested = structs_.find(type->structName);
            if (nested == structs_.end())
                error(field.line, field.col,
                      "unknown type '" + type->structName + "'");
            // Imported layouts are authoritative; never recompute them.
            if (!nested->second->isImported)
                layoutStruct(nested->second, field.line, field.col);
        }
        if (type->kind == TypeKind::File && !hasStdFile_)
            error(field.line, field.col,
                  "type 'file' requires <IMPORT>StdFileIO<IMPORT>");
        if (type->kind == TypeKind::Vector && !hasVector_)
            error(field.line, field.col,
                  "type 'Vector' requires <IMPORT>Vector<IMPORT>");

        // Fields sit on 8-byte boundaries; dynamic takes two words.
        field.offset = offset;
        offset += type->kind == TypeKind::Dynamic ? 16 : 8;
    }
    info->size = offset == 0 ? 8 : offset;
    structType(info->name)->structSize = info->size;
    layoutState_[info->name] = 2;
}

void Sema::registerFunctions() {
    for (auto &fn : program_->functions) {
        if (fn->isBuiltin) continue;
        if (fn->isMethod) {
            // Methods are reached through their struct, never through the global
            // table, so two classes may both define `draw`.
            fn->asmName = "paper_m_" + fn->owner + "_" + fn->name;
            continue;
        }
        auto found = functions_.find(fn->name);
        if (found != functions_.end()) {
            std::string msg = "duplicate function '" + fn->name + "'";
            if (found->second->isBuiltin)
                msg += " (conflicts with an imported or runtime library function)";
            error(fn->line, fn->col, msg);
        }
        if (constants_.count(fn->name))
            error(fn->line, fn->col,
                  "function '" + fn->name + "' conflicts with a constant");
        if (fn->isC) {
            if (fn->name == "main")
                error(fn->line, fn->col,
                      "'main' cannot be a C function; main needs a Paper body");
            if (!isCCompatibleType(fn->ret))
                error(fn->line, fn->col,
                      "C function '" + fn->name + "' cannot return type '" +
                          nameOf(fn->ret) + "'");
            if (!fn->hasCBody && program_->cImports.empty())
                error(fn->line, fn->col,
                      "external C declaration '" + fn->name +
                          "' needs a <C_IMPORT> header with its prototype");
            std::set<std::string> seen;
            for (auto &param : fn->params) {
                if (!seen.insert(param.name).second)
                    error(fn->line, fn->col,
                          "duplicate C parameter '" + param.name + "'");
                if (param.type->kind == TypeKind::Void)
                    error(fn->line, fn->col,
                          "C parameter '" + param.name + "' cannot be void");
                if (!isCCompatibleType(param.type))
                    error(fn->line, fn->col,
                          "C parameter '" + param.name + "' cannot use type '" +
                              nameOf(param.type) + "'");
            }
            fn->asmName = cWrapperName(cPrefix_, fn->name);
            functions_[fn->name] = fn.get();
            continue;
        }
        fn->asmName = fn->name == "main"
                          ? "paper_main"
                          : (runtimeSymbols_ ? "paper_" + fn->name
                                             : "paper_fn_" + fn->name);
        functions_[fn->name] = fn.get();
    }
}

void Sema::checkEntryPoint() {
    FunctionInfo *mainFn = nullptr;
    auto found = functions_.find("main");
    if (found != functions_.end() && !found->second->isBuiltin) mainFn = found->second;

    if (libraryMode_) {
        if (mainFn)
            error(mainFn->line, mainFn->col,
                  "'main' is not allowed in a library; libraries export "
                  "functions only");
        return;
    }

    if (!mainFn)
        error(1, 1, "program has no entry point: define function<int> main(...)");
    if (mainFn->isC)
        error(mainFn->line, mainFn->col,
              "'main' cannot be a C function; main needs a Paper body");

    using Kind = TypeKind;
    auto isArgc = [](const TypePtr &type) {
        return type->isInteger() && type->kind != TypeKind::Bool &&
               type->kind != TypeKind::Char;
    };
    auto isArgvVector = [](const TypePtr &type) {
        return type->kind == TypeKind::Vector && type->element &&
               type->element->kind == TypeKind::String;
    };
    auto isArgvRaw = [](const TypePtr &type) {
        return type->kind == TypeKind::Pointer && type->pointee &&
               type->pointee->kind == TypeKind::String;
    };

    if (!(mainFn->ret->kind == Kind::Void || mainFn->ret->isInteger()))
        error(mainFn->line, mainFn->col,
              "'main' must return void or an integer type");
    if (mainFn->params.size() > 2)
        error(mainFn->line, mainFn->col,
              "'main' takes at most 2 parameters (argc, argv)");
    if (!mainFn->params.empty() && !isArgc(mainFn->params[0].type))
        error(mainFn->line, mainFn->col,
              "first parameter of 'main' must be an integer 'argc', got '" +
                  nameOf(mainFn->params[0].type) + "'");
    if (mainFn->params.size() == 2 &&
        !isArgvVector(mainFn->params[1].type) &&
        !isArgvRaw(mainFn->params[1].type))
        error(mainFn->line, mainFn->col,
              "second parameter of 'main' must be Vector<string> argv or "
              "string* argv, got '" +
                  nameOf(mainFn->params[1].type) + "'");
}

void Sema::resolveFunction(FunctionInfo *fn) {
    current_ = fn;
    loopDepth_ = 0;
    validateTypeUse(fn->ret, fn->line, fn->col);
    pushScope();
    std::set<std::string> seen;
    for (auto &param : fn->params) {
        if (param.type->kind == TypeKind::Void)
            error(fn->line, fn->col,
                  "parameter '" + param.name + "' cannot have type void");
        if (!seen.insert(param.name).second)
            error(fn->line, fn->col, "duplicate parameter '" + param.name + "'");
        validateTypeUse(param.type, fn->line, fn->col);
        param.sym = declareVar(param.name, param.type, fn->line, fn->col);
    }
    resolveBlock(fn->body, false);
    popScope();
    current_ = nullptr;
}

void Sema::resolveBlock(const std::shared_ptr<BlockStmt> &block, bool createScope) {
    if (createScope) pushScope();
    for (const auto &stmt : block->stmts) resolveStmt(stmt);
    if (createScope) popScope();
}

void Sema::resolveStmt(const StmtPtr &stmt) {
    switch (stmt->kind) {
        case Stmt::Kind::VarDecl: {
            auto decl = std::static_pointer_cast<VarDeclStmt>(stmt);
            if (decl->declared->kind == TypeKind::Void)
                error(decl->line, decl->col,
                      "variable '" + decl->name + "' cannot have type void");
            validateTypeUse(decl->declared, decl->line, decl->col);
            if (decl->declared->kind == TypeKind::Dynamic && !decl->init)
                error(decl->line, decl->col,
                      "dynamic variable '" + decl->name + "' needs an initializer");
            if (decl->init) {
                resolveExpr(decl->init);
                decl->init = coerce(decl->init, decl->declared, false,
                                    "initializer of '" + decl->name + "'");
            }
            decl->sym = declareVar(decl->name, decl->declared, decl->line, decl->col);
            break;
        }
        case Stmt::Kind::Expr: {
            auto exprStmt = std::static_pointer_cast<ExprStmt>(stmt);
            resolveExpr(exprStmt->expr);
            break;
        }
        case Stmt::Kind::If: {
            auto ifStmt = std::static_pointer_cast<IfStmt>(stmt);
            resolveExpr(ifStmt->cond);
            ifStmt->cond = coerce(ifStmt->cond, boolType(), false, "if condition");
            resolveStmt(ifStmt->thenBranch);
            if (ifStmt->elseBranch) resolveStmt(ifStmt->elseBranch);
            break;
        }
        case Stmt::Kind::While: {
            auto whileStmt = std::static_pointer_cast<WhileStmt>(stmt);
            resolveExpr(whileStmt->cond);
            whileStmt->cond = coerce(whileStmt->cond, boolType(), false,
                                     "while condition");
            loopDepth_++;
            resolveStmt(whileStmt->body);
            loopDepth_--;
            break;
        }
        case Stmt::Kind::Return: {
            auto ret = std::static_pointer_cast<ReturnStmt>(stmt);
            if (!current_)
                error(ret->line, ret->col, "'return' outside of a function");
            if (current_->ret->kind == TypeKind::Void) {
                if (ret->value)
                    error(ret->line, ret->col,
                          "void function '" + current_->name +
                              "' cannot return a value");
            } else {
                if (!ret->value)
                    error(ret->line, ret->col,
                          "function '" + current_->name + "' must return a value");
                if (ret->annotation && !sameType(ret->annotation, current_->ret))
                    error(ret->line, ret->col,
                          "return type '" + nameOf(ret->annotation) +
                              "' does not match function return type '" +
                              nameOf(current_->ret) + "'");
                resolveExpr(ret->value);
                ret->value = coerce(ret->value, current_->ret, false,
                                    "return statement");
            }
            break;
        }
        case Stmt::Kind::Break: {
            if (loopDepth_ == 0)
                error(stmt->line, stmt->col, "'break' outside of a loop");
            break;
        }
        case Stmt::Kind::Continue: {
            if (loopDepth_ == 0)
                error(stmt->line, stmt->col, "'continue' outside of a loop");
            break;
        }
        case Stmt::Kind::Block: {
            auto block = std::static_pointer_cast<BlockStmt>(stmt);
            resolveBlock(block, true);
            break;
        }
        case Stmt::Kind::InlineAsm: {
            auto asmStmt = std::static_pointer_cast<InlineAsmStmt>(stmt);
            if (!hasAssembly_)
                error(stmt->line, stmt->col,
                      "inline assembly requires <IMPORT>assembly<IMPORT>");
            if (asmStmt->text.empty())
                error(stmt->line, stmt->col,
                      "inline assembly body is empty");
            break;
        }
    }
}

void Sema::resolveExpr(ExprPtr &expr) {
    switch (expr->kind) {
        case Expr::Kind::IntLit:
            expr->type = int64Type();
            break;
        case Expr::Kind::FloatLit:
            expr->type = float64Type();
            break;
        case Expr::Kind::BoolLit:
            expr->type = boolType();
            break;
        case Expr::Kind::CharLit:
            expr->type = charType();
            break;
        case Expr::Kind::StringLit:
            expr->type = stringType();
            break;
        case Expr::Kind::WStringLit:
            expr->type = wstringType();
            break;
        case Expr::Kind::Utf16Lit:
            expr->type = utf16Type();
            break;
        case Expr::Kind::Var: {
            if (expr->preResolved) break;
            if (!hasVar(expr->name) && current_ && current_->isMethod) {
                StructInfo *owner = findStruct(current_->owner);
                if (owner) {
                    for (const auto &field : owner->fields) {
                        if (field.name != expr->name) continue;
                        auto self = std::make_shared<Expr>(Expr::Kind::Var);
                        self->line = expr->line;
                        self->col = expr->col;
                        self->name = "this";
                        self->var = lookupVar("this", expr->line, expr->col);
                        self->type = self->var->type;
                        auto member = std::make_shared<Expr>(Expr::Kind::Member);
                        member->line = expr->line;
                        member->col = expr->col;
                        member->name = field.name;
                        member->a = self;
                        member->fieldOffset = field.offset;
                        member->type = field.type;
                        expr = member;
                        break;
                    }
                }
                if (expr->kind == Expr::Kind::Member) break;
            }
            if (!hasVar(expr->name)) {
                auto constant = constants_.find(expr->name);
                if (constant != constants_.end()) {
                    expr = constantExpr(constant->second, expr->line, expr->col);
                    break;
                }
            }
            expr->var = lookupVar(expr->name, expr->line, expr->col);
            expr->type = expr->var->type;
            break;
        }
        case Expr::Kind::Member:
            resolveMember(expr);
            break;
        case Expr::Kind::Unary: {
            resolveExpr(expr->a);
            TypePtr t = expr->a->type;
            if (expr->op == "!") {
                if (t->kind == TypeKind::Dynamic) {
                    expr->a = coerce(expr->a, boolType(), false, "operator '!'");
                    t = boolType();
                }
                if (t->kind != TypeKind::Bool)
                    error(expr->line, expr->col,
                          "operator '!' requires a bool operand, got '" +
                              nameOf(t) + "'");
                expr->type = boolType();
            } else if (expr->op == "+" || expr->op == "-") {
                if (t->kind == TypeKind::Dynamic) {
                    expr->type = dynamicType();
                    break;
                }
                if (!t->isNumeric() || t->kind == TypeKind::Bool)
                    error(expr->line, expr->col,
                          "unary '" + expr->op +
                              "' requires a numeric operand, got '" + nameOf(t) +
                              "'");
                TypePtr result = t->isFloat() ? t : promoteInt(t);
                if (!sameType(result, t))
                    expr->a = coerce(expr->a, result, false, "unary '" + expr->op + "'");
                expr->type = result;
            } else if (expr->op == "~") {
                if (!t->isInteger() || t->kind == TypeKind::Bool)
                    error(expr->line, expr->col,
                          "operator '~' requires an integer operand, got '" +
                              nameOf(t) + "'");
                TypePtr result = promoteInt(t);
                if (!sameType(result, t))
                    expr->a = coerce(expr->a, result, false, "operator '~'");
                expr->type = result;
            } else {
                error(expr->line, expr->col, "unknown unary operator '" + expr->op + "'");
            }
            break;
        }
        case Expr::Kind::Binary:
            resolveBinary(expr);
            break;
        case Expr::Kind::Assign: {
            if (expr->a->kind == Expr::Kind::Var && !hasVar(expr->a->name) &&
                constants_.count(expr->a->name))
                error(expr->line, expr->col,
                      "cannot assign to constant '" + expr->a->name + "'");
            if (expr->a->kind == Expr::Kind::Index) {
                // Resolve receiver and key once up front. A Struct receiver
                // turns `m[k] = v` into `m.set(k, v)` and `m[k] += x` into a
                // staged read/modify/write so the key is evaluated once.
                resolveExpr(expr->a->a);
                resolveExpr(expr->a->b);
                TypePtr base = expr->a->a->type;
                if (base->kind == TypeKind::Pointer) base = base->pointee;
                if (base && base->kind == TypeKind::Struct) {
                    resolveStructIndexAssign(expr);
                    break;
                }
                if (!expr->op.empty() && expr->op != "=")
                    error(expr->line, expr->col,
                          "compound assignment to a Vector or bytes element is "
                          "not supported");
                if (expr->a->a->type->kind == TypeKind::Bytes) {
                    if (!expr->a->b->type->isInteger() ||
                        expr->a->b->type->kind == TypeKind::Bool)
                        error(expr->a->b->line, expr->a->b->col,
                              "bytes index must be an integer, got '" +
                                  nameOf(expr->a->b->type) + "'");
                    expr->a->b = coerce(expr->a->b, int64Type(), false,
                                        "bytes index");
                    expr->a->type = charType();
                } else if (expr->a->a->type->kind == TypeKind::Vector) {
                    if (!expr->a->b->type->isInteger() ||
                        expr->a->b->type->kind == TypeKind::Bool)
                        error(expr->a->b->line, expr->a->b->col,
                              "Vector index must be an integer, got '" +
                                  nameOf(expr->a->b->type) + "'");
                    expr->a->b = coerce(expr->a->b, int64Type(), false,
                                        "Vector index");
                    expr->a->type = expr->a->a->type->element;
                } else {
                    error(expr->a->line, expr->a->col,
                          "indexing requires a Vector value, got '" +
                              nameOf(expr->a->a->type) + "'");
                }
                resolveExpr(expr->b);
                expr->b =
                    coerce(expr->b, expr->a->type, false, "Vector element assignment");
                expr->type = expr->a->type;
                break;
            }
            if (expr->a->kind != Expr::Kind::Var &&
                expr->a->kind != Expr::Kind::Member)
                error(expr->line, expr->col,
                      "assignment target must be a variable or a field");
            resolveExpr(expr->a);
            resolveExpr(expr->b);
            TypePtr target = expr->a->type;
            if (expr->op.empty() || expr->op == "=") {
                expr->b = coerce(expr->b, target, false, "assignment");
            } else {
                ExprPtr reference;
                if (expr->a->kind == Expr::Kind::Member) {
                    auto member = std::make_shared<Expr>(Expr::Kind::Member);
                    member->line = expr->a->line;
                    member->col = expr->a->col;
                    member->name = expr->a->name;
                    member->a = expr->a->a;
                    member->fieldOffset = expr->a->fieldOffset;
                    member->type = target;
                    reference = member;
                } else {
                    auto variable = std::make_shared<Expr>(Expr::Kind::Var);
                    variable->line = expr->a->line;
                    variable->col = expr->a->col;
                    variable->name = expr->a->name;
                    variable->var = expr->a->var;
                    variable->type = target;
                    reference = variable;
                }
                auto binary = std::make_shared<Expr>(Expr::Kind::Binary);
                binary->line = expr->line;
                binary->col = expr->col;
                binary->op = expr->op.substr(0, 1);
                binary->a = reference;
                binary->b = expr->b;
                ExprPtr binaryExpr = binary;
                resolveBinary(binaryExpr);
                expr->b = coerce(binaryExpr, target, true, "compound assignment");
            }
            expr->type = target;
            break;
        }
        case Expr::Kind::Call:
            if (expr->receiver)
                resolveMethodCall(expr);
            else
                resolveCall(expr);
            break;
        case Expr::Kind::Index: {
            resolveExpr(expr->a);
            resolveExpr(expr->b);
            TypePtr base = expr->a->type;
            if (base->kind == TypeKind::Pointer) base = base->pointee;
            if (base && base->kind == TypeKind::Struct) {
                resolveStructIndex(expr);
                break;
            }
            if (expr->a->type->kind == TypeKind::Bytes) {
                if (!expr->b->type->isInteger() ||
                    expr->b->type->kind == TypeKind::Bool)
                    error(expr->line, expr->col,
                          "bytes index must be an integer, got '" +
                              nameOf(expr->b->type) + "'");
                expr->b = coerce(expr->b, int64Type(), false, "bytes index");
                expr->type = charType();
                break;
            }
            if (expr->a->type->kind != TypeKind::Vector)
                error(expr->line, expr->col,
                      "indexing requires a Vector value, got '" +
                          nameOf(expr->a->type) + "'");
            if (!expr->b->type->isInteger() ||
                expr->b->type->kind == TypeKind::Bool)
                error(expr->line, expr->col,
                      "Vector index must be an integer, got '" +
                          nameOf(expr->b->type) + "'");
            expr->b = coerce(expr->b, int64Type(), false, "Vector index");
            expr->type = expr->a->type->element;
            break;
        }
        case Expr::Kind::VectorAppend: {
            resolveExpr(expr->a);
            resolveExpr(expr->b);
            if (expr->a->type->kind != TypeKind::Vector)
                error(expr->line, expr->col,
                      "'append' requires a Vector receiver, got '" +
                          nameOf(expr->a->type) + "'");
            expr->b = coerce(expr->b, expr->a->type->element, false,
                             "'Vector.append' argument");
            expr->type = voidType();
            break;
        }
        case Expr::Kind::VectorLength: {
            resolveExpr(expr->a);
            if (expr->a->type->kind != TypeKind::Vector)
                error(expr->line, expr->col,
                      "'length' requires a Vector receiver, got '" +
                          nameOf(expr->a->type) + "'");
            expr->type = int64Type();
            break;
        }
        case Expr::Kind::Cast: {
            resolveExpr(expr->a);
            validateTypeUse(expr->castType, expr->line, expr->col);
            if (expr->castType->kind == TypeKind::Void)
                error(expr->line, expr->col, "cannot cast to void");
            if (!canExplicit(expr->a->type, expr->castType))
                error(expr->line, expr->col,
                      "cannot cast '" + nameOf(expr->a->type) + "' to '" +
                          nameOf(expr->castType) + "'");
            expr->type = expr->castType;
            break;
        }
        case Expr::Kind::StructIndexUpdate:
            // Built fully resolved by the assignment path; nothing to do.
            break;
    }
}

void Sema::resolveBinary(ExprPtr &expr) {
    resolveExpr(expr->a);
    resolveExpr(expr->b);
    TypePtr at = expr->a->type;
    TypePtr bt = expr->b->type;
    const std::string &op = expr->op;

    auto mismatch = [&]() {
        error(expr->line, expr->col,
              "invalid operands to '" + op + "': '" + nameOf(at) + "' and '" +
                  nameOf(bt) + "'");
    };

    if (op == "&&" || op == "||") {
        if (at->kind == TypeKind::Dynamic) {
            expr->a = coerce(expr->a, boolType(), false, "operator '" + op + "'");
            at = expr->a->type;
        }
        if (bt->kind == TypeKind::Dynamic) {
            expr->b = coerce(expr->b, boolType(), false, "operator '" + op + "'");
            bt = expr->b->type;
        }
        if (at->kind != TypeKind::Bool || bt->kind != TypeKind::Bool)
            error(expr->line, expr->col,
                  "operator '" + op + "' requires bool operands, got '" +
                      nameOf(at) + "' and '" + nameOf(bt) + "'");
        expr->type = boolType();
        return;
    }

    if (op == "==" || op == "!=") {
        if (at->kind == TypeKind::Dynamic || bt->kind == TypeKind::Dynamic) {
            expr->a = coerce(expr->a, dynamicType(), false, "comparison");
            expr->b = coerce(expr->b, dynamicType(), false, "comparison");
            expr->type = boolType();
            return;
        }
        if (at->isStringLike() || bt->isStringLike()) {
            if (!at->isStringLike() || !bt->isStringLike() ||
                at->kind != bt->kind)
                mismatch();
            expr->type = boolType();
            return;
        }
        if (at->kind == TypeKind::Pointer || bt->kind == TypeKind::Pointer) {
            if (at->kind != TypeKind::Pointer || bt->kind != TypeKind::Pointer ||
                !sameType(at, bt))
                mismatch();
            expr->type = boolType();
            return;
        }
        TypePtr common = commonNumeric(at, bt, expr->line, expr->col, true,
                                       "comparison");
        expr->a = coerce(expr->a, common, false, "comparison");
        expr->b = coerce(expr->b, common, false, "comparison");
        expr->type = boolType();
        return;
    }

    if (at->kind == TypeKind::Dynamic || bt->kind == TypeKind::Dynamic) {
        if (op == "+" || op == "-" || op == "*" || op == "/" || op == "%" ||
            op == "<" || op == ">" || op == "<=" || op == ">=") {
            expr->a = coerce(expr->a, dynamicType(), false, "operator " + op);
            expr->b = coerce(expr->b, dynamicType(), false, "operator " + op);
            expr->type = (op == "<" || op == ">" || op == "<=" || op == ">=")
                             ? boolType()
                             : dynamicType();
            return;
        }
        error(expr->line, expr->col,
              "operator '" + op +
                  "' needs an explicit cast for dynamic operands (e.g. int: value)");
    }

    if (op == "<" || op == ">" || op == "<=" || op == ">=") {
        if (at->kind == TypeKind::Bool || bt->kind == TypeKind::Bool)
            error(expr->line, expr->col, "bool values cannot be ordered");
        TypePtr common =
            commonNumeric(at, bt, expr->line, expr->col, false, "comparison");
        expr->a = coerce(expr->a, common, false, "comparison");
        expr->b = coerce(expr->b, common, false, "comparison");
        expr->type = boolType();
        return;
    }

    if (op == "+") {
        if (at->isStringLike() || bt->isStringLike()) {
            if (at->kind == TypeKind::String && bt->kind == TypeKind::String) {
                expr->type = stringType();
                return;
            }
            error(expr->line, expr->col,
                  "operator '+' is only defined for string + string; got '" +
                      nameOf(at) + "' and '" + nameOf(bt) + "'");
        }
        TypePtr common = commonNumeric(at, bt, expr->line, expr->col, false,
                                       "operator +");
        expr->a = coerce(expr->a, common, false, "operator +");
        expr->b = coerce(expr->b, common, false, "operator +");
        expr->type = common;
        return;
    }

    if (op == "-" || op == "*" || op == "/") {
        TypePtr common = commonNumeric(at, bt, expr->line, expr->col, false,
                                       "operator " + op);
        expr->a = coerce(expr->a, common, false, "operator " + op);
        expr->b = coerce(expr->b, common, false, "operator " + op);
        expr->type = common;
        return;
    }

    if (op == "%") {
        if (!at->isInteger() || !bt->isInteger() || at->kind == TypeKind::Bool ||
            bt->kind == TypeKind::Bool)
            error(expr->line, expr->col,
                  "operator '%' requires integer operands, got '" + nameOf(at) +
                      "' and '" + nameOf(bt) + "'");
        TypePtr common =
            commonNumeric(at, bt, expr->line, expr->col, false, "operator %");
        expr->a = coerce(expr->a, common, false, "operator %");
        expr->b = coerce(expr->b, common, false, "operator %");
        expr->type = common;
        return;
    }

    if (op == "<<" || op == ">>") {
        if (!at->isInteger() || !bt->isInteger() || at->kind == TypeKind::Bool ||
            bt->kind == TypeKind::Bool)
            error(expr->line, expr->col,
                  "operator '" + op + "' requires integer operands, got '" +
                      nameOf(at) + "' and '" + nameOf(bt) + "'");
        TypePtr result = promoteInt(at);
        if (!sameType(result, at))
            expr->a = coerce(expr->a, result, false, "operator " + op);
        expr->type = result;
        return;
    }

    if (op == "&" || op == "|" || op == "^") {
        if (!at->isInteger() || !bt->isInteger() || at->kind == TypeKind::Bool ||
            bt->kind == TypeKind::Bool)
            error(expr->line, expr->col,
                  "operator '" + op + "' requires integer operands, got '" +
                      nameOf(at) + "' and '" + nameOf(bt) + "'");
        TypePtr common =
            commonNumeric(at, bt, expr->line, expr->col, false, "operator " + op);
        expr->a = coerce(expr->a, common, false, "operator " + op);
        expr->b = coerce(expr->b, common, false, "operator " + op);
        expr->type = common;
        return;
    }

    error(expr->line, expr->col, "unknown binary operator '" + op + "'");
}

void Sema::resolveCall(ExprPtr &expr) {
    // A bare call inside a method resolves to a method of the same struct, with
    // `this` as the receiver: `return raw();` means `return this.raw();`.
    if (expr->name != "" && functions_.find(expr->name) == functions_.end() &&
        current_ && current_->isMethod && current_->owner == current_->owner) {
      StructInfo *owner = findStruct(current_->owner);
      if (owner) {
        for (FunctionInfo *method : owner->methods) {
            if (method->name != expr->name) continue;
            auto self = std::make_shared<Expr>(Expr::Kind::Var);
            self->line = expr->line;
            self->col = expr->col;
            self->name = "this";
            self->var = lookupVar("this", expr->line, expr->col);
            self->type = self->var->type;
            expr->receiver = self;
            resolveObjectMethod(expr);
            return;
        }
      }
    }
    auto found = functions_.find(expr->name);
    if (found == functions_.end()) {
        std::string message = "unknown function '" + expr->name + "'";
        if (expr->name == "print" || expr->name == "input" ||
            expr->name == "getch" || expr->name == "alloc" ||
            expr->name == "strlen" || expr->name == "eprint" ||
            expr->name == "bytes_alloc" || expr->name == "bytes_from_string" ||
            expr->name == "parse_int" || expr->name == "parse_float")
            message += " (did you forget <IMPORT>MainLib<IMPORT>?)";
        else if (expr->name.compare(0, 5, "file.") == 0)
            message += " (did you forget <IMPORT>StdFileIO<IMPORT>?)";
        else if (expr->name.compare(0, 4, "sys.") == 0)
            message += " (did you forget <IMPORT>Sys<IMPORT>?)";
        else if (expr->name == "rnd")
            message += " (did you forget <IMPORT>Rnd_O<IMPORT>?)";
        else if (expr->name == "append" || expr->name == "length")
            message += " (Vector methods require <IMPORT>Vector<IMPORT>)";
        else {
            bool hinted = false;
            for (const auto &library : libraries_) {
                for (const LibraryFunction &function : library.second.functions) {
                    if (function.name == expr->name) {
                        message += " (did you forget <IMPORT>" +
                                   library.first + "<IMPORT>?)";
                        hinted = true;
                        break;
                    }
                }
                if (hinted) break;
            }
        }
        error(expr->line, expr->col, message);
    }
    FunctionInfo *fn = found->second;
    if (expr->args.size() != fn->params.size())
        error(expr->line, expr->col,
              "function '" + expr->name + "' expects " +
                  std::to_string(fn->params.size()) + " argument(s), got " +
                  std::to_string(expr->args.size()));
    for (size_t i = 0; i < expr->args.size(); ++i) {
        resolveExpr(expr->args[i]);
        expr->args[i] = coerce(expr->args[i], fn->params[i].type, false,
                               "argument " + std::to_string(i + 1) + " of '" +
                                   expr->name + "'");
    }
    expr->fn = fn;
    expr->type = fn->ret;
}

void Sema::resolveMethodCall(ExprPtr &expr) {
    ExprPtr receiver = expr->receiver;
    const std::string &method = expr->name;

    // `sys.run(...)`, `sys.run_capture(...)`, `sys.env(...)`: static functions
    // on the Sys module, not methods on a value.
    if (receiver->kind == Expr::Kind::Var && receiver->name == "sys" &&
        !hasVar("sys")) {
        std::string key = "sys." + method;
        if (functions_.count(key)) {
            expr->name = key;
            expr->receiver = nullptr;
            resolveCall(expr);
            return;
        }
        error(expr->line, expr->col,
              "sys has no function '" + method +
                  "' (available: run, run_capture, env)");
    }

    // `file.open("name")`: static constructor on the file type, not a method
    // on a handle (there is no `file` variable in that position). The other
    // `file.*` entries can be called either statically with an explicit handle
    // (`file.size(h)`) or as a method (`h.size()`).
    if (receiver->kind == Expr::Kind::Var && receiver->name == "file" &&
        !hasVar("file")) {
        std::string key = "file." + method;
        if (method == "open" || method == "size") {
            expr->name = key;
            expr->receiver = nullptr;
            resolveCall(expr);
            return;
        }
        error(expr->line, expr->col,
              "'file." + method +
                  "' is a method on a file handle; open one first, e.g. "
                  "file handle = file.open(\"name\");");
    }

    resolveExpr(receiver);
    TypePtr receiverType = receiver->type;

    if (receiverType->kind == TypeKind::Struct ||
        (receiverType->kind == TypeKind::Pointer && receiverType->pointee &&
         receiverType->pointee->kind == TypeKind::Struct)) {
        resolveObjectMethod(expr);
        return;
    }

    if (receiverType->kind == TypeKind::Bytes) {
        if (!hasMainLib_)
            error(expr->line, expr->col,
                  "bytes methods require <IMPORT>MainLib<IMPORT>");
        std::string key = "bytes." + method;
        auto found = functions_.find(key);
        if (found == functions_.end())
            error(expr->line, expr->col,
                  "bytes has no method '" + method +
                      "' (available: length, append_char, append_string, "
                      "append_bytes, append_int, to_string, equals)");
        FunctionInfo *fn = found->second;
        size_t expected = fn->params.size() - 1; // receiver is prepended
        if (expr->args.size() != expected)
            error(expr->line, expr->col,
                  "bytes." + method + " expects " + std::to_string(expected) +
                      " argument(s), got " + std::to_string(expr->args.size()));
        for (size_t i = 0; i < expr->args.size(); ++i) {
            resolveExpr(expr->args[i]);
            expr->args[i] = coerce(expr->args[i], fn->params[i + 1].type, false,
                                   "argument " + std::to_string(i + 1) +
                                       " of 'bytes." + method + "'");
        }
        expr->args.insert(expr->args.begin(), receiver);
        expr->receiver = nullptr;
        expr->name = key;
        expr->fn = fn;
        expr->type = fn->ret;
        return;
    }

    if (receiverType->kind == TypeKind::Vector) {
        if (method == "length") {
            if (!hasVector_)
                error(expr->line, expr->col,
                      "Vector methods require <IMPORT>Vector<IMPORT>");
            if (!expr->args.empty())
                error(expr->line, expr->col,
                      "Vector.length takes no arguments");
            auto length = std::make_shared<Expr>(Expr::Kind::VectorLength);
            length->line = expr->line;
            length->col = expr->col;
            length->a = receiver;
            length->type = int64Type();
            expr = length;
            return;
        }
        if (method != "append")
            error(expr->line, expr->col,
                  "Vector has no method '" + method +
                      "' (available: append, length)");
        if (!hasVector_)
            error(expr->line, expr->col,
                  "Vector methods require <IMPORT>Vector<IMPORT>");
        if (expr->args.size() != 1)
            error(expr->line, expr->col,
                  "Vector.append expects 1 argument, got " +
                      std::to_string(expr->args.size()));
        resolveExpr(expr->args[0]);
        ExprPtr value = coerce(expr->args[0], receiverType->element, false,
                               "'Vector.append' argument");
        auto append = std::make_shared<Expr>(Expr::Kind::VectorAppend);
        append->line = expr->line;
        append->col = expr->col;
        append->a = receiver;
        append->b = value;
        append->type = voidType();
        expr = append;
        return;
    }

    if (receiverType->kind != TypeKind::File)
        error(expr->line, expr->col,
              "method '" + method + "' requires a file handle or a Vector, got '" +
                  nameOf(receiverType) + "'");
    if (!hasStdFile_)
        error(expr->line, expr->col,
              "file methods require <IMPORT>StdFileIO<IMPORT>");

    // `handle.open(name)` replaces the handle in place; it is shorthand for
    // `handle = file.open(name)`.
    if (method == "open") {
        if (receiver->kind != Expr::Kind::Var)
            error(expr->line, expr->col,
                  "file.open is a method on a file variable; use "
                  "file.open(name) as a constructor for expressions");
        auto call = std::make_shared<Expr>(Expr::Kind::Call);
        call->line = expr->line;
        call->col = expr->col;
        call->name = "file.open";
        call->args = expr->args;
        resolveCall(call);
        auto assign = std::make_shared<Expr>(Expr::Kind::Assign);
        assign->line = expr->line;
        assign->col = expr->col;
        assign->op = "=";
        assign->a = receiver;
        assign->b = call;
        assign->type = fileType();
        expr = assign;
        return;
    }

    if (method != "append" && method != "write" && method != "read" &&
        method != "size" && method != "read_at" && method != "write_bytes" &&
        method != "append_bytes")
        error(expr->line, expr->col,
              "file has no method '" + method +
                  "' (available: append, write, read, size, read_at, "
                  "write_bytes, append_bytes)");

    std::string key = "file." + method;
    auto found = functions_.find(key);
    if (found == functions_.end())
        error(expr->line, expr->col,
              "unknown file method '" + method + "'");
    FunctionInfo *fn = found->second;
    size_t expected = fn->params.size() - 1; // receiver is prepended
    if (expr->args.size() != expected)
        error(expr->line, expr->col,
              "file." + method + " expects " + std::to_string(expected) +
                  " argument(s), got " + std::to_string(expr->args.size()));
    for (size_t i = 0; i < expr->args.size(); ++i) {
        resolveExpr(expr->args[i]);
        expr->args[i] = coerce(expr->args[i], fn->params[i + 1].type, false,
                               "argument " + std::to_string(i + 1) + " of 'file." +
                                   method + "'");
    }
    expr->args.insert(expr->args.begin(), receiver);
    expr->receiver = nullptr;
    expr->name = key;
    expr->fn = fn;
    expr->type = fn->ret;
}

// `value.field` and `handle.field`. A struct value is an 8-byte handle to its
// object, and a `Struct*` is the same address, so both forms load through the
// same base pointer.
void Sema::resolveMember(ExprPtr &expr) {
    resolveExpr(expr->a);
    TypePtr base = expr->a->type;
    if (base->kind == TypeKind::Pointer) base = base->pointee;
    if (!base || base->kind != TypeKind::Struct)
        error(expr->line, expr->col,
              "type '" + nameOf(expr->a->type) + "' has no field '" + expr->name +
                  "'");
    StructInfo *info = findStruct(base->structName);
    if (!info)
        error(expr->line, expr->col, "unknown type '" + base->structName + "'");
    for (const auto &field : info->fields) {
        if (field.name != expr->name) continue;
        if (field.isPrivate && !insideOwner(info->name))
            error(expr->line, expr->col,
                  "field '" + expr->name + "' is private to '" + info->name + "'");
        expr->fieldOffset = field.offset;
        expr->type = field.type;
        return;
    }
    for (FunctionInfo *method : info->methods) {
        if (method->name == expr->name)
            error(expr->line, expr->col,
                  "'" + expr->name + "' is a method of '" + info->name +
                      "'; call it with (...)");
    }
    error(expr->line, expr->col,
          "'" + info->name + "' has no field '" + expr->name + "'");
}

void Sema::resolveObjectMethod(ExprPtr &expr) {
    ExprPtr receiver = expr->receiver;
    // Every caller resolves the receiver before building the call (the bare
    // sibling-method path builds an already-resolved `this`), so resolving it
    // again would lower a method-call receiver twice. Map indexing relies on
    // this for chains such as `outer["a"]["b"]`.
    TypePtr base = receiver->type;
    if (base->kind == TypeKind::Pointer) base = base->pointee;
    StructInfo *info = findStruct(base->structName);
    if (!info)
        error(expr->line, expr->col, "unknown type '" + base->structName + "'");

    FunctionInfo *method = nullptr;
    for (FunctionInfo *candidate : info->methods) {
        if (candidate->name == expr->name) {
            method = candidate;
            break;
        }
    }
    if (!method) {
        std::string available;
        for (FunctionInfo *candidate : info->methods) {
            if (!available.empty()) available += ", ";
            if (candidate->isPrivate && !insideOwner(info->name)) continue;
            available += candidate->name;
        }
        error(expr->line, expr->col,
              "'" + info->name + "' has no method '" + expr->name +
                  "'" + (available.empty() ? "" : " (available: " + available + ")"));
    }
    if (method->isPrivate && !insideOwner(info->name))
        error(expr->line, expr->col,
              "method '" + expr->name + "' is private to '" + info->name + "'");

    size_t expected = method->params.size() - 1; // params[0] is `this`
    if (expr->args.size() != expected)
        error(expr->line, expr->col,
              method->name + " expects " + std::to_string(expected) +
                  " argument(s), got " + std::to_string(expr->args.size()));
    for (size_t i = 0; i < expr->args.size(); ++i) {
        resolveExpr(expr->args[i]);
        expr->args[i] = coerce(expr->args[i], method->params[i + 1].type, false,
                               "argument " + std::to_string(i + 1) + " of '" +
                                   method->name + "'");
    }
    // The receiver becomes argument 1, exactly like the file-handle methods.
    expr->args.insert(expr->args.begin(), receiver);
    expr->receiver = nullptr;
    expr->fn = method;
    expr->type = method->ret;
}

// `m["k"]` where `m` is a struct/class: lower to `m.at("k")`. The element type
// comes from `at`'s return type; the key is coerced to its string parameter.
void Sema::resolveStructIndex(ExprPtr &expr) {
    TypePtr base = expr->a->type;
    if (base->kind == TypeKind::Pointer) base = base->pointee;
    StructInfo *info = findStruct(base->structName);
    if (!info)
        error(expr->line, expr->col, "unknown type '" + base->structName + "'");

    FunctionInfo *reader = nullptr;
    for (FunctionInfo *method : info->methods) {
        if (method->name == "at") {
            reader = method;
            break;
        }
    }
    if (!reader)
        error(expr->line, expr->col,
              "'" + info->name +
                  "' cannot be indexed: define function<T> at(string key) and "
                  "function<void> set(string key, T value)");
    if (reader->params.size() != 2 || reader->params[1].type->kind != TypeKind::String)
        error(expr->line, expr->col,
              "'" + info->name +
                  ".at' must take exactly one string key parameter");
    if (reader->ret->kind == TypeKind::Void)
        error(expr->line, expr->col,
              "'" + info->name + ".at' must return a value");

    expr->b = coerce(expr->b, reader->params[1].type, false, "map key");
    auto call = std::make_shared<Expr>(Expr::Kind::Call);
    call->line = expr->line;
    call->col = expr->col;
    call->name = "at";
    call->receiver = expr->a;
    call->args.push_back(expr->b);
    resolveObjectMethod(call);
    expr = call;
}

// `m["k"] = v` lowers to `m.set("k", v)`. Compound assignment (`+=`, ...) is a
// read/modify/write: the `at` result is staged in a hidden temp and the key is
// evaluated exactly once, then `set` receives the computed value.
void Sema::resolveStructIndexAssign(ExprPtr &assign) {
    ExprPtr index = assign->a;
    ExprPtr receiver = index->a;
    ExprPtr key = index->b;
    TypePtr base = receiver->type;
    if (base->kind == TypeKind::Pointer) base = base->pointee;
    StructInfo *info = findStruct(base->structName);
    if (!info)
        error(assign->line, assign->col,
              "unknown type '" + base->structName + "'");

    FunctionInfo *reader = nullptr;
    FunctionInfo *writer = nullptr;
    for (FunctionInfo *method : info->methods) {
        if (method->name == "at") reader = method;
        if (method->name == "set") writer = method;
    }
    if (!reader || !writer)
        error(assign->line, assign->col,
              "'" + info->name +
                  "' cannot be indexed: define function<T> at(string key) and "
                  "function<void> set(string key, T value)");
    if (reader->params.size() != 2 ||
        reader->params[1].type->kind != TypeKind::String)
        error(assign->line, assign->col,
              "'" + info->name +
                  ".at' must take exactly one string key parameter");
    if (writer->params.size() != 3 ||
        writer->params[1].type->kind != TypeKind::String)
        error(assign->line, assign->col,
              "'" + info->name +
                  ".set' must take a string key and one value parameter");
    if (!sameType(reader->params[1].type, writer->params[1].type))
        error(assign->line, assign->col,
              "'" + info->name +
                  ".at' and '.set' must use the same key type");
    key = coerce(key, reader->params[1].type, false, "map key");

    if (assign->op.empty() || assign->op == "=") {
        resolveExpr(assign->b);
        assign->b =
            coerce(assign->b, writer->params[2].type, false, "map value");
        auto call = std::make_shared<Expr>(Expr::Kind::Call);
        call->line = assign->line;
        call->col = assign->col;
        call->name = "set";
        call->receiver = receiver;
        call->args.push_back(key);
        call->args.push_back(assign->b);
        resolveObjectMethod(call);
        assign = call;
        return;
    }

    if (reader->ret->kind == TypeKind::Void)
        error(assign->line, assign->col,
              "'" + info->name + ".at' must return a value");

    resolveExpr(assign->b);
    auto temp = std::make_shared<VarSym>();
    temp->name = "__map_value";
    temp->type = reader->ret;
    auto staged = std::make_shared<Expr>(Expr::Kind::Var);
    staged->line = assign->line;
    staged->col = assign->col;
    staged->name = temp->name;
    staged->var = temp;
    staged->type = reader->ret;
    staged->preResolved = true;
    auto binary = std::make_shared<Expr>(Expr::Kind::Binary);
    binary->line = assign->line;
    binary->col = assign->col;
    binary->op = assign->op.substr(0, 1);
    binary->a = staged;
    binary->b = assign->b;
    ExprPtr combined = binary;
    resolveBinary(combined);
    combined = coerce(combined, writer->params[2].type, false, "map value");

    auto update = std::make_shared<Expr>(Expr::Kind::StructIndexUpdate);
    update->line = assign->line;
    update->col = assign->col;
    update->a = receiver;
    update->b = key;
    update->args.push_back(combined);
    update->fn = writer;
    update->auxFn = reader;
    update->var = temp;
    update->elementType = reader->ret;
    update->type = writer->ret;
    assign = update;
}

ExprPtr Sema::coerce(ExprPtr expr, TypePtr target, bool explicitOnly,
                     const std::string &context) {
    TypePtr from = expr->type;
    if (!from) error(expr->line, expr->col, "internal: expression has no type");
    if (sameType(from, target)) return expr;

    bool literalFits = false;
    bool intLiteral = false;
    long long literalValue = 0;
    if (expr->kind == Expr::Kind::IntLit) {
        intLiteral = true;
        literalValue = expr->ival;
    } else if (expr->kind == Expr::Kind::Unary && expr->op == "-" &&
               expr->a && expr->a->kind == Expr::Kind::IntLit) {
        intLiteral = true;
        literalValue = -expr->a->ival;
    }
    if (!explicitOnly && intLiteral && target->isInteger() &&
        target->kind != TypeKind::Bool) {
        if (target->kind == TypeKind::Char) {
            literalFits = literalValue >= -128 && literalValue <= 255;
        } else {
            int bits = target->byteSize() * 8;
            if (bits >= 64) {
                literalFits = true;
            } else {
                long long minimum = -(1LL << (bits - 1));
                long long maximum = (1LL << (bits - 1)) - 1;
                literalFits = literalValue >= minimum && literalValue <= maximum;
            }
        }
    }
    if (!explicitOnly && target->kind == TypeKind::Float32) {
        if (expr->kind == Expr::Kind::FloatLit)
            literalFits = true;
        else if (expr->kind == Expr::Kind::Unary && expr->op == "-" &&
                 expr->a && expr->a->kind == Expr::Kind::FloatLit)
            literalFits = true;
    }

    bool ok = explicitOnly ? canExplicit(from, target)
                           : (literalFits || canImplicit(from, target));
    if (!ok) {
        std::string message = "cannot convert '" + nameOf(from) + "' to '" +
                              nameOf(target) + "'";
        if (!context.empty()) message += " in " + context;
        if (from->kind == TypeKind::Dynamic)
            message += "; use an explicit cast, e.g. '" + nameOf(target) + ": value'";
        error(expr->line, expr->col, message);
    }
    auto cast = std::make_shared<Expr>(Expr::Kind::Cast);
    cast->line = expr->line;
    cast->col = expr->col;
    cast->castType = target;
    cast->a = std::move(expr);
    cast->type = target;
    return cast;
}

TypePtr Sema::commonNumeric(TypePtr a, TypePtr b, int line, int col,
                            bool allowBool, const std::string &what) {
    if (!a->isNumeric() || !b->isNumeric())
        error(line, col, "invalid operands to " + what + ": '" + nameOf(a) +
                             "' and '" + nameOf(b) + "'");
    if (!allowBool && (a->kind == TypeKind::Bool || b->kind == TypeKind::Bool))
        error(line, col, "bool values are not valid for " + what +
                             "; cast explicitly");
    if (a->kind == TypeKind::Float64 || b->kind == TypeKind::Float64)
        return float64Type();
    if (a->kind == TypeKind::Float32 || b->kind == TypeKind::Float32)
        return float32Type();
    int width = std::max({32, a->byteSize() * 8, b->byteSize() * 8});
    return width > 32 ? int64Type() : int32Type();
}

TypePtr Sema::promoteInt(TypePtr type) {
    if (type->isFloat()) return type;
    int width = type->byteSize() * 8;
    if (width >= 64) return int64Type();
    return int32Type();
}

bool Sema::canImplicit(TypePtr from, TypePtr to) {
    if (!from || !to) return false;
    if (from->kind == TypeKind::Void || to->kind == TypeKind::Void) return false;
    if (sameType(from, to)) return true;
    if (to->kind == TypeKind::Dynamic)
        return from->kind != TypeKind::Pointer &&
               from->kind != TypeKind::File &&
               from->kind != TypeKind::Bytes &&
               from->kind != TypeKind::Vector &&
               from->kind != TypeKind::Struct;
    if (from->kind == TypeKind::Dynamic) return to->kind == TypeKind::Bool;

    if (from->kind == TypeKind::Bool) {
        return to->isInteger() && to->kind != TypeKind::Bool;
    }
    if (to->kind == TypeKind::Bool) return false;

    if (from->kind == TypeKind::Char) {
        if (to->isInteger()) return true;
        if (to->isFloat()) return true;
        return false;
    }

    if (from->kind == TypeKind::Int8 || from->kind == TypeKind::Int16 ||
        from->kind == TypeKind::Int32 || from->kind == TypeKind::Int64) {
        if (to->isInteger() && to->kind != TypeKind::Char &&
            to->kind != TypeKind::Bool)
            return to->byteSize() >= from->byteSize();
        if (to->isFloat()) return true;
        return false;
    }

    if (from->kind == TypeKind::Float32) return to->kind == TypeKind::Float64;
    if (from->kind == TypeKind::Float64) return false;

    if (from->kind == TypeKind::String) return to->kind == TypeKind::Pointer;
    if (from->kind == TypeKind::Pointer) return false;
    // A struct value already is the address of its object, so handing it to a
    // `Struct*` parameter needs no conversion instruction at all.
    if (from->kind == TypeKind::Struct && to->kind == TypeKind::Pointer &&
        to->pointee && to->pointee->kind == TypeKind::Struct &&
        from->structName == to->pointee->structName)
        return true;

    return false;
}

bool Sema::canExplicit(TypePtr from, TypePtr to) {
    if (!from || !to) return false;
    if (from->kind == TypeKind::Void || to->kind == TypeKind::Void) return false;
    if (sameType(from, to)) return true;
    if (to->kind == TypeKind::Dynamic)
        return from->kind != TypeKind::Pointer &&
               from->kind != TypeKind::File &&
               from->kind != TypeKind::Bytes &&
               from->kind != TypeKind::Vector &&
               from->kind != TypeKind::Struct;
    if (from->kind == TypeKind::Dynamic) {
        switch (to->kind) {
            case TypeKind::Bool:
            case TypeKind::Int8:
            case TypeKind::Int16:
            case TypeKind::Int32:
            case TypeKind::Int64:
            case TypeKind::Float32:
            case TypeKind::Float64:
            case TypeKind::Char:
            case TypeKind::String:
            case TypeKind::WString:
            case TypeKind::Utf16:
                return true;
            default:
                return false;
        }
    }
    if (from->isNumeric() && to->isNumeric()) return true;
    if (from->isInteger() && to->kind == TypeKind::Pointer) return true;
    if (from->kind == TypeKind::Pointer && to->isInteger()) return true;
    if (from->kind == TypeKind::String && to->kind == TypeKind::Pointer) return true;
    if (from->kind == TypeKind::Pointer && to->kind == TypeKind::String) return true;
    if (from->kind == TypeKind::Pointer && to->kind == TypeKind::Pointer) return true;
    if (from->kind == TypeKind::Struct && to->kind == TypeKind::Pointer &&
        to->pointee && to->pointee->kind == TypeKind::Struct &&
        from->structName == to->pointee->structName)
        return true;
    if (from->kind == TypeKind::Pointer && to->kind == TypeKind::Struct &&
        from->pointee && from->pointee->kind == TypeKind::Struct &&
        from->pointee->structName == to->structName)
        return true;
    return false;
}

void Sema::run() {
    // C interoperability is allowed in library mode: the driver compiles the
    // generated bridge and merges it into the library object, and records the
    // <C_LIB> names in .paper_exports so consumers add them to their link line.
    std::vector<const ImportDecl *> customImports;
    for (const auto &import : program_->imports) {
        if (import.name == "MainLib") {
            hasMainLib_ = true;
        } else if (import.name == "StdFileIO") {
            hasStdFile_ = true;
        } else if (import.name == "Rnd_O") {
            hasRnd_ = true;
        } else if (import.name == "Sys") {
            hasSys_ = true;
        } else if (import.name == "Vector") {
            hasVector_ = true;
        } else if (import.name == "assembly") {
            hasAssembly_ = true;
        } else {
            customImports.push_back(&import);
        }
    }
    installBuiltins();

    std::set<std::string> installedLibraries;
    for (const ImportDecl *import : customImports) {
        auto library = libraries_.find(import->name);
        if (library == libraries_.end())
            error(import->line, import->col,
                  "unknown library '" + import->name +
                      "' (no Paper library object was loaded)");
        if (installedLibraries.insert(import->name).second)
            installLibrary(library->second, import->line, import->col);
    }

    registerStructs();
    registerFunctions();
    resolveConstants();
    resolveFieldDefaults();
    checkEntryPoint();

    for (auto &fn : program_->functions) {
        if (!fn->isBuiltin && !fn->isC) resolveFunction(fn.get());
    }
}

} // namespace paper

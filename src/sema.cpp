#include "sema.h"

#include "cffi.h"

#include <algorithm>
#include <set>

namespace paper {

using namespace types;

Sema::Sema(std::shared_ptr<Program> program, std::string filename,
           LibraryMap libraries, bool libraryMode, std::string cPrefix)
    : program_(std::move(program)), file_(std::move(filename)),
      libraries_(std::move(libraries)), libraryMode_(libraryMode),
      cPrefix_(std::move(cPrefix)) {}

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
    if (hasMainLib_) installMainLib();
    if (hasStdFile_) installStdFile();
    if (hasRnd_) installRnd();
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
    add("input", voidType(),
        {Param{pointerTo(stringType()), "buffer", nullptr}}, "paper_input");
    add("getch", voidType(),
        {Param{pointerTo(charType()), "buffer", nullptr}}, "paper_getch");
    add("alloc", stringType(),
        {Param{int64Type(), "bytes", nullptr}}, "paper_alloc");
    add("strlen", int64Type(),
        {Param{stringType(), "text", nullptr}}, "paper_strlen");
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
}

void Sema::validateTypeUse(const TypePtr &type, int line, int col) {
    if (!type) return;
    if (type->kind == TypeKind::File && !hasStdFile_)
        error(line, col,
              "type 'file' requires <IMPORT>StdFileIO<IMPORT>");
    if (type->kind == TypeKind::Vector) {
        if (!hasVector_)
            error(line, col,
                  "type 'Vector' requires <IMPORT>Vector<IMPORT>");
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
    auto state = layoutState_.find(info->name);
    if (state != layoutState_.end()) {
        if (state->second == 2) return;
        error(line, col,
              "struct '" + info->name + "' contains itself by value");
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
        fn->asmName = fn->name == "main" ? "paper_main" : "paper_fn_" + fn->name;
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
            if (expr->a->kind == Expr::Kind::Index) {
                if (!expr->op.empty() && expr->op != "=")
                    error(expr->line, expr->col,
                          "compound assignment to a Vector element is not supported");
                resolveExpr(expr->a);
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
            expr->name == "strlen")
            message += " (did you forget <IMPORT>MainLib<IMPORT>?)";
        else if (expr->name.compare(0, 5, "file.") == 0)
            message += " (did you forget <IMPORT>StdFileIO<IMPORT>?)";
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

    // `file.open("name")`: static constructor on the file type, not a method
    // on a handle (there is no `file` variable in that position).
    if (receiver->kind == Expr::Kind::Var && receiver->name == "file" &&
        !hasVar("file")) {
        if (method == "open") {
            expr->name = "file.open";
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

    if (method != "append" && method != "write" && method != "read")
        error(expr->line, expr->col,
              "file has no method '" + method +
                  "' (available: append, write, read)");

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
    resolveExpr(receiver);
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
    resolveFieldDefaults();
    checkEntryPoint();

    for (auto &fn : program_->functions) {
        if (!fn->isBuiltin && !fn->isC) resolveFunction(fn.get());
    }
}

} // namespace paper

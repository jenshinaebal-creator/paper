#pragma once

#include "ast.h"
#include "lexer.h"
#include "library.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace paper {

class Sema {
public:
    Sema(std::shared_ptr<Program> program, std::string filename,
         LibraryMap libraries = {}, bool libraryMode = false,
         std::string cPrefix = "", bool runtimeSymbols = false);

    void run();

private:
    std::shared_ptr<Program> program_;
    std::string file_;
    LibraryMap libraries_;
    bool libraryMode_ = false;
    // Prefix for generated C wrapper symbols; set to the library name in
    // library mode so two libraries cannot define the same wrapper.
    std::string cPrefix_;
    bool runtimeSymbols_ = false;

    std::vector<std::unordered_map<std::string, std::shared_ptr<VarSym>>> scopes_;
    std::unordered_map<std::string, FunctionInfo *> functions_;
    std::unordered_map<std::string, std::shared_ptr<StructInfo>> structs_;
    std::unordered_map<std::string, int> layoutState_; // 1 in progress, 2 done

    // Compile-time constants have no storage. Values are evaluated once and
    // re-emitted as typed literals at each use.
    struct ConstValue {
        enum class Kind { Int, Double, Bool, String } kind = Kind::Int;
        long long i = 0;
        double d = 0;
        std::string s;
    };
    struct ConstInfo {
        TypePtr type;
        ConstValue value;
    };
    std::unordered_map<std::string, ConstInfo> constants_;
    FunctionInfo *current_ = nullptr;
    int loopDepth_ = 0;
    bool hasMainLib_ = false;
    bool hasStdFile_ = false;
    bool hasRnd_ = false;
    bool hasVector_ = false;
    bool hasAssembly_ = false;
    bool hasSys_ = false;

    void pushScope();
    void popScope();
    std::shared_ptr<VarSym> lookupVar(const std::string &name, int line, int col);
    bool hasVar(const std::string &name) const;
    std::shared_ptr<VarSym> declareVar(const std::string &name, TypePtr type,
                                       int line, int col);

    void installBuiltins();
    void installMainLib();
    void installStdFile();
    void installRnd();
    void installSys();
    void installLibrary(const LibraryInfo &library, int line, int col);
    void resolveConstants();
    ConstValue evaluateConst(const ExprPtr &expr);
    ConstValue convertConst(const ConstValue &value, const TypePtr &target,
                             int line, int col, const std::string &name);
    ExprPtr constantExpr(const ConstInfo &constant, int line, int col);
    void validateTypeUse(const TypePtr &type, int line, int col);
    void registerStructs();
    void resolveFieldDefaults();
    void layoutStruct(const std::shared_ptr<StructInfo> &info, int line, int col);
    StructInfo *findStruct(const std::string &name) const;
    bool insideOwner(const std::string &owner) const;
    void registerFunctions();
    void checkEntryPoint();
    void resolveFunction(FunctionInfo *fn);
    void resolveBlock(const std::shared_ptr<BlockStmt> &block, bool createScope);
    void resolveStmt(const StmtPtr &stmt);
    void resolveExpr(ExprPtr &expr);
    void resolveBinary(ExprPtr &expr);
    void resolveCall(ExprPtr &expr);
    void resolveMethodCall(ExprPtr &expr);
    void resolveMember(ExprPtr &expr);
    void resolveObjectMethod(ExprPtr &expr);
    void resolveStructIndex(ExprPtr &expr);
    void resolveStructIndexAssign(ExprPtr &assign);

    ExprPtr coerce(ExprPtr expr, TypePtr target, bool explicitOnly,
                   const std::string &context);
    TypePtr commonNumeric(TypePtr a, TypePtr b, int line, int col,
                          bool allowBool, const std::string &what);
    TypePtr promoteInt(TypePtr type);
    static bool canImplicit(TypePtr from, TypePtr to);
    static bool canExplicit(TypePtr from, TypePtr to);

    [[noreturn]] void error(int line, int col, const std::string &message) const;
};

} // namespace paper

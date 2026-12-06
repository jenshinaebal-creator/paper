#pragma once

#include "types.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace paper {

struct VarSym {
    std::string name;
    TypePtr type;
    int slot = 0; // rbp-relative, assigned by the code generator
};

struct Expr;
using ExprPtr = std::shared_ptr<Expr>;
struct Stmt;
using StmtPtr = std::shared_ptr<Stmt>;
struct BlockStmt;
struct FunctionInfo;

struct Expr {
    enum class Kind {
        IntLit,
        FloatLit,
        BoolLit,
        CharLit,
        StringLit,
        WStringLit,
        Utf16Lit,
        Var,
        Unary,
        Binary,
        Assign,
        Call,
        Cast,
        Index,
        VectorAppend,
        VectorLength,
        Member,
        StructIndexUpdate
    };

    Kind kind;
    int line = 0;
    int col = 0;
    TypePtr type; // filled in by sema

    long long ival = 0;
    double fval = 0;
    bool bval = false;
    std::string sval;
    std::vector<uint32_t> wval;
    std::vector<uint16_t> u16val;

    std::string name; // variable / callee name
    std::string op;   // unary or binary operator

    ExprPtr a;
    ExprPtr b;
    std::vector<ExprPtr> args;

    TypePtr castType;
    std::shared_ptr<VarSym> var;
    FunctionInfo *fn = nullptr;
    // StructIndexUpdate only: the `at` reader (fn is the `set` writer), the
    // element type, and the hidden temp that stages the key's value.
    FunctionInfo *auxFn = nullptr;
    TypePtr elementType;
    bool preResolved = false; // hidden temp already carries its type and symbol
    ExprPtr receiver; // method-call receiver (Call only)
    int fieldOffset = 0; // Member only, filled in by sema

    explicit Expr(Kind k) : kind(k) {}
};

struct Stmt {
    enum class Kind {
        VarDecl,
        Expr,
        If,
        While,
        Return,
        Break,
        Continue,
        Block,
        InlineAsm
    };

    Kind kind;
    int line = 0;
    int col = 0;
    virtual ~Stmt() = default;
};

struct BlockStmt : Stmt {
    std::vector<StmtPtr> stmts;
    bool createsScope = true;
    BlockStmt() { kind = Kind::Block; }
};

struct Param {
    TypePtr type;
    std::string name;
    std::shared_ptr<VarSym> sym;
};

struct FunctionInfo {
    std::string name;
    std::string asmName;
    TypePtr ret;
    std::vector<Param> params;
    std::shared_ptr<BlockStmt> body;
    int line = 0;
    int col = 0;
    bool isBuiltin = false;
    bool isC = false;
    bool hasCBody = false;
    std::string cBody;
    // Methods live in program.functions like every other function so codegen
    // emits them normally, but sema resolves them through `owner`, never through
    // the global function table.
    std::string owner;
    bool isMethod = false;
    bool isPrivate = false;
};

struct FieldInfo {
    std::string name;
    TypePtr type;
    int offset = 0; // byte offset inside the heap object
    ExprPtr init;   // declared default, may be null
    bool isPrivate = false;
    int line = 0;
    int col = 0;
};

struct StructInfo {
    std::string name;
    bool isClass = false;
    // Imported from a library object. The layout was computed by the producer,
    // so sema skips layout and re-export, and codegen only needs the fields and
    // size to allocate defaults.
    bool isImported = false;
    std::vector<FieldInfo> fields;
    std::vector<FunctionInfo *> methods; // owned by program.functions
    int size = 0; // 8-byte aligned, filled in by sema layout
    int line = 0;
    int col = 0;
};

struct ImportDecl {
    std::string name;
    int line = 0;
    int col = 0;
};

struct CImportDecl {
    std::string header;
    int line = 0;
    int col = 0;
};

struct CLibDecl {
    std::string name;
    int line = 0;
    int col = 0;
};

// A top-level compile-time constant. It has no storage: sema records the value
// and inlines a typed literal at each use.
struct ConstDecl {
    TypePtr type;
    std::string name;
    ExprPtr init;
    std::string valueText; // canonical metadata form, filled in by sema
    int line = 0;
    int col = 0;
};

struct Program {
    std::vector<ImportDecl> imports;
    std::vector<CImportDecl> cImports;
    std::vector<CLibDecl> cLibs;
    std::vector<std::shared_ptr<ConstDecl>> consts;
    std::vector<std::shared_ptr<StructInfo>> structs;
    std::vector<std::shared_ptr<FunctionInfo>> functions;
};

struct VarDeclStmt : Stmt {
    TypePtr declared;
    std::string name;
    ExprPtr init;
    std::shared_ptr<VarSym> sym;
    VarDeclStmt() { kind = Kind::VarDecl; }
};

struct ExprStmt : Stmt {
    ExprPtr expr;
    ExprStmt() { kind = Kind::Expr; }
};

struct IfStmt : Stmt {
    ExprPtr cond;
    StmtPtr thenBranch;
    StmtPtr elseBranch;
    IfStmt() { kind = Kind::If; }
};

struct WhileStmt : Stmt {
    ExprPtr cond;
    StmtPtr body;
    WhileStmt() { kind = Kind::While; }
};

struct ReturnStmt : Stmt {
    TypePtr annotation;
    ExprPtr value;
    ReturnStmt() { kind = Kind::Return; }
};

struct BreakStmt : Stmt {
    BreakStmt() { kind = Kind::Break; }
};

struct ContinueStmt : Stmt {
    ContinueStmt() { kind = Kind::Continue; }
};

struct InlineAsmStmt : Stmt {
    std::string text;
    InlineAsmStmt() { kind = Kind::InlineAsm; }
};

} // namespace paper

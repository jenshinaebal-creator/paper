#pragma once

#include "ast.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace paper {

class CodeGen {
public:
    CodeGen(std::shared_ptr<Program> program, std::string filename,
            bool exportFunctions = false);

    std::string generate();

private:
    struct ParamLoc {
        bool inReg = false;
        int reg = -1;       // first integer-argument register slot
        int stackOffset = 0;
    };

    std::shared_ptr<Program> program_;
    std::string file_;
    bool exportFunctions_ = false;
    std::unordered_map<std::string, StructInfo *> structs_;

    std::string text_;
    std::string rodata_;
    int labelCounter_ = 0;
    int rodataCounter_ = 0;

    FunctionInfo *current_ = nullptr;
    std::string body_;
    int nextLocal_ = 0;
    int stackWords_ = 0;
    std::string epilogue_;
    std::vector<std::string> breakLabels_;
    std::vector<std::string> continueLabels_;
    std::vector<std::string> defaultStack_;

    void emitFunction(const std::shared_ptr<FunctionInfo> &fn);
    void emitMainWrapper(FunctionInfo *mainFn);

    void assignSlots(const StmtPtr &stmt);
    int allocSlot(TypePtr type);
    void emitStmt(const StmtPtr &stmt);
    void emitExpr(const ExprPtr &expr);
    void emitUnary(const ExprPtr &expr);
    void emitBinary(const ExprPtr &expr);
    void emitCall(const ExprPtr &expr);
    void emitCast(TypePtr from, TypePtr to);
    void emitDynamicUnpack(TypePtr target);
    void emitNumericConvert(TypePtr from, TypePtr to);
    void emitDynamicCompare(const ExprPtr &expr);
    void emitDynamicBinary(const ExprPtr &expr, const std::string &runtimeName);
    void emitStringCompare(const ExprPtr &expr);
    void emitStringConcat(const ExprPtr &expr);
    void emitRuntimeCall(const std::string &name);

    void emitStore(TypePtr type, int slot);
    void emitLoad(TypePtr type, int slot);
    void emitZero(TypePtr type, int slot);
    void emitLoadThrough(TypePtr type, const std::string &ptrReg);
    void emitStoreThrough(TypePtr type, const std::string &ptrReg);
    void emitFieldDefaults(TypePtr type, int slot);
    StructInfo *structInfo(const std::string &name) const;
    void emitIndexStore(const ExprPtr &target, const ExprPtr &value);
    void emitVectorAppend(const ExprPtr &expr);
    void emitStructIndexUpdate(const ExprPtr &expr);
    void emitInlineAsm(const std::string &text);

    void pushValue(TypePtr type);
    void popScalar(const std::string &reg);
    void popXmm(const std::string &reg);
    void popDynamic(const std::string &tagReg, const std::string &payloadReg);

    std::vector<ParamLoc> paramLocations(const FunctionInfo *fn) const;
    static std::string reg64(int index);
    static int wordCount(TypePtr type);

    std::string mem(int offset) const;
    std::string newLabel(const char *prefix = "L");
    std::string internString(const std::string &bytes);
    std::string internWString(const std::vector<uint32_t> &cp);
    std::string internUtf16(const std::vector<uint16_t> &units);

    void o(const std::string &line);
    static std::string hex64(unsigned long long value);
    static int tagFor(TypePtr type);
    static int align16(int value);
};

} // namespace paper

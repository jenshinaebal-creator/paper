#include "codegen.h"

#include <cstdint>
#include <cstring>
#include <sstream>

namespace paper {

using namespace types;

namespace {

const char *kArgRegs[6] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};

std::string hexOf(unsigned long long value) {
    std::ostringstream out;
    out << "0x" << std::hex << value;
    return out.str();
}

} // namespace

CodeGen::CodeGen(std::shared_ptr<Program> program, std::string filename,
                 bool exportFunctions)
    : program_(std::move(program)), file_(std::move(filename)),
      exportFunctions_(exportFunctions) {
    for (const auto &info : program_->structs) structs_[info->name] = info.get();
}

StructInfo *CodeGen::structInfo(const std::string &name) const {
    auto it = structs_.find(name);
    return it == structs_.end() ? nullptr : it->second;
}

int CodeGen::align16(int value) { return (value + 15) & ~15; }

std::string CodeGen::hex64(unsigned long long value) { return hexOf(value); }

int CodeGen::tagFor(TypePtr type) {
    switch (type->kind) {
        case TypeKind::Bool: return 1;
        case TypeKind::Int8:
        case TypeKind::Int16:
        case TypeKind::Int32:
        case TypeKind::Int64: return 2;
        case TypeKind::Float32:
        case TypeKind::Float64: return 3;
        case TypeKind::String: return 4;
        case TypeKind::WString: return 5;
        case TypeKind::Utf16: return 6;
        case TypeKind::Char: return 7;
        default: return 0;
    }
}

int CodeGen::wordCount(TypePtr type) {
    return type->kind == TypeKind::Dynamic ? 2 : 1;
}

std::string CodeGen::newLabel(const char *prefix) {
    return std::string(".L") + prefix + std::to_string(labelCounter_++);
}

std::string CodeGen::mem(int offset) const {
    std::string result = "[rbp";
    if (offset >= 0) result += "+";
    result += std::to_string(offset);
    result += "]";
    return result;
}

std::string CodeGen::reg64(int index) {
    if (index < 0 || index >= 6) return "rax";
    return kArgRegs[index];
}

void CodeGen::o(const std::string &line) { body_ += "    " + line + "\n"; }

int CodeGen::allocSlot(TypePtr type) {
    int size = type->kind == TypeKind::Dynamic ? 16 : 8;
    nextLocal_ += size;
    return -nextLocal_;
}

void CodeGen::assignSlots(const StmtPtr &stmt) {
    switch (stmt->kind) {
        case Stmt::Kind::VarDecl: {
            auto decl = std::static_pointer_cast<VarDeclStmt>(stmt);
            decl->sym->slot = allocSlot(decl->declared);
            break;
        }
        case Stmt::Kind::Block: {
            auto block = std::static_pointer_cast<BlockStmt>(stmt);
            for (const auto &inner : block->stmts) assignSlots(inner);
            break;
        }
        case Stmt::Kind::If: {
            auto ifStmt = std::static_pointer_cast<IfStmt>(stmt);
            assignSlots(ifStmt->thenBranch);
            if (ifStmt->elseBranch) assignSlots(ifStmt->elseBranch);
            break;
        }
        case Stmt::Kind::While: {
            auto whileStmt = std::static_pointer_cast<WhileStmt>(stmt);
            assignSlots(whileStmt->body);
            break;
        }
        default:
            break;
    }
}

std::vector<CodeGen::ParamLoc>
CodeGen::paramLocations(const FunctionInfo *fn) const {
    std::vector<ParamLoc> locations;
    int regSlot = 0;
    int stackOffset = 0;
    bool spilling = false;
    for (const auto &param : fn->params) {
        int words = wordCount(param.type);
        if (!spilling && regSlot + words <= 6) {
            ParamLoc location;
            location.inReg = true;
            location.reg = regSlot;
            location.stackOffset = 0;
            locations.push_back(location);
            regSlot += words;
        } else {
            spilling = true;
            ParamLoc location;
            location.inReg = false;
            location.reg = -1;
            location.stackOffset = stackOffset;
            locations.push_back(location);
            stackOffset += words * 8;
        }
    }
    return locations;
}

void CodeGen::emitFunction(const std::shared_ptr<FunctionInfo> &fn) {
    current_ = fn.get();
    body_.clear();
    nextLocal_ = 0;
    stackWords_ = 0;
    epilogue_ = newLabel("ret");

    for (auto &param : fn->params) param.sym->slot = allocSlot(param.type);
    assignSlots(fn->body);

    auto locations = paramLocations(fn.get());
    for (size_t i = 0; i < fn->params.size(); ++i) {
        const Param &param = fn->params[i];
        int slot = param.sym->slot;
        if (locations[i].inReg) {
            if (param.type->kind == TypeKind::Dynamic) {
                o("mov qword ptr " + mem(slot) + ", " +
                  reg64(locations[i].reg));
                o("mov qword ptr " + mem(slot + 8) + ", " +
                  reg64(locations[i].reg + 1));
            } else {
                o("mov qword ptr " + mem(slot) + ", " +
                  reg64(locations[i].reg));
            }
        } else {
            int offset = 16 + locations[i].stackOffset;
            if (param.type->kind == TypeKind::Dynamic) {
                o("mov rax, qword ptr [rbp+" + std::to_string(offset) + "]");
                o("mov qword ptr " + mem(slot) + ", rax");
                o("mov rax, qword ptr [rbp+" + std::to_string(offset + 8) + "]");
                o("mov qword ptr " + mem(slot + 8) + ", rax");
            } else {
                o("mov rax, qword ptr [rbp+" + std::to_string(offset) + "]");
                o("mov qword ptr " + mem(slot) + ", rax");
            }
        }
    }

    for (const auto &stmt : fn->body->stmts) emitStmt(stmt);

    if (fn->ret->kind != TypeKind::Void) {
        o("call paper_missing_return");
        o("ud2");
    }
    o(epilogue_ + ":");
    o("mov rsp, rbp");
    o("pop rbp");
    o("ret");

    int frame = align16(nextLocal_);
    text_ += ".p2align 4\n";
    if (exportFunctions_) text_ += ".globl " + fn->asmName + "\n";
    text_ += fn->asmName + ":\n";
    text_ += "    push rbp\n";
    text_ += "    mov rbp, rsp\n";
    if (frame > 0) text_ += "    sub rsp, " + std::to_string(frame) + "\n";
    text_ += body_;

    current_ = nullptr;
    nextLocal_ = 0;
    stackWords_ = 0;
}

void CodeGen::emitMainWrapper(FunctionInfo *mainFn) {
    bool vectorArgv = mainFn->params.size() == 2 &&
                      mainFn->params[1].type->kind == TypeKind::Vector;
    bool hasArgc = !mainFn->params.empty();
    bool voidReturn = mainFn->ret->kind == TypeKind::Void;

    text_ += ".p2align 4\n";
    text_ += ".globl main\n";
    text_ += "main:\n";
    text_ += "    push rbp\n";
    text_ += "    mov rbp, rsp\n";

    if (vectorArgv) {
        // Build a Vector<string> from the raw argv before entering Paper code.
        // r12 is callee-saved, so argc survives paper_args_create.
        text_ += "    push r12\n";
        text_ += "    sub rsp, 8\n";
        text_ += "    mov r12d, edi\n";
        text_ += "    mov edi, r12d\n";
        text_ += "    call paper_args_create\n";
        text_ += "    mov rsi, rax\n";
        text_ += "    mov rdi, r12\n";
        text_ += "    call paper_main\n";
        if (voidReturn) text_ += "    xor eax, eax\n";
        text_ += "    add rsp, 8\n";
        text_ += "    pop r12\n";
    } else {
        // Raw argc/argv already arrive in rdi/rsi (C ABI); normalize argc.
        if (hasArgc) text_ += "    mov edi, edi\n";
        text_ += "    call paper_main\n";
        if (voidReturn) text_ += "    xor eax, eax\n";
    }

    text_ += "    pop rbp\n";
    text_ += "    ret\n";
}

void CodeGen::emitStmt(const StmtPtr &stmt) {
    switch (stmt->kind) {
        case Stmt::Kind::VarDecl: {
            auto decl = std::static_pointer_cast<VarDeclStmt>(stmt);
            if (decl->declared->kind == TypeKind::Bytes && !decl->init) {
                // A bytes value is a heap handle, like a Vector: a declaration
                // without an initializer starts empty but non-null so methods
                // can grow the same buffer through parameters.
                o("xor edi, edi");
                emitRuntimeCall("paper_bytes_alloc");
                emitStore(decl->declared, decl->sym->slot);
            } else if (decl->declared->kind == TypeKind::Vector && !decl->init) {
                // Vectors are heap handles; every declaration starts empty but
                // non-null so methods can mutate in place through parameters.
                o("mov edi, " +
                  std::to_string(decl->declared->element->byteSize()));
                emitRuntimeCall("paper_vec_create");
                emitStore(decl->declared, decl->sym->slot);
            } else if (decl->declared->kind == TypeKind::Struct && !decl->init) {
                // Structs and classes are heap objects behind an 8-byte handle,
                // like vectors: allocate, store the handle, then apply the
                // declared field defaults.
                o("mov edi, " + std::to_string(decl->declared->structSize));
                emitRuntimeCall("paper_alloc");
                emitStore(decl->declared, decl->sym->slot);
                emitFieldDefaults(decl->declared, decl->sym->slot);
            } else if (decl->init) {
                emitExpr(decl->init);
                emitStore(decl->declared, decl->sym->slot);
            } else {
                emitZero(decl->declared, decl->sym->slot);
            }
            break;
        }
        case Stmt::Kind::Expr: {
            auto exprStmt = std::static_pointer_cast<ExprStmt>(stmt);
            emitExpr(exprStmt->expr);
            break;
        }
        case Stmt::Kind::If: {
            auto ifStmt = std::static_pointer_cast<IfStmt>(stmt);
            std::string elseLabel = newLabel("else");
            std::string endLabel = newLabel("endif");
            emitExpr(ifStmt->cond);
            o("test al, al");
            if (ifStmt->elseBranch) {
                o("jz " + elseLabel);
                emitStmt(ifStmt->thenBranch);
                o("jmp " + endLabel);
                o(elseLabel + ":");
                emitStmt(ifStmt->elseBranch);
                o(endLabel + ":");
            } else {
                o("jz " + endLabel);
                emitStmt(ifStmt->thenBranch);
                o(endLabel + ":");
            }
            break;
        }
        case Stmt::Kind::While: {
            auto whileStmt = std::static_pointer_cast<WhileStmt>(stmt);
            std::string condLabel = newLabel("while");
            std::string endLabel = newLabel("endwhile");
            continueLabels_.push_back(condLabel);
            breakLabels_.push_back(endLabel);
            o(condLabel + ":");
            emitExpr(whileStmt->cond);
            o("test al, al");
            o("jz " + endLabel);
            emitStmt(whileStmt->body);
            o("jmp " + condLabel);
            o(endLabel + ":");
            continueLabels_.pop_back();
            breakLabels_.pop_back();
            break;
        }
        case Stmt::Kind::Return: {
            auto ret = std::static_pointer_cast<ReturnStmt>(stmt);
            if (ret->value) {
                emitExpr(ret->value);
                if (current_->ret->kind == TypeKind::Float32 ||
                    current_->ret->kind == TypeKind::Float64)
                    o("movq rax, xmm0");
            }
            o("jmp " + epilogue_);
            break;
        }
        case Stmt::Kind::Break: {
            o("jmp " + breakLabels_.back());
            break;
        }
        case Stmt::Kind::Continue: {
            o("jmp " + continueLabels_.back());
            break;
        }
        case Stmt::Kind::Block: {
            auto block = std::static_pointer_cast<BlockStmt>(stmt);
            for (const auto &inner : block->stmts) emitStmt(inner);
            break;
        }
        case Stmt::Kind::InlineAsm: {
            auto asmStmt = std::static_pointer_cast<InlineAsmStmt>(stmt);
            emitInlineAsm(asmStmt->text);
            break;
        }
    }
}

void CodeGen::pushValue(TypePtr type) {
    if (type->kind == TypeKind::Dynamic) {
        o("sub rsp, 16");
        o("mov qword ptr [rsp], rax");
        o("mov qword ptr [rsp+8], rdx");
        stackWords_ += 2;
        return;
    }
    if (type->kind == TypeKind::Float32 || type->kind == TypeKind::Float64)
        o("movq rax, xmm0");
    o("push rax");
    stackWords_++;
}

void CodeGen::popScalar(const std::string &reg) {
    o("pop " + reg);
    stackWords_--;
}

void CodeGen::popXmm(const std::string &reg) {
    o("movsd " + reg + ", qword ptr [rsp]");
    o("add rsp, 8");
    stackWords_--;
}

void CodeGen::popDynamic(const std::string &tagReg,
                         const std::string &payloadReg) {
    o("mov " + tagReg + ", qword ptr [rsp]");
    o("mov " + payloadReg + ", qword ptr [rsp+8]");
    o("add rsp, 16");
    stackWords_ -= 2;
}

void CodeGen::emitLoad(TypePtr type, int slot) {
    switch (type->kind) {
        case TypeKind::Bool:
            o("movzx eax, byte ptr " + mem(slot));
            break;
        case TypeKind::Int8:
        case TypeKind::Char:
            o("movsx rax, byte ptr " + mem(slot));
            break;
        case TypeKind::Int16:
            o("movsx rax, word ptr " + mem(slot));
            break;
        case TypeKind::Int32:
            o("movsxd rax, dword ptr " + mem(slot));
            break;
        case TypeKind::Int64:
        case TypeKind::String:
        case TypeKind::WString:
        case TypeKind::Utf16:
        case TypeKind::Pointer:
        case TypeKind::File:
        case TypeKind::Bytes:
        case TypeKind::Vector:
        case TypeKind::Struct:
            o("mov rax, qword ptr " + mem(slot));
            break;
        case TypeKind::Float32:
            o("movss xmm0, dword ptr " + mem(slot));
            break;
        case TypeKind::Float64:
            o("movsd xmm0, qword ptr " + mem(slot));
            break;
        case TypeKind::Dynamic:
            o("mov rax, qword ptr " + mem(slot));
            o("mov rdx, qword ptr " + mem(slot + 8));
            break;
        default:
            break;
    }
}

void CodeGen::emitStore(TypePtr type, int slot) {
    switch (type->kind) {
        case TypeKind::Bool:
        case TypeKind::Int8:
        case TypeKind::Char:
            o("mov byte ptr " + mem(slot) + ", al");
            break;
        case TypeKind::Int16:
            o("mov word ptr " + mem(slot) + ", ax");
            break;
        case TypeKind::Int32:
            o("mov dword ptr " + mem(slot) + ", eax");
            break;
        case TypeKind::Int64:
        case TypeKind::String:
        case TypeKind::WString:
        case TypeKind::Utf16:
        case TypeKind::Pointer:
        case TypeKind::File:
        case TypeKind::Bytes:
        case TypeKind::Vector:
        case TypeKind::Struct:
            o("mov qword ptr " + mem(slot) + ", rax");
            break;
        case TypeKind::Float32:
            o("movss dword ptr " + mem(slot) + ", xmm0");
            break;
        case TypeKind::Float64:
            o("movsd qword ptr " + mem(slot) + ", xmm0");
            break;
        case TypeKind::Dynamic:
            o("mov qword ptr " + mem(slot) + ", rax");
            o("mov qword ptr " + mem(slot + 8) + ", rdx");
            break;
        default:
            break;
    }
}

void CodeGen::emitZero(TypePtr type, int slot) {
    switch (type->kind) {
        case TypeKind::Bool:
        case TypeKind::Int8:
        case TypeKind::Char:
            o("mov byte ptr " + mem(slot) + ", 0");
            break;
        case TypeKind::Int16:
            o("mov word ptr " + mem(slot) + ", 0");
            break;
        case TypeKind::Int32:
            o("mov dword ptr " + mem(slot) + ", 0");
            break;
        case TypeKind::Int64:
        case TypeKind::String:
        case TypeKind::WString:
        case TypeKind::Utf16:
        case TypeKind::Pointer:
        case TypeKind::File:
        case TypeKind::Bytes:
        case TypeKind::Vector:
        case TypeKind::Struct:
            o("mov qword ptr " + mem(slot) + ", 0");
            break;
        case TypeKind::Float32:
            o("mov dword ptr " + mem(slot) + ", 0");
            break;
        case TypeKind::Float64:
            o("mov qword ptr " + mem(slot) + ", 0");
            break;
        case TypeKind::Dynamic:
            o("mov qword ptr " + mem(slot) + ", 0");
            o("mov qword ptr " + mem(slot + 8) + ", 0");
            break;
        default:
            break;
    }
}

void CodeGen::emitFieldDefaults(TypePtr type, int slot) {
    StructInfo *info = structInfo(type->structName);
    if (!info) return;
    defaultStack_.push_back(type->structName);
    for (const auto &field : info->fields) {
        const std::string offset = std::to_string(field.offset);
        if (field.type->kind == TypeKind::Struct && !field.init) {
            // A self-referential or cyclic field is a handle with no valid
            // default object: leave it zero instead of recursing forever.
            bool cyclic = false;
            for (const std::string &active : defaultStack_) {
                if (active == field.type->structName) {
                    cyclic = true;
                    break;
                }
            }
            if (cyclic) continue;
            // Nested object: allocate it, park the handle in a scratch slot so
            // the recursion has a base, and store it into the outer object.
            int scratch = allocSlot(types::pointerTo(types::stringType()));
            o("mov edi, " + std::to_string(field.type->structSize));
            emitRuntimeCall("paper_alloc");
            o("mov qword ptr " + mem(scratch) + ", rax");
            o("mov rcx, qword ptr " + mem(slot));
            o("mov qword ptr [rcx+" + offset + "], rax");
            emitFieldDefaults(field.type, scratch);
            continue;
        }
        if (field.type->kind == TypeKind::Vector && !field.init) {
            // Like a local Vector declaration: fields start as an empty but
            // non-null vector so methods can grow it through the handle.
            o("mov edi, " +
              std::to_string(field.type->element->byteSize()));
            emitRuntimeCall("paper_vec_create");
            o("mov rcx, qword ptr " + mem(slot));
            o("mov qword ptr [rcx+" + offset + "], rax");
            continue;
        }
        if (field.type->kind == TypeKind::Bytes && !field.init) {
            o("xor edi, edi");
            emitRuntimeCall("paper_bytes_alloc");
            o("mov rcx, qword ptr " + mem(slot));
            o("mov qword ptr [rcx+" + offset + "], rax");
            continue;
        }
        if (!field.init) continue;
        emitExpr(field.init);
        o("mov rcx, qword ptr " + mem(slot));
        if (field.offset != 0) o("add rcx, " + offset);
        if (field.type->kind == TypeKind::Struct)
            o("mov qword ptr [rcx], rax");
        else
            emitStoreThrough(field.type, "rcx");
    }
    defaultStack_.pop_back();
}

void CodeGen::emitLoadThrough(TypePtr type, const std::string &ptrReg) {
    const std::string base = "[" + ptrReg + "]";
    const std::string base8 = "[" + ptrReg + "+8]";
    switch (type->kind) {
        case TypeKind::Bool:
            o("movzx eax, byte ptr " + base);
            break;
        case TypeKind::Int8:
        case TypeKind::Char:
            o("movsx rax, byte ptr " + base);
            break;
        case TypeKind::Int16:
            o("movsx rax, word ptr " + base);
            break;
        case TypeKind::Int32:
            o("movsxd rax, dword ptr " + base);
            break;
        case TypeKind::Float32:
            o("movss xmm0, dword ptr " + base);
            break;
        case TypeKind::Float64:
            o("movsd xmm0, qword ptr " + base);
            break;
        case TypeKind::Dynamic:
            o("mov rdx, qword ptr " + base8);
            o("mov rax, qword ptr " + base);
            break;
        default:
            o("mov rax, qword ptr " + base);
            break;
    }
}

void CodeGen::emitStoreThrough(TypePtr type, const std::string &ptrReg) {
    const std::string base = "[" + ptrReg + "]";
    const std::string base8 = "[" + ptrReg + "+8]";
    switch (type->kind) {
        case TypeKind::Bool:
        case TypeKind::Int8:
        case TypeKind::Char:
            o("mov byte ptr " + base + ", al");
            break;
        case TypeKind::Int16:
            o("mov word ptr " + base + ", ax");
            break;
        case TypeKind::Int32:
            o("mov dword ptr " + base + ", eax");
            break;
        case TypeKind::Float32:
            o("movss dword ptr " + base + ", xmm0");
            break;
        case TypeKind::Float64:
            o("movsd qword ptr " + base + ", xmm0");
            break;
        case TypeKind::Dynamic:
            o("mov qword ptr " + base + ", rax");
            o("mov qword ptr " + base8 + ", rdx");
            break;
        default:
            o("mov qword ptr " + base + ", rax");
            break;
    }
}

void CodeGen::emitIndexStore(const ExprPtr &target, const ExprPtr &value) {
    TypePtr container = target->a->type;
    if (container->kind == TypeKind::Bytes) {
        emitExpr(target->a);
        o("push rax");
        stackWords_++;
        emitExpr(target->b);
        o("push rax");
        stackWords_++;
        emitExpr(value);
        o("push rax");
        stackWords_++;
        o("mov rdi, qword ptr [rsp+16]");
        o("mov rsi, qword ptr [rsp+8]");
        emitRuntimeCall("paper_bytes_extend");
        o("mov rcx, rax");
        o("mov al, byte ptr [rsp]");
        o("mov byte ptr [rcx], al");
        o("add rsp, 24");
        stackWords_ -= 3;
        return;
    }

    TypePtr vectorType = target->a->type;
    TypePtr element = vectorType->element;
    int valueWords = wordCount(element);
    int valueBytes = valueWords * 8;

    // Evaluate the value before reserving the slot: if the value expression
    // appends to (and reallocates) the same vector, the slot must be obtained
    // afterwards or it would dangle.
    emitExpr(target->a);
    o("push rax");
    stackWords_++;
    emitExpr(target->b);
    o("push rax");
    stackWords_++;
    emitExpr(value);
    pushValue(element);

    o("mov rsi, qword ptr [rsp+" + std::to_string(valueBytes) + "]");
    o("mov rdi, qword ptr [rsp+" + std::to_string(valueBytes + 8) + "]");
    emitRuntimeCall("paper_vec_extend");
    o("mov r10, rax");
    if (element->kind == TypeKind::Dynamic) {
        o("mov rax, qword ptr [rsp]");
        o("mov rdx, qword ptr [rsp+8]");
    } else if (element->kind == TypeKind::Float32) {
        o("movss xmm0, dword ptr [rsp]");
    } else if (element->kind == TypeKind::Float64) {
        o("movsd xmm0, qword ptr [rsp]");
    } else {
        o("mov rax, qword ptr [rsp]");
    }
    o("add rsp, " + std::to_string(valueBytes + 16));
    stackWords_ -= valueWords + 2;
    emitStoreThrough(element, "r10");
}

void CodeGen::emitVectorAppend(const ExprPtr &expr) {
    TypePtr vectorType = expr->a->type;
    TypePtr element = vectorType->element;
    int valueWords = wordCount(element);
    int valueBytes = valueWords * 8;

    emitExpr(expr->a);
    o("push rax");
    stackWords_++;
    emitExpr(expr->b);
    pushValue(element);

    o("mov rdi, qword ptr [rsp+" + std::to_string(valueBytes) + "]");
    emitRuntimeCall("paper_vec_push");
    o("mov r10, rax");
    if (element->kind == TypeKind::Dynamic) {
        o("mov rax, qword ptr [rsp]");
        o("mov rdx, qword ptr [rsp+8]");
    } else if (element->kind == TypeKind::Float32) {
        o("movss xmm0, dword ptr [rsp]");
    } else if (element->kind == TypeKind::Float64) {
        o("movsd xmm0, qword ptr [rsp]");
    } else {
        o("mov rax, qword ptr [rsp]");
    }
    o("add rsp, " + std::to_string(valueBytes + 8));
    stackWords_ -= valueWords + 1;
    emitStoreThrough(element, "r10");
}

void CodeGen::emitStructIndexUpdate(const ExprPtr &expr) {
    TypePtr element = expr->elementType;
    TypePtr keyType = expr->auxFn->params[1].type;
    TypePtr valueType = expr->fn->params[2].type;

    int receiverSlot = allocSlot(int64Type());
    int keySlot = allocSlot(keyType);
    int tempSlot = allocSlot(element);
    int valueSlot = allocSlot(valueType);
    expr->var->slot = tempSlot;

    emitExpr(expr->a);
    o("mov qword ptr " + mem(receiverSlot) + ", rax");
    emitExpr(expr->b);
    emitStore(keyType, keySlot);

    // Read once: the key lives in its slot, so a side-effecting key expression
    // is evaluated exactly once for the whole read/modify/write.
    o("mov rdi, qword ptr " + mem(receiverSlot));
    o("mov rsi, qword ptr " + mem(keySlot));
    emitRuntimeCall(expr->auxFn->asmName);
    if (element->kind == TypeKind::Dynamic) {
        o("mov qword ptr " + mem(tempSlot) + ", rax");
        o("mov qword ptr " + mem(tempSlot + 8) + ", rdx");
    } else {
        o("mov qword ptr " + mem(tempSlot) + ", rax");
    }

    emitExpr(expr->args[0]);
    emitStore(valueType, valueSlot);

    o("mov rdi, qword ptr " + mem(receiverSlot));
    o("mov rsi, qword ptr " + mem(keySlot));
    if (valueType->kind == TypeKind::Dynamic) {
        o("mov rdx, qword ptr " + mem(valueSlot));
        o("mov rcx, qword ptr " + mem(valueSlot + 8));
    } else {
        o("mov rdx, qword ptr " + mem(valueSlot));
    }
    emitRuntimeCall(expr->fn->asmName);
}

void CodeGen::emitInlineAsm(const std::string &text) {
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find_first_not_of(" \t") == std::string::npos) continue;
        o(line);
    }
}

void CodeGen::emitExpr(const ExprPtr &expr) {
    switch (expr->kind) {
        case Expr::Kind::IntLit: {
            o("movabs rax, " +
              hex64(static_cast<unsigned long long>(expr->ival)));
            break;
        }
        case Expr::Kind::FloatLit: {
            unsigned long long bits = 0;
            std::memcpy(&bits, &expr->fval, sizeof(bits));
            o("movabs rax, " + hex64(bits));
            o("movq xmm0, rax");
            break;
        }
        case Expr::Kind::BoolLit: {
            o(std::string("mov eax, ") + (expr->bval ? "1" : "0"));
            break;
        }
        case Expr::Kind::CharLit: {
            unsigned long long value =
                static_cast<unsigned long long>(static_cast<long long>(
                    static_cast<signed char>(expr->ival & 0xFF)));
            o("movabs rax, " + hex64(value));
            break;
        }
        case Expr::Kind::StringLit: {
            std::string label = internString(expr->sval);
            o("lea rax, [rip+" + label + "]");
            break;
        }
        case Expr::Kind::WStringLit: {
            std::string label = internWString(expr->wval);
            o("lea rax, [rip+" + label + "]");
            break;
        }
        case Expr::Kind::Utf16Lit: {
            std::string label = internUtf16(expr->u16val);
            o("lea rax, [rip+" + label + "]");
            break;
        }
        case Expr::Kind::Var:
            emitLoad(expr->var->type, expr->var->slot);
            break;
        case Expr::Kind::Unary:
            emitUnary(expr);
            break;
        case Expr::Kind::Binary:
            emitBinary(expr);
            break;
        case Expr::Kind::Assign:
            if (expr->a->kind == Expr::Kind::Index) {
                emitIndexStore(expr->a, expr->b);
                break;
            }
            if (expr->a->kind == Expr::Kind::Member) {
                // Value first, then the base address, so `m.x = m.y` reads the
                // old value before the store.
                emitExpr(expr->b);
                pushValue(expr->b->type);
                emitExpr(expr->a->a);
                if (expr->a->fieldOffset != 0)
                    o("add rax, " + std::to_string(expr->a->fieldOffset));
                o("mov rcx, rax");
                if (expr->b->type->kind == TypeKind::Dynamic) {
                    popDynamic("rax", "rdx");
                } else if (expr->b->type->kind == TypeKind::Float32 ||
                           expr->b->type->kind == TypeKind::Float64) {
                    popXmm("xmm0");
                } else {
                    popScalar("rax");
                }
                emitStoreThrough(expr->a->type, "rcx");
                break;
            }
            emitExpr(expr->b);
            emitStore(expr->a->type, expr->a->var->slot);
            break;
        case Expr::Kind::Call:
            emitCall(expr);
            break;
        case Expr::Kind::Cast:
            emitExpr(expr->a);
            emitCast(expr->a->type, expr->castType);
            break;
        case Expr::Kind::Index: {
            TypePtr containerType = expr->a->type;
            if (containerType->kind == TypeKind::Bytes) {
                emitExpr(expr->a);
                pushValue(containerType);
                emitExpr(expr->b);
                o("mov rsi, rax");
                popScalar("rdi");
                emitRuntimeCall("paper_bytes_at");
                o("movsx rax, byte ptr [rax]");
                break;
            }
            TypePtr vectorType = expr->a->type;
            emitExpr(expr->a);
            pushValue(vectorType);
            emitExpr(expr->b);
            o("mov rsi, rax");
            popScalar("rdi");
            emitRuntimeCall("paper_vec_at");
            emitLoadThrough(vectorType->element, "rax");
            break;
        }
        case Expr::Kind::VectorAppend:
            emitVectorAppend(expr);
            break;
        case Expr::Kind::StructIndexUpdate:
            emitStructIndexUpdate(expr);
            break;
        case Expr::Kind::VectorLength: {
            emitExpr(expr->a);
            o("mov rdi, rax");
            emitRuntimeCall("paper_vec_length");
            break;
        }
        case Expr::Kind::Member: {
            emitExpr(expr->a);
            if (expr->fieldOffset != 0)
                o("add rax, " + std::to_string(expr->fieldOffset));
            emitLoadThrough(expr->type, "rax");
            break;
        }
    }
}

void CodeGen::emitUnary(const ExprPtr &expr) {
    emitExpr(expr->a);
    if (expr->op == "!") {
        o("test al, al");
        o("sete al");
        o("movzx eax, al");
    } else if (expr->op == "-") {
        if (expr->type->kind == TypeKind::Dynamic) {
            o("mov rdi, rax");
            o("mov rsi, rdx");
            emitRuntimeCall("paper_dyn_neg");
        } else if (expr->type->kind == TypeKind::Float32) {
            o("mov eax, 0x80000000");
            o("movd xmm1, eax");
            o("xorps xmm0, xmm1");
        } else if (expr->type->kind == TypeKind::Float64) {
            o("movabs rax, 0x8000000000000000");
            o("movq xmm1, rax");
            o("xorpd xmm0, xmm1");
        } else {
            o("neg rax");
        }
    } else if (expr->op == "~") {
        o("not rax");
    }
    // Unary '+' is a no-op.
}

void CodeGen::emitBinary(const ExprPtr &expr) {
    const std::string &op = expr->op;
    TypePtr type = expr->a->type;

    if (op == "&&" || op == "||") {
        std::string shortLabel = newLabel("logic");
        std::string endLabel = newLabel("logicend");
        emitExpr(expr->a);
        o("test al, al");
        o(std::string(op == "&&" ? "jz " : "jnz ") + shortLabel);
        emitExpr(expr->b);
        o("test al, al");
        o("setne al");
        o("movzx eax, al");
        o("jmp " + endLabel);
        o(shortLabel + ":");
        o(std::string("mov eax, ") + (op == "&&" ? "0" : "1"));
        o(endLabel + ":");
        return;
    }

    if ((op == "==" || op == "!=") && type->kind == TypeKind::Dynamic) {
        emitDynamicCompare(expr);
        return;
    }
    if ((op == "==" || op == "!=") && type->isStringLike()) {
        emitStringCompare(expr);
        return;
    }
    if (op == "+" && type->kind == TypeKind::String) {
        emitStringConcat(expr);
        return;
    }

    if (type->kind == TypeKind::Dynamic) {
        if (op == "+" || op == "-" || op == "*" || op == "/" || op == "%") {
            std::string helper = "paper_dyn_add";
            if (op == "-") helper = "paper_dyn_sub";
            else if (op == "*") helper = "paper_dyn_mul";
            else if (op == "/") helper = "paper_dyn_div";
            else if (op == "%") helper = "paper_dyn_mod";
            emitDynamicBinary(expr, helper);
            return;
        }
        if (op == "<" || op == ">" || op == "<=" || op == ">=") {
            emitDynamicBinary(expr, "paper_dyn_cmp");
            o("cmp rax, 0");
            if (op == "<") o("setl al");
            else if (op == ">") o("setg al");
            else if (op == "<=") o("setle al");
            else o("setge al");
            o("movzx eax, al");
            return;
        }
    }

    if (op == "<<" || op == ">>") {
        emitExpr(expr->a);
        pushValue(expr->a->type);
        emitExpr(expr->b);
        o("mov rcx, rax");
        popScalar("r10");
        o("mov rax, r10");
        o(op == "<<" ? "shl rax, cl" : "sar rax, cl");
        return;
    }

    bool isFloat = type->isFloat();
    emitExpr(expr->a);
    pushValue(expr->a->type);
    emitExpr(expr->b);

    if (isFloat) {
        popXmm("xmm1");
        std::string suffix = type->kind == TypeKind::Float32 ? "ss" : "sd";
        if (op == "+" || op == "-" || op == "*" || op == "/") {
            std::string instruction;
            if (op == "+") instruction = "add";
            else if (op == "-") instruction = "sub";
            else if (op == "*") instruction = "mul";
            else instruction = "div";
            o(instruction + suffix + " xmm1, xmm0");
            o("mov" + suffix + " xmm0, xmm1");
            return;
        }
        o("ucomi" + suffix + " xmm1, xmm0");
        if (op == "==") {
            o("sete al");
            o("setnp cl");
            o("and al, cl");
        } else if (op == "!=") {
            o("setne al");
            o("setp cl");
            o("or al, cl");
        } else if (op == "<") {
            o("setb al");
            o("setnp cl");
            o("and al, cl");
        } else if (op == ">") {
            o("seta al");
        } else if (op == "<=") {
            o("setbe al");
            o("setnp cl");
            o("and al, cl");
        } else if (op == ">=") {
            o("setae al");
        }
        o("movzx eax, al");
        return;
    }

    popScalar("r10");

    if (op == "==" || op == "!=" || op == "<" || op == ">" || op == "<=" ||
        op == ">=") {
        o("cmp r10, rax");
        if (op == "==") o("sete al");
        else if (op == "!=") o("setne al");
        else if (op == "<") o("setl al");
        else if (op == ">") o("setg al");
        else if (op == "<=") o("setle al");
        else o("setge al");
        o("movzx eax, al");
        return;
    }

    if (op == "/" || op == "%") {
        std::string ok = newLabel("divok");
        o("test rax, rax");
        o("jne " + ok);
        o("call paper_divzero");
        o("ud2");
        o(ok + ":");
        o("mov r8, rax");
        o("mov rax, r10");
        o("cqo");
        o("idiv r8");
        if (op == "%") o("mov rax, rdx");
        return;
    }

    if (op == "+" || op == "-" || op == "*" || op == "&" || op == "|" ||
        op == "^") {
        if (op == "+") o("add r10, rax");
        else if (op == "-") o("sub r10, rax");
        else if (op == "*") o("imul r10, rax");
        else if (op == "&") o("and r10, rax");
        else if (op == "|") o("or r10, rax");
        else o("xor r10, rax");
        o("mov rax, r10");
        return;
    }

    o("ud2");
}

void CodeGen::emitDynamicCompare(const ExprPtr &expr) {
    emitExpr(expr->a);
    pushValue(expr->a->type);
    emitExpr(expr->b);
    o("mov r8, rdx");
    o("mov r9, rax");
    popDynamic("rdi", "rsi");
    o("mov rdx, r9");
    o("mov rcx, r8");
    emitRuntimeCall("paper_dyn_eq");
    if (expr->op == "!=") o("xor eax, 1");
}

void CodeGen::emitDynamicBinary(const ExprPtr &expr,
                                const std::string &runtimeName) {
    emitExpr(expr->a);
    pushValue(expr->a->type);
    emitExpr(expr->b);
    o("mov r8, rdx");
    o("mov r9, rax");
    popDynamic("rdi", "rsi");
    o("mov rdx, r9");
    o("mov rcx, r8");
    emitRuntimeCall(runtimeName);
}

void CodeGen::emitStringCompare(const ExprPtr &expr) {
    emitExpr(expr->a);
    pushValue(expr->a->type);
    emitExpr(expr->b);
    o("mov rsi, rax");
    popScalar("rdi");
    std::string helper = "paper_str_eq";
    if (expr->a->type->kind == TypeKind::WString) helper = "paper_wstr_eq";
    else if (expr->a->type->kind == TypeKind::Utf16) helper = "paper_u16_eq";
    emitRuntimeCall(helper);
    if (expr->op == "!=") o("xor eax, 1");
}

void CodeGen::emitStringConcat(const ExprPtr &expr) {
    emitExpr(expr->a);
    pushValue(expr->a->type);
    emitExpr(expr->b);
    o("mov rsi, rax");
    popScalar("rdi");
    emitRuntimeCall("paper_str_concat");
}

void CodeGen::emitRuntimeCall(const std::string &name) {
    bool pad = (stackWords_ % 2) != 0;
    if (pad) {
        o("sub rsp, 8");
        stackWords_++;
    }
    o("call " + name);
    if (pad) {
        o("add rsp, 8");
        stackWords_--;
    }
}

void CodeGen::emitCall(const ExprPtr &expr) {
    FunctionInfo *fn = expr->fn;
    auto locations = paramLocations(fn);

    int argumentWords = 0;
    for (const auto &arg : expr->args) argumentWords += wordCount(arg->type);
    int registerWords = 0;
    for (size_t i = 0; i < locations.size(); ++i) {
        if (locations[i].inReg) registerWords += wordCount(fn->params[i].type);
    }
    int stackArgumentWords = argumentWords - registerWords;
    bool pad = ((stackWords_ + stackArgumentWords) % 2) != 0;
    if (pad) {
        o("sub rsp, 8");
        stackWords_++;
    }

    for (int i = static_cast<int>(expr->args.size()) - 1; i >= 0; --i) {
        emitExpr(expr->args[i]);
        pushValue(expr->args[i]->type);
    }

    for (size_t i = 0; i < locations.size(); ++i) {
        if (!locations[i].inReg) continue;
        if (fn->params[i].type->kind == TypeKind::Dynamic) {
            popScalar(reg64(locations[i].reg));
            popScalar(reg64(locations[i].reg + 1));
        } else {
            popScalar(reg64(locations[i].reg));
        }
    }

    o("call " + fn->asmName);

    int cleanupWords = stackArgumentWords + (pad ? 1 : 0);
    if (cleanupWords > 0) {
        o("add rsp, " + std::to_string(cleanupWords * 8));
        stackWords_ -= cleanupWords;
    }

    if (fn->ret->kind == TypeKind::Float32 ||
        fn->ret->kind == TypeKind::Float64)
        o("movq xmm0, rax");
}

void CodeGen::emitCast(TypePtr from, TypePtr to) {
    if (sameType(from, to)) return;

    if (to->kind == TypeKind::Dynamic) {
        if (from->kind == TypeKind::Float32) {
            o("cvtss2sd xmm0, xmm0");
            o("movq rdx, xmm0");
        } else if (from->kind == TypeKind::Float64) {
            o("movq rdx, xmm0");
        } else {
            o("mov rdx, rax");
        }
        o("mov eax, " + std::to_string(tagFor(from)));
        return;
    }

    if (from->kind == TypeKind::Dynamic) {
        emitDynamicUnpack(to);
        return;
    }

    if (from->isNumeric() && to->isNumeric()) {
        emitNumericConvert(from, to);
        return;
    }

    // Integer <-> pointer casts are explicit FFI escape hatches; both are
    // 64-bit values in registers. This is how `void*: 0` produces null.
    if ((from->isInteger() && to->kind == TypeKind::Pointer) ||
        (from->kind == TypeKind::Pointer && to->isInteger()))
        return;

    // String and pointer values share representation; conversions are no-ops.
    if ((from->kind == TypeKind::String || from->kind == TypeKind::Pointer) &&
        (to->kind == TypeKind::String || to->kind == TypeKind::Pointer))
        return;

    // A struct value is the address of its object, so passing it to a
    // `Struct*` parameter (or reading one back) is already the right bits.
    if ((from->kind == TypeKind::Struct && to->kind == TypeKind::Pointer) ||
        (from->kind == TypeKind::Pointer && to->kind == TypeKind::Struct))
        return;

    o("ud2");
}

void CodeGen::emitNumericConvert(TypePtr from, TypePtr to) {
    if (to->kind == TypeKind::Bool) {
        if (from->isFloat()) {
            std::string suffix = from->kind == TypeKind::Float32 ? "ss" : "sd";
            o("pxor xmm1, xmm1");
            o("ucomi" + suffix + " xmm0, xmm1");
            o("setne al");
            o("setp cl");
            o("or al, cl");
            o("movzx eax, al");
        } else {
            o("test rax, rax");
            o("setne al");
            o("movzx eax, al");
        }
        return;
    }

    bool toInt = to->kind == TypeKind::Char || to->kind == TypeKind::Int8 ||
                 to->kind == TypeKind::Int16 || to->kind == TypeKind::Int32 ||
                 to->kind == TypeKind::Int64;

    if (toInt) {
        if (from->kind == TypeKind::Float32) o("cvttss2si rax, xmm0");
        else if (from->kind == TypeKind::Float64) o("cvttsd2si rax, xmm0");
        if (to->kind == TypeKind::Char || to->kind == TypeKind::Int8)
            o("movsx rax, al");
        else if (to->kind == TypeKind::Int16) o("movsx rax, ax");
        else if (to->kind == TypeKind::Int32) o("movsxd rax, eax");
        return;
    }

    if (to->kind == TypeKind::Float32) {
        if (from->kind == TypeKind::Float64) o("cvtsd2ss xmm0, xmm0");
        else if (from->isInteger()) o("cvtsi2ss xmm0, rax");
        return;
    }

    if (to->kind == TypeKind::Float64) {
        if (from->kind == TypeKind::Float32) o("cvtss2sd xmm0, xmm0");
        else if (from->isInteger()) o("cvtsi2sd xmm0, rax");
        return;
    }
}

void CodeGen::emitDynamicUnpack(TypePtr target) {
    int expected = tagFor(target);

    auto failBlock = [&](const std::string &label) {
        o(label + ":");
        o("mov esi, eax");
        o("mov edi, " + std::to_string(expected));
        o("call paper_dyn_fail");
        o("ud2");
    };

    if (target->kind == TypeKind::Bool) {
        o("mov rdi, rax");
        o("mov rsi, rdx");
        emitRuntimeCall("paper_dyn_truthy");
        return;
    }

    if (target->kind == TypeKind::Float32 || target->kind == TypeKind::Float64) {
        bool single = target->kind == TypeKind::Float32;
        std::string numeric = newLabel("dinum");
        std::string doubleL = newLabel("didbl");
        std::string failL = newLabel("difail");
        std::string doneL = newLabel("didone");
        o("cmp eax, 3"); o("je " + doubleL);
        o("cmp eax, 1"); o("je " + numeric);
        o("cmp eax, 2"); o("je " + numeric);
        o("cmp eax, 7"); o("je " + numeric);
        o("jmp " + failL);
        failBlock(failL);
        o(doubleL + ":");
        o("movq xmm0, rdx");
        if (single) o("cvtsd2ss xmm0, xmm0");
        o("jmp " + doneL);
        o(numeric + ":");
        o(std::string(single ? "cvtsi2ss" : "cvtsi2sd") + " xmm0, rdx");
        o(doneL + ":");
        return;
    }

    if (target->isInteger()) {
        bool isChar = target->kind == TypeKind::Char;
        std::string numeric = newLabel("dint");
        std::string doubleL = newLabel("dintdbl");
        std::string failL = newLabel("dintfail");
        std::string doneL = newLabel("dintdone");
        o("cmp eax, 3"); o("je " + doubleL);
        o("cmp eax, 1"); o("je " + numeric);
        o("cmp eax, 2"); o("je " + numeric);
        o("cmp eax, 7"); o("je " + numeric);
        o("jmp " + failL);
        failBlock(failL);
        o(doubleL + ":");
        o("movq xmm0, rdx");
        o("cvttsd2si rax, xmm0");
        o("jmp " + doneL);
        o(numeric + ":");
        o("mov rax, rdx");
        o(doneL + ":");
        if (isChar || target->kind == TypeKind::Int8) o("movsx rax, al");
        else if (target->kind == TypeKind::Int16) o("movsx rax, ax");
        else if (target->kind == TypeKind::Int32) o("movsxd rax, eax");
        return;
    }

    // String-like targets.
    std::string failL = newLabel("dstrfail");
    std::string doneL = newLabel("dstrdone");
    o("cmp eax, " + std::to_string(expected));
    o("jne " + failL);
    o("mov rax, rdx");
    o("jmp " + doneL);
    failBlock(failL);
    o(doneL + ":");
}

std::string CodeGen::internString(const std::string &bytes) {
    std::string label = ".Lstr" + std::to_string(rodataCounter_++);
    rodata_ += ".p2align 3\n" + label + ":\n";
    if (!bytes.empty()) {
        for (size_t i = 0; i < bytes.size(); ++i) {
            if (i % 16 == 0) rodata_ += "    .byte ";
            rodata_ += std::to_string(static_cast<unsigned char>(bytes[i]));
            if (i % 16 == 15 || i + 1 == bytes.size()) rodata_ += "\n";
            else rodata_ += ", ";
        }
    }
    rodata_ += "    .byte 0\n";
    return label;
}

std::string CodeGen::internWString(const std::vector<uint32_t> &codepoints) {
    std::string label = ".Lwstr" + std::to_string(rodataCounter_++);
    rodata_ += ".p2align 4\n" + label + ":\n";
    if (!codepoints.empty()) {
        for (size_t i = 0; i < codepoints.size(); ++i) {
            if (i % 8 == 0) rodata_ += "    .long ";
            rodata_ += std::to_string(codepoints[i]);
            if (i % 8 == 7 || i + 1 == codepoints.size()) rodata_ += "\n";
            else rodata_ += ", ";
        }
    }
    rodata_ += "    .long 0\n";
    return label;
}

std::string CodeGen::internUtf16(const std::vector<uint16_t> &units) {
    std::string label = ".Lu16str" + std::to_string(rodataCounter_++);
    rodata_ += ".p2align 2\n" + label + ":\n";
    if (!units.empty()) {
        for (size_t i = 0; i < units.size(); ++i) {
            if (i % 12 == 0) rodata_ += "    .short ";
            rodata_ += std::to_string(units[i]);
            if (i % 12 == 11 || i + 1 == units.size()) rodata_ += "\n";
            else rodata_ += ", ";
        }
    }
    rodata_ += "    .short 0\n";
    return label;
}

std::string CodeGen::generate() {
    text_.clear();
    rodata_.clear();
    labelCounter_ = 0;
    rodataCounter_ = 0;

    FunctionInfo *mainFn = nullptr;
    for (const auto &fn : program_->functions) {
        if (!fn->isBuiltin) {
            if (fn->name == "main" && !fn->isC) mainFn = fn.get();
            if (!fn->isC) emitFunction(fn);
        }
    }

    // Sema guarantees a main function exists and has a supported signature.
    if (mainFn) emitMainWrapper(mainFn);

    std::string output = ".intel_syntax noprefix\n.text\n";
    output += text_;
    if (!rodata_.empty()) {
        output += ".section .rodata\n";
        output += rodata_;
    }
    output += ".section .note.GNU-stack,\"\",@progbits\n";
    return output;
}

} // namespace paper

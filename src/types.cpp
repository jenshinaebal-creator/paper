#include "types.h"

#include <unordered_map>

namespace paper {
namespace types {

namespace {
TypePtr make(TypeKind k, TypePtr pointee = nullptr) {
    auto t = std::make_shared<Type>();
    t->kind = k;
    t->pointee = std::move(pointee);
    return t;
}
} // namespace

TypePtr voidType() { static TypePtr t = make(TypeKind::Void); return t; }
TypePtr boolType() { static TypePtr t = make(TypeKind::Bool); return t; }
TypePtr int8Type() { static TypePtr t = make(TypeKind::Int8); return t; }
TypePtr int16Type() { static TypePtr t = make(TypeKind::Int16); return t; }
TypePtr int32Type() { static TypePtr t = make(TypeKind::Int32); return t; }
TypePtr int64Type() { static TypePtr t = make(TypeKind::Int64); return t; }
TypePtr float32Type() { static TypePtr t = make(TypeKind::Float32); return t; }
TypePtr float64Type() { static TypePtr t = make(TypeKind::Float64); return t; }
TypePtr stringType() { static TypePtr t = make(TypeKind::String); return t; }
TypePtr wstringType() { static TypePtr t = make(TypeKind::WString); return t; }
TypePtr utf16Type() { static TypePtr t = make(TypeKind::Utf16); return t; }
TypePtr charType() { static TypePtr t = make(TypeKind::Char); return t; }
TypePtr dynamicType() { static TypePtr t = make(TypeKind::Dynamic); return t; }
TypePtr fileType() { static TypePtr t = make(TypeKind::File); return t; }
TypePtr bytesType() { static TypePtr t = make(TypeKind::Bytes); return t; }

TypePtr pointerTo(TypePtr pointee) {
    return make(TypeKind::Pointer, std::move(pointee));
}

TypePtr vectorOf(TypePtr element) {
    auto t = make(TypeKind::Vector);
    t->element = std::move(element);
    return t;
}

TypePtr structType(const std::string &name) {
    static std::unordered_map<std::string, TypePtr> cache;
    auto it = cache.find(name);
    if (it != cache.end()) return it->second;
    auto t = make(TypeKind::Struct);
    t->structName = name;
    cache.emplace(name, t);
    return t;
}

bool sameType(const TypePtr &a, const TypePtr &b) {
    if (!a || !b) return false;
    if (a->kind != b->kind) return false;
    if (a->kind == TypeKind::Pointer) return sameType(a->pointee, b->pointee);
    if (a->kind == TypeKind::Vector) return sameType(a->element, b->element);
    if (a->kind == TypeKind::Struct) return a->structName == b->structName;
    return true;
}

TypePtr parseTypeName(const std::string &name) {
    if (name.empty()) return nullptr;
    if (name.back() == '*') return pointerTo(parseTypeName(name.substr(0, name.size() - 1)));
    if (name.compare(0, 7, "Vector<") == 0 && name.back() == '>') {
        TypePtr element = parseTypeName(name.substr(7, name.size() - 8));
        if (!element || element->kind == TypeKind::Void) return nullptr;
        return vectorOf(element);
    }
    if (name == "void") return voidType();
    if (name == "bool") return boolType();
    if (name == "int" || name == "int64") return int64Type();
    if (name == "int8") return int8Type();
    if (name == "int16") return int16Type();
    if (name == "int32") return int32Type();
    if (name == "float") return float32Type();
    if (name == "double") return float64Type();
    if (name == "string") return stringType();
    if (name == "wstring") return wstringType();
    if (name == "strutf16") return utf16Type();
    if (name == "char") return charType();
    if (name == "dynamic") return dynamicType();
    if (name == "file") return fileType();
    if (name == "bytes") return bytesType();
    // Anything else is a struct/class name; sema checks that it was declared.
    return structType(name);
}

std::string nameOf(const TypePtr &t) {
    if (!t) return "<none>";
    switch (t->kind) {
        case TypeKind::Void: return "void";
        case TypeKind::Bool: return "bool";
        case TypeKind::Int8: return "int8";
        case TypeKind::Int16: return "int16";
        case TypeKind::Int32: return "int32";
        case TypeKind::Int64: return "int64";
        case TypeKind::Float32: return "float";
        case TypeKind::Float64: return "double";
        case TypeKind::String: return "string";
        case TypeKind::WString: return "wstring";
        case TypeKind::Utf16: return "strutf16";
        case TypeKind::Char: return "char";
        case TypeKind::Dynamic: return "dynamic";
        case TypeKind::Pointer: return nameOf(t->pointee) + "*";
        case TypeKind::File: return "file";
        case TypeKind::Bytes: return "bytes";
        case TypeKind::Vector: return "Vector<" + nameOf(t->element) + ">";
        case TypeKind::Struct: return t->structName;
    }
    return "?";
}

} // namespace types
} // namespace paper

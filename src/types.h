#pragma once

#include <memory>
#include <string>

namespace paper {

enum class TypeKind {
    Void,
    Bool,
    Int8,
    Int16,
    Int32,
    Int64,
    Float32,
    Float64,
    String,
    WString,
    Utf16,
    Char,
    Dynamic,
    Pointer,
    File,
    Bytes,
    Vector,
    Struct
};

struct Type {
    TypeKind kind;
    std::shared_ptr<Type> pointee; // only for Pointer
    std::shared_ptr<Type> element; // only for Vector
    std::string structName;        // only for Struct
    int structSize = 0;            // only for Struct, filled in by sema
    bool isClass = false;          // Struct only: declared with `class`

    bool isInteger() const {
        return kind == TypeKind::Bool || kind == TypeKind::Char ||
               kind == TypeKind::Int8 || kind == TypeKind::Int16 ||
               kind == TypeKind::Int32 || kind == TypeKind::Int64;
    }
    bool isFloat() const {
        return kind == TypeKind::Float32 || kind == TypeKind::Float64;
    }
    bool isNumeric() const { return isInteger() || isFloat(); }
    bool isStringLike() const {
        return kind == TypeKind::String || kind == TypeKind::WString ||
               kind == TypeKind::Utf16;
    }
    bool isObject() const { return kind == TypeKind::Struct; }
    int byteSize() const {
        switch (kind) {
            case TypeKind::Bool: return 1;
            case TypeKind::Char: return 1;
            case TypeKind::Int8: return 1;
            case TypeKind::Int16: return 2;
            case TypeKind::Int32: return 4;
            case TypeKind::Float32: return 4;
            case TypeKind::Int64: return 8;
            case TypeKind::Float64: return 8;
            case TypeKind::String: return 8;
            case TypeKind::WString: return 8;
            case TypeKind::Utf16: return 8;
            case TypeKind::Pointer: return 8;
            case TypeKind::Dynamic: return 16;
            case TypeKind::File: return 8;
            case TypeKind::Bytes: return 8;
            case TypeKind::Vector: return 8;
            // A struct or class value is a handle to heap storage, exactly like
            // Vector and file. That keeps the ABI, word counts and dynamic
            // packing rules unchanged; the object layout lives behind a pointer.
            case TypeKind::Struct: return 8;
            case TypeKind::Void: return 0;
        }
        return 0;
    }
};

using TypePtr = std::shared_ptr<Type>;

namespace types {

TypePtr voidType();
TypePtr boolType();
TypePtr int8Type();
TypePtr int16Type();
TypePtr int32Type();
TypePtr int64Type();
TypePtr float32Type();
TypePtr float64Type();
TypePtr stringType();
TypePtr wstringType();
TypePtr utf16Type();
TypePtr charType();
TypePtr dynamicType();
TypePtr fileType();
TypePtr bytesType();
TypePtr pointerTo(TypePtr pointee);
TypePtr vectorOf(TypePtr element);
// Struct types are interned by name: every reference to `Mouse` shares one
// Type object, so the size computed during layout is visible everywhere.
TypePtr structType(const std::string &name);
bool sameType(const TypePtr &a, const TypePtr &b);
TypePtr parseTypeName(const std::string &name);
std::string nameOf(const TypePtr &t);

} // namespace types
} // namespace paper

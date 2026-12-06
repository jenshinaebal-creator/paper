#pragma once

#include "types.h"

#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace paper {

struct LibraryFunction {
    std::string name;
    TypePtr ret;
    std::vector<TypePtr> params;
};

// A struct or class exported by a library. Field types stay as metadata
// spellings until the whole section has been read, so a field typed as another
// struct in the same object resolves regardless of declaration order.
struct LibraryStruct {
    std::string name;
    bool isClass = false;
    int size = 0;
    std::vector<std::tuple<std::string, std::string, int, bool>> fields;
};

struct LibraryMethod {
    std::string owner;
    std::string name;
    std::string returnType;
    std::vector<std::string> params;
};

// A compile-time constant exported by a library. Values are canonical text:
// decimal for bool/char/integers, 0x + 16 hex digits for double, and hex bytes
// for string ('-' means the empty string).
struct LibraryConstant {
    std::string name;
    std::string typeName;
    std::string valueText;
};

struct LibraryInfo {
    std::string name;
    std::string objectPath;
    std::vector<std::string> imports;
    // `<C_LIB>` names recorded by the library itself. The consumer adds these to
    // its link line, because the library's bridge object is merged into the same
    // `.o` and its C symbols stay undefined until then.
    std::vector<std::string> cLibs;
    std::vector<LibraryFunction> functions;
    std::vector<LibraryStruct> structs;
    std::vector<LibraryMethod> methods;
    std::vector<LibraryConstant> constants;
};

using LibraryMap = std::map<std::string, LibraryInfo>;

bool isBuiltinLibraryName(const std::string &name);

// Reads the .paper_exports metadata section from a Paper library object.
// `expectedName` must match the library name recorded in the object.
LibraryInfo readLibraryObject(const std::string &path,
                              const std::string &expectedName, int line, int col);

// Resolves <IMPORT>Name<IMPORT> to Name.o, recursively loads dependency
// metadata, and records every object that must be linked into the final binary.
class LibraryResolver {
public:
    explicit LibraryResolver(std::vector<std::string> searchDirs);

    void resolve(const std::string &name, int line, int col);

    const LibraryMap &libraries() const { return libraries_; }
    const std::vector<std::string> &linkObjects() const { return linkObjects_; }

private:
    std::vector<std::string> searchDirs_;
    LibraryMap libraries_;
    std::vector<std::string> linkObjects_;
    std::set<std::string> loading_;
    std::set<std::string> linked_;

    void resolveWithDirs(const std::string &name,
                         const std::vector<std::string> &dirs, int line, int col);
    std::string findObject(const std::string &name,
                           const std::vector<std::string> &dirs, int line,
                           int col) const;
    void addLinkObject(const std::string &path);
};

} // namespace paper

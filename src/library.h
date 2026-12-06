#pragma once

#include "types.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace paper {

struct LibraryFunction {
    std::string name;
    TypePtr ret;
    std::vector<TypePtr> params;
};

struct LibraryInfo {
    std::string name;
    std::string objectPath;
    std::vector<std::string> imports;
    std::vector<LibraryFunction> functions;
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

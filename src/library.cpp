#include "library.h"

#include "lexer.h"

#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace paper {

namespace {

const std::size_t kMaxMetadataSize = 16u * 1024u * 1024u;

bool isIdentifier(const std::string &text) {
    if (text.empty()) return false;
    auto first = static_cast<unsigned char>(text[0]);
    if (!(std::isalpha(first) || text[0] == '_')) return false;
    for (char c : text) {
        auto uc = static_cast<unsigned char>(c);
        if (!(std::isalnum(uc) || c == '_')) return false;
    }
    return true;
}

std::string trim(const std::string &text) {
    std::size_t begin = 0;
    while (begin < text.size() &&
           std::isspace(static_cast<unsigned char>(text[begin])))
        ++begin;
    std::size_t end = text.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])))
        --end;
    return text.substr(begin, end - begin);
}

[[noreturn]] void libraryError(const std::string &path, int line, int col,
                               const std::string &message) {
    throw CompileError(line, col,
                       "library '" + path + "': " + message);
}

std::uint16_t readU16(const std::vector<unsigned char> &data, std::size_t offset,
                      const std::string &path, int line, int col) {
    if (offset + 2 > data.size())
        libraryError(path, line, col, "truncated ELF object");
    return static_cast<std::uint16_t>(data[offset]) |
           static_cast<std::uint16_t>(data[offset + 1] << 8);
}

std::uint32_t readU32(const std::vector<unsigned char> &data, std::size_t offset,
                      const std::string &path, int line, int col) {
    if (offset + 4 > data.size())
        libraryError(path, line, col, "truncated ELF object");
    return static_cast<std::uint32_t>(data[offset]) |
           (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(data[offset + 3]) << 24);
}

std::uint64_t readU64(const std::vector<unsigned char> &data, std::size_t offset,
                      const std::string &path, int line, int col) {
    if (offset + 8 > data.size())
        libraryError(path, line, col, "truncated ELF object");
    std::uint64_t value = 0;
    for (int i = 7; i >= 0; --i)
        value = (value << 8) | static_cast<std::uint64_t>(data[offset + i]);
    return value;
}

bool readFile(const std::string &path, std::vector<unsigned char> &data) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    input.seekg(0, std::ios::end);
    std::streamoff size = input.tellg();
    if (size < 0) return false;
    input.seekg(0, std::ios::beg);
    data.resize(static_cast<std::size_t>(size));
    if (!data.empty())
        input.read(reinterpret_cast<char *>(data.data()),
                   static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(input) || data.empty();
}

struct ElfSection {
    std::uint32_t nameOffset = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

std::string sectionName(const std::vector<unsigned char> &data,
                        const ElfSection &stringTable, std::uint32_t offset,
                        const std::string &path, int line, int col) {
    if (offset >= stringTable.size)
        libraryError(path, line, col, "invalid ELF section name");
    std::uint64_t position = stringTable.offset + offset;
    if (position >= data.size())
        libraryError(path, line, col, "invalid ELF section name");
    std::size_t begin = static_cast<std::size_t>(position);
    std::size_t limit =
        std::min<std::size_t>(data.size(),
                              static_cast<std::size_t>(stringTable.offset +
                                                       stringTable.size));
    std::size_t end = begin;
    while (end < limit && data[end] != 0) ++end;
    if (end == limit)
        libraryError(path, line, col, "unterminated ELF section name");
    return std::string(reinterpret_cast<const char *>(data.data() + begin),
                       end - begin);
}

} // namespace

bool isBuiltinLibraryName(const std::string &name) {
    return name == "MainLib" || name == "StdFileIO" || name == "Rnd_O" ||
           name == "Vector" || name == "Sys" || name == "assembly";
}

LibraryInfo readLibraryObject(const std::string &path,
                              const std::string &expectedName, int line, int col) {
    std::vector<unsigned char> data;
    if (!readFile(path, data))
        libraryError(path, line, col, "cannot read object file");
    if (data.size() < 64 || data[0] != 0x7F || data[1] != 'E' ||
        data[2] != 'L' || data[3] != 'F')
        libraryError(path, line, col, "not an ELF object file");
    if (data[4] != 2)
        libraryError(path, line, col, "not a 64-bit ELF object");
    if (data[5] != 1)
        libraryError(path, line, col, "not a little-endian ELF object");
    if (readU16(data, 16, path, line, col) != 1)
        libraryError(path, line, col, "not a relocatable object file");

    std::uint64_t sectionTableOffset = readU64(data, 0x28, path, line, col);
    std::uint16_t sectionEntrySize = readU16(data, 0x3A, path, line, col);
    std::uint16_t sectionCount = readU16(data, 0x3C, path, line, col);
    std::uint16_t stringTableIndex = readU16(data, 0x3E, path, line, col);

    if (sectionCount == 0 || sectionTableOffset == 0)
        libraryError(path, line, col, "ELF object has no sections");
    if (sectionEntrySize < 64)
        libraryError(path, line, col, "invalid ELF section table");
    if (sectionTableOffset > data.size() ||
        sectionCount >
            (data.size() - static_cast<std::size_t>(sectionTableOffset)) /
                sectionEntrySize)
        libraryError(path, line, col, "truncated ELF section table");
    if (stringTableIndex >= sectionCount)
        libraryError(path, line, col, "invalid ELF string table index");

    std::vector<ElfSection> sections;
    sections.reserve(sectionCount);
    for (std::uint16_t i = 0; i < sectionCount; ++i) {
        std::size_t base = static_cast<std::size_t>(sectionTableOffset) +
                           static_cast<std::size_t>(i) * sectionEntrySize;
        ElfSection section;
        section.nameOffset = readU32(data, base + 0, path, line, col);
        section.offset = readU64(data, base + 24, path, line, col);
        section.size = readU64(data, base + 32, path, line, col);
        sections.push_back(section);
    }

    const ElfSection &strings = sections[stringTableIndex];
    if (strings.offset > data.size() ||
        strings.size > data.size() - static_cast<std::size_t>(strings.offset))
        libraryError(path, line, col, "invalid ELF string table");
    const ElfSection *metadata = nullptr;
    for (const ElfSection &section : sections) {
        if (sectionName(data, strings, section.nameOffset, path, line, col) ==
            ".paper_exports") {
            metadata = &section;
            break;
        }
    }
    if (!metadata)
        libraryError(path, line, col,
                     "missing .paper_exports section (not a Paper library)");
    if (metadata->size == 0 || metadata->size > kMaxMetadataSize)
        libraryError(path, line, col, "invalid .paper_exports size");
    if (metadata->offset > data.size() ||
        static_cast<std::size_t>(metadata->size) >
            data.size() - static_cast<std::size_t>(metadata->offset))
        libraryError(path, line, col, "truncated .paper_exports section");

    std::string text(
        reinterpret_cast<const char *>(data.data() +
                                      static_cast<std::size_t>(metadata->offset)),
        static_cast<std::size_t>(metadata->size));
    std::size_t nul = text.find('\0');
    if (nul != std::string::npos) text.resize(nul);

    LibraryInfo info;
    info.objectPath = path;
    bool sawHeader = false;
    bool sawName = false;
    int metadataVersion = 0;
    std::set<std::string> importSet;
    std::set<std::string> functionSet;
    std::set<std::string> clibSet;
    std::set<std::string> structSet;
    std::set<std::string> methodSet;
    std::set<std::string> constantSet;
    std::istringstream lines(text);
    std::string raw;
    int metadataLine = 0;

    auto malformed = [&](const std::string &message) -> void {
        libraryError(path, line, col,
                     "malformed .paper_exports (line " +
                         std::to_string(metadataLine) + "): " + message);
    };

    while (std::getline(lines, raw)) {
        ++metadataLine;
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        std::string entry = trim(raw);
        if (entry.empty()) continue;
        if (!sawHeader) {
            if (entry != "paperlib 1" && entry != "paperlib 2")
                libraryError(path, line, col,
                             "unsupported library metadata version");
            metadataVersion = entry == "paperlib 2" ? 2 : 1;
            sawHeader = true;
            continue;
        }

        std::size_t space = entry.find(' ');
        std::string key =
            space == std::string::npos ? entry : entry.substr(0, space);
        std::string rest =
            space == std::string::npos ? "" : trim(entry.substr(space + 1));

        if (key == "name") {
            if (sawName) malformed("duplicate name entry");
            std::istringstream value(rest);
            std::string name;
            std::string extra;
            if (!(value >> name) || (value >> extra)) malformed("invalid name");
            if (!isIdentifier(name)) malformed("invalid library name");
            info.name = name;
            sawName = true;
        } else if (key == "import") {
            std::istringstream value(rest);
            std::string name;
            std::string extra;
            if (!(value >> name) || (value >> extra))
                malformed("invalid import");
            if (!isIdentifier(name)) malformed("invalid import name");
            if (importSet.insert(name).second) info.imports.push_back(name);
        } else if (key == "clib") {
            std::istringstream value(rest);
            std::string name;
            std::string extra;
            if (!(value >> name) || (value >> extra))
                malformed("invalid clib entry");
            if (name.empty()) malformed("invalid clib entry");
            for (char c : name) {
                if (std::isspace(static_cast<unsigned char>(c)))
                    malformed("invalid clib name");
            }
            if (clibSet.insert(name).second) info.cLibs.push_back(name);
        } else if (key == "fn") {
            std::istringstream value(rest);
            LibraryFunction function;
            std::string returnTypeName;
            if (!(value >> function.name >> returnTypeName))
                malformed("function needs a name and return type");
            function.ret = types::parseTypeName(returnTypeName);
            if (!function.ret)
                malformed("unknown return type '" + returnTypeName + "'");

            // Metadata format:
            //   fn <name> <return-type>
            //   fn <name> <return-type> <param-type>[,<param-type>...]
            std::string paramList;
            if (value >> paramList) {
                std::istringstream list(paramList);
                std::string typeName;
                while (std::getline(list, typeName, ',')) {
                    typeName = trim(typeName);
                    if (typeName.empty())
                        malformed("empty parameter type");
                    TypePtr type = types::parseTypeName(typeName);
                    if (!type)
                        malformed("unknown parameter type '" + typeName + "'");
                    if (type->kind == TypeKind::Void)
                        malformed("void parameter type");
                    function.params.push_back(type);
                }
            }
            std::string extra;
            if (value >> extra) malformed("extra function metadata");
            if (!isIdentifier(function.name))
                malformed("invalid function name");
            if (function.name == "main")
                malformed("libraries cannot export 'main'");
            if (!functionSet.insert(function.name).second)
                malformed("duplicate function '" + function.name + "'");
            info.functions.push_back(function);
        } else if (key == "struct") {
            std::istringstream value(rest);
            LibraryStruct structure;
            std::string kind;
            std::string sizeText;
            if (!(value >> structure.name >> kind >> sizeText))
                malformed("struct needs a name, kind and size");
            if (!isIdentifier(structure.name))
                malformed("invalid struct name");
            if (kind == "class")
                structure.isClass = true;
            else if (kind != "struct")
                malformed("struct kind must be 'struct' or 'class'");
            try {
                std::size_t used = 0;
                long long size = std::stoll(sizeText, &used);
                if (used != sizeText.size() || size <= 0 || size > (1 << 24))
                    malformed("invalid struct size");
                structure.size = static_cast<int>(size);
            } catch (...) {
                malformed("invalid struct size");
            }

            // Format:
            //   struct <Name> <struct|class> <size>
            //   struct <Name> <struct|class> <size> <f>:<type>:<off>[:private][,...]
            // Fields accept both comma and space separators so a hand-written
            // object is not rejected over punctuation.
            std::string token;
            std::set<std::string> fieldSet;
            while (value >> token) {
                std::size_t begin = 0;
                while (begin <= token.size()) {
                    std::size_t end = token.find(',', begin);
                    std::string spec = token.substr(
                        begin, end == std::string::npos ? std::string::npos
                                                        : end - begin);
                    begin = end == std::string::npos ? token.size() + 1 : end + 1;
                    if (spec.empty()) malformed("empty field entry");
                    std::size_t first = spec.find(':');
                    std::size_t second =
                        first == std::string::npos ? std::string::npos
                                                   : spec.find(':', first + 1);
                    if (first == std::string::npos || second == std::string::npos)
                        malformed("field must be name:type:offset");
                    std::string fieldName = spec.substr(0, first);
                    std::string typeName =
                        spec.substr(first + 1, second - first - 1);
                    std::string trailing = spec.substr(second + 1);
                    std::string offsetText = trailing;
                    bool isPrivate = false;
                    std::size_t third = trailing.find(':');
                    if (third != std::string::npos) {
                        offsetText = trailing.substr(0, third);
                        std::string visibility = trailing.substr(third + 1);
                        if (visibility != "private")
                            malformed("unknown field visibility '" + visibility + "'");
                        isPrivate = true;
                    }
                    if (!isIdentifier(fieldName))
                        malformed("invalid field name '" + fieldName + "'");
                    if (!fieldSet.insert(fieldName).second)
                        malformed("duplicate field '" + fieldName + "'");
                    if (typeName.empty()) malformed("empty field type");
                    long long offset = -1;
                    try {
                        std::size_t used = 0;
                        offset = std::stoll(offsetText, &used);
                        if (used != offsetText.size())
                            malformed("invalid field offset");
                    } catch (...) {
                        malformed("invalid field offset");
                    }
                    structure.fields.push_back(std::make_tuple(
                        fieldName, typeName, static_cast<int>(offset), isPrivate));
                }
            }
            if (!structSet.insert(structure.name).second)
                malformed("duplicate struct '" + structure.name + "'");
            info.structs.push_back(structure);
        } else if (key == "const") {
            if (metadataVersion < 2)
                malformed("const entries require paperlib 2");
            std::istringstream value(rest);
            LibraryConstant constant;
            if (!(value >> constant.name >> constant.typeName >>
                  constant.valueText))
                malformed("const needs a name, type and value");
            std::string extra;
            if (value >> extra) malformed("extra const metadata");
            if (!isIdentifier(constant.name))
                malformed("invalid constant name");
            if (!constantSet.insert(constant.name).second)
                malformed("duplicate constant '" + constant.name + "'");
            info.constants.push_back(constant);
        } else if (key == "method") {
            std::istringstream value(rest);
            LibraryMethod method;
            std::string returnType;
            if (!(value >> method.owner >> method.name >> returnType))
                malformed("method needs an owner, name and return type");
            if (!isIdentifier(method.owner))
                malformed("invalid method owner");
            if (!isIdentifier(method.name) || method.name == "main")
                malformed("invalid method name");
            method.returnType = returnType;
            std::string paramList;
            if (value >> paramList) {
                std::istringstream list(paramList);
                std::string typeName;
                while (std::getline(list, typeName, ',')) {
                    typeName = trim(typeName);
                    if (typeName.empty())
                        malformed("empty method parameter type");
                    method.params.push_back(typeName);
                }
            }
            std::string extra;
            if (value >> extra) malformed("extra method metadata");
            if (!methodSet.insert(method.owner + "." + method.name).second)
                malformed("duplicate method '" + method.owner + "." +
                          method.name + "'");
            info.methods.push_back(method);
        } else {
            malformed("unknown entry '" + key + "'");
        }
    }

    if (!sawHeader)
        libraryError(path, line, col,
                     "missing .paper_exports header (not a Paper library)");
    if (!sawName)
        libraryError(path, line, col, "library metadata has no name");

    // Post-pass: the whole section is in memory now, so struct/type names can be
    // resolved in any order and offsets can be checked against the final layout.
    for (const LibraryStruct &structure : info.structs) {
        if (structure.size % 8 != 0)
            malformed("struct '" + structure.name + "' size is not 8-byte aligned");
        for (const auto &field : structure.fields) {
            const std::string &fieldName = std::get<0>(field);
            const std::string &typeName = std::get<1>(field);
            int offset = std::get<2>(field);
            TypePtr type = types::parseTypeName(typeName);
            if (!type || type->kind == TypeKind::Void)
                malformed("unknown field type '" + typeName + "' in struct '" +
                          structure.name + "'");
            int slot = type->kind == TypeKind::Dynamic ? 16 : 8;
            if (offset < 0 || offset % 8 != 0 || offset + slot > structure.size)
                malformed("bad offset " + std::to_string(offset) + " for field '" +
                          fieldName + "' in struct '" + structure.name + "'");
        }
    }
    for (const LibraryMethod &method : info.methods) {
        if (!structSet.count(method.owner))
            malformed("method '" + method.owner + "." + method.name +
                      "' names an unknown struct");
        TypePtr ret = types::parseTypeName(method.returnType);
        if (!ret)
            malformed("unknown return type '" + method.returnType +
                      "' for method '" + method.owner + "." + method.name + "'");
        for (const std::string &typeName : method.params) {
            TypePtr param = types::parseTypeName(typeName);
            if (!param)
                malformed("unknown parameter type '" + typeName +
                          "' for method '" + method.owner + "." + method.name + "'");
            if (param->kind == TypeKind::Void)
                malformed("void parameter type in method '" + method.owner + "." +
                          method.name + "'");
        }
    }
    for (const LibraryConstant &constant : info.constants) {
        TypePtr type = types::parseTypeName(constant.typeName);
        bool allowed =
            type && (type->kind == TypeKind::Bool || type->kind == TypeKind::Char ||
                     type->kind == TypeKind::Int8 ||
                     type->kind == TypeKind::Int16 ||
                     type->kind == TypeKind::Int32 ||
                     type->kind == TypeKind::Int64 ||
                     type->kind == TypeKind::Float64 ||
                     type->kind == TypeKind::String);
        if (!allowed)
            malformed("constant '" + constant.name + "' has unsupported type '" +
                      constant.typeName + "'");
        if (constant.valueText.empty())
            malformed("constant '" + constant.name + "' has no value");
    }

    if (info.name != expectedName)
        libraryError(path, line, col,
                     "library metadata names itself '" + info.name +
                         "' but it was imported as '" + expectedName + "'");
    return info;
}

LibraryResolver::LibraryResolver(std::vector<std::string> searchDirs) {
    std::error_code error;
    for (const std::string &dir : searchDirs) {
        std::filesystem::path path =
            std::filesystem::weakly_canonical(
                std::filesystem::path(dir.empty() ? "." : dir), error);
        searchDirs_.push_back(error ? dir : path.string());
        error.clear();
    }
}

void LibraryResolver::addLinkObject(const std::string &path) {
    std::error_code error;
    std::filesystem::path canonical =
        std::filesystem::weakly_canonical(path, error);
    std::string resolved = error ? path : canonical.string();
    if (linked_.insert(resolved).second) linkObjects_.push_back(resolved);
}

std::string LibraryResolver::findObject(
    const std::string &name, const std::vector<std::string> &dirs, int line,
    int col) const {
    std::vector<std::string> looked;
    for (const std::string &dir : dirs) {
        std::filesystem::path candidate =
            std::filesystem::path(dir.empty() ? "." : dir) / (name + ".o");
        std::error_code error;
        if (std::filesystem::is_regular_file(candidate, error)) {
            std::filesystem::path canonical =
                std::filesystem::weakly_canonical(candidate, error);
            return error ? candidate.string() : canonical.string();
        }
        looked.push_back(candidate.string());
    }
    std::string message = "cannot find Paper library '" + name + ".o'";
    if (!looked.empty()) {
        message += " (searched ";
        for (std::size_t i = 0; i < looked.size(); ++i) {
            if (i) message += ", ";
            message += looked[i];
        }
        message += "; set PAPER_LIBPATH to add directories)";
    }
    throw CompileError(line, col, message);
}

void LibraryResolver::resolveWithDirs(
    const std::string &name, const std::vector<std::string> &dirs, int line,
    int col) {
    if (isBuiltinLibraryName(name)) return;
    if (loading_.count(name)) {
        throw CompileError(line, col,
                           "cyclic Paper library import involving '" + name + "'");
    }
    if (libraries_.count(name)) return;

    loading_.insert(name);
    try {
        std::string path = findObject(name, dirs, line, col);
        LibraryInfo info = readLibraryObject(path, name, line, col);

        std::vector<std::string> dependencyDirs;
        std::filesystem::path parent =
            std::filesystem::path(path).parent_path();
        dependencyDirs.push_back(parent.empty() ? "." : parent.string());
        for (const std::string &dir : searchDirs_)
            dependencyDirs.push_back(dir);

        for (const std::string &dependency : info.imports)
            resolveWithDirs(dependency, dependencyDirs, line, col);

        libraries_[name] = info;
        loading_.erase(name);
        addLinkObject(path);
    } catch (...) {
        loading_.erase(name);
        throw;
    }
}

void LibraryResolver::resolve(const std::string &name, int line, int col) {
    resolveWithDirs(name, searchDirs_, line, col);
}

} // namespace paper

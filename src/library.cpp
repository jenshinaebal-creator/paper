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
           name == "Vector" || name == "assembly";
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
    std::set<std::string> importSet;
    std::set<std::string> functionSet;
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
            if (entry != "paperlib 1")
                libraryError(path, line, col,
                             "unsupported library metadata version");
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
        } else {
            malformed("unknown entry '" + key + "'");
        }
    }

    if (!sawHeader)
        libraryError(path, line, col,
                     "missing .paper_exports header (not a Paper library)");
    if (!sawName)
        libraryError(path, line, col, "library metadata has no name");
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

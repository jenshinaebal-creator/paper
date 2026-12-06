#include "codegen.h"
#include "cffi.h"
#include "lexer.h"
#include "library.h"
#include "parser.h"
#include "runtime.h"
#include "sema.h"

#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

namespace {

using namespace paper;

const char *kVersion = "0.12.0";

void usage() {
    std::cout
        << "Paper compiler " << kVersion << "\n"
        << "\n"
        << "usage:\n"
        << "  paper build <file.paper> [-o <output>] [--runtime <object.o>] [--keep] [--c-include <dir>] [--c-flag <flag>] [--c-link <flag>]\n"
        << "  paper run <file.paper> [--runtime <object.o>] [--c-include <dir>] [--c-flag <flag>] [--c-link <flag>] [-- <program args>]\n"
        << "  paper compile <file.paper> --library [-o <output.o>] [--runtime-symbols] [--keep] [--c-include <dir>] [--c-flag <flag>]\n"
        << "  paper asm <file.paper> [--library] [--runtime-symbols]\n"
        << "  paper check <file.paper> [--library]\n"
        << "  paper --version\n"
        << "  paper --help\n";
}

std::string readFile(const std::string &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot read '" + path + "'");
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

bool writeFile(const std::string &path, const std::string &data,
               std::string &error) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        error = "cannot write '" + path + "'";
        return false;
    }
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!output) {
        error = "failed while writing '" + path + "'";
        return false;
    }
    return true;
}

std::string shellQuote(const std::string &text) {
    std::string result = "'";
    for (char c : text) {
        if (c == '\'') result += "'\\''";
        else result += c;
    }
    result += "'";
    return result;
}

std::string makeTempDir() {
    std::string pattern = "/tmp/paper-XXXXXX";
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    char *created = mkdtemp(buffer.data());
    if (!created) throw std::runtime_error("cannot create a temporary directory");
    return std::string(created);
}

void removeDir(const std::string &directory) {
    if (directory.empty()) return;
    std::string command = "rm -rf " + shellQuote(directory);
    int status = std::system(command.c_str());
    (void)status;
}

std::string defaultOutput(const std::string &input) {
    std::string base = input;
    size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base = base.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) base = base.substr(0, dot);
    if (base.empty()) base = "a.out";
    return base;
}

struct FrontendResult {
    std::shared_ptr<Program> program;
    LibraryMap libraries;
    std::vector<std::string> linkObjects;
};

std::string paperLibraryDir() {
    const char *configured = std::getenv("PAPER_LIBDIR");
    if (configured && *configured) return configured;
    return "/lib/paper";
}

std::vector<std::string> librarySearchDirs(const std::string &sourcePath) {
    std::vector<std::string> dirs;
    dirs.push_back(paperLibraryDir());
    std::size_t slash = sourcePath.find_last_of("/\\");
    dirs.push_back(slash == std::string::npos ? "." : sourcePath.substr(0, slash));
    dirs.push_back(".");

    const char *configured = std::getenv("PAPER_LIBPATH");
    if (configured) {
        std::string paths = configured;
        std::size_t begin = 0;
        while (begin <= paths.size()) {
            std::size_t end = paths.find(':', begin);
            std::string part = paths.substr(
                begin, end == std::string::npos ? std::string::npos : end - begin);
            if (!part.empty()) dirs.push_back(part);
            if (end == std::string::npos) break;
            begin = end + 1;
        }
    }

    std::vector<std::string> unique;
    for (const std::string &dir : dirs) {
        bool seen = false;
        for (const std::string &existing : unique) {
            if (existing == dir) {
                seen = true;
                break;
            }
        }
        if (!seen) unique.push_back(dir);
    }
    return unique;
}

FrontendResult frontend(const std::string &path, bool libraryMode = false,
                        const std::string &cPrefix = "",
                        bool runtimeSymbols = false) {
    std::string source = readFile(path);
    Lexer lexer(source, path);
    auto tokens = lexer.tokenize();
    Parser parser(std::move(tokens), path);
    auto program = parser.parse();

    LibraryResolver resolver(librarySearchDirs(path));
    for (const auto &import : program->imports) {
        if (!isBuiltinLibraryName(import.name))
            resolver.resolve(import.name, import.line, import.col);
    }

    Sema sema(program, path, resolver.libraries(), libraryMode, cPrefix,
              runtimeSymbols);
    sema.run();

    FrontendResult result;
    result.program = std::move(program);
    result.libraries = resolver.libraries();
    result.linkObjects = resolver.linkObjects();
    return result;
}

struct CLinkOptions {
    std::vector<std::string> includeDirs;
    std::vector<std::string> compileFlags;
    std::vector<std::string> linkFlags;
};

int compileToExecutable(const std::shared_ptr<Program> &program,
                        const std::string &sourcePath,
                        const std::string &exePath,
                        const std::string &directory,
                        const std::vector<std::string> &linkObjects,
                        const LibraryMap &libraries,
                        const CLinkOptions &cOptions,
                        const std::string &runtimeObject) {
    std::string assembly = CodeGen(program, sourcePath).generate();
    std::string assemblyPath = directory + "/program.s";
    std::string runtimePath = directory + "/paper_runtime.cpp";
    std::string error;
    bool writeRuntime = runtimeObject.empty();
    if (!writeFile(assemblyPath, assembly, error) ||
        (writeRuntime && !writeFile(runtimePath, runtimeSource(), error))) {
        std::cerr << "paper: " << error << "\n";
        return 1;
    }

    const char *configured = std::getenv("PAPER_CXX");
    std::string compiler = (configured && *configured) ? configured : "g++";

    std::string bridgeObject;
    if (programNeedsCBridge(*program)) {
        std::string bridgeSourcePath = directory + "/paper_c_bridge.c";
        bridgeObject = directory + "/paper_c_bridge.o";
        if (!writeFile(bridgeSourcePath, buildCBridge(*program, ""), error)) {
            std::cerr << "paper: " << error << "\n";
            return 1;
        }
        std::string bridgeCommand =
            shellQuote(compiler) + " -x c -std=gnu11 -O2 -c -o " +
            shellQuote(bridgeObject) + " " + shellQuote(bridgeSourcePath);
        for (const std::string &dir : cOptions.includeDirs)
            bridgeCommand += " -I" + shellQuote(dir);
        for (const std::string &flag : cOptions.compileFlags)
            bridgeCommand += " " + shellQuote(flag);
        int bridgeStatus = std::system(bridgeCommand.c_str());
        if (bridgeStatus != 0) {
            std::cerr << "paper: C bridge failed\n"
                      << "  " << bridgeCommand << "\n";
            return 1;
        }
    }

    std::string command = shellQuote(compiler) + " -O2 -std=c++17 -o " +
                          shellQuote(exePath) + " " + shellQuote(assemblyPath);
    if (writeRuntime) command += " " + shellQuote(runtimePath);
    else command += " " + shellQuote(runtimeObject);
    if (!bridgeObject.empty()) command += " " + shellQuote(bridgeObject);
    for (const std::string &object : linkObjects)
        command += " " + shellQuote(object);

    std::vector<std::string> cLinkFlags;
    auto addLinkFlag = [&](const std::string &flag) {
        for (const std::string &existing : cLinkFlags)
            if (existing == flag) return;
        cLinkFlags.push_back(flag);
    };
    for (const CLibDecl &lib : program->cLibs)
        addLinkFlag(!lib.name.empty() && lib.name[0] == '-' ? lib.name
                                                           : "-l" + lib.name);
    // Imported libraries carry their own <C_LIB> names in .paper_exports; their
    // bridge objects are already merged into the .o, so only the link flags are
    // missing here.
    for (const auto &entry : libraries) {
        for (const std::string &name : entry.second.cLibs)
            addLinkFlag(!name.empty() && name[0] == '-' ? name : "-l" + name);
    }
    for (const std::string &flag : cOptions.linkFlags) addLinkFlag(flag);
    for (const std::string &flag : cLinkFlags)
        command += " " + shellQuote(flag);

    int status = std::system(command.c_str());
    if (status != 0) {
        std::cerr << "paper: toolchain failed\n"
                  << "  " << command << "\n";
        return 1;
    }
    return 0;
}

int commandBuild(const std::string &input, const std::string &output,
                 bool keep, const CLinkOptions &cOptions,
                 const std::string &runtimeObject) {
    FrontendResult result = frontend(input);
    std::string directory = makeTempDir();
    std::string exePath = output.empty() ? defaultOutput(input) : output;
    int status = compileToExecutable(result.program, input, exePath, directory,
                                     result.linkObjects, result.libraries,
                                     cOptions, runtimeObject);
    if (status != 0) {
        if (!keep) removeDir(directory);
        return status;
    }
    if (keep) std::cerr << "paper: kept assembly and runtime in " << directory << "\n";
    else removeDir(directory);
    return 0;
}

int commandRun(const std::string &input,
               const std::vector<std::string> &programArgs,
               const CLinkOptions &cOptions,
               const std::string &runtimeObject) {
    FrontendResult result = frontend(input);
    std::string directory = makeTempDir();
    std::string exePath = directory + "/program";
    int status = compileToExecutable(result.program, input, exePath, directory,
                                     result.linkObjects, result.libraries,
                                     cOptions, runtimeObject);
    if (status != 0) {
        removeDir(directory);
        return status;
    }

    pid_t pid = fork();
    if (pid < 0) {
        std::cerr << "paper: fork failed\n";
        removeDir(directory);
        return 1;
    }
    if (pid == 0) {
        std::vector<std::string> values;
        values.push_back(exePath);
        for (const auto &arg : programArgs) values.push_back(arg);
        std::vector<char *> argv;
        for (auto &value : values) argv.push_back(const_cast<char *>(value.c_str()));
        argv.push_back(nullptr);
        execv(exePath.c_str(), argv.data());
        std::perror("paper");
        _exit(127);
    }

    int waitStatus = 0;
    while (waitpid(pid, &waitStatus, 0) < 0) {
        if (errno == EINTR) continue;
        std::perror("paper");
        removeDir(directory);
        return 1;
    }
    removeDir(directory);
    if (WIFEXITED(waitStatus)) return WEXITSTATUS(waitStatus);
    if (WIFSIGNALED(waitStatus)) return 128 + WTERMSIG(waitStatus);
    return 1;
}

bool endsWith(const std::string &text, const std::string &suffix);
bool isLibraryName(const std::string &name);
std::string libraryNameFromOutput(const std::string &output);
std::string libraryMetadata(const Program &program,
                            const std::string &libraryName);
void appendLibraryMetadata(std::string &assembly, const std::string &metadata);

int commandAsm(const std::string &input, bool libraryMode,
               bool runtimeSymbols) {
    FrontendResult result = frontend(input, libraryMode, "", runtimeSymbols);
    std::string assembly = CodeGen(result.program, input, libraryMode).generate();
    if (libraryMode) {
        std::string name = libraryNameFromOutput(defaultOutput(input) + ".o");
        if (!isLibraryName(name))
            throw std::runtime_error(
                "library name '" + name +
                "' is not a valid Paper identifier; rename the source file");
        if (isBuiltinLibraryName(name) && !runtimeSymbols)
            throw std::runtime_error(
                "library name '" + name +
                "' is reserved for a built-in library");
        appendLibraryMetadata(assembly, libraryMetadata(*result.program, name));
    }
    std::cout << assembly;
    return 0;
}

bool endsWith(const std::string &text, const std::string &suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool isLibraryName(const std::string &name) {
    if (name.empty()) return false;
    unsigned char first = static_cast<unsigned char>(name[0]);
    if (!(std::isalpha(first) || name[0] == '_')) return false;
    for (char c : name) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (!(std::isalnum(uc) || c == '_')) return false;
    }
    return true;
}

std::string libraryNameFromOutput(const std::string &output) {
    std::string base = output;
    std::size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base = base.substr(slash + 1);
    if (endsWith(base, ".o")) base.resize(base.size() - 2);
    return base;
}

std::string libraryMetadata(const Program &program,
                            const std::string &libraryName) {
    std::ostringstream out;
    out << "paperlib 2\n";
    out << "name " << libraryName << "\n";

    std::set<std::string> imports;
    for (const ImportDecl &import : program.imports) {
        if (imports.insert(import.name).second)
            out << "import " << import.name << "\n";
    }

    // Constants are inlined, so the object carries values rather than symbols.
    for (const auto &constant : program.consts) {
        out << "const " << constant->name << " "
            << types::nameOf(constant->type) << " " << constant->valueText
            << "\n";
    }

    for (const auto &fn : program.functions) {
        if (fn->isBuiltin || fn->isC) continue;
        out << "fn " << fn->name << " " << types::nameOf(fn->ret);
        if (!fn->params.empty()) {
            out << " ";
            for (std::size_t i = 0; i < fn->params.size(); ++i) {
                if (i) out << ",";
                out << types::nameOf(fn->params[i].type);
            }
        }
        out << "\n";
    }

    // Struct and class layouts. Imported structs are not re-exported: their
    // metadata came from the dependency and was already validated on import.
    for (const auto &info : program.structs) {
        if (info->isImported) continue;
        out << "struct " << info->name << " " << (info->isClass ? "class" : "struct")
            << " " << info->size;
        for (std::size_t i = 0; i < info->fields.size(); ++i) {
            const FieldInfo &field = info->fields[i];
            out << (i == 0 ? " " : ",");
            out << field.name << ":" << types::nameOf(field.type) << ":"
                << field.offset;
            if (field.isPrivate) out << ":private";
        }
        out << "\n";
    }

    // Methods are not global functions: the consumer finds them through the
    // struct, so they get their own metadata key and asm name. params[0] is the
    // hidden `this` parameter and is never part of the metadata.
    for (const auto &fn : program.functions) {
        if (!fn->isMethod || fn->isBuiltin || fn->isC) continue;
        out << "method " << fn->owner << " " << fn->name << " "
            << types::nameOf(fn->ret);
        bool first = true;
        for (std::size_t i = 1; i < fn->params.size(); ++i) {
            out << (first ? " " : ",");
            first = false;
            out << types::nameOf(fn->params[i].type);
        }
        out << "\n";
    }

    // C libraries this object needs at link time. The bridge object is merged
    // into the .o, so the consumer only has to add these flags.
    std::set<std::string> clibs;
    for (const CLibDecl &lib : program.cLibs) {
        if (clibs.insert(lib.name).second) out << "clib " << lib.name << "\n";
    }
    return out.str();
}

void appendLibraryMetadata(std::string &assembly, const std::string &metadata) {
    std::string bytes = metadata;
    bytes.push_back('\0');
    assembly += "\n.section .paper_exports,\"\",@progbits\n";
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i % 16 == 0) {
            if (i) assembly += "\n";
            assembly += "    .byte ";
        } else {
            assembly += ", ";
        }
        assembly += std::to_string(
            static_cast<unsigned int>(static_cast<unsigned char>(bytes[i])));
    }
    assembly += "\n";
}

bool pathHasDirectory(const std::string &path) {
    return path.find('/') != std::string::npos ||
           path.find('\\') != std::string::npos;
}

std::string resolveLibraryOutput(const std::string &input,
                                 const std::string &output) {
    std::string path;
    if (output.empty())
        path = paperLibraryDir() + "/" + defaultOutput(input) + ".o";
    else if (!pathHasDirectory(output))
        path = paperLibraryDir() + "/" + output;
    else
        path = output;
    if (!endsWith(path, ".o")) path += ".o";
    return path;
}

void ensureParentDirectory(const std::string &path) {
    std::filesystem::path parent = std::filesystem::path(path).parent_path();
    if (parent.empty()) return;
    std::error_code error;
    std::filesystem::create_directories(parent, error);
    if (error)
        throw std::runtime_error(
            "cannot create library directory '" + parent.string() + "': " +
            error.message() +
            " (set PAPER_LIBDIR to a writable directory or use -o <path>)");
    if (::access(parent.c_str(), W_OK) != 0)
        throw std::runtime_error(
            "library directory '" + parent.string() +
            "' is not writable (set PAPER_LIBDIR to a writable directory or "
            "use -o <path>)");
}

int commandCompileLibrary(const std::string &input, const std::string &output,
                          bool keep, const CLinkOptions &cOptions,
                          bool runtimeSymbols) {
    std::string outputPath = resolveLibraryOutput(input, output);
    std::string libraryName = libraryNameFromOutput(outputPath);
    if (!isLibraryName(libraryName))
        throw std::runtime_error(
            "library output name '" + libraryName +
            "' is not a valid Paper identifier; it must match the <IMPORT> name");
    if (isBuiltinLibraryName(libraryName) && !runtimeSymbols)
        throw std::runtime_error(
            "library name '" + libraryName +
            "' is reserved for a built-in library");
    ensureParentDirectory(outputPath);

    // The library name doubles as the C wrapper prefix, so two libraries may
    // both wrap the same C symbol without colliding in the final link.
    FrontendResult result = frontend(input, true, libraryName, runtimeSymbols);

    std::string directory = makeTempDir();
    std::string assembly = CodeGen(result.program, input, true).generate();
    appendLibraryMetadata(assembly, libraryMetadata(*result.program, libraryName));
    std::string assemblyPath = directory + "/library.s";
    std::string error;
    if (!writeFile(assemblyPath, assembly, error)) {
        std::cerr << "paper: " << error << "\n";
        removeDir(directory);
        return 1;
    }

    const char *configured = std::getenv("PAPER_CXX");
    std::string compiler = (configured && *configured) ? configured : "g++";

    std::string objectPath = directory + "/library.o";
    std::string command = shellQuote(compiler) + " -c -o " +
                          shellQuote(objectPath) + " " + shellQuote(assemblyPath);
    int status = std::system(command.c_str());
    if (status != 0) {
        std::cerr << "paper: toolchain failed\n"
                  << "  " << command << "\n";
        if (!keep) removeDir(directory);
        return 1;
    }

    // C functions in a library are compiled here and merged into the library
    // object, so the consumer needs neither the headers nor the bridge: only the
    // <C_LIB> names recorded in the metadata.
    if (programNeedsCBridge(*result.program)) {
        std::string bridgeSourcePath = directory + "/paper_c_bridge.c";
        std::string bridgeObject = directory + "/paper_c_bridge.o";
        if (!writeFile(bridgeSourcePath,
                       buildCBridge(*result.program, libraryName, runtimeSymbols),
                       error)) {
            std::cerr << "paper: " << error << "\n";
            removeDir(directory);
            return 1;
        }
        std::string bridgeCommand =
            shellQuote(compiler) + " -x c -std=gnu11 -O2 -c -o " +
            shellQuote(bridgeObject) + " " + shellQuote(bridgeSourcePath);
        for (const std::string &dir : cOptions.includeDirs)
            bridgeCommand += " -I" + shellQuote(dir);
        for (const std::string &flag : cOptions.compileFlags)
            bridgeCommand += " " + shellQuote(flag);
        int bridgeStatus = std::system(bridgeCommand.c_str());
        if (bridgeStatus != 0) {
            std::cerr << "paper: C bridge failed\n"
                      << "  " << bridgeCommand << "\n";
            if (!keep) removeDir(directory);
            return 1;
        }

        std::string merged = directory + "/merged.o";
        std::string mergeCommand =
            "ld -r -o " + shellQuote(merged) + " " + shellQuote(objectPath) +
            " " + shellQuote(bridgeObject);
        int mergeStatus = std::system(mergeCommand.c_str());
        if (mergeStatus != 0) {
            std::cerr << "paper: merging the C bridge into the library failed\n"
                      << "  " << mergeCommand << "\n";
            if (!keep) removeDir(directory);
            return 1;
        }
        objectPath = merged;
    }

    std::error_code copyError;
    std::filesystem::copy_file(objectPath, outputPath,
                               std::filesystem::copy_options::overwrite_existing,
                               copyError);
    if (copyError) {
        std::cerr << "paper: cannot write '" << outputPath
                  << "': " << copyError.message() << "\n";
        if (!keep) removeDir(directory);
        return 1;
    }

    if (keep) std::cerr << "paper: kept library assembly in " << directory << "\n";
    else removeDir(directory);
    return 0;
}

int commandCheck(const std::string &input, bool libraryMode) {
    (void)frontend(input, libraryMode);
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        usage();
        return 1;
    }

    std::string command = argv[1];
    if (command == "--help" || command == "-h") {
        usage();
        return 0;
    }
    if (command == "--version" || command == "-v") {
        std::cout << "paper " << kVersion << "\n";
        return 0;
    }
    if (command != "build" && command != "run" && command != "asm" &&
        command != "compile" && command != "check") {
        std::cerr << "paper: unknown command '" << command << "'\n";
        usage();
        return 1;
    }

    std::vector<std::string> rest(argv + 2, argv + argc);
    std::string input;
    std::string output;
    bool keep = false;
    bool library = false;
    bool runtimeSymbols = false;
    std::string runtimeObject;
    bool afterDash = false;
    std::vector<std::string> extra;
    CLinkOptions cOptions;

    for (size_t i = 0; i < rest.size(); ++i) {
        const std::string &arg = rest[i];
        if (afterDash) {
            extra.push_back(arg);
            continue;
        }
        if (arg == "--") {
            afterDash = true;
            continue;
        }
        if (arg == "-o") {
            if (i + 1 >= rest.size()) {
                std::cerr << "paper: '-o' needs a path\n";
                return 1;
            }
            output = rest[++i];
            continue;
        }
        if (arg == "--keep") {
            keep = true;
            continue;
        }
        if (arg == "--library") {
            library = true;
            continue;
        }
        if (arg == "--runtime-symbols") {
            runtimeSymbols = true;
            continue;
        }
        if (arg == "--runtime") {
            if (i + 1 >= rest.size()) {
                std::cerr << "paper: '--runtime' needs an object file\n";
                return 1;
            }
            runtimeObject = rest[++i];
            continue;
        }
        if (arg == "--c-include") {
            if (i + 1 >= rest.size()) {
                std::cerr << "paper: '--c-include' needs a directory\n";
                return 1;
            }
            cOptions.includeDirs.push_back(rest[++i]);
            continue;
        }
        if (arg == "--c-link") {
            if (i + 1 >= rest.size()) {
                std::cerr << "paper: '--c-link' needs a flag\n";
                return 1;
            }
            cOptions.linkFlags.push_back(rest[++i]);
            continue;
        }
        if (arg == "--c-flag") {
            if (i + 1 >= rest.size()) {
                std::cerr << "paper: '--c-flag' needs a flag\n";
                return 1;
            }
            cOptions.compileFlags.push_back(rest[++i]);
            continue;
        }
        if (arg == "-h" || arg == "--help") {
            usage();
            return 0;
        }
        if (!arg.empty() && arg[0] == '-') {
            std::cerr << "paper: unknown option '" << arg << "'\n";
            return 1;
        }
        if (input.empty()) input = arg;
        else extra.push_back(arg);
    }

    if (input.empty()) {
        std::cerr << "paper: no input file\n";
        usage();
        return 1;
    }

    try {
        if (command == "compile") {
            if (!library) {
                std::cerr << "paper: 'compile' requires --library\n";
                return 1;
            }
            if (!extra.empty()) {
                std::cerr << "paper: unexpected argument '" << extra.front() << "'\n";
                return 1;
            }
            return commandCompileLibrary(input, output, keep, cOptions,
                                         runtimeSymbols);
        }
        if (library && command != "asm" && command != "check") {
            std::cerr << "paper: --library is only valid with 'paper compile', "
                         "'paper asm' or 'paper check'\n";
            return 1;
        }
        if (runtimeSymbols && command != "compile" && command != "asm") {
            std::cerr << "paper: --runtime-symbols is only valid with "
                         "'paper compile --library' or 'paper asm --library'\n";
            return 1;
        }
        if (!runtimeObject.empty() && command != "build" && command != "run") {
            std::cerr << "paper: '--runtime' is only valid with 'paper build' "
                         "or 'paper run'\n";
            return 1;
        }
        if (command == "build") {
            if (!extra.empty()) {
                std::cerr << "paper: unexpected argument '" << extra.front() << "'\n";
                return 1;
            }
            return commandBuild(input, output, keep, cOptions, runtimeObject);
        }
        if (command == "run") {
            return commandRun(input, extra, cOptions, runtimeObject);
        }
        if (command == "asm") {
            return commandAsm(input, library, runtimeSymbols);
        }
        return commandCheck(input, library);
    } catch (const CompileError &error) {
        std::cerr << input << ":" << error.line << ":" << error.col
                  << ": error: " << error.what() << "\n";
        return 1;
    } catch (const std::exception &error) {
        std::cerr << "paper: " << error.what() << "\n";
        return 1;
    }
}

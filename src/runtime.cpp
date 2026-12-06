#include "runtime.h"

namespace paper {

namespace {

const char kRuntimeSource[] = R"PAPER_RUNTIME(// Paper language runtime (MainLib, StdFileIO, Rnd_O, Vector).
// Compiled into every Paper program as an object file.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cerrno>
#include <limits>
#include <random>
#include <string>
#include <unistd.h>
#include <termios.h>
#include <sys/wait.h>

namespace {

enum Tag : long long {
    TAG_BOOL = 1,
    TAG_INT = 2,
    TAG_DOUBLE = 3,
    TAG_STRING = 4,
    TAG_WSTRING = 5,
    TAG_UTF16 = 6,
    TAG_CHAR = 7
};

const long long kMaxAllocation = 64LL * 1024 * 1024;
const int kMaxLine = 4096;

[[noreturn]] void fail(const char *message) {
    std::fprintf(stderr, "paper runtime error: %s\n", message);
    std::fflush(stderr);
    std::exit(1);
}

double bitsToDouble(long long bits) {
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

const char *asCString(long long pointer) {
    return reinterpret_cast<const char *>(static_cast<std::uintptr_t>(pointer));
}

const std::uint32_t *asWide(long long pointer) {
    return reinterpret_cast<const std::uint32_t *>(
        static_cast<std::uintptr_t>(pointer));
}

const std::uint16_t *asUtf16(long long pointer) {
    return reinterpret_cast<const std::uint16_t *>(
        static_cast<std::uintptr_t>(pointer));
}

void writeUtf8(FILE *out, std::uint32_t cp) {
    unsigned char buffer[4];
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
    if (cp <= 0x7F) {
        buffer[0] = static_cast<unsigned char>(cp);
        std::fwrite(buffer, 1, 1, out);
    } else if (cp <= 0x7FF) {
        buffer[0] = static_cast<unsigned char>(0xC0 | (cp >> 6));
        buffer[1] = static_cast<unsigned char>(0x80 | (cp & 0x3F));
        std::fwrite(buffer, 1, 2, out);
    } else if (cp <= 0xFFFF) {
        buffer[0] = static_cast<unsigned char>(0xE0 | (cp >> 12));
        buffer[1] = static_cast<unsigned char>(0x80 | ((cp >> 6) & 0x3F));
        buffer[2] = static_cast<unsigned char>(0x80 | (cp & 0x3F));
        std::fwrite(buffer, 1, 3, out);
    } else {
        buffer[0] = static_cast<unsigned char>(0xF0 | (cp >> 18));
        buffer[1] = static_cast<unsigned char>(0x80 | ((cp >> 12) & 0x3F));
        buffer[2] = static_cast<unsigned char>(0x80 | ((cp >> 6) & 0x3F));
        buffer[3] = static_cast<unsigned char>(0x80 | (cp & 0x3F));
        std::fwrite(buffer, 1, 4, out);
    }
}

void writeWide(FILE *out, const std::uint32_t *text) {
    for (std::size_t i = 0; text[i] != 0; ++i) writeUtf8(out, text[i]);
}

void writeUtf16Text(FILE *out, const std::uint16_t *text) {
    for (std::size_t i = 0; text[i] != 0; ++i) {
        std::uint32_t cp = text[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && text[i + 1] >= 0xDC00 &&
            text[i + 1] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (text[i + 1] - 0xDC00);
            ++i;
        } else if (cp >= 0xD800 && cp <= 0xDFFF) {
            cp = 0xFFFD;
        }
        writeUtf8(out, cp);
    }
}

void writeDynamic(FILE *out, long long tag, long long payload) {
    switch (tag) {
        case TAG_BOOL:
            std::fputs(payload ? "true" : "false", out);
            break;
        case TAG_INT:
            std::fprintf(out, "%lld", payload);
            break;
        case TAG_DOUBLE:
            std::fprintf(out, "%g", bitsToDouble(payload));
            break;
        case TAG_STRING: {
            const char *text = payload ? asCString(payload) : "";
            std::fputs(text, out);
            break;
        }
        case TAG_WSTRING:
            if (payload) writeWide(out, asWide(payload));
            break;
        case TAG_UTF16:
            if (payload) writeUtf16Text(out, asUtf16(payload));
            break;
        case TAG_CHAR:
            std::fputc(static_cast<unsigned char>(payload), out);
            break;
        default:
            fail("write: unknown dynamic tag");
    }
}

bool isNumericTag(long long tag) {
    return tag == TAG_BOOL || tag == TAG_INT || tag == TAG_DOUBLE ||
           tag == TAG_CHAR;
}

double numericValue(long long tag, long long payload) {
    if (tag == TAG_DOUBLE) return bitsToDouble(payload);
    return static_cast<double>(payload);
}

bool wideEqual(const std::uint32_t *a, const std::uint32_t *b) {
    if (a == b) return true;
    if (!a || !b) return false;
    while (*a && *b) {
        if (*a != *b) return false;
        ++a;
        ++b;
    }
    return *a == 0 && *b == 0;
}

bool utf16Equal(const std::uint16_t *a, const std::uint16_t *b) {
    if (a == b) return true;
    if (!a || !b) return false;
    while (*a && *b) {
        if (*a != *b) return false;
        ++a;
        ++b;
    }
    return *a == 0 && *b == 0;
}

const long long kMaxVectorElements = 1LL << 26;

struct PaperVector {
    long long length;
    long long capacity;
    long long elemSize;
    unsigned char *data;
};

PaperVector *asVector(long long handle) {
    return reinterpret_cast<PaperVector *>(static_cast<std::uintptr_t>(handle));
}

void vectorReserve(PaperVector *vector, long long needed) {
    if (!vector) fail("Vector: null handle");
    if (needed <= vector->capacity) return;
    long long capacity = vector->capacity ? vector->capacity : 8;
    while (capacity < needed) {
        if (capacity > kMaxVectorElements / 2) {
            capacity = kMaxVectorElements;
            break;
        }
        capacity *= 2;
    }
    if (capacity > kMaxAllocation / vector->elemSize)
        fail("Vector is too large");
    unsigned char *grown = static_cast<unsigned char *>(
        std::realloc(vector->data,
                     static_cast<std::size_t>(capacity) *
                         static_cast<std::size_t>(vector->elemSize)));
    if (!grown) fail("Vector: out of memory");
    vector->data = grown;
    vector->capacity = capacity;
}

// ---- bytes ---------------------------------------------------------------
// A bytes value is an 8-byte handle to a growable binary buffer. Unlike
// Vector<T>, the element count is the byte length and every byte is unsigned.

struct PaperBytes {
    long long length;
    long long capacity;
    unsigned char *data;
};

PaperBytes *asBytes(long long handle) {
    return reinterpret_cast<PaperBytes *>(static_cast<std::uintptr_t>(handle));
}

void bytesReserve(PaperBytes *bytes, long long needed) {
    if (!bytes) fail("bytes: null handle");
    if (needed <= bytes->capacity) return;
    if (needed < 0 || needed > kMaxAllocation) fail("bytes is too large");
    long long capacity = bytes->capacity ? bytes->capacity : 8;
    while (capacity < needed) {
        if (capacity > kMaxAllocation / 2) {
            capacity = kMaxAllocation;
            break;
        }
        capacity *= 2;
    }
    unsigned char *grown = static_cast<unsigned char *>(
        std::realloc(bytes->data, static_cast<std::size_t>(capacity)));
    if (!grown) fail("bytes: out of memory");
    bytes->data = grown;
    bytes->capacity = capacity;
}

PaperBytes *bytesCreate(long long length) {
    if (length < 0 || length > kMaxAllocation)
        fail("bytes: size must be between 0 and 67108864 bytes");
    PaperBytes *bytes =
        static_cast<PaperBytes *>(std::calloc(1, sizeof(PaperBytes)));
    if (!bytes) fail("bytes: out of memory");
    bytes->length = length;
    bytes->capacity = length > 0 ? length : 8;
    bytes->data = static_cast<unsigned char *>(
        std::calloc(1, static_cast<std::size_t>(bytes->capacity)));
    if (!bytes->data) fail("bytes: out of memory");
    return bytes;
}

long long bytesHandle(PaperBytes *bytes) {
    return static_cast<long long>(
        reinterpret_cast<std::uintptr_t>(bytes));
}

void bytesAppendRaw(PaperBytes *bytes, const void *source, long long count) {
    if (count <= 0) return;
    if (bytes->length > kMaxAllocation - count) fail("bytes is too large");
    bytesReserve(bytes, bytes->length + count);
    std::memcpy(bytes->data + bytes->length, source,
                static_cast<std::size_t>(count));
    bytes->length += count;
}

std::string stripUnderscores(const char *text) {
    std::string cleaned;
    for (const char *cursor = text; *cursor; ++cursor) {
        if (*cursor != '_') cleaned.push_back(*cursor);
    }
    return cleaned;
}

[[noreturn]] void parseIntFail(const char *reason) {
    std::fprintf(stderr, "paper runtime error: parse_int: %s\n", reason);
    std::fflush(stderr);
    std::exit(1);
}

[[noreturn]] void parseFloatFail(const char *reason) {
    std::fprintf(stderr, "paper runtime error: parse_float: %s\n", reason);
    std::fflush(stderr);
    std::exit(1);
}

std::mt19937_64 &randomEngine() {
    static std::mt19937_64 engine = [] {
        std::random_device device;
        std::seed_seq seed{device(), device(), device(), device(),
                           static_cast<unsigned>(std::time(nullptr))};
        return std::mt19937_64(seed);
    }();
    return engine;
}

} // namespace

struct PaperDynamicValue {
    long long tag;
    long long payload;
};

static PaperDynamicValue dynInt(long long value) {
    PaperDynamicValue result;
    result.tag = TAG_INT;
    result.payload = value;
    return result;
}

static PaperDynamicValue dynDouble(double value) {
    PaperDynamicValue result;
    result.tag = TAG_DOUBLE;
    std::memcpy(&result.payload, &value, sizeof(value));
    return result;
}

extern "C" {

PaperDynamicValue paper_print(long long tag, long long payload) {
    writeDynamic(stdout, tag, payload);
    std::fputc('\n', stdout);
    PaperDynamicValue result;
    result.tag = tag;
    result.payload = payload;
    return result;
}

PaperDynamicValue paper_eprint(long long tag, long long payload) {
    writeDynamic(stderr, tag, payload);
    std::fputc('\n', stderr);
    std::fflush(stderr);
    PaperDynamicValue result;
    result.tag = tag;
    result.payload = payload;
    return result;
}

long long paper_alloc(long long bytes) {
    if (bytes <= 0 || bytes > kMaxAllocation)
        fail("alloc: size must be between 1 and 67108864 bytes");
    void *memory = std::calloc(1, static_cast<std::size_t>(bytes));
    if (!memory) fail("alloc: out of memory");
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(memory));
}

void paper_input(char *buffer) {
    if (!buffer) fail("input: null buffer");
    std::fflush(stdout);
    if (!std::fgets(buffer, kMaxLine, stdin)) {
        buffer[0] = '\0';
        return;
    }
    std::size_t length = std::strlen(buffer);
    while (length > 0 &&
           (buffer[length - 1] == '\n' || buffer[length - 1] == '\r'))
        buffer[--length] = '\0';
}

void paper_getch(char *buffer) {
    if (!buffer) fail("getch: null buffer");
    std::fflush(stdout);
    if (isatty(STDIN_FILENO)) {
        struct termios original;
        if (tcgetattr(STDIN_FILENO, &original) == 0) {
            struct termios raw = original;
            raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
            raw.c_cc[VMIN] = 1;
            raw.c_cc[VTIME] = 0;
            if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
                int c = std::fgetc(stdin);
                tcsetattr(STDIN_FILENO, TCSANOW, &original);
                buffer[0] = (c == EOF) ? '\0' : static_cast<char>(c);
                return;
            }
        }
    }
    int c = std::fgetc(stdin);
    buffer[0] = (c == EOF) ? '\0' : static_cast<char>(c);
}

long long paper_strlen(const char *text) {
    if (!text) fail("strlen: null string");
    return static_cast<long long>(std::strlen(text));
}

char *paper_str_concat(const char *a, const char *b) {
    if (!a || !b) fail("string concatenation with a null string");
    std::size_t lengthA = std::strlen(a);
    std::size_t lengthB = std::strlen(b);
    if (lengthA + lengthB + 1 > static_cast<std::size_t>(kMaxAllocation))
        fail("string concatenation exceeds 64 MiB");
    char *result = static_cast<char *>(std::malloc(lengthA + lengthB + 1));
    if (!result) fail("string concatenation: out of memory");
    std::memcpy(result, a, lengthA);
    std::memcpy(result + lengthA, b, lengthB + 1);
    return result;
}

long long paper_str_eq(const char *a, const char *b) {
    if (a == b) return 1;
    if (!a || !b) return 0;
    return std::strcmp(a, b) == 0 ? 1 : 0;
}

long long paper_wstr_eq(const std::uint32_t *a, const std::uint32_t *b) {
    return wideEqual(a, b) ? 1 : 0;
}

long long paper_u16_eq(const std::uint16_t *a, const std::uint16_t *b) {
    return utf16Equal(a, b) ? 1 : 0;
}

long long paper_dyn_eq(long long tagA, long long payloadA, long long tagB,
                       long long payloadB) {
    if (isNumericTag(tagA) && isNumericTag(tagB))
        return numericValue(tagA, payloadA) == numericValue(tagB, payloadB) ? 1
                                                                           : 0;
    if (tagA != tagB) return 0;
    switch (tagA) {
        case TAG_STRING:
            return paper_str_eq(asCString(payloadA), asCString(payloadB));
        case TAG_WSTRING:
            return wideEqual(asWide(payloadA), asWide(payloadB)) ? 1 : 0;
        case TAG_UTF16:
            return utf16Equal(asUtf16(payloadA), asUtf16(payloadB)) ? 1 : 0;
        default:
            return payloadA == payloadB ? 1 : 0;
    }
}

void paper_divzero(void) {
    fail("division by zero");
}

void paper_dyn_fail(long long expected, long long got) {
    std::fprintf(stderr,
                 "paper runtime error: dynamic cast failed "
                 "(expected tag %lld, got %lld)\n",
                 expected, got);
    std::fflush(stderr);
    std::exit(1);
}

void paper_missing_return(void) {
    fail("function reached the end of its body without returning a value");
}

// int64 parse_int(string text, int64 base). Supports an optional sign, '_'
// separators, and 0x / 0b prefixes. base 0 auto-detects, otherwise the base
// must be 2, 8, 10 or 16; a prefix is accepted when it matches.
long long paper_parse_int(const char *text, long long base) {
    if (!text) parseIntFail("null string");
    if (base != 0 && (base < 2 || base > 36))
        parseIntFail("base must be 0 or between 2 and 36");
    std::string cleaned = stripUnderscores(text);
    std::size_t begin = 0;
    bool negative = false;
    if (begin < cleaned.size() &&
        (cleaned[begin] == '+' || cleaned[begin] == '-')) {
        negative = cleaned[begin] == '-';
        ++begin;
    }
    long long effective = base;
    bool hasPrefix = false;
    if (begin + 1 < cleaned.size() && cleaned[begin] == '0' &&
        (cleaned[begin + 1] == 'x' || cleaned[begin + 1] == 'X')) {
        if (base != 0 && base != 16)
            parseIntFail("0x prefix does not match the requested base");
        effective = 16;
        hasPrefix = true;
        begin += 2;
    } else if (begin + 1 < cleaned.size() && cleaned[begin] == '0' &&
               (cleaned[begin + 1] == 'b' || cleaned[begin + 1] == 'B')) {
        if (base != 0 && base != 2)
            parseIntFail("0b prefix does not match the requested base");
        effective = 2;
        hasPrefix = true;
        begin += 2;
    } else if (effective == 0) {
        effective = 10;
    }

    std::string digits = cleaned.substr(begin);
    if (digits.empty())
        parseIntFail(hasPrefix ? "prefix has no digits" : "empty string");
    for (char c : digits) {
        int digit = -1;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'z') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z') digit = c - 'A' + 10;
        if (digit < 0 || digit >= effective) parseIntFail("invalid digit");
    }

    std::string parser = negative ? "-" + digits : digits;
    errno = 0;
    char *end = nullptr;
    long long value = std::strtoll(parser.c_str(), &end, static_cast<int>(effective));
    if (end == parser.c_str() || *end != '\0')
        parseIntFail("malformed integer");
    if (errno == ERANGE) parseIntFail("integer overflows 64 bits");
    return value;
}

// double parse_float(string text). Returns the raw IEEE-754 bits in rax, which
// is the Paper float-return ABI; codegen moves them into xmm0.
long long paper_parse_float(const char *text) {
    if (!text) parseFloatFail("null string");
    std::string cleaned = stripUnderscores(text);
    if (cleaned.empty()) parseFloatFail("empty string");
    errno = 0;
    char *end = nullptr;
    double value = std::strtod(cleaned.c_str(), &end);
    if (end == cleaned.c_str() || *end != '\0')
        parseFloatFail("malformed floating-point number");
    if (errno == ERANGE) parseFloatFail("floating-point value out of range");
    long long bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

PaperDynamicValue paper_dyn_add(long long tagA, long long payloadA,
                                long long tagB, long long payloadB) {
    if (tagA == TAG_STRING && tagB == TAG_STRING) {
        char *joined = paper_str_concat(asCString(payloadA), asCString(payloadB));
        PaperDynamicValue result;
        result.tag = TAG_STRING;
        result.payload = static_cast<long long>(
            reinterpret_cast<std::uintptr_t>(joined));
        return result;
    }
    if (!isNumericTag(tagA) || !isNumericTag(tagB))
        fail("dynamic '+': expected two numbers or two strings");
    if (tagA == TAG_DOUBLE || tagB == TAG_DOUBLE)
        return dynDouble(numericValue(tagA, payloadA) +
                         numericValue(tagB, payloadB));
    return dynInt(payloadA + payloadB);
}

PaperDynamicValue paper_dyn_sub(long long tagA, long long payloadA,
                                long long tagB, long long payloadB) {
    if (!isNumericTag(tagA) || !isNumericTag(tagB))
        fail("dynamic '-': expected numbers");
    if (tagA == TAG_DOUBLE || tagB == TAG_DOUBLE)
        return dynDouble(numericValue(tagA, payloadA) -
                         numericValue(tagB, payloadB));
    return dynInt(payloadA - payloadB);
}

PaperDynamicValue paper_dyn_mul(long long tagA, long long payloadA,
                                long long tagB, long long payloadB) {
    if (!isNumericTag(tagA) || !isNumericTag(tagB))
        fail("dynamic '*': expected numbers");
    if (tagA == TAG_DOUBLE || tagB == TAG_DOUBLE)
        return dynDouble(numericValue(tagA, payloadA) *
                         numericValue(tagB, payloadB));
    return dynInt(payloadA * payloadB);
}

PaperDynamicValue paper_dyn_div(long long tagA, long long payloadA,
                                long long tagB, long long payloadB) {
    if (!isNumericTag(tagA) || !isNumericTag(tagB))
        fail("dynamic '/': expected numbers");
    if (tagA == TAG_DOUBLE || tagB == TAG_DOUBLE)
        return dynDouble(numericValue(tagA, payloadA) /
                         numericValue(tagB, payloadB));
    if (payloadB == 0) fail("division by zero");
    if (payloadA == std::numeric_limits<long long>::min() && payloadB == -1)
        fail("integer division overflow");
    return dynInt(payloadA / payloadB);
}

PaperDynamicValue paper_dyn_mod(long long tagA, long long payloadA,
                                long long tagB, long long payloadB) {
    if (!isNumericTag(tagA) || !isNumericTag(tagB))
        fail("dynamic '%': expected numbers");
    if (tagA == TAG_DOUBLE || tagB == TAG_DOUBLE)
        fail("dynamic '%': modulo requires integer operands");
    if (payloadB == 0) fail("division by zero");
    if (payloadA == std::numeric_limits<long long>::min() && payloadB == -1)
        return dynInt(0);
    return dynInt(payloadA % payloadB);
}

PaperDynamicValue paper_dyn_neg(long long tag, long long payload) {
    if (!isNumericTag(tag))
        fail("dynamic unary '-': expected a number");
    if (tag == TAG_DOUBLE) return dynDouble(-bitsToDouble(payload));
    if (payload == std::numeric_limits<long long>::min())
        return dynInt(payload);
    return dynInt(-payload);
}

long long paper_dyn_truthy(long long tag, long long payload) {
    switch (tag) {
        case TAG_BOOL:
        case TAG_INT:
        case TAG_CHAR:
            return payload != 0 ? 1 : 0;
        case TAG_DOUBLE:
            return bitsToDouble(payload) != 0.0 ? 1 : 0;
        case TAG_STRING:
            return (payload && asCString(payload)[0] != '\0') ? 1 : 0;
        case TAG_WSTRING:
            return (payload && asWide(payload)[0] != 0) ? 1 : 0;
        case TAG_UTF16:
            return (payload && asUtf16(payload)[0] != 0) ? 1 : 0;
        default:
            fail("truthiness: unknown dynamic tag");
    }
}

long long paper_dyn_cmp(long long tagA, long long payloadA, long long tagB,
                        long long payloadB) {
    if (isNumericTag(tagA) && isNumericTag(tagB)) {
        double a = numericValue(tagA, payloadA);
        double b = numericValue(tagB, payloadB);
        if (a < b) return -1;
        if (a > b) return 1;
        return 0;
    }
    if (tagA == TAG_STRING && tagB == TAG_STRING) {
        int result = std::strcmp(asCString(payloadA), asCString(payloadB));
        return result < 0 ? -1 : (result > 0 ? 1 : 0);
    }
    if (tagA == TAG_WSTRING && tagB == TAG_WSTRING) {
        const std::uint32_t *a = asWide(payloadA);
        const std::uint32_t *b = asWide(payloadB);
        while (*a != 0 && *b != 0) {
            if (*a < *b) return -1;
            if (*a > *b) return 1;
            ++a;
            ++b;
        }
        if (*a == *b) return 0;
        return *a != 0 ? 1 : -1;
    }
    if (tagA == TAG_UTF16 && tagB == TAG_UTF16) {
        const std::uint16_t *a = asUtf16(payloadA);
        const std::uint16_t *b = asUtf16(payloadB);
        while (*a != 0 && *b != 0) {
            if (*a < *b) return -1;
            if (*a > *b) return 1;
            ++a;
            ++b;
        }
        if (*a == *b) return 0;
        return *a != 0 ? 1 : -1;
    }
    fail("dynamic comparison: incompatible types");
}

// ---- StdFileIO -----------------------------------------------------------

const char *filePath(long long handle) {
    const char *path =
        reinterpret_cast<const char *>(static_cast<std::uintptr_t>(handle));
    if (!path || path[0] == '\0') fail("file: handle is not open");
    return path;
}

long long paper_file_open(const char *name) {
    if (!name) fail("file.open: null file name");
    FILE *probe = std::fopen(name, "ab");
    if (!probe) fail("file.open: cannot open file");
    std::fclose(probe);

    std::size_t length = std::strlen(name);
    char *path = static_cast<char *>(std::malloc(length + 1));
    if (!path) fail("file.open: out of memory");
    std::memcpy(path, name, length + 1);
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(path));
}

long long paper_file_append(long long handle, long long tag, long long payload) {
    const char *path = filePath(handle);
    FILE *out = std::fopen(path, "ab");
    if (!out) fail("file.append: cannot open file");
    writeDynamic(out, tag, payload);
    std::fclose(out);
    return handle;
}

long long paper_file_write(long long handle, long long tag, long long payload) {
    const char *path = filePath(handle);
    FILE *out = std::fopen(path, "wb");
    if (!out) fail("file.write: cannot open file");
    writeDynamic(out, tag, payload);
    std::fclose(out);
    return handle;
}

long long paper_file_read(long long handle, char *buffer) {
    if (!buffer) fail("file.read: null buffer");
    const char *path = filePath(handle);
    FILE *in = std::fopen(path, "rb");
    if (!in) fail("file.read: cannot open file");
    std::size_t count = std::fread(buffer, 1, kMaxLine - 1, in);
    buffer[count] = '\0';
    std::fclose(in);
    return static_cast<long long>(count);
}

long long paper_file_size(long long handle) {
    const char *path = filePath(handle);
    FILE *in = std::fopen(path, "rb");
    if (!in) fail("file.size: cannot open file");
    if (std::fseek(in, 0, SEEK_END) != 0) {
        std::fclose(in);
        fail("file.size: cannot seek");
    }
    long offset = std::ftell(in);
    std::fclose(in);
    if (offset < 0) fail("file.size: cannot determine size");
    return static_cast<long long>(offset);
}

// Binary-safe window read: returns exactly the bytes available, an empty
// handle past EOF, and preserves embedded NULs.
long long paper_file_read_at(long long handle, long long offset,
                             long long length) {
    if (offset < 0) fail("file.read_at: offset must be >= 0");
    if (length < 0 || length > kMaxAllocation)
        fail("file.read_at: length must be between 0 and 67108864 bytes");
    const char *path = filePath(handle);
    FILE *in = std::fopen(path, "rb");
    if (!in) fail("file.read_at: cannot open file");
    if (std::fseek(in, static_cast<long>(offset), SEEK_SET) != 0) {
        std::fclose(in);
        fail("file.read_at: cannot seek");
    }
    PaperBytes *bytes = bytesCreate(length);
    std::size_t count =
        std::fread(bytes->data, 1, static_cast<std::size_t>(length), in);
    bool failed = std::ferror(in) != 0;
    std::fclose(in);
    if (failed) fail("file.read_at: read failed");
    bytes->length = static_cast<long long>(count);
    return bytesHandle(bytes);
}

long long paper_file_write_bytes(long long handle, long long data) {
    const char *path = filePath(handle);
    PaperBytes *bytes = asBytes(data);
    if (!bytes) fail("file.write_bytes: null bytes handle");
    FILE *out = std::fopen(path, "wb");
    if (!out) fail("file.write_bytes: cannot open file");
    std::size_t written =
        bytes->length > 0
            ? std::fwrite(bytes->data, 1, static_cast<std::size_t>(bytes->length),
                          out)
            : 0;
    bool ok = std::fclose(out) == 0 && written == static_cast<std::size_t>(bytes->length);
    if (!ok) fail("file.write_bytes: write failed");
    return handle;
}

long long paper_file_append_bytes(long long handle, long long data) {
    const char *path = filePath(handle);
    PaperBytes *bytes = asBytes(data);
    if (!bytes) fail("file.append_bytes: null bytes handle");
    FILE *out = std::fopen(path, "ab");
    if (!out) fail("file.append_bytes: cannot open file");
    std::size_t written =
        bytes->length > 0
            ? std::fwrite(bytes->data, 1, static_cast<std::size_t>(bytes->length),
                          out)
            : 0;
    bool ok = std::fclose(out) == 0 && written == static_cast<std::size_t>(bytes->length);
    if (!ok) fail("file.append_bytes: write failed");
    return handle;
}

// ---- Sys -----------------------------------------------------------------

long long paper_sys_run(const char *command) {
    if (!command) fail("sys.run: null command");
    int status = std::system(command);
    if (status == -1) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return status;
}

long long paper_sys_run_capture(const char *command, long long data) {
    if (!command) fail("sys.run_capture: null command");
    PaperBytes *bytes = asBytes(data);
    if (!bytes) fail("sys.run_capture: null bytes handle");
    bytes->length = 0;
    std::string line = "( " + std::string(command) + " ) 2>&1";
    FILE *pipe = popen(line.c_str(), "r");
    if (!pipe) fail("sys.run_capture: cannot start command");
    char buffer[4096];
    std::size_t count;
    while ((count = std::fread(buffer, 1, sizeof(buffer), pipe)) > 0)
        bytesAppendRaw(bytes, buffer, static_cast<long long>(count));
    int status = pclose(pipe);
    if (status == -1) fail("sys.run_capture: cannot collect exit status");
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return status;
}

char *paper_sys_env(const char *name) {
    if (!name) fail("sys.env: null name");
    const char *value = std::getenv(name);
    static char empty[] = "";
    return const_cast<char *>(value ? value : empty);
}

// ---- Bytes ---------------------------------------------------------------

long long paper_bytes_alloc(long long length) {
    return bytesHandle(bytesCreate(length));
}

long long paper_bytes_from_string(const char *text) {
    if (!text) fail("bytes_from_string: null string");
    long long length = static_cast<long long>(std::strlen(text));
    PaperBytes *bytes = bytesCreate(length);
    std::memcpy(bytes->data, text, static_cast<std::size_t>(length));
    return bytesHandle(bytes);
}

long long paper_bytes_at(long long handle, long long index) {
    PaperBytes *bytes = asBytes(handle);
    if (!bytes) fail("bytes: null handle");
    if (index < 0 || index >= bytes->length) fail("bytes: index out of range");
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(
        bytes->data + index));
}

long long paper_bytes_extend(long long handle, long long index) {
    PaperBytes *bytes = asBytes(handle);
    if (!bytes) fail("bytes: null handle");
    if (index < 0 || index >= kMaxAllocation) fail("bytes: index out of range");
    bytesReserve(bytes, index + 1);
    if (index >= bytes->length) {
        std::memset(bytes->data + bytes->length, 0,
                    static_cast<std::size_t>(index + 1 - bytes->length));
        bytes->length = index + 1;
    }
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(
        bytes->data + index));
}

long long paper_bytes_length(long long handle) {
    PaperBytes *bytes = asBytes(handle);
    return bytes ? bytes->length : 0;
}

long long paper_bytes_append_char(long long handle, long long value) {
    PaperBytes *bytes = asBytes(handle);
    if (!bytes) fail("bytes: null handle");
    unsigned char byte = static_cast<unsigned char>(value);
    bytesAppendRaw(bytes, &byte, 1);
    return handle;
}

long long paper_bytes_append_string(long long handle, const char *text) {
    PaperBytes *bytes = asBytes(handle);
    if (!bytes) fail("bytes: null handle");
    if (!text) fail("bytes.append_string: null string");
    bytesAppendRaw(bytes, text, static_cast<long long>(std::strlen(text)));
    return handle;
}

long long paper_bytes_append_bytes(long long handle, long long otherHandle) {
    PaperBytes *bytes = asBytes(handle);
    PaperBytes *other = asBytes(otherHandle);
    if (!bytes || !other) fail("bytes: null handle");
    long long count = other->length;
    if (count <= 0) return handle;
    // Self-append: remember the offset before realloc can move the storage.
    long long offset = other == bytes
                           ? static_cast<long long>(other->data - bytes->data)
                           : 0;
    if (bytes->length > kMaxAllocation - count) fail("bytes is too large");
    bytesReserve(bytes, bytes->length + count);
    const unsigned char *source =
        other == bytes ? bytes->data + offset : other->data;
    std::memcpy(bytes->data + bytes->length, source,
                static_cast<std::size_t>(count));
    bytes->length += count;
    return handle;
}

long long paper_bytes_append_int(long long handle, long long value,
                                 long long base) {
    PaperBytes *bytes = asBytes(handle);
    if (!bytes) fail("bytes: null handle");
    char text[32];
    if (base == 10) {
        std::snprintf(text, sizeof(text), "%lld", value);
    } else if (base == 16) {
        std::snprintf(text, sizeof(text), "%llx",
                      static_cast<unsigned long long>(value));
    } else {
        fail("bytes.append_int: base must be 10 or 16");
    }
    bytesAppendRaw(bytes, text, static_cast<long long>(std::strlen(text)));
    return handle;
}

char *paper_bytes_to_string(long long handle) {
    PaperBytes *bytes = asBytes(handle);
    if (!bytes) fail("bytes: null handle");
    char *text = static_cast<char *>(
        std::malloc(static_cast<std::size_t>(bytes->length) + 1));
    if (!text) fail("bytes.to_string: out of memory");
    if (bytes->length > 0)
        std::memcpy(text, bytes->data, static_cast<std::size_t>(bytes->length));
    text[bytes->length] = '\0';
    return text;
}

long long paper_bytes_equals(long long handle, const char *text) {
    PaperBytes *bytes = asBytes(handle);
    if (!bytes) fail("bytes: null handle");
    if (!text) fail("bytes.equals: null string");
    std::size_t length = std::strlen(text);
    if (static_cast<long long>(length) != bytes->length) return 0;
    return std::memcmp(bytes->data, text, length) == 0 ? 1 : 0;
}

// ---- Vector --------------------------------------------------------------

long long paper_vec_create(long long elemSize) {
    if (elemSize < 1 || elemSize > 16)
        fail("Vector: element size must be between 1 and 16 bytes");
    PaperVector *vector =
        static_cast<PaperVector *>(std::calloc(1, sizeof(PaperVector)));
    if (!vector) fail("Vector: out of memory");
    vector->elemSize = elemSize;
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(vector));
}

long long paper_vec_push(long long handle) {
    PaperVector *vector = asVector(handle);
    if (!vector) fail("Vector: null handle");
    if (vector->length >= kMaxVectorElements) fail("Vector is too large");
    vectorReserve(vector, vector->length + 1);
    vector->length++;
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(
        vector->data + (vector->length - 1) * vector->elemSize));
}

long long paper_vec_at(long long handle, long long index) {
    PaperVector *vector = asVector(handle);
    if (!vector) fail("Vector: null handle");
    if (index < 0 || index >= vector->length)
        fail("Vector: index out of range");
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(
        vector->data + index * vector->elemSize));
}

long long paper_vec_length(long long handle) {
    PaperVector *vector = asVector(handle);
    return vector ? vector->length : 0;
}

// Build the Vector<string> passed to main(int argc, Vector<string> argv).
// argv strings are process-lifetime storage, so the vector can point at them.
long long paper_args_create(long long argc, char **argv) {
    if (argc < 0) argc = 0;
    if (argc > kMaxVectorElements) fail("argv: too many arguments");
    PaperVector *vector = asVector(paper_vec_create(8));
    vectorReserve(vector, argc);
    vector->length = argc;
    char **slots = reinterpret_cast<char **>(vector->data);
    static char empty[] = "";
    for (long long i = 0; i < argc; ++i)
        slots[i] = (argv && argv[i]) ? argv[i] : empty;
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(vector));
}

long long paper_vec_extend(long long handle, long long index) {
    PaperVector *vector = asVector(handle);
    if (!vector) fail("Vector: null handle");
    if (index < 0 || index >= kMaxVectorElements)
        fail("Vector: index out of range");
    vectorReserve(vector, index + 1);
    if (index >= vector->length) {
        std::memset(vector->data + vector->length * vector->elemSize, 0,
                    static_cast<std::size_t>(index + 1 - vector->length) *
                        static_cast<std::size_t>(vector->elemSize));
        vector->length = index + 1;
    }
    return static_cast<long long>(reinterpret_cast<std::uintptr_t>(
        vector->data + index * vector->elemSize));
}

// ---- Rnd_O ---------------------------------------------------------------

PaperDynamicValue paper_rnd(long long tagMin, long long payloadMin,
                            long long tagMax, long long payloadMax,
                            char *buffer) {
    if (!isNumericTag(tagMin) || !isNumericTag(tagMax))
        fail("rnd: bounds must be numbers");
    if (tagMin == TAG_DOUBLE || tagMax == TAG_DOUBLE) {
        double low = numericValue(tagMin, payloadMin);
        double high = numericValue(tagMax, payloadMax);
        if (!(low <= high)) fail("rnd: min must be <= max");
        std::uniform_real_distribution<double> distribution(low, high);
        double value = distribution(randomEngine());
        if (buffer) std::snprintf(buffer, 64, "%g", value);
        return dynDouble(value);
    }
    if (payloadMin > payloadMax) fail("rnd: min must be <= max");
    std::uniform_int_distribution<long long> distribution(payloadMin,
                                                          payloadMax);
    long long value = distribution(randomEngine());
    if (buffer) std::snprintf(buffer, 64, "%lld", value);
    return dynInt(value);
}

} // extern "C"
)PAPER_RUNTIME";

} // namespace

const char *runtimeSource() { return kRuntimeSource; }

} // namespace paper

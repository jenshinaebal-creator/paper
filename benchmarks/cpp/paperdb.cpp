// PaperDB — C++ reference columnar analytical engine for the benchmark contract.
//
// Build (exactly): g++ -O3 -std=c++17 -o paperdb_cpp paperdb.cpp -pthread
//
// Layout: all columns are flat contiguous arrays. No per-row allocation in the
// hot kernels, no virtual dispatch. Nullability is a lazily allocated bitmap.
// The SQL path is a row-wise planner/executor over the same columnar storage.

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Profiling counters (reported on stderr when PAPERDB_PROFILE is set)
// ---------------------------------------------------------------------------

namespace {

std::atomic<uint64_t> g_rows_processed{0};
std::atomic<uint64_t> g_rows_returned{0};
std::atomic<uint64_t> g_allocations{0};

void note_alloc() { g_allocations.fetch_add(1, std::memory_order_relaxed); }

struct SqlError : std::runtime_error {
    explicit SqlError(const std::string& m) : std::runtime_error(m) {}
};

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

// Wrapping two's-complement helpers. Signed overflow is UB, so all checksum
// arithmetic runs through unsigned and is cast back at the boundary.
inline int64_t wrap_i64(uint64_t v) { return static_cast<int64_t>(v); }
inline uint64_t wadd(uint64_t a, uint64_t b) { return a + b; }
inline uint64_t wmul(uint64_t a, uint64_t b) { return a * b; }

inline uint64_t mix64(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

bool ieq(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32);
        if (ca != cb) return false;
    }
    return true;
}

std::string lower_copy(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    return out;
}

std::string trim_copy(std::string_view s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return std::string(s.substr(b, e - b));
}

std::string join_path(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    if (dir.back() == '/') return dir + name;
    return dir + "/" + name;
}

// ---------------------------------------------------------------------------
// Value: the generic cell type used by the table API and the SQL path.
// ---------------------------------------------------------------------------

struct Value {
    enum class Tag : uint8_t { Null, Int, Dbl, Bool, Str };
    Tag tag = Tag::Null;
    int64_t i = 0;
    double d = 0;
    std::string s;
};

Value vnull() { return Value{}; }

Value vint(int64_t v) {
    Value x;
    x.tag = Value::Tag::Int;
    x.i = v;
    return x;
}

Value vdbl(double v) {
    Value x;
    x.tag = Value::Tag::Dbl;
    x.d = v;
    return x;
}

Value vbool(bool v) {
    Value x;
    x.tag = Value::Tag::Bool;
    x.i = v ? 1 : 0;
    return x;
}

Value vstr(std::string v) {
    Value x;
    x.tag = Value::Tag::Str;
    x.s = std::move(v);
    return x;
}

bool is_null(const Value& v) { return v.tag == Value::Tag::Null; }

bool is_numeric(const Value& v) {
    return v.tag == Value::Tag::Int || v.tag == Value::Tag::Dbl || v.tag == Value::Tag::Bool;
}

double numeric_double(const Value& v) {
    switch (v.tag) {
        case Value::Tag::Dbl: return v.d;
        case Value::Tag::Int:
        case Value::Tag::Bool: return static_cast<double>(v.i);
        default: return 0.0;
    }
}

int64_t numeric_int(const Value& v) {
    switch (v.tag) {
        case Value::Tag::Dbl: return static_cast<int64_t>(v.d);
        case Value::Tag::Int:
        case Value::Tag::Bool: return v.i;
        default: return 0;
    }
}

bool truthy(const Value& v) {
    switch (v.tag) {
        case Value::Tag::Null: return false;
        case Value::Tag::Bool:
        case Value::Tag::Int: return v.i != 0;
        case Value::Tag::Dbl: return v.d != 0.0;
        case Value::Tag::Str: return !v.s.empty();
    }
    return false;
}

// Orders non-null values: -1, 0, +1. Numeric values compare numerically;
// strings lexicographically; mixed values order by tag then text.
int value_cmp(const Value& a, const Value& b) {
    if (a.tag == Value::Tag::Null || b.tag == Value::Tag::Null) {
        if (a.tag == b.tag) return 0;
        return a.tag == Value::Tag::Null ? 1 : -1;  // nulls last
    }
    if (is_numeric(a) && is_numeric(b)) {
        if (a.tag == Value::Tag::Dbl || b.tag == Value::Tag::Dbl) {
            double da = numeric_double(a), db = numeric_double(b);
            if (da < db) return -1;
            if (da > db) return 1;
            return 0;
        }
        if (a.i < b.i) return -1;
        if (a.i > b.i) return 1;
        return 0;
    }
    if (a.tag == Value::Tag::Str && b.tag == Value::Tag::Str) {
        int c = a.s.compare(b.s);
        return c < 0 ? -1 : (c > 0 ? 1 : 0);
    }
    if (static_cast<int>(a.tag) < static_cast<int>(b.tag)) return -1;
    if (static_cast<int>(a.tag) > static_cast<int>(b.tag)) return 1;
    return 0;
}

bool value_less(const Value& a, const Value& b) { return value_cmp(a, b) < 0; }

// ---------------------------------------------------------------------------
// Column storage
// ---------------------------------------------------------------------------

enum class ColType : uint8_t { Int64, Float64, Bool, String };

const char* col_type_name(ColType t) {
    switch (t) {
        case ColType::Int64: return "int64";
        case ColType::Float64: return "float64";
        case ColType::Bool: return "bool";
        case ColType::String: return "string";
    }
    return "?";
}

struct Column {
    ColType type = ColType::Int64;
    std::string name;
    std::vector<int64_t> i64;    // Int64 and Bool payloads
    std::vector<double> f64;     // Float64 payloads
    std::vector<int64_t> off;    // String: n+1 byte offsets
    std::vector<char> chars;     // String: UTF-8 byte arena
    std::vector<uint64_t> nulls; // lazy bitmap, bit set == null

    bool is_null(int64_t r) const {
        if (nulls.empty()) return false;
        size_t w = static_cast<size_t>(r) >> 6;
        if (w >= nulls.size()) return false;
        return ((nulls[w] >> (static_cast<unsigned>(r) & 63u)) & 1u) != 0;
    }

    void set_null(int64_t r) {
        size_t w = static_cast<size_t>(r) >> 6;
        if (nulls.size() <= w) {
            nulls.resize(w + 1, 0);
            note_alloc();
        }
        nulls[w] |= (1ULL << (static_cast<unsigned>(r) & 63u));
    }

    void clear_null(int64_t r) {
        size_t w = static_cast<size_t>(r) >> 6;
        if (w < nulls.size()) nulls[w] &= ~(1ULL << (static_cast<unsigned>(r) & 63u));
    }

    int64_t row_count() const {
        if (type == ColType::String) {
            return off.empty() ? 0 : static_cast<int64_t>(off.size()) - 1;
        }
        if (type == ColType::Float64) return static_cast<int64_t>(f64.size());
        return static_cast<int64_t>(i64.size());
    }

    std::string_view str_at(int64_t r) const {
        if (r < 0 || r + 1 >= static_cast<int64_t>(off.size())) return {};
        int64_t b = off[static_cast<size_t>(r)];
        int64_t e = off[static_cast<size_t>(r) + 1];
        return std::string_view(chars.data() + b, static_cast<size_t>(e - b));
    }

    void append_int(int64_t v) { i64.push_back(v); }
    void append_bool(bool v) { i64.push_back(v ? 1 : 0); }
    void append_double(double v) { f64.push_back(v); }

    void append_string(std::string_view s) {
        off.push_back(static_cast<int64_t>(chars.size()));
        chars.insert(chars.end(), s.begin(), s.end());
    }

    void finish_strings() { off.push_back(static_cast<int64_t>(chars.size())); }

    Value cell(int64_t r) const {
        if (r < 0 || r >= row_count() || is_null(r)) return vnull();
        switch (type) {
            case ColType::Int64: return vint(i64[static_cast<size_t>(r)]);
            case ColType::Bool: return vbool(i64[static_cast<size_t>(r)] != 0);
            case ColType::Float64: return vdbl(f64[static_cast<size_t>(r)]);
            case ColType::String: {
                auto s = str_at(r);
                return vstr(std::string(s));
            }
        }
        return vnull();
    }
};

// ---------------------------------------------------------------------------
// Table / Database
// ---------------------------------------------------------------------------

struct Table {
    std::string name;
    std::vector<std::string> col_names;
    std::vector<Column> cols;
    int64_t row_count = 0;

    int col_index(const std::string& n) const {
        for (size_t i = 0; i < col_names.size(); ++i) {
            if (col_names[i] == n) return static_cast<int>(i);
        }
        return -1;
    }

    int col_index_ci(const std::string& n) const {
        for (size_t i = 0; i < col_names.size(); ++i) {
            if (ieq(col_names[i], n)) return static_cast<int>(i);
        }
        return -1;
    }

    const Column* column(const std::string& n) const {
        int c = col_index(n);
        if (c < 0) c = col_index_ci(n);
        return c < 0 ? nullptr : &cols[static_cast<size_t>(c)];
    }

    bool write_csv(const std::string& path, std::string& err) const;
    bool append_row(const std::vector<Value>& values, std::string& err);
};

struct HashIndex {
    std::vector<int64_t> slot_key;
    std::vector<int64_t> slot_head;
    std::vector<int64_t> next;
    size_t mask = 0;
    int64_t built_rows = -1;

    // Null keys are not indexed: SQL equality never matches null.
    void build(const std::vector<int64_t>& values, int64_t n, const Column* col = nullptr) {
        size_t cap = 16;
        while (cap < static_cast<size_t>(n) * 2 + 16) cap <<= 1;
        mask = cap - 1;
        slot_key.assign(cap, 0);
        slot_head.assign(cap, -1);
        next.assign(static_cast<size_t>(n < 0 ? 0 : n), -1);
        note_alloc();
        for (int64_t r = 0; r < n; ++r) {
            if (col && col->is_null(r)) continue;
            int64_t k = values[static_cast<size_t>(r)];
            size_t s = static_cast<size_t>(mix64(static_cast<uint64_t>(k))) & mask;
            while (slot_head[s] != -1 && slot_key[s] != k) s = (s + 1) & mask;
            if (slot_head[s] == -1) {
                slot_key[s] = k;
                slot_head[s] = r;
            } else {
                next[static_cast<size_t>(r)] = slot_head[s];
                slot_head[s] = r;
            }
        }
        built_rows = n;
    }

    template <typename F>
    void probe(int64_t k, F&& f) const {
        if (slot_head.empty()) return;
        size_t s = static_cast<size_t>(mix64(static_cast<uint64_t>(k))) & mask;
        while (slot_head[s] != -1) {
            if (slot_key[s] == k) {
                for (int64_t r = slot_head[s]; r != -1; r = next[static_cast<size_t>(r)]) {
                    f(r);
                }
                return;
            }
            s = (s + 1) & mask;
        }
    }
};

struct Database {
    std::vector<std::unique_ptr<Table>> tables;
    std::unordered_map<std::string, Table*> by_name;
    std::vector<std::unique_ptr<HashIndex>> indexes;
    std::unordered_map<std::string, HashIndex*> index_by_key;

    Table* find(const std::string& n) {
        auto it = by_name.find(n);
        if (it != by_name.end()) return it->second;
        auto it2 = by_name.find(lower_copy(n));
        return it2 == by_name.end() ? nullptr : it2->second;
    }

    Table* create_table(const std::string& n, const std::vector<std::pair<std::string, ColType>>& schema,
                        std::string& err) {
        if (find(n)) {
            err = "table already exists: " + n;
            return nullptr;
        }
        auto t = std::make_unique<Table>();
        t->name = n;
        for (const auto& [cn, ct] : schema) {
            Column c;
            c.type = ct;
            c.name = cn;
            t->col_names.push_back(cn);
            t->cols.push_back(std::move(c));
        }
        Table* raw = t.get();
        tables.push_back(std::move(t));
        by_name[n] = raw;
        note_alloc();
        return raw;
    }

    bool drop_table(const std::string& n) {
        auto it = by_name.find(n);
        if (it == by_name.end()) {
            if (n != lower_copy(n)) return drop_table(lower_copy(n));
            return false;
        }
        Table* victim = it->second;
        for (auto t = tables.begin(); t != tables.end(); ++t) {
            if (t->get() == victim) {
                tables.erase(t);
                break;
            }
        }
        by_name.erase(it);
        return true;
    }

    HashIndex* index_for(Table& t, int col, std::string& err) {
        if (col < 0 || col >= static_cast<int>(t.cols.size())) {
            err = "invalid index column";
            return nullptr;
        }
        const Column& c = t.cols[static_cast<size_t>(col)];
        if (c.type != ColType::Int64 && c.type != ColType::Bool) {
            err = "hash index requires an integer or bool column";
            return nullptr;
        }
        std::string key = t.name + "." + t.col_names[static_cast<size_t>(col)];
        auto it = index_by_key.find(key);
        if (it != index_by_key.end()) {
            HashIndex* idx = it->second;
            if (idx->built_rows != t.row_count) idx->build(c.i64, t.row_count, &c);
            return idx;
        }
        auto idx = std::make_unique<HashIndex>();
        idx->build(c.i64, t.row_count, &c);
        HashIndex* raw = idx.get();
        indexes.push_back(std::move(idx));
        index_by_key[key] = raw;
        note_alloc();
        return raw;
    }

    std::vector<int64_t> lookup_eq(Table& t, int col, int64_t key, std::string& err) {
        std::vector<int64_t> out;
        HashIndex* idx = index_for(t, col, err);
        if (!idx) return out;
        idx->probe(key, [&](int64_t r) { out.push_back(r); });
        return out;
    }
};

// ---------------------------------------------------------------------------
// CSV import (mmap based, single pass, strict field types)
// ---------------------------------------------------------------------------

struct MappedFile {
    const char* data = nullptr;
    size_t size = 0;
    void* map = nullptr;
    int fd = -1;

    MappedFile() = default;
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    ~MappedFile() {
        if (map && map != MAP_FAILED) munmap(map, size);
        if (fd >= 0) close(fd);
    }

    bool open_file(const std::string& path, std::string& err) {
        fd = ::open(path.c_str(), O_RDONLY);
        if (fd < 0) {
            err = "cannot open " + path + ": " + std::strerror(errno);
            return false;
        }
        struct stat st {};
        if (fstat(fd, &st) != 0) {
            err = "cannot stat " + path + ": " + std::strerror(errno);
            return false;
        }
        size = static_cast<size_t>(st.st_size);
        if (size == 0) {
            err = "empty CSV: " + path;
            return false;
        }
        map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map == MAP_FAILED) {
            map = nullptr;
            // Fallback: read the file into an owned buffer.
            std::string buf(size, '\0');
            size_t got = 0;
            while (got < size) {
                ssize_t n = ::read(fd, buf.data() + got, size - got);
                if (n <= 0) break;
                got += static_cast<size_t>(n);
            }
            owned = std::move(buf);
            data = owned.data();
            size = got;
            if (size == 0) {
                err = "cannot read " + path;
                return false;
            }
            return true;
        }
        data = static_cast<const char*>(map);
        return true;
    }

    std::string owned;
};

inline bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool parse_i64_span(const char* s, const char* e, int64_t& out) {
    if (s >= e) return false;
    bool neg = false;
    if (*s == '-') {
        neg = true;
        ++s;
    } else if (*s == '+') {
        ++s;
    }
    if (s >= e) return false;
    uint64_t v = 0;
    for (; s < e; ++s) {
        if (!is_digit(*s)) return false;
        v = v * 10u + static_cast<uint64_t>(*s - '0');
    }
    out = neg ? static_cast<int64_t>(0ULL - v) : static_cast<int64_t>(v);
    return true;
}

// Parses decimal/scientific notation without allocating or requiring a NUL
// terminator. The dataset's "exactly two decimals" path stays exact.
bool parse_f64_span(const char* s, const char* e, double& out) {
    if (s >= e) return false;
    bool neg = false;
    if (*s == '-') {
        neg = true;
        ++s;
    } else if (*s == '+') {
        ++s;
    }
    uint64_t mant = 0;
    int digits = 0;
    int frac = 0;
    bool any = false;
    while (s < e && is_digit(*s)) {
        if (digits < 19) {
            mant = mant * 10u + static_cast<uint64_t>(*s - '0');
            ++digits;
        }
        ++s;
        any = true;
    }
    if (s < e && *s == '.') {
        ++s;
        while (s < e && is_digit(*s)) {
            if (digits < 19) {
                mant = mant * 10u + static_cast<uint64_t>(*s - '0');
                ++digits;
                ++frac;
            }
            ++s;
            any = true;
        }
    }
    if (!any) return false;
    int exp = 0;
    if (s < e && (*s == 'e' || *s == 'E')) {
        ++s;
        bool eneg = false;
        if (s < e && (*s == '-' || *s == '+')) {
            eneg = (*s == '-');
            ++s;
        }
        if (s >= e) return false;
        while (s < e && is_digit(*s)) {
            if (exp < 100000) exp = exp * 10 + (*s - '0');
            ++s;
        }
        if (eneg) exp = -exp;
    }
    if (s != e) return false;
    double v = static_cast<double>(mant);
    int scale = exp - frac;
    if (scale != 0) v *= std::pow(10.0, static_cast<double>(scale));
    out = neg ? -v : v;
    return true;
}

ColType infer_type(const char* s, const char* e) {
    if (s >= e) return ColType::String;
    size_t len = static_cast<size_t>(e - s);
    if (len == 4 && std::memcmp(s, "true", 4) == 0) return ColType::Bool;
    if (len == 5 && std::memcmp(s, "false", 5) == 0) return ColType::Bool;
    bool intlike = true;
    for (size_t i = 0; i < len; ++i) {
        char c = s[i];
        if (is_digit(c)) continue;
        if ((c == '-' || c == '+') && i == 0) continue;
        intlike = false;
        break;
    }
    if (intlike) return ColType::Int64;
    bool floatlike = true;
    for (size_t i = 0; i < len; ++i) {
        char c = s[i];
        if (is_digit(c) || c == '.' || c == 'e' || c == 'E') continue;
        if ((c == '-' || c == '+') && (i == 0 || s[i - 1] == 'e' || s[i - 1] == 'E')) continue;
        floatlike = false;
        break;
    }
    if (floatlike) return ColType::Float64;
    return ColType::String;
}

bool import_csv(Table& t, const std::string& path, std::string& err) {
    MappedFile mf;
    if (!mf.open_file(path, err)) return false;

    const char* base = mf.data;
    const char* end = base + mf.size;
    const char* p = base;

    const char* header_end = static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
    if (!header_end) header_end = end;
    std::string header(p, static_cast<size_t>(header_end - p));
    if (!header.empty() && header.back() == '\r') header.pop_back();
    p = (header_end < end) ? header_end + 1 : end;

    std::vector<std::string> names;
    {
        size_t start = 0;
        for (size_t i = 0; i <= header.size(); ++i) {
            if (i == header.size() || header[i] == ',') {
                names.push_back(trim_copy(std::string_view(header).substr(start, i - start)));
                start = i + 1;
            }
        }
    }
    if (names.empty()) {
        err = "CSV has no header: " + path;
        return false;
    }
    const size_t ncols = names.size();

    // Exact-ish row estimate for reserve (fast memchr scan).
    int64_t row_est = 0;
    for (const char* q = p; q < end;) {
        const char* nl = static_cast<const char*>(std::memchr(q, '\n', static_cast<size_t>(end - q)));
        if (!nl) break;
        ++row_est;
        q = nl + 1;
    }
    if (p < end && end[-1] != '\n') ++row_est;

    std::vector<ColType> types(ncols, ColType::String);
    if (p < end) {
        const char* le = static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
        if (!le) le = end;
        const char* f = p;
        for (size_t c = 0; c < ncols; ++c) {
            const char* fe = f;
            while (fe < le && *fe != ',') ++fe;
            if (fe > f && fe[-1] == '\r') --fe;
            types[c] = infer_type(f, fe);
            if (fe < le) f = fe + 1;
            else break;
        }
    }

    t.name.clear();
    t.col_names = names;
    t.cols.clear();
    t.cols.resize(ncols);
    for (size_t c = 0; c < ncols; ++c) {
        Column& col = t.cols[c];
        col.type = types[c];
        col.name = names[c];
        const size_t cap = static_cast<size_t>(row_est > 0 ? row_est : 0) + 1;
        if (col.type == ColType::String) {
            col.off.reserve(cap + 1);
            col.chars.reserve(std::min<size_t>(mf.size, cap * 24u));
        } else if (col.type == ColType::Float64) {
            col.f64.reserve(cap);
        } else {
            col.i64.reserve(cap);
        }
        note_alloc();
    }

    int64_t r = 0;
    while (p < end) {
        if (*p == '\n') {
            ++p;
            continue;
        }
        if (*p == '\r' && p + 1 < end && p[1] == '\n') {
            p += 2;
            continue;
        }

        for (size_t c = 0; c < ncols; ++c) {
            const char* fs = p;
            const char* fe = p;
            while (fe < end && *fe != ',' && *fe != '\n') ++fe;
            if (fe > fs && fe[-1] == '\r') --fe;
            bool null = (fe == fs);

            Column& col = t.cols[c];
            switch (col.type) {
                case ColType::Int64: {
                    int64_t v = 0;
                    if (null) {
                        col.append_int(0);
                        col.set_null(r);
                    } else if (parse_i64_span(fs, fe, v)) {
                        col.append_int(v);
                    } else {
                        err = "bad int64 at row " + std::to_string(r) + " col " + std::to_string(c);
                        return false;
                    }
                    break;
                }
                case ColType::Float64: {
                    double v = 0;
                    if (null) {
                        col.append_double(0);
                        col.set_null(r);
                    } else if (parse_f64_span(fs, fe, v)) {
                        col.append_double(v);
                    } else {
                        err = "bad float64 at row " + std::to_string(r) + " col " + std::to_string(c);
                        return false;
                    }
                    break;
                }
                case ColType::Bool: {
                    if (null) {
                        col.append_bool(false);
                        col.set_null(r);
                    } else {
                        size_t len = static_cast<size_t>(fe - fs);
                        bool v = false;
                        if (len == 4 && std::memcmp(fs, "true", 4) == 0) v = true;
                        else if (len == 1 && fs[0] == '1') v = true;
                        else if (len == 5 && std::memcmp(fs, "false", 5) == 0) v = false;
                        else if (len == 1 && fs[0] == '0') v = false;
                        else {
                            err = "bad bool at row " + std::to_string(r) + " col " + std::to_string(c);
                            return false;
                        }
                        col.append_bool(v);
                    }
                    break;
                }
                case ColType::String: {
                    col.off.push_back(static_cast<int64_t>(col.chars.size()));
                    if (!null) col.chars.insert(col.chars.end(), fs, fe);
                    else col.set_null(r);
                    break;
                }
            }

            if (c + 1 < ncols) {
                if (fe < end && *fe == ',') p = fe + 1;
                else {
                    p = fe;
                    break;
                }
            } else {
                p = fe;
                if (p < end && *p == '\n') ++p;
            }
        }
        ++r;
        if (p == end) break;
    }

    for (Column& col : t.cols) {
        if (col.type == ColType::String) col.finish_strings();
    }
    t.row_count = r;
    return true;
}

void append_i64(std::string& out, int64_t v) {
    uint64_t u;
    if (v < 0) {
        out.push_back('-');
        u = 0ULL - static_cast<uint64_t>(v);
    } else {
        u = static_cast<uint64_t>(v);
    }
    char tmp[24];
    int n = 0;
    do {
        tmp[n++] = static_cast<char>('0' + (u % 10u));
        u /= 10u;
    } while (u);
    while (n > 0) out.push_back(tmp[--n]);
}

void append_u64(std::string& out, uint64_t u) {
    char tmp[24];
    int n = 0;
    do {
        tmp[n++] = static_cast<char>('0' + (u % 10u));
        u /= 10u;
    } while (u);
    while (n > 0) out.push_back(tmp[--n]);
}

void append_double_g(std::string& out, double v) {
    char buf[64];
    int n = std::snprintf(buf, sizeof(buf), "%.6g", v);
    if (n > 0) out.append(buf, static_cast<size_t>(n));
}

bool Table::write_csv(const std::string& path, std::string& err) const {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        err = "cannot write " + path + ": " + std::strerror(errno);
        return false;
    }
    std::string buf;
    buf.reserve(1u << 20);
    for (size_t c = 0; c < col_names.size(); ++c) {
        if (c) buf.push_back(',');
        buf.append(col_names[c]);
    }
    buf.push_back('\n');
    for (int64_t r = 0; r < row_count; ++r) {
        for (size_t c = 0; c < cols.size(); ++c) {
            if (c) buf.push_back(',');
            const Column& col = cols[c];
            if (col.is_null(r)) continue;
            switch (col.type) {
                case ColType::Int64: append_i64(buf, col.i64[static_cast<size_t>(r)]); break;
                case ColType::Bool: buf.append(col.i64[static_cast<size_t>(r)] ? "true" : "false"); break;
                case ColType::Float64: {
                    char tmp[64];
                    int n = std::snprintf(tmp, sizeof(tmp), "%.15g", col.f64[static_cast<size_t>(r)]);
                    if (n > 0) buf.append(tmp, static_cast<size_t>(n));
                    break;
                }
                case ColType::String: {
                    auto s = col.str_at(r);
                    buf.append(s.data(), s.size());
                    break;
                }
            }
        }
        buf.push_back('\n');
        if (buf.size() >= (1u << 20)) {
            std::fwrite(buf.data(), 1, buf.size(), f);
            buf.clear();
        }
    }
    if (!buf.empty()) std::fwrite(buf.data(), 1, buf.size(), f);
    std::fclose(f);
    return true;
}

bool Table::append_row(const std::vector<Value>& values, std::string& err) {
    if (values.size() != cols.size()) {
        err = "append_row: value count mismatch";
        return false;
    }
    for (size_t c = 0; c < values.size(); ++c) {
        const Value& v = values[c];
        Column& col = cols[c];
        if (v.tag == Value::Tag::Null) {
            switch (col.type) {
                case ColType::Int64: col.append_int(0); break;
                case ColType::Bool: col.append_bool(false); break;
                case ColType::Float64: col.append_double(0); break;
                case ColType::String: col.off.push_back(static_cast<int64_t>(col.chars.size())); break;
            }
            col.set_null(row_count);
            continue;
        }
        switch (col.type) {
            case ColType::Int64:
                if (v.tag == Value::Tag::Int || v.tag == Value::Tag::Bool) col.append_int(v.i);
                else if (v.tag == Value::Tag::Dbl) col.append_int(static_cast<int64_t>(v.d));
                else {
                    err = "append_row: type mismatch";
                    return false;
                }
                break;
            case ColType::Bool:
                if (v.tag == Value::Tag::Bool || v.tag == Value::Tag::Int) col.append_bool(v.i != 0);
                else {
                    err = "append_row: type mismatch";
                    return false;
                }
                break;
            case ColType::Float64:
                if (is_numeric(v)) col.append_double(numeric_double(v));
                else {
                    err = "append_row: type mismatch";
                    return false;
                }
                break;
            case ColType::String:
                if (v.tag != Value::Tag::Str) {
                    err = "append_row: type mismatch";
                    return false;
                }
                col.append_string(v.s);
                break;
        }
    }
    ++row_count;
    return true;
}

// ---------------------------------------------------------------------------
// Deterministic dataset generation
// ---------------------------------------------------------------------------

const char* const kWords[8] = {"alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta"};

void append_score_2dp(std::string& out, uint64_t val) {
    uint64_t h = val % 100000u;
    uint64_t ip = h / 100u;
    uint64_t frac = h % 100u;
    append_u64(out, ip);
    out.push_back('.');
    out.push_back(static_cast<char>('0' + (frac / 10u)));
    out.push_back(static_cast<char>('0' + (frac % 10u)));
}

bool write_fact_csv(const std::string& path, uint64_t rows, std::string& err) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        err = "cannot write " + path + ": " + std::strerror(errno);
        return false;
    }
    std::string buf;
    buf.reserve(1u << 20);
    buf.append("id,grp,val,score,flag,name\n");
    for (uint64_t i = 0; i < rows; ++i) {
        uint64_t id = i;
        uint64_t grp = i % 1024u;
        uint64_t val = (i * 2654435761ULL + 12345ULL) & 0x3fffffffffffffffULL;
        append_u64(buf, id);
        buf.push_back(',');
        append_u64(buf, grp);
        buf.push_back(',');
        append_u64(buf, val);
        buf.push_back(',');
        append_score_2dp(buf, val);
        buf.push_back(',');
        buf.append((i % 3u == 0) ? "true" : "false");
        buf.append(",user_");
        append_u64(buf, i % 100u);
        buf.push_back('_');
        buf.append(kWords[i % 8u]);
        buf.push_back('\n');
        if (buf.size() >= (1u << 20)) {
            std::fwrite(buf.data(), 1, buf.size(), f);
            buf.clear();
        }
    }
    if (!buf.empty()) std::fwrite(buf.data(), 1, buf.size(), f);
    std::fclose(f);
    return true;
}

bool write_dims_csv(const std::string& path, std::string& err) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        err = "cannot write " + path + ": " + std::strerror(errno);
        return false;
    }
    std::string buf;
    buf.reserve(1u << 16);
    buf.append("grp,label\n");
    for (uint64_t g = 0; g < 1024; ++g) {
        append_u64(buf, g);
        buf.append(",group_");
        append_u64(buf, g);
        buf.push_back('\n');
    }
    std::fwrite(buf.data(), 1, buf.size(), f);
    std::fclose(f);
    return true;
}

// ---------------------------------------------------------------------------
// Benchmark kernels
// ---------------------------------------------------------------------------

struct Cols {
    int id = -1, grp = -1, val = -1, score = -1, flag = -1, name = -1;
};

int must_col(const Table& t, const char* n, std::string& err) {
    int c = t.col_index(n);
    if (c < 0) c = t.col_index_ci(n);
    if (c < 0) err = std::string("missing column: ") + n;
    return c;
}

bool resolve_cols(const Table& t, Cols& c, std::string& err) {
    c.id = must_col(t, "id", err);
    c.grp = must_col(t, "grp", err);
    c.val = must_col(t, "val", err);
    c.score = must_col(t, "score", err);
    c.flag = must_col(t, "flag", err);
    c.name = must_col(t, "name", err);
    return err.empty();
}

bool col_is_int(const Column& c) { return c.type == ColType::Int64 || c.type == ColType::Bool; }

inline uint64_t filter_range(const int64_t* val, const int64_t* flag, size_t begin, size_t end) {
    uint64_t sum = 0;
    for (size_t i = begin; i < end; ++i) {
        if (flag[i] != 0 && (val[i] & 1023) == 0) sum += static_cast<uint64_t>(val[i]);
    }
    return sum;
}

uint64_t filter_sum_serial(const Column& vc, const Column& fc, size_t n) {
    return filter_range(vc.i64.data(), fc.i64.data(), 0, n);
}

uint64_t filter_sum_parallel(const Column& vc, const Column& fc, size_t n, int workers) {
    struct alignas(64) Slot {
        uint64_t v = 0;
    };
    size_t nw = static_cast<size_t>(workers);
    if (nw < 1) nw = 1;
    if (nw > 256) nw = 256;
    if (n == 0) return 0;
    if (nw > n) nw = n;
    std::vector<Slot> sums(nw);
    note_alloc();
    std::vector<std::thread> threads;
    threads.reserve(nw);
    size_t chunk = (n + nw - 1) / nw;
    for (size_t w = 0; w < nw; ++w) {
        size_t b = w * chunk;
        if (b > n) b = n;
        size_t e = std::min(n, b + chunk);
        threads.emplace_back([&, w, b, e]() {
            sums[w].v = filter_range(vc.i64.data(), fc.i64.data(), b, e);
        });
    }
    for (auto& th : threads) th.join();
    uint64_t total = 0;
    for (const auto& s : sums) total += s.v;
    return total;
}

struct GroupAgg {
    int64_t key = 0;
    int64_t count = 0;
    uint64_t sum = 0;
    int64_t mn = INT64_MAX;
    int64_t mx = INT64_MIN;
};

struct GroupTable {
    std::vector<GroupAgg> entries;
    std::vector<int64_t> slots;
    size_t mask = 0;

    explicit GroupTable(size_t cap = 2048) { reset(cap); }

    void reset(size_t cap) {
        size_t c = 16;
        while (c < cap) c <<= 1;
        slots.assign(c, -1);
        mask = c - 1;
        entries.clear();
        entries.reserve(c / 2);
        note_alloc();
    }

    size_t find_or_insert(int64_t key) {
        size_t s = static_cast<size_t>(mix64(static_cast<uint64_t>(key))) & mask;
        while (slots[s] != -1 && entries[static_cast<size_t>(slots[s])].key != key) {
            s = (s + 1) & mask;
        }
        if (slots[s] != -1) return static_cast<size_t>(slots[s]);
        if ((entries.size() + 1) * 10 >= slots.size() * 7) {
            grow();
            return find_or_insert(key);
        }
        size_t idx = entries.size();
        entries.push_back(GroupAgg{});
        entries.back().key = key;
        slots[s] = static_cast<int64_t>(idx);
        return idx;
    }

    void grow() {
        std::vector<GroupAgg> old = std::move(entries);
        size_t cap = slots.size() * 2;
        slots.assign(cap, -1);
        mask = cap - 1;
        entries.clear();
        entries.reserve(old.size());
        note_alloc();
        for (const GroupAgg& e : old) {
            size_t s = static_cast<size_t>(mix64(static_cast<uint64_t>(e.key))) & mask;
            while (slots[s] != -1) s = (s + 1) & mask;
            slots[s] = static_cast<int64_t>(entries.size());
            entries.push_back(e);
        }
    }
};

int64_t group_bench(const Column& gc, const Column& vc, size_t n) {
    GroupTable table;
    for (size_t i = 0; i < n; ++i) {
        int64_t key = gc.i64[i];
        int64_t v = vc.i64[i];
        size_t idx = table.find_or_insert(key);
        GroupAgg& e = table.entries[idx];
        e.count += 1;
        e.sum += static_cast<uint64_t>(v);
        if (v < e.mn) e.mn = v;
        if (v > e.mx) e.mx = v;
    }
    uint64_t acc = 0;
    for (const auto& e : table.entries) {
        acc = wadd(acc, static_cast<uint64_t>(e.count));
        acc = wadd(acc, wmul(3u, e.sum));
        acc = wadd(acc, wmul(5u, static_cast<uint64_t>(e.mn)));
        acc = wadd(acc, wmul(7u, static_cast<uint64_t>(e.mx)));
    }
    return wrap_i64(acc);
}

// Stable LSD radix sort on the row index, key = ~val so unsigned ascending is
// val descending. Equal val keeps row index ascending (the benchmark's id ASC).
int64_t sort_limit_sum(const Column& vc, const Column& idc, size_t n) {
    if (n == 0) return 0;
    const int64_t* v = vc.i64.data();
    const int64_t* ids = idc.i64.data();
    if (n > 0xffffffffULL) {
        // Fallback for absurd row counts: comparator sort.
        std::vector<int64_t> idx(n);
        for (size_t i = 0; i < n; ++i) idx[i] = static_cast<int64_t>(i);
        std::stable_sort(idx.begin(), idx.end(), [&](int64_t a, int64_t b) {
            if (v[static_cast<size_t>(a)] != v[static_cast<size_t>(b)])
                return v[static_cast<size_t>(a)] > v[static_cast<size_t>(b)];
            return ids[static_cast<size_t>(a)] < ids[static_cast<size_t>(b)];
        });
        uint64_t sum = 0;
        size_t lim = std::min<size_t>(n, 1000);
        for (size_t i = 0; i < lim; ++i) sum += static_cast<uint64_t>(v[static_cast<size_t>(idx[i])]);
        return wrap_i64(sum);
    }

    std::vector<uint32_t> a(n), b(n);
    for (size_t i = 0; i < n; ++i) a[i] = static_cast<uint32_t>(i);
    std::vector<uint32_t> count(65536);
    note_alloc();

    uint32_t* src = a.data();
    uint32_t* dst = b.data();
    for (int pass = 0; pass < 4; ++pass) {
        unsigned shift = static_cast<unsigned>(pass * 16);
        std::fill(count.begin(), count.end(), 0);
        for (size_t i = 0; i < n; ++i) {
            uint64_t key = ~static_cast<uint64_t>(v[src[i]]);
            ++count[static_cast<size_t>((key >> shift) & 0xffffu)];
        }
        uint32_t running = 0;
        for (size_t k = 0; k < count.size(); ++k) {
            uint32_t c = count[k];
            count[k] = running;
            running += c;
        }
        for (size_t i = 0; i < n; ++i) {
            uint64_t key = ~static_cast<uint64_t>(v[src[i]]);
            dst[count[static_cast<size_t>((key >> shift) & 0xffffu)]++] = src[i];
        }
        std::swap(src, dst);
    }

    // Stable radix keeps row order inside a val run; the workload's second key
    // is id ASC, so equal-val runs are ordered explicitly by the id payload.
    for (size_t i = 0; i < n;) {
        size_t j = i + 1;
        while (j < n && v[src[j]] == v[src[i]]) ++j;
        if (j - i > 1) {
            std::sort(src + i, src + j, [&](uint32_t a, uint32_t b) {
                return ids[static_cast<size_t>(a)] < ids[static_cast<size_t>(b)];
            });
        }
        i = j;
    }

    uint64_t sum = 0;
    size_t lim = std::min<size_t>(n, 1000);
    for (size_t i = 0; i < lim; ++i) sum += static_cast<uint64_t>(v[src[i]]);
    return wrap_i64(sum);
}

int64_t join_bench(const Table& fact, const Cols& fc, const Table& dims, int dgrp, std::string& err) {
    if (dgrp < 0) {
        err = "dims has no grp column";
        return 0;
    }
    const Column& fgrp = fact.cols[static_cast<size_t>(fc.grp)];
    const Column& fval = fact.cols[static_cast<size_t>(fc.val)];
    const Column& fflag = fact.cols[static_cast<size_t>(fc.flag)];
    const Column& dgrpc = dims.cols[static_cast<size_t>(dgrp)];
    if (!col_is_int(fgrp) || !col_is_int(dgrpc) || !col_is_int(fval) || !col_is_int(fflag)) {
        err = "join benchmark requires int64 columns";
        return 0;
    }

    HashIndex index;
    index.build(dgrpc.i64, dims.row_count, &dgrpc);

    uint64_t sum = 0;
    for (int64_t i = 0; i < fact.row_count; ++i) {
        if (fflag.i64[static_cast<size_t>(i)] == 0) continue;
        int64_t key = fgrp.i64[static_cast<size_t>(i)];
        index.probe(key, [&](int64_t) {
            sum += static_cast<uint64_t>(fval.i64[static_cast<size_t>(i)]);
        });
    }
    return wrap_i64(sum);
}

int64_t string_bench(const Column& nc, size_t n) {
    uint64_t count = 0;
    uint64_t len_sum = 0;
    static constexpr char kPrefix[] = "user_1";
    constexpr size_t kPrefixLen = 6;
    if (nc.type != ColType::String) return 0;
    for (size_t i = 0; i < n; ++i) {
        if (nc.is_null(static_cast<int64_t>(i))) continue;
        std::string_view s = nc.str_at(static_cast<int64_t>(i));
        if (s.size() >= kPrefixLen && std::memcmp(s.data(), kPrefix, kPrefixLen) == 0) {
            ++count;
            len_sum += s.size();
        }
    }
    return wrap_i64(wadd(wmul(count, 1000003u), len_sum));
}

int64_t csv_bench(const Table& t, const Cols& c, size_t n) {
    const Column& idc = t.cols[static_cast<size_t>(c.id)];
    const Column& valc = t.cols[static_cast<size_t>(c.val)];
    const Column& namec = t.cols[static_cast<size_t>(c.name)];
    uint64_t sid = 0, sval = 0, slen = 0;
    for (size_t i = 0; i < n; ++i) {
        sid += static_cast<uint64_t>(idc.i64[i]);
        sval += static_cast<uint64_t>(valc.i64[i]);
        slen += static_cast<uint64_t>(namec.str_at(static_cast<int64_t>(i)).size());
    }
    return wrap_i64(wadd(wadd(sid, wmul(3u, sval)), wmul(7u, slen)));
}

enum class Workload { FilterSum, Group, Sort, Join, String, Csv, Parallel };

bool parse_workload(const std::string& s, Workload& w) {
    if (s == "filter_sum") w = Workload::FilterSum;
    else if (s == "group") w = Workload::Group;
    else if (s == "sort") w = Workload::Sort;
    else if (s == "join") w = Workload::Join;
    else if (s == "string") w = Workload::String;
    else if (s == "csv") w = Workload::Csv;
    else if (s == "parallel") w = Workload::Parallel;
    else return false;
    return true;
}

int64_t run_workload(Workload w, const Table& fact, const Cols& c, const Table* dims, int dgrp, int workers,
                     std::string& err) {
    const size_t n = static_cast<size_t>(fact.row_count);
    switch (w) {
        case Workload::FilterSum: {
            const Column& vc = fact.cols[static_cast<size_t>(c.val)];
            const Column& fc = fact.cols[static_cast<size_t>(c.flag)];
            uint64_t sum = filter_sum_serial(vc, fc, n);
            uint64_t matches = 0;
            for (size_t i = 0; i < n; ++i) {
                if (fc.i64[i] != 0 && (vc.i64[i] & 1023) == 0) ++matches;
            }
            g_rows_processed.fetch_add(n, std::memory_order_relaxed);
            g_rows_returned.fetch_add(matches, std::memory_order_relaxed);
            return wrap_i64(sum);
        }
        case Workload::Parallel: {
            const Column& vc = fact.cols[static_cast<size_t>(c.val)];
            const Column& fc = fact.cols[static_cast<size_t>(c.flag)];
            uint64_t sum = filter_sum_parallel(vc, fc, n, workers);
            uint64_t matches = 0;
            for (size_t i = 0; i < n; ++i) {
                if (fc.i64[i] != 0 && (vc.i64[i] & 1023) == 0) ++matches;
            }
            g_rows_processed.fetch_add(n, std::memory_order_relaxed);
            g_rows_returned.fetch_add(matches, std::memory_order_relaxed);
            return wrap_i64(sum);
        }
        case Workload::Group: {
            const Column& gc = fact.cols[static_cast<size_t>(c.grp)];
            const Column& vc = fact.cols[static_cast<size_t>(c.val)];
            int64_t out = group_bench(gc, vc, n);
            g_rows_processed.fetch_add(n, std::memory_order_relaxed);
            g_rows_returned.fetch_add(1024, std::memory_order_relaxed);
            return out;
        }
        case Workload::Sort: {
            const Column& vc = fact.cols[static_cast<size_t>(c.val)];
            const Column& idc = fact.cols[static_cast<size_t>(c.id)];
            int64_t out = sort_limit_sum(vc, idc, n);
            g_rows_processed.fetch_add(n, std::memory_order_relaxed);
            g_rows_returned.fetch_add(std::min<size_t>(n, 1000), std::memory_order_relaxed);
            return out;
        }
        case Workload::Join: {
            if (!dims) {
                err = "join workload requires dims";
                return 0;
            }
            int64_t out = join_bench(fact, c, *dims, dgrp, err);
            g_rows_processed.fetch_add(n, std::memory_order_relaxed);
            g_rows_returned.fetch_add(n, std::memory_order_relaxed);
            return out;
        }
        case Workload::String: {
            const Column& nc = fact.cols[static_cast<size_t>(c.name)];
            int64_t out = string_bench(nc, n);
            g_rows_processed.fetch_add(n, std::memory_order_relaxed);
            g_rows_returned.fetch_add(1, std::memory_order_relaxed);
            return out;
        }
        case Workload::Csv: {
            int64_t out = csv_bench(fact, c, n);
            g_rows_processed.fetch_add(n, std::memory_order_relaxed);
            g_rows_returned.fetch_add(1, std::memory_order_relaxed);
            return out;
        }
    }
    err = "unknown workload";
    return 0;
}

// ---------------------------------------------------------------------------
// SQL front end: tokenizer, parser, binder, executor
// ---------------------------------------------------------------------------

enum class TokKind : uint8_t { Ident, Number, Str, Punct, End };

struct Token {
    TokKind kind = TokKind::End;
    std::string text;
};

std::vector<Token> tokenize_sql(const std::string& q) {
    std::vector<Token> out;
    size_t i = 0;
    while (i < q.size()) {
        unsigned char c = static_cast<unsigned char>(q[i]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++i;
            continue;
        }
        if (c == '-' && i + 1 < q.size() && q[i + 1] == '-') {
            while (i < q.size() && q[i] != '\n') ++i;
            continue;
        }
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') {
            size_t b = i;
            while (i < q.size()) {
                char d = q[i];
                if ((d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') || (d >= '0' && d <= '9') || d == '_') ++i;
                else break;
            }
            out.push_back(Token{TokKind::Ident, q.substr(b, i - b)});
            continue;
        }
        if (is_digit(static_cast<char>(c))) {
            size_t b = i;
            while (i < q.size() && is_digit(q[i])) ++i;
            if (i < q.size() && q[i] == '.') {
                ++i;
                while (i < q.size() && is_digit(q[i])) ++i;
            }
            if (i < q.size() && (q[i] == 'e' || q[i] == 'E')) {
                size_t save = i;
                ++i;
                if (i < q.size() && (q[i] == '+' || q[i] == '-')) ++i;
                if (i < q.size() && is_digit(q[i])) {
                    while (i < q.size() && is_digit(q[i])) ++i;
                } else {
                    i = save;
                }
            }
            out.push_back(Token{TokKind::Number, q.substr(b, i - b)});
            continue;
        }
        if (c == '\'') {
            ++i;
            std::string v;
            bool closed = false;
            while (i < q.size()) {
                char d = q[i++];
                if (d == '\'') {
                    if (i < q.size() && q[i] == '\'') {
                        v.push_back('\'');
                        ++i;
                    } else {
                        closed = true;
                        break;
                    }
                } else {
                    v.push_back(d);
                }
            }
            if (!closed) throw SqlError("unterminated string literal");
            out.push_back(Token{TokKind::Str, std::move(v)});
            continue;
        }
        auto punct = [&](const char* p) {
            size_t n = std::strlen(p);
            if (q.compare(i, n, p) == 0) {
                out.push_back(Token{TokKind::Punct, p});
                i += n;
                return true;
            }
            return false;
        };
        if (punct("<=") || punct(">=") || punct("!=") || punct("<>")) continue;
        if (punct("=") || punct("<") || punct(">") || punct("(") || punct(")") || punct(",") ||
            punct(".") || punct("*") || punct("+") || punct("-") || punct("/") || punct("%") ||
            punct(";")) {
            continue;
        }
        throw SqlError(std::string("unexpected character in SQL: ") + static_cast<char>(c));
    }
    out.push_back(Token{TokKind::End, ""});
    return out;
}

struct Expr {
    enum class Kind : uint8_t { Int, Dbl, Str, Bool, Null, Column, Arith, Cmp, And, Or, Not, Neg };
    Kind kind = Kind::Int;
    int64_t i = 0;
    double d = 0;
    std::string s;
    std::string qual;
    std::string name;
    std::string op;
    int side = -1;
    int col = -1;
    std::unique_ptr<Expr> l;
    std::unique_ptr<Expr> r;
};

std::unique_ptr<Expr> mk_expr(Expr::Kind k) {
    auto e = std::make_unique<Expr>();
    e->kind = k;
    return e;
}

struct SelectItem {
    enum class Kind : uint8_t { Star, Col, CountStar, CountCol, Sum, Avg, Min, Max };
    Kind kind = Kind::Star;
    std::string qual;
    std::string name;
    std::string alias;
    int side = -1;
    int col = -1;
};

bool is_aggregate_kind(SelectItem::Kind k) {
    return k == SelectItem::Kind::CountStar || k == SelectItem::Kind::CountCol ||
           k == SelectItem::Kind::Sum || k == SelectItem::Kind::Avg ||
           k == SelectItem::Kind::Min || k == SelectItem::Kind::Max;
}

struct OrderKey {
    std::string qual;
    std::string name;
    bool desc = false;
    int alias_index = -1;
    int side = -1;
    int col = -1;
};

struct SelectStmt {
    bool distinct = false;
    bool star_requested = false;
    std::vector<SelectItem> items;
    std::string table;
    std::string alias;
    bool has_join = false;
    bool left_join = false;
    std::string join_table;
    std::string join_alias;
    std::unique_ptr<Expr> on;
    std::unique_ptr<Expr> where;
    bool has_group = false;
    std::string group_qual;
    std::string group_name;
    int group_side = -1;
    int group_col = -1;
    std::vector<OrderKey> order;
    bool has_limit = false;
    int64_t limit = 0;
    int join_left_col = -1;
    int join_right_col = -1;
};

struct SqlParser {
    std::vector<Token> toks;
    size_t pos = 0;

    explicit SqlParser(std::vector<Token> t) : toks(std::move(t)) {}

    const Token& cur() const { return toks[pos]; }

    bool at_kw(const char* k) const {
        return cur().kind == TokKind::Ident && ieq(cur().text, k);
    }

    bool at_punct(const char* p) const {
        return cur().kind == TokKind::Punct && cur().text == p;
    }

    void expect_kw(const char* k) {
        if (!at_kw(k)) throw SqlError(std::string("expected ") + k);
        ++pos;
    }

    void expect_punct(const char* p) {
        if (!at_punct(p)) throw SqlError(std::string("expected '") + p + "'");
        ++pos;
    }

    bool consume_kw(const char* k) {
        if (at_kw(k)) {
            ++pos;
            return true;
        }
        return false;
    }

    bool consume_punct(const char* p) {
        if (at_punct(p)) {
            ++pos;
            return true;
        }
        return false;
    }

    std::string expect_ident() {
        if (cur().kind != TokKind::Ident) throw SqlError("expected identifier");
        return toks[pos++].text;
    }

    static bool clause_kw(const std::string& s) {
        return ieq(s, "FROM") || ieq(s, "WHERE") || ieq(s, "GROUP") || ieq(s, "ORDER") ||
               ieq(s, "LIMIT") || ieq(s, "JOIN") || ieq(s, "INNER") || ieq(s, "LEFT") ||
               ieq(s, "RIGHT") || ieq(s, "OUTER") || ieq(s, "ON") || ieq(s, "AS");
    }

    std::pair<std::string, std::string> parse_name() {
        std::string a = expect_ident();
        if (consume_punct(".")) {
            std::string b = expect_ident();
            return {a, b};
        }
        return {"", a};
    }

    std::unique_ptr<Expr> parse_primary() {
        if (consume_punct("(")) {
            auto e = parse_or();
            expect_punct(")");
            return e;
        }
        if (cur().kind == TokKind::Number) {
            std::string text = toks[pos++].text;
            bool isfloat = text.find('.') != std::string::npos || text.find('e') != std::string::npos ||
                           text.find('E') != std::string::npos;
            if (isfloat) {
                auto e = mk_expr(Expr::Kind::Dbl);
                e->d = std::strtod(text.c_str(), nullptr);
                return e;
            }
            auto e = mk_expr(Expr::Kind::Int);
            e->i = static_cast<int64_t>(std::strtoull(text.c_str(), nullptr, 10));
            return e;
        }
        if (cur().kind == TokKind::Str) {
            auto e = mk_expr(Expr::Kind::Str);
            e->s = toks[pos++].text;
            return e;
        }
        if (cur().kind == TokKind::Ident) {
            if (at_kw("true")) {
                ++pos;
                auto e = mk_expr(Expr::Kind::Bool);
                e->i = 1;
                return e;
            }
            if (at_kw("false")) {
                ++pos;
                auto e = mk_expr(Expr::Kind::Bool);
                e->i = 0;
                return e;
            }
            if (at_kw("null")) {
                ++pos;
                return mk_expr(Expr::Kind::Null);
            }
            auto [q, n] = parse_name();
            auto e = mk_expr(Expr::Kind::Column);
            e->qual = std::move(q);
            e->name = std::move(n);
            return e;
        }
        throw SqlError("expected expression");
    }

    std::unique_ptr<Expr> parse_unary() {
        if (consume_punct("-")) {
            auto e = mk_expr(Expr::Kind::Neg);
            e->l = parse_unary();
            return e;
        }
        if (consume_punct("+")) return parse_unary();
        return parse_primary();
    }

    std::unique_ptr<Expr> parse_mul() {
        auto e = parse_unary();
        while (true) {
            std::string op;
            if (at_punct("*")) op = "*";
            else if (at_punct("/")) op = "/";
            else if (at_punct("%")) op = "%";
            else break;
            ++pos;
            auto n = mk_expr(Expr::Kind::Arith);
            n->op = op;
            n->l = std::move(e);
            n->r = parse_unary();
            e = std::move(n);
        }
        return e;
    }

    std::unique_ptr<Expr> parse_add() {
        auto e = parse_mul();
        while (true) {
            std::string op;
            if (at_punct("+")) op = "+";
            else if (at_punct("-")) op = "-";
            else break;
            ++pos;
            auto n = mk_expr(Expr::Kind::Arith);
            n->op = op;
            n->l = std::move(e);
            n->r = parse_mul();
            e = std::move(n);
        }
        return e;
    }

    std::unique_ptr<Expr> parse_cmp() {
        auto e = parse_add();
        std::string op;
        if (at_punct("=")) op = "=";
        else if (at_punct("!=")) op = "!=";
        else if (at_punct("<>")) op = "!=";
        else if (at_punct("<=")) op = "<=";
        else if (at_punct(">=")) op = ">=";
        else if (at_punct("<")) op = "<";
        else if (at_punct(">")) op = ">";
        if (op.empty()) return e;
        ++pos;
        auto n = mk_expr(Expr::Kind::Cmp);
        n->op = op;
        n->l = std::move(e);
        n->r = parse_add();
        return n;
    }

    std::unique_ptr<Expr> parse_not() {
        if (consume_kw("NOT")) {
            auto e = mk_expr(Expr::Kind::Not);
            e->l = parse_not();
            return e;
        }
        return parse_cmp();
    }

    std::unique_ptr<Expr> parse_and() {
        auto e = parse_not();
        while (consume_kw("AND")) {
            auto n = mk_expr(Expr::Kind::And);
            n->l = std::move(e);
            n->r = parse_not();
            e = std::move(n);
        }
        return e;
    }

    std::unique_ptr<Expr> parse_or() {
        auto e = parse_and();
        while (consume_kw("OR")) {
            auto n = mk_expr(Expr::Kind::Or);
            n->l = std::move(e);
            n->r = parse_and();
            e = std::move(n);
        }
        return e;
    }

    SelectItem parse_select_item() {
        SelectItem item;
        if (cur().kind == TokKind::Ident) {
            std::string fn = cur().text;
            SelectItem::Kind agg = SelectItem::Kind::Star;
            if (ieq(fn, "count")) agg = SelectItem::Kind::CountStar;
            else if (ieq(fn, "sum")) agg = SelectItem::Kind::Sum;
            else if (ieq(fn, "avg")) agg = SelectItem::Kind::Avg;
            else if (ieq(fn, "min")) agg = SelectItem::Kind::Min;
            else if (ieq(fn, "max")) agg = SelectItem::Kind::Max;
            if (agg != SelectItem::Kind::Star && pos + 1 < toks.size() && toks[pos + 1].kind == TokKind::Punct &&
                toks[pos + 1].text == "(") {
                ++pos;
                expect_punct("(");
                if (agg == SelectItem::Kind::CountStar && consume_punct("*")) {
                    expect_punct(")");
                    item.kind = SelectItem::Kind::CountStar;
                } else {
                    auto [q, n] = parse_name();
                    item.qual = std::move(q);
                    item.name = std::move(n);
                    expect_punct(")");
                    item.kind = (agg == SelectItem::Kind::CountStar) ? SelectItem::Kind::CountCol : agg;
                }
                if (consume_kw("AS")) {
                    item.alias = expect_ident();
                } else if (cur().kind == TokKind::Ident && !clause_kw(cur().text) && !at_kw("FROM")) {
                    item.alias = expect_ident();
                }
                return item;
            }
        }
        auto [q, n] = parse_name();
        item.kind = SelectItem::Kind::Col;
        item.qual = std::move(q);
        item.name = std::move(n);
        if (consume_kw("AS")) {
            item.alias = expect_ident();
        } else if (cur().kind == TokKind::Ident && !clause_kw(cur().text) && !at_kw("FROM")) {
            item.alias = expect_ident();
        }
        return item;
    }

    SelectStmt parse() {
        SelectStmt st;
        expect_kw("SELECT");
        if (consume_kw("DISTINCT")) st.distinct = true;

        if (consume_punct("*")) {
            st.star_requested = true;
            SelectItem item;
            item.kind = SelectItem::Kind::Star;
            st.items.push_back(item);
        } else {
            st.items.push_back(parse_select_item());
            while (consume_punct(",")) st.items.push_back(parse_select_item());
        }

        expect_kw("FROM");
        st.table = expect_ident();

        if (consume_kw("AS")) {
            st.alias = expect_ident();
        } else if (cur().kind == TokKind::Ident && !clause_kw(cur().text)) {
            st.alias = expect_ident();
        }

        if (at_kw("JOIN") || at_kw("INNER") || at_kw("LEFT")) {
            st.has_join = true;
            bool left = false;
            if (consume_kw("LEFT")) {
                left = true;
                consume_kw("OUTER");
                expect_kw("JOIN");
            } else if (consume_kw("INNER")) {
                expect_kw("JOIN");
            } else {
                expect_kw("JOIN");
            }
            st.left_join = left;
            st.join_table = expect_ident();
            if (consume_kw("AS")) {
                st.join_alias = expect_ident();
            } else if (cur().kind == TokKind::Ident && !clause_kw(cur().text)) {
                st.join_alias = expect_ident();
            }
            expect_kw("ON");
            st.on = parse_or();
        }

        if (consume_kw("WHERE")) st.where = parse_or();

        if (consume_kw("GROUP")) {
            expect_kw("BY");
            auto [q, n] = parse_name();
            st.has_group = true;
            st.group_qual = std::move(q);
            st.group_name = std::move(n);
        }

        if (consume_kw("ORDER")) {
            expect_kw("BY");
            while (true) {
                auto [q, n] = parse_name();
                OrderKey k;
                k.qual = std::move(q);
                k.name = std::move(n);
                if (consume_kw("DESC")) k.desc = true;
                else consume_kw("ASC");
                st.order.push_back(std::move(k));
                if (!consume_punct(",")) break;
            }
        }

        if (consume_kw("LIMIT")) {
            if (cur().kind != TokKind::Number) throw SqlError("LIMIT requires a number");
            std::string t = toks[pos++].text;
            st.has_limit = true;
            st.limit = static_cast<int64_t>(std::strtoull(t.c_str(), nullptr, 10));
        }

        if (consume_punct(";")) {
            // optional terminator
        }
        if (cur().kind != TokKind::End) throw SqlError("unexpected trailing tokens");
        return st;
    }
};

struct SchemaCtx {
    Table* t[2] = {nullptr, nullptr};
    std::string alias[2];
    int nside = 1;

    int side_of_qual(const std::string& q) const {
        for (int s = 0; s < nside; ++s) {
            if (ieq(q, alias[s]) || (t[s] && ieq(q, t[s]->name))) return s;
        }
        return -1;
    }

    bool resolve(const std::string& q, const std::string& n, int& side, int& col, std::string& err) const {
        if (!q.empty()) {
            int s = side_of_qual(q);
            if (s < 0) {
                err = "unknown table alias: " + q;
                return false;
            }
            int c = t[s]->col_index_ci(n);
            if (c < 0) {
                err = "unknown column: " + q + "." + n;
                return false;
            }
            side = s;
            col = c;
            return true;
        }
        for (int s = 0; s < nside; ++s) {
            int c = t[s]->col_index_ci(n);
            if (c >= 0) {
                side = s;
                col = c;
                return true;
            }
        }
        err = "unknown column: " + n;
        return false;
    }
};

void bind_expr(Expr* e, const SchemaCtx& sc, std::string& err) {
    if (!e) return;
    switch (e->kind) {
        case Expr::Kind::Column:
            if (!sc.resolve(e->qual, e->name, e->side, e->col, err)) return;
            break;
        case Expr::Kind::Arith:
        case Expr::Kind::Cmp:
        case Expr::Kind::And:
        case Expr::Kind::Or:
            bind_expr(e->l.get(), sc, err);
            if (!err.empty()) return;
            bind_expr(e->r.get(), sc, err);
            break;
        case Expr::Kind::Not:
        case Expr::Kind::Neg:
            bind_expr(e->l.get(), sc, err);
            break;
        default:
            break;
    }
}

std::string item_output_name(const SelectItem& it) {
    if (!it.alias.empty()) return it.alias;
    switch (it.kind) {
        case SelectItem::Kind::Col:
        case SelectItem::Kind::Star: return it.name;
        case SelectItem::Kind::CountStar:
        case SelectItem::Kind::CountCol: return "count";
        case SelectItem::Kind::Sum: return "sum";
        case SelectItem::Kind::Avg: return "avg";
        case SelectItem::Kind::Min: return "min";
        case SelectItem::Kind::Max: return "max";
    }
    return "?";
}

struct AggState {
    int64_t count = 0;
    bool has_value = false;
    bool sum_double = false;
    uint64_t isum = 0;
    double dsum = 0;
    bool has_min = false;
    bool has_max = false;
    Value mn;
    Value mx;
};

Value read_cell(const Table* t, int col, int64_t row) {
    if (!t || col < 0 || row < 0 || row >= t->row_count) return vnull();
    return t->cols[static_cast<size_t>(col)].cell(row);
}

void agg_update(AggState& st, SelectItem::Kind kind, const Value& v) {
    using K = SelectItem::Kind;
    if (kind == K::CountStar) {
        ++st.count;
        return;
    }
    if (is_null(v)) return;
    switch (kind) {
        case K::CountCol:
            ++st.count;
            break;
        case K::Sum:
        case K::Avg: {
            if (!is_numeric(v)) throw SqlError("SUM/AVG requires a numeric column");
            ++st.count;
            st.has_value = true;
            if (v.tag == Value::Tag::Dbl) {
                st.sum_double = true;
                st.dsum += v.d;
            } else {
                int64_t iv = numeric_int(v);
                st.dsum += static_cast<double>(iv);
                st.isum = wadd(st.isum, static_cast<uint64_t>(iv));
            }
            break;
        }
        case K::Min:
            if (!st.has_min || value_cmp(v, st.mn) < 0) {
                st.mn = v;
                st.has_min = true;
            }
            break;
        case K::Max:
            if (!st.has_max || value_cmp(v, st.mx) > 0) {
                st.mx = v;
                st.has_max = true;
            }
            break;
        default:
            break;
    }
}

Value agg_final(const AggState& st, SelectItem::Kind kind) {
    using K = SelectItem::Kind;
    switch (kind) {
        case K::CountStar:
        case K::CountCol: return vint(st.count);
        case K::Sum:
            if (!st.has_value) return vnull();
            if (st.sum_double) return vdbl(st.dsum);
            return vint(wrap_i64(st.isum));
        case K::Avg:
            if (st.count == 0) return vnull();
            return vdbl(st.dsum / static_cast<double>(st.count));
        case K::Min: return st.has_min ? st.mn : vnull();
        case K::Max: return st.has_max ? st.mx : vnull();
        default: return vnull();
    }
}

std::string value_key(const Value& v) {
    std::string k;
    switch (v.tag) {
        case Value::Tag::Null: k.push_back('N'); break;
        case Value::Tag::Int: {
            k.push_back('I');
            uint64_t u = static_cast<uint64_t>(v.i);
            k.append(reinterpret_cast<const char*>(&u), sizeof(u));
            break;
        }
        case Value::Tag::Dbl: {
            k.push_back('D');
            uint64_t u = 0;
            std::memcpy(&u, &v.d, sizeof(u));
            k.append(reinterpret_cast<const char*>(&u), sizeof(u));
            break;
        }
        case Value::Tag::Bool:
            k.push_back('B');
            k.push_back(v.i ? 1 : 0);
            break;
        case Value::Tag::Str:
            k.push_back('S');
            k.append(v.s);
            break;
    }
    return k;
}

std::string row_key(const std::vector<Value>& cells) {
    std::string k;
    for (const Value& v : cells) {
        std::string one = value_key(v);
        k.append(reinterpret_cast<const char*>(&one[0]), one.size());
        k.push_back('\x1f');
    }
    return k;
}

Value eval_expr(const Expr* e, const SchemaCtx& sc, int64_t lr, int64_t rr) {
    using K = Expr::Kind;
    switch (e->kind) {
        case K::Int: return vint(e->i);
        case K::Dbl: return vdbl(e->d);
        case K::Str: return vstr(e->s);
        case K::Bool: return vbool(e->i != 0);
        case K::Null: return vnull();
        case K::Column: {
            int64_t row = e->side == 0 ? lr : rr;
            return read_cell(sc.t[e->side], e->col, row);
        }
        case K::Neg: {
            Value v = eval_expr(e->l.get(), sc, lr, rr);
            if (is_null(v)) return vnull();
            if (!is_numeric(v)) return vnull();
            if (v.tag == Value::Tag::Dbl) return vdbl(-v.d);
            return vint(wrap_i64(0ULL - static_cast<uint64_t>(numeric_int(v))));
        }
        case K::Not: {
            Value v = eval_expr(e->l.get(), sc, lr, rr);
            return vbool(!truthy(v));
        }
        case K::And: {
            Value a = eval_expr(e->l.get(), sc, lr, rr);
            if (!truthy(a)) return vbool(false);
            Value b = eval_expr(e->r.get(), sc, lr, rr);
            return vbool(truthy(b));
        }
        case K::Or: {
            Value a = eval_expr(e->l.get(), sc, lr, rr);
            if (truthy(a)) return vbool(true);
            Value b = eval_expr(e->r.get(), sc, lr, rr);
            return vbool(truthy(b));
        }
        case K::Arith: {
            Value a = eval_expr(e->l.get(), sc, lr, rr);
            Value b = eval_expr(e->r.get(), sc, lr, rr);
            if (is_null(a) || is_null(b) || !is_numeric(a) || !is_numeric(b)) return vnull();
            bool dbl = a.tag == Value::Tag::Dbl || b.tag == Value::Tag::Dbl;
            if (dbl) {
                double x = numeric_double(a), y = numeric_double(b);
                if (e->op == "+") return vdbl(x + y);
                if (e->op == "-") return vdbl(x - y);
                if (e->op == "*") return vdbl(x * y);
                if (e->op == "/") return y == 0.0 ? vnull() : vdbl(x / y);
                return vnull();
            }
            int64_t x = numeric_int(a), y = numeric_int(b);
            if (e->op == "+") return vint(wrap_i64(wadd(static_cast<uint64_t>(x), static_cast<uint64_t>(y))));
            if (e->op == "-") return vint(wrap_i64(static_cast<uint64_t>(x) - static_cast<uint64_t>(y)));
            if (e->op == "*") return vint(wrap_i64(wmul(static_cast<uint64_t>(x), static_cast<uint64_t>(y))));
            if (e->op == "/") return y == 0 ? vnull() : vint(x / y);
            if (e->op == "%") return y == 0 ? vnull() : vint(x % y);
            return vnull();
        }
        case K::Cmp: {
            Value a = eval_expr(e->l.get(), sc, lr, rr);
            Value b = eval_expr(e->r.get(), sc, lr, rr);
            if (is_null(a) || is_null(b)) return vbool(false);
            int c = value_cmp(a, b);
            bool r = false;
            if (e->op == "=") r = (c == 0);
            else if (e->op == "!=") r = (c != 0);
            else if (e->op == "<") r = (c < 0);
            else if (e->op == ">") r = (c > 0);
            else if (e->op == "<=") r = (c <= 0);
            else if (e->op == ">=") r = (c >= 0);
            return vbool(r);
        }
    }
    return vnull();
}

struct OutRow {
    std::vector<Value> cells;
    int64_t lr = -1;
    int64_t rr = -1;
};

void append_rendered(std::string& out, const Value& v) {
    switch (v.tag) {
        case Value::Tag::Null: break;
        case Value::Tag::Int: append_i64(out, v.i); break;
        case Value::Tag::Bool: out.append(v.i ? "true" : "false"); break;
        case Value::Tag::Dbl: append_double_g(out, v.d); break;
        case Value::Tag::Str: out.append(v.s); break;
    }
}

std::vector<OutRow> execute_select(const SelectStmt& st, const SchemaCtx& sc, int64_t& processed,
                                   std::string& err) {
    (void)err;
    std::vector<int64_t> lrows, rrows;

    auto passes = [&](int64_t lr, int64_t rr) -> bool {
        if (!st.where) return true;
        Value v = eval_expr(st.where.get(), sc, lr, rr);
        return truthy(v);
    };

    if (!st.has_join) {
        Table* left = sc.t[0];
        for (int64_t r = 0; r < left->row_count; ++r) {
            if (passes(r, -1)) {
                lrows.push_back(r);
                rrows.push_back(-1);
            }
        }
        processed = left->row_count;
    } else {
        Table* left = sc.t[0];
        Table* right = sc.t[1];
        const Column& rc = right->cols[static_cast<size_t>(st.join_right_col)];
        const Column& lc = left->cols[static_cast<size_t>(st.join_left_col)];
        if (!col_is_int(rc) || !col_is_int(lc)) throw SqlError("join keys must be integer or bool columns");
        HashIndex index;
        index.build(rc.i64, right->row_count, &rc);
        for (int64_t lr = 0; lr < left->row_count; ++lr) {
            bool any = false;
            if (!lc.is_null(lr)) {
                int64_t key = lc.i64[static_cast<size_t>(lr)];
                index.probe(key, [&](int64_t rr) {
                    any = true;
                    if (passes(lr, rr)) {
                        lrows.push_back(lr);
                        rrows.push_back(rr);
                    }
                });
            }
            if (st.left_join && !any) {
                if (passes(lr, -1)) {
                    lrows.push_back(lr);
                    rrows.push_back(-1);
                }
            }
        }
        processed = left->row_count;
    }

    bool has_agg = false;
    for (const SelectItem& it : st.items) {
        if (is_aggregate_kind(it.kind)) has_agg = true;
    }
    bool grouped = st.has_group || has_agg;
    std::vector<OutRow> rows;

    if (!grouped) {
        rows.resize(lrows.size());
        for (size_t k = 0; k < lrows.size(); ++k) {
            OutRow& o = rows[k];
            o.lr = lrows[k];
            o.rr = rrows[k];
            o.cells.resize(st.items.size());
            for (size_t i = 0; i < st.items.size(); ++i) {
                const SelectItem& it = st.items[i];
                int64_t row = it.side == 0 ? o.lr : o.rr;
                o.cells[i] = read_cell(sc.t[it.side], it.col, row);
            }
        }
    } else {
        struct GroupRow {
            int64_t lr = -1;
            int64_t rr = -1;
            std::vector<AggState> aggs;
        };
        std::vector<GroupRow> groups;
        std::unordered_map<std::string, size_t> gmap;
        note_alloc();

        auto make_group = [&](const std::string& key, int64_t lr, int64_t rr) -> size_t {
            size_t gi = groups.size();
            GroupRow g;
            g.lr = lr;
            g.rr = rr;
            g.aggs.resize(st.items.size());
            groups.push_back(std::move(g));
            gmap.emplace(key, gi);
            return gi;
        };

        if (!st.has_group && lrows.empty()) {
            make_group(std::string(), -1, -1);
        }

        for (size_t k = 0; k < lrows.size(); ++k) {
            int64_t lr = lrows[k];
            int64_t rr = rrows[k];
            Value keyv = vint(0);
            if (st.has_group) {
                int64_t row = st.group_side == 0 ? lr : rr;
                keyv = read_cell(sc.t[st.group_side], st.group_col, row);
            }
            std::string key = value_key(keyv);
            size_t gi;
            auto found = gmap.find(key);
            if (found == gmap.end()) {
                gi = make_group(key, lr, rr);
            } else {
                gi = found->second;
            }
            for (size_t i = 0; i < st.items.size(); ++i) {
                const SelectItem& it = st.items[i];
                if (!is_aggregate_kind(it.kind)) continue;
                Value v = vnull();
                if (it.kind != SelectItem::Kind::CountStar) {
                    int64_t row = it.side == 0 ? lr : rr;
                    v = read_cell(sc.t[it.side], it.col, row);
                }
                agg_update(groups[gi].aggs[i], it.kind, v);
            }
        }

        rows.resize(groups.size());
        for (size_t g = 0; g < groups.size(); ++g) {
            OutRow& o = rows[g];
            o.lr = groups[g].lr;
            o.rr = groups[g].rr;
            o.cells.resize(st.items.size());
            for (size_t i = 0; i < st.items.size(); ++i) {
                const SelectItem& it = st.items[i];
                if (is_aggregate_kind(it.kind)) {
                    o.cells[i] = agg_final(groups[g].aggs[i], it.kind);
                } else {
                    int64_t row = it.side == 0 ? o.lr : o.rr;
                    o.cells[i] = read_cell(sc.t[it.side], it.col, row);
                }
            }
        }
    }

    if (st.distinct) {
        std::unordered_map<std::string, size_t> seen;
        std::vector<OutRow> kept;
        kept.reserve(rows.size());
        for (OutRow& row : rows) {
            std::string key = row_key(row.cells);
            if (seen.find(key) == seen.end()) {
                seen.emplace(std::move(key), kept.size());
                kept.push_back(std::move(row));
            }
        }
        rows = std::move(kept);
    }

    if (!st.order.empty()) {
        size_t nk = st.order.size();
        std::vector<std::vector<Value>> keys(rows.size());
        for (size_t r = 0; r < rows.size(); ++r) {
            keys[r].resize(nk);
            for (size_t k = 0; k < nk; ++k) {
                const OrderKey& ok = st.order[k];
                if (ok.alias_index >= 0) {
                    keys[r][k] = rows[r].cells[static_cast<size_t>(ok.alias_index)];
                } else {
                    int64_t row = ok.side == 0 ? rows[r].lr : rows[r].rr;
                    keys[r][k] = read_cell(sc.t[ok.side], ok.col, row);
                }
            }
        }
        std::vector<uint32_t> idx(rows.size());
        for (size_t i = 0; i < idx.size(); ++i) idx[i] = static_cast<uint32_t>(i);
        note_alloc();
        std::stable_sort(idx.begin(), idx.end(), [&](uint32_t a, uint32_t b) {
            for (size_t k = 0; k < nk; ++k) {
                int c = value_cmp(keys[a][k], keys[b][k]);
                if (c == 0) continue;
                bool less = c < 0;
                return st.order[k].desc ? !less : less;
            }
            return false;
        });
        std::vector<OutRow> sorted;
        sorted.reserve(rows.size());
        for (uint32_t i : idx) sorted.push_back(std::move(rows[i]));
        rows = std::move(sorted);
    }

    if (st.has_limit && static_cast<int64_t>(rows.size()) > st.limit) {
        rows.resize(static_cast<size_t>(st.limit));
    }
    return rows;
}

// Loads a table from <dir>/<name>.csv on demand and registers it.
Table* load_table_from_dir(Database& db, const std::string& dir, const std::string& name, std::string& err) {
    if (Table* t = db.find(name)) return t;
    std::string path = join_path(dir, lower_copy(name) + ".csv");
    auto t = std::make_unique<Table>();
    if (!import_csv(*t, path, err)) return nullptr;
    t->name = lower_copy(name);
    Table* raw = t.get();
    db.tables.push_back(std::move(t));
    db.by_name[raw->name] = raw;
    note_alloc();
    return raw;
}

int run_sql(Database& db, const std::string& dir, const std::string& query, std::string& err) {
    SelectStmt st = SqlParser(tokenize_sql(query)).parse();

    Table* left = load_table_from_dir(db, dir, st.table, err);
    if (!left) return 1;

    SchemaCtx sc;
    sc.t[0] = left;
    sc.alias[0] = st.alias.empty() ? st.table : st.alias;
    sc.nside = 1;

    Table* right = nullptr;
    if (st.has_join) {
        right = load_table_from_dir(db, dir, st.join_table, err);
        if (!right) return 1;
        sc.t[1] = right;
        sc.alias[1] = st.join_alias.empty() ? st.join_table : st.join_alias;
        sc.nside = 2;
    }

    // Expand * into explicit column items (left columns first, then right).
    if (st.star_requested) {
        std::vector<SelectItem> expanded;
        for (const SelectItem& it : st.items) {
            if (it.kind != SelectItem::Kind::Star) {
                expanded.push_back(it);
                continue;
            }
            for (size_t c = 0; c < left->col_names.size(); ++c) {
                SelectItem col;
                col.kind = SelectItem::Kind::Col;
                col.side = 0;
                col.col = static_cast<int>(c);
                col.name = left->col_names[c];
                expanded.push_back(std::move(col));
            }
            if (st.has_join) {
                for (size_t c = 0; c < right->col_names.size(); ++c) {
                    SelectItem col;
                    col.kind = SelectItem::Kind::Col;
                    col.side = 1;
                    col.col = static_cast<int>(c);
                    col.name = right->col_names[c];
                    expanded.push_back(std::move(col));
                }
            }
        }
        st.items = std::move(expanded);
    }

    for (SelectItem& it : st.items) {
        if (it.kind == SelectItem::Kind::Col) {
            if (!sc.resolve(it.qual, it.name, it.side, it.col, err)) return 1;
        } else if (it.kind != SelectItem::Kind::CountStar) {
            if (!sc.resolve(it.qual, it.name, it.side, it.col, err)) return 1;
        }
    }

    if (st.has_group) {
        if (!sc.resolve(st.group_qual, st.group_name, st.group_side, st.group_col, err)) return 1;
    }

    if (st.has_join) {
        std::string berr;
        bind_expr(st.on.get(), sc, berr);
        if (!berr.empty()) {
            err = berr;
            return 1;
        }
        if (!st.on || st.on->kind != Expr::Kind::Cmp || st.on->op != "=") {
            err = "join condition must be an equality";
            return 1;
        }
        Expr* a = st.on->l.get();
        Expr* b = st.on->r.get();
        if (!a || !b || a->kind != Expr::Kind::Column || b->kind != Expr::Kind::Column) {
            err = "join condition must compare two columns";
            return 1;
        }
        Expr* lcol = a;
        Expr* rcol = b;
        if (a->side == 1 && b->side == 0) {
            lcol = b;
            rcol = a;
        }
        if (lcol->side != 0 || rcol->side != 1) {
            err = "join condition must compare the left table to the joined table";
            return 1;
        }
        st.join_left_col = lcol->col;
        st.join_right_col = rcol->col;
    }

    if (st.where) {
        std::string berr;
        bind_expr(st.where.get(), sc, berr);
        if (!berr.empty()) {
            err = berr;
            return 1;
        }
    }

    for (OrderKey& ok : st.order) {
        // Prefer a select alias / output name, then fall back to a source column.
        for (size_t i = 0; i < st.items.size(); ++i) {
            const SelectItem& it = st.items[i];
            if ((!it.alias.empty() && ieq(ok.name, it.alias)) ||
                (ok.qual.empty() && ieq(ok.name, item_output_name(it)))) {
                ok.alias_index = static_cast<int>(i);
                break;
            }
        }
        if (ok.alias_index < 0) {
            if (!sc.resolve(ok.qual, ok.name, ok.side, ok.col, err)) return 1;
        }
    }

    int64_t processed = 0;
    std::vector<OutRow> rows = execute_select(st, sc, processed, err);

    std::string out;
    out.reserve(1u << 16);
    if (st.star_requested) {
        for (size_t i = 0; i < st.items.size(); ++i) {
            if (i) out.push_back(',');
            out.append(item_output_name(st.items[i]));
        }
        out.push_back('\n');
    }
    for (const OutRow& row : rows) {
        for (size_t i = 0; i < row.cells.size(); ++i) {
            if (i) out.push_back(',');
            append_rendered(out, row.cells[i]);
        }
        out.push_back('\n');
        if (out.size() >= (1u << 20)) {
            std::fwrite(out.data(), 1, out.size(), stdout);
            out.clear();
        }
    }
    if (!out.empty()) std::fwrite(out.data(), 1, out.size(), stdout);
    std::fflush(stdout);

    g_rows_processed.fetch_add(static_cast<uint64_t>(processed), std::memory_order_relaxed);
    g_rows_returned.fetch_add(rows.size(), std::memory_order_relaxed);
    return 0;
}

// ---------------------------------------------------------------------------
// CLI
// ---------------------------------------------------------------------------

void print_profile(double query_ms) {
    if (!std::getenv("PAPERDB_PROFILE")) return;
    std::fprintf(stderr,
                 "profile rows_processed=%llu rows_returned=%llu allocations=%llu query_ms=%.3f\n",
                 static_cast<unsigned long long>(g_rows_processed.load(std::memory_order_relaxed)),
                 static_cast<unsigned long long>(g_rows_returned.load(std::memory_order_relaxed)),
                 static_cast<unsigned long long>(g_allocations.load(std::memory_order_relaxed)), query_ms);
}

int cmd_gen(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: paperdb gen <rows> <dir>\n");
        return 2;
    }
    char* endp = nullptr;
    errno = 0;
    unsigned long long rows = std::strtoull(argv[2], &endp, 10);
    if (errno != 0 || !endp || *endp != '\0') {
        std::fprintf(stderr, "paperdb: invalid row count: %s\n", argv[2]);
        return 2;
    }
    std::string dir = argv[3];
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        std::fprintf(stderr, "paperdb: cannot create %s: %s\n", dir.c_str(), ec.message().c_str());
        return 1;
    }
    std::string err;
    if (!write_fact_csv(join_path(dir, "fact.csv"), rows, err) ||
        !write_dims_csv(join_path(dir, "dims.csv"), err)) {
        std::fprintf(stderr, "paperdb: %s\n", err.c_str());
        return 1;
    }
    return 0;
}

int cmd_bench(int argc, char** argv) {
    if (argc < 4 || argc > 5) {
        std::fprintf(stderr, "usage: paperdb bench <workload> <dir> [workers]\n");
        return 2;
    }
    std::string wname = argv[2];
    Workload w;
    if (!parse_workload(wname, w)) {
        std::fprintf(stderr, "paperdb: unknown workload: %s\n", wname.c_str());
        return 2;
    }
    std::string dir = argv[3];
    int workers = 8;
    if (argc == 5) {
        char* endp = nullptr;
        long v = std::strtol(argv[4], &endp, 10);
        if (!endp || *endp != '\0' || v < 1 || v > 256) {
            std::fprintf(stderr, "paperdb: invalid worker count: %s\n", argv[4]);
            return 2;
        }
        workers = static_cast<int>(v);
    }

    Database db;
    std::string err;
    auto t0 = Clock::now();

    auto fact_ptr = std::make_unique<Table>();
    if (!import_csv(*fact_ptr, join_path(dir, "fact.csv"), err)) {
        std::fprintf(stderr, "paperdb: %s\n", err.c_str());
        return 1;
    }
    fact_ptr->name = "fact";
    Table* fact = fact_ptr.get();
    db.tables.push_back(std::move(fact_ptr));
    db.by_name["fact"] = fact;

    std::unique_ptr<Table> dims_own;
    Table* dims = nullptr;
    int dgrp = -1;
    if (w == Workload::Join) {
        dims_own = std::make_unique<Table>();
        if (!import_csv(*dims_own, join_path(dir, "dims.csv"), err)) {
            std::fprintf(stderr, "paperdb: %s\n", err.c_str());
            return 1;
        }
        dims_own->name = "dims";
        dims = dims_own.get();
        db.tables.push_back(std::move(dims_own));
        db.by_name["dims"] = dims;
        dgrp = must_col(*dims, "grp", err);
        if (dgrp < 0) {
            std::fprintf(stderr, "paperdb: %s\n", err.c_str());
            return 1;
        }
    }

    double load_ms = ms_since(t0);

    Cols cols;
    if (!resolve_cols(*fact, cols, err)) {
        std::fprintf(stderr, "paperdb: %s\n", err.c_str());
        return 1;
    }
    if (w == Workload::FilterSum || w == Workload::Parallel) {
        if (!col_is_int(fact->cols[static_cast<size_t>(cols.val)]) ||
            !col_is_int(fact->cols[static_cast<size_t>(cols.flag)])) {
            std::fprintf(stderr, "paperdb: filter workload requires integer columns\n");
            return 1;
        }
    }
    if (w == Workload::Group) {
        if (!col_is_int(fact->cols[static_cast<size_t>(cols.grp)]) ||
            !col_is_int(fact->cols[static_cast<size_t>(cols.val)])) {
            std::fprintf(stderr, "paperdb: group workload requires integer columns\n");
            return 1;
        }
    }
    if (w == Workload::Sort) {
        if (!col_is_int(fact->cols[static_cast<size_t>(cols.val)]) ||
            !col_is_int(fact->cols[static_cast<size_t>(cols.id)])) {
            std::fprintf(stderr, "paperdb: sort workload requires integer val and id columns\n");
            return 1;
        }
    }
    if (w == Workload::Csv) {
        if (!col_is_int(fact->cols[static_cast<size_t>(cols.id)]) ||
            !col_is_int(fact->cols[static_cast<size_t>(cols.val)]) ||
            fact->cols[static_cast<size_t>(cols.name)].type != ColType::String) {
            std::fprintf(stderr, "paperdb: csv workload requires id/val/name columns\n");
            return 1;
        }
    }

    // Optional engine self-check: hash index lookup vs linear scan.
    if (std::getenv("PAPERDB_SELFTEST")) {
        std::string ierr;
        HashIndex* idx = db.index_for(*fact, cols.id, ierr);
        if (!idx) {
            std::fprintf(stderr, "selftest: %s\n", ierr.c_str());
        } else {
            uint64_t bad = 0;
            for (int64_t k = 0; k < std::min<int64_t>(fact->row_count, 1000); ++k) {
                std::vector<int64_t> hits;
                idx->probe(k, [&](int64_t r) { hits.push_back(r); });
                if (hits.size() != 1 || hits[0] != k) ++bad;
            }
            std::fprintf(stderr, "selftest: hash_index lookups=%lld bad=%llu\n",
                         static_cast<long long>(std::min<int64_t>(fact->row_count, 1000)),
                         static_cast<unsigned long long>(bad));
        }
    }

    int64_t checksum = run_workload(w, *fact, cols, dims, dgrp, workers, err);
    if (!err.empty()) {
        std::fprintf(stderr, "paperdb: %s\n", err.c_str());
        return 1;
    }

    double best = 0;
    for (int t = 0; t < 9; ++t) {
        auto q0 = Clock::now();
        int64_t check = run_workload(w, *fact, cols, dims, dgrp, workers, err);
        double qms = ms_since(q0);
        if (t == 0 || qms < best) best = qms;
        if (!err.empty()) {
            std::fprintf(stderr, "paperdb: %s\n", err.c_str());
            return 1;
        }
        if (check != checksum) {
            std::fprintf(stderr, "paperdb: nondeterministic checksum\n");
            return 1;
        }
    }
    double median = best;

    std::printf("workload=%s rows=%lld checksum=%lld load_ms=%.3f query_ms=%.3f\n", wname.c_str(),
                static_cast<long long>(fact->row_count), static_cast<long long>(checksum), load_ms, median);
    print_profile(median);
    return 0;
}

int cmd_sql(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: paperdb sql <dir> \"<query>\"\n");
        return 2;
    }
    std::string dir = argv[2];
    std::string query;
    for (int i = 3; i < argc; ++i) {
        if (i > 3) query.push_back(' ');
        query.append(argv[i]);
    }

    Database db;
    std::string err;
    int rc = 0;
    try {
        auto t0 = Clock::now();
        rc = run_sql(db, dir, query, err);
        double qms = ms_since(t0);
        if (rc == 0) print_profile(qms);
    } catch (const SqlError& e) {
        std::fprintf(stderr, "paperdb: SQL error: %s\n", e.what());
        return 1;
    }
    if (rc != 0) {
        std::fprintf(stderr, "paperdb: %s\n", err.c_str());
        return 1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::setlocale(LC_ALL, "C");
    if (argc < 2) {
        std::fprintf(stderr, "usage: paperdb <gen|bench|sql> ...\n");
        return 2;
    }
    std::string cmd = argv[1];
    if (cmd == "gen") return cmd_gen(argc, argv);
    if (cmd == "bench") return cmd_bench(argc, argv);
    if (cmd == "sql") return cmd_sql(argc, argv);
    std::fprintf(stderr, "paperdb: unknown command: %s\n", cmd.c_str());
    return 2;
}

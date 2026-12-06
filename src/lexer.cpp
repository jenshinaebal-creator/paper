#include "lexer.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace paper {

namespace {

bool isIdentStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}
bool isIdentCont(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}
int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
void appendUtf8(std::string &out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

} // namespace

Lexer::Lexer(std::string source, std::string filename)
    : src_(std::move(source)), file_(std::move(filename)) {}

char Lexer::peek(size_t offset) const {
    if (pos_ + offset >= src_.size()) return '\0';
    return src_[pos_ + offset];
}

char Lexer::advance() {
    char c = src_[pos_++];
    if (c == '\n') {
        line_++;
        col_ = 1;
    } else {
        col_++;
    }
    return c;
}

bool Lexer::atEnd() const { return pos_ >= src_.size(); }

bool Lexer::matchText(const char *text) {
    size_t n = std::strlen(text);
    if (src_.compare(pos_, n, text) != 0) return false;
    for (size_t i = 0; i < n; ++i) advance();
    return true;
}

void Lexer::fail(int line, int col, const std::string &message) const {
    throw CompileError(line, col, message);
}

Token Lexer::make(Tok kind, std::string text, int line, int col) const {
    Token t;
    t.kind = kind;
    t.text = std::move(text);
    t.line = line;
    t.col = col;
    return t;
}

void Lexer::skipTrivia() {
    for (;;) {
        char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance();
            continue;
        }
        if (c == '/' && peek(1) == '/') {
            while (!atEnd() && peek() != '\n') advance();
            continue;
        }
        if (c == '/' && peek(1) == '*') {
            int sl = line_, sc = col_;
            advance();
            advance();
            bool closed = false;
            while (!atEnd()) {
                if (peek() == '*' && peek(1) == '/') {
                    advance();
                    advance();
                    closed = true;
                    break;
                }
                advance();
            }
            if (!closed) fail(sl, sc, "unterminated block comment");
            continue;
        }
        break;
    }
}

Token Lexer::lexNumber() {
    int sl = line_, sc = col_;
    std::string raw;
    bool isFloat = false;

    if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
        raw.push_back(advance());
        raw.push_back(advance());
        bool any = false;
        while (isxdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
            char c = advance();
            if (c != '_') {
                raw.push_back(c);
                any = true;
            }
        }
        if (!any) fail(sl, sc, "hex literal has no digits");
        unsigned long long value = 0;
        for (size_t i = 2; i < raw.size(); ++i) {
            int d = hexValue(raw[i]);
            if (value > (std::numeric_limits<unsigned long long>::max() >> 4))
                fail(sl, sc, "integer literal overflows 64 bits");
            value = (value << 4) | static_cast<unsigned long long>(d);
        }
        if (value > static_cast<unsigned long long>(std::numeric_limits<long long>::max()))
            fail(sl, sc, "integer literal overflows 64 bits");
        Token t = make(Tok::IntLit, raw, sl, sc);
        t.ival = static_cast<long long>(value);
        return t;
    }

    if (peek() == '0' && (peek(1) == 'b' || peek(1) == 'B')) {
        raw.push_back(advance());
        raw.push_back(advance());
        bool any = false;
        unsigned long long value = 0;
        while (peek() == '0' || peek() == '1' || peek() == '_') {
            char c = advance();
            raw.push_back(c);
            if (c == '_') continue;
            any = true;
            if (value & (1ULL << 63)) fail(sl, sc, "integer literal overflows 64 bits");
            value = (value << 1) | static_cast<unsigned long long>(c - '0');
        }
        if (!any) fail(sl, sc, "binary literal has no digits");
        Token t = make(Tok::IntLit, raw, sl, sc);
        t.ival = static_cast<long long>(value);
        return t;
    }

    while (isdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
        char c = advance();
        if (c != '_') raw.push_back(c);
    }
    if (peek() == '.' && isdigit(static_cast<unsigned char>(peek(1)))) {
        isFloat = true;
        raw.push_back(advance());
        while (isdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
            char c = advance();
            if (c != '_') raw.push_back(c);
        }
    }
    if ((peek() == 'e' || peek() == 'E') &&
        (isdigit(static_cast<unsigned char>(peek(1))) ||
         ((peek(1) == '+' || peek(1) == '-') &&
          isdigit(static_cast<unsigned char>(peek(2)))))) {
        isFloat = true;
        raw.push_back(advance());
        if (peek() == '+' || peek() == '-') raw.push_back(advance());
        while (isdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
            char c = advance();
            if (c != '_') raw.push_back(c);
        }
    }

    if (isFloat) {
        double value = std::strtod(raw.c_str(), nullptr);
        Token t = make(Tok::FloatLit, raw, sl, sc);
        t.fval = value;
        return t;
    }

    unsigned long long value = 0;
    for (char c : raw) {
        int d = hexValue(c);
        if (value > (std::numeric_limits<unsigned long long>::max() - static_cast<unsigned>(d)) / 10)
            fail(sl, sc, "integer literal overflows 64 bits");
        value = value * 10 + static_cast<unsigned long long>(d);
    }
    if (value > static_cast<unsigned long long>(std::numeric_limits<long long>::max()))
        fail(sl, sc, "integer literal overflows 64 bits");
    Token t = make(Tok::IntLit, raw, sl, sc);
    t.ival = static_cast<long long>(value);
    return t;
}

Token Lexer::lexIdentifier() {
    int sl = line_, sc = col_;
    std::string text;
    while (isIdentCont(peek())) text.push_back(advance());
    return make(Tok::Ident, text, sl, sc);
}

Token Lexer::lexCBody(int line, int col) {
    if (peek() != '{')
        fail(line, col, "internal: C function body without '{'");
    advance(); // opening '{'
    int depth = 1;
    std::string text;
    while (!atEnd()) {
        char c = advance();
        if (c == '/' && peek() == '/') {
            text.push_back(c);
            text.push_back(advance());
            while (!atEnd()) {
                char d = advance();
                text.push_back(d);
                if (d == '\n') break;
            }
            continue;
        }
        if (c == '/' && peek() == '*') {
            text.push_back(c);
            text.push_back(advance());
            while (!atEnd()) {
                char d = advance();
                text.push_back(d);
                if (d == '*' && peek() == '/') {
                    text.push_back(advance());
                    break;
                }
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            char quote = c;
            text.push_back(c);
            while (!atEnd()) {
                char d = advance();
                text.push_back(d);
                if (d == '\\') {
                    if (!atEnd()) text.push_back(advance());
                    continue;
                }
                if (d == quote) break;
            }
            continue;
        }
        if (c == '{') {
            depth++;
            text.push_back(c);
            continue;
        }
        if (c == '}') {
            depth--;
            if (depth == 0) break;
            text.push_back(c);
            continue;
        }
        text.push_back(c);
    }
    if (depth != 0)
        fail(line, col, "unterminated C function body; expected '}'");

    std::size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin != std::string::npos) {
        std::size_t end = text.find_last_not_of(" \t\r\n");
        text = text.substr(begin, end - begin + 1);
    } else {
        text.clear();
    }
    return make(Tok::CBody, text, line, col);
}

Token Lexer::lexInlineAsmBody(int line, int col) {
    if (peek() != '(')
        fail(line, col, "internal: inline assembly without '('");
    advance(); // opening '('
    int depth = 1;
    std::string text;
    while (!atEnd()) {
        char c = advance();
        if (c == '(') {
            depth++;
        } else if (c == ')') {
            depth--;
            if (depth == 0) break;
        }
        text.push_back(c);
    }
    if (depth != 0)
        fail(line, col, "unterminated inline assembly; expected ')'");

    std::size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        text.clear();
    } else {
        std::size_t end = text.find_last_not_of(" \t\r\n");
        text = text.substr(begin, end - begin + 1);
    }
    return make(Tok::InlineAsm, text, line, col);
}

uint32_t Lexer::lexEscape(int line, int col) {
    if (peek() != '\\') fail(line, col, "internal: escape without backslash");
    advance();
    if (atEnd()) fail(line, col, "unterminated escape sequence");
    char c = advance();
    switch (c) {
        case 'n': return '\n';
        case 't': return '\t';
        case 'r': return '\r';
        case '\\': return '\\';
        case '\'': return '\'';
        case '"': return '"';
        case '0': return 0;
        case 'a': return 7;
        case 'b': return 8;
        case 'f': return 12;
        case 'v': return 11;
        case 'x': {
            uint32_t value = 0;
            int digits = 0;
            while (digits < 2 && hexValue(peek()) >= 0) {
                value = value * 16 + static_cast<uint32_t>(hexValue(advance()));
                digits++;
            }
            if (digits == 0) fail(line, col, "\\x escape needs at least one hex digit");
            return value;
        }
        case 'u': {
            uint32_t value = 0;
            for (int i = 0; i < 4; ++i) {
                int d = hexValue(peek());
                if (d < 0) fail(line, col, "\\u escape needs exactly four hex digits");
                value = value * 16 + static_cast<uint32_t>(d);
                advance();
            }
            if (value >= 0xD800 && value <= 0xDFFF)
                fail(line, col, "\\u escape is a surrogate codepoint");
            return value;
        }
        default:
            fail(line, col, std::string("unknown escape sequence '\\") + c + "'");
    }
}

Token Lexer::lexString(bool wide, bool utf16) {
    int sl = line_, sc = col_;
    if (peek() != '"') fail(sl, sc, "internal: string without quote");
    advance(); // opening quote

    std::string bytes;
    std::vector<uint32_t> words;
    std::vector<uint16_t> utf16Words;

    while (true) {
        if (atEnd()) fail(sl, sc, "unterminated string literal");
        char c = peek();
        if (c == '"') {
            advance();
            break;
        }
        if (c == '\n') fail(sl, sc, "unterminated string literal (newline in string)");
        if (c == '\\') {
            uint32_t cp = lexEscape(line_, col_);
            if (wide) {
                words.push_back(cp);
            } else if (utf16) {
                if (cp <= 0xFFFF) {
                    utf16Words.push_back(static_cast<uint16_t>(cp));
                } else {
                    cp -= 0x10000;
                    utf16Words.push_back(static_cast<uint16_t>(0xD800 + (cp >> 10)));
                    utf16Words.push_back(static_cast<uint16_t>(0xDC00 + (cp & 0x3FF)));
                }
            } else {
                appendUtf8(bytes, cp);
            }
            continue;
        }
        if (wide || utf16) {
            // Decode UTF-8 source bytes into codepoints in wide literals.
            unsigned char uc = static_cast<unsigned char>(c);
            if (uc < 0x80) {
                advance();
                if (wide) words.push_back(uc);
                else utf16Words.push_back(uc);
                continue;
            }
            int extra = 0;
            uint32_t cp = 0;
            if ((uc & 0xE0) == 0xC0) { extra = 1; cp = uc & 0x1F; }
            else if ((uc & 0xF0) == 0xE0) { extra = 2; cp = uc & 0x0F; }
            else if ((uc & 0xF8) == 0xF0) { extra = 3; cp = uc & 0x07; }
            else fail(line_, col_, "invalid UTF-8 in literal");
            advance();
            for (int i = 0; i < extra; ++i) {
                unsigned char cc = static_cast<unsigned char>(peek());
                if ((cc & 0xC0) != 0x80) fail(line_, col_, "invalid UTF-8 in literal");
                cp = (cp << 6) | (cc & 0x3F);
                advance();
            }
            if (cp > 0x10FFFF) fail(sl, sc, "codepoint out of range");
            if (wide) {
                words.push_back(cp);
            } else {
                if (cp <= 0xFFFF) {
                    utf16Words.push_back(static_cast<uint16_t>(cp));
                } else {
                    cp -= 0x10000;
                    utf16Words.push_back(static_cast<uint16_t>(0xD800 + (cp >> 10)));
                    utf16Words.push_back(static_cast<uint16_t>(0xDC00 + (cp & 0x3FF)));
                }
            }
            continue;
        }
        advance();
        bytes.push_back(c);
    }

    Token t;
    t.line = sl;
    t.col = sc;
    if (wide) {
        t.kind = Tok::WStringLit;
        t.wval = std::move(words);
        t.text = "<wstring>";
    } else if (utf16) {
        t.kind = Tok::Utf16Lit;
        t.u16val = std::move(utf16Words);
        t.text = "<utf16 string>";
    } else {
        t.kind = Tok::StringLit;
        t.text = std::move(bytes);
    }
    return t;
}

Token Lexer::lexChar() {
    int sl = line_, sc = col_;
    if (peek() != '\'') fail(sl, sc, "internal: char without quote");
    advance();
    if (atEnd()) fail(sl, sc, "unterminated character literal");
    if (peek() == '\n') fail(sl, sc, "unterminated character literal");

    uint32_t cp;
    if (peek() == '\\') {
        cp = lexEscape(line_, col_);
    } else {
        cp = static_cast<unsigned char>(advance());
    }
    if (peek() != '\'') fail(sl, sc, "character literal must contain exactly one character");
    advance();
    if (cp > 255) fail(sl, sc, "character literal does not fit in a byte");
    Token t = make(Tok::CharLit, std::string(1, static_cast<char>(cp)), sl, sc);
    t.ival = static_cast<long long>(cp);
    return t;
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> tokens;
    while (true) {
        skipTrivia();
        int sl = line_, sc = col_;
        if (atEnd()) {
            tokens.push_back(make(Tok::Eof, "", sl, sc));
            return tokens;
        }

        if (pos_ + 8 <= src_.size() && src_.compare(pos_, 8, "<IMPORT>") == 0) {
            matchText("<IMPORT>");
            tokens.push_back(make(Tok::ImportTag, "<IMPORT>", sl, sc));
            continue;
        }

        auto readRawTag = [&](const char *tag, std::size_t tagLength,
                              Tok kind) -> bool {
            if (pos_ + tagLength > src_.size() ||
                src_.compare(pos_, tagLength, tag) != 0)
                return false;
            int tagLine = line_, tagCol = col_;
            for (std::size_t i = 0; i < tagLength; ++i) advance();
            std::size_t end = src_.find(tag, pos_);
            if (end == std::string::npos)
                fail(tagLine, tagCol,
                     std::string("unterminated ") + tag + " tag");
            std::string text = src_.substr(pos_, end - pos_);
            while (pos_ < end + tagLength) advance();
            std::size_t begin = text.find_first_not_of(" \t\r\n");
            if (begin == std::string::npos) {
                fail(tagLine, tagCol,
                     std::string("empty ") + tag + " value");
            }
            std::size_t last = text.find_last_not_of(" \t\r\n");
            text = text.substr(begin, last - begin + 1);
            tokens.push_back(make(kind, text, tagLine, tagCol));
            return true;
        };

        if (readRawTag("<C_IMPORT>", 10, Tok::CImport)) continue;
        if (readRawTag("<C_LIB>", 7, Tok::CLib)) continue;

        char c = peek();
        if (isIdentStart(c)) {
            if (c == 'L' && peek(1) == '"') {
                advance();
                tokens.push_back(lexString(true, false));
                continue;
            }
            if (c == 'u' && peek(1) == '"') {
                advance();
                tokens.push_back(lexString(false, true));
                continue;
            }
            Token identifier = lexIdentifier();
            if (identifier.text == "inline__asm__") {
                std::size_t savedPos = pos_;
                int savedLine = line_;
                int savedCol = col_;
                while (peek() == ' ' || peek() == '\t' || peek() == '\r' ||
                       peek() == '\n')
                    advance();
                if (peek() == '(') {
                    tokens.push_back(
                        lexInlineAsmBody(identifier.line, identifier.col));
                    continue;
                }
                pos_ = savedPos;
                line_ = savedLine;
                col_ = savedCol;
            }
            if (identifier.text == "__C__function") pendingCFunction_ = true;
            tokens.push_back(std::move(identifier));
            continue;
        }
        if (isdigit(static_cast<unsigned char>(c))) {
            tokens.push_back(lexNumber());
            continue;
        }
        if (c == '"') {
            tokens.push_back(lexString(false, false));
            continue;
        }
        if (c == '\'') {
            tokens.push_back(lexChar());
            continue;
        }

        switch (c) {
            case '(': advance(); tokens.push_back(make(Tok::LParen, "(", sl, sc)); continue;
            case ')': advance(); tokens.push_back(make(Tok::RParen, ")", sl, sc)); continue;
            case '{':
                if (pendingCFunction_) {
                    tokens.push_back(lexCBody(sl, sc));
                    pendingCFunction_ = false;
                    continue;
                }
                advance();
                tokens.push_back(make(Tok::LBrace, "{", sl, sc));
                continue;
            case '}': advance(); tokens.push_back(make(Tok::RBrace, "}", sl, sc)); continue;
            case '[': advance(); tokens.push_back(make(Tok::LBracket, "[", sl, sc)); continue;
            case ']': advance(); tokens.push_back(make(Tok::RBracket, "]", sl, sc)); continue;
            case ',': advance(); tokens.push_back(make(Tok::Comma, ",", sl, sc)); continue;
            case '.': advance(); tokens.push_back(make(Tok::Dot, ".", sl, sc)); continue;
            case ':': advance(); tokens.push_back(make(Tok::Colon, ":", sl, sc)); continue;
            case ';':
                advance();
                tokens.push_back(make(Tok::Semi, ";", sl, sc));
                pendingCFunction_ = false;
                continue;
            case '~': advance(); tokens.push_back(make(Tok::Tilde, "~", sl, sc)); continue;
            case '^': advance(); tokens.push_back(make(Tok::Caret, "^", sl, sc)); continue;
            case '+':
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::PlusEq, "+=", sl, sc)); }
                else tokens.push_back(make(Tok::Plus, "+", sl, sc));
                continue;
            case '-':
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::MinusEq, "-=", sl, sc)); }
                else tokens.push_back(make(Tok::Minus, "-", sl, sc));
                continue;
            case '*':
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::StarEq, "*=", sl, sc)); }
                else tokens.push_back(make(Tok::Star, "*", sl, sc));
                continue;
            case '/':
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::SlashEq, "/=", sl, sc)); }
                else tokens.push_back(make(Tok::Slash, "/", sl, sc));
                continue;
            case '%':
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::PercentEq, "%=", sl, sc)); }
                else tokens.push_back(make(Tok::Percent, "%", sl, sc));
                continue;
            case '=':
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::EqEq, "==", sl, sc)); }
                else tokens.push_back(make(Tok::Assign, "=", sl, sc));
                continue;
            case '!':
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::NotEq, "!=", sl, sc)); }
                else tokens.push_back(make(Tok::Bang, "!", sl, sc));
                continue;
            case '<':
                if (pos_ + 8 <= src_.size() && src_.compare(pos_, 8, "<IMPORT>") == 0) {
                    // Handled before the switch; defensive.
                    matchText("<IMPORT>");
                    tokens.push_back(make(Tok::ImportTag, "<IMPORT>", sl, sc));
                    continue;
                }
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::Le, "<=", sl, sc)); }
                else if (peek() == '<') { advance(); tokens.push_back(make(Tok::Shl, "<<", sl, sc)); }
                else tokens.push_back(make(Tok::Lt, "<", sl, sc));
                continue;
            case '>':
                advance();
                if (peek() == '=') { advance(); tokens.push_back(make(Tok::Ge, ">=", sl, sc)); }
                else if (peek() == '>') { advance(); tokens.push_back(make(Tok::Shr, ">>", sl, sc)); }
                else tokens.push_back(make(Tok::Gt, ">", sl, sc));
                continue;
            case '&':
                advance();
                if (peek() == '&') { advance(); tokens.push_back(make(Tok::AndAnd, "&&", sl, sc)); }
                else tokens.push_back(make(Tok::Amp, "&", sl, sc));
                continue;
            case '|':
                advance();
                if (peek() == '|') { advance(); tokens.push_back(make(Tok::OrOr, "||", sl, sc)); }
                else tokens.push_back(make(Tok::Pipe, "|", sl, sc));
                continue;
            default:
                fail(sl, sc, std::string("unexpected character '") + c + "'");
        }
    }
}

} // namespace paper

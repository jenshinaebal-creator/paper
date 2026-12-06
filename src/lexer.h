#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace paper {

enum class Tok {
    Eof,
    Ident,
    IntLit,
    FloatLit,
    StringLit,
    WStringLit,
    Utf16Lit,
    CharLit,
    ImportTag, // <IMPORT>
    InlineAsm, // inline__asm__(... raw text ...)
    CImport,   // <C_IMPORT>header<C_IMPORT>
    CLib,      // <C_LIB>name<C_LIB>
    CBody,     // raw C function body

    LParen,
    RParen,
    LBrace,
    RBrace,
    LBracket,
    RBracket,
    Comma,
    Colon,
    Semi,
    Star,
    Dot,

    Plus,
    Minus,
    Slash,
    Percent,
    Bang,
    Tilde,
    Amp,
    Pipe,
    Caret,
    Shl,
    Shr,

    Assign,
    PlusEq,
    MinusEq,
    StarEq,
    SlashEq,
    PercentEq,

    EqEq,
    NotEq,
    Lt,
    Gt,
    Le,
    Ge,
    AndAnd,
    OrOr
};

struct Token {
    Tok kind = Tok::Eof;
    std::string text;
    int line = 1;
    int col = 1;
    long long ival = 0;
    double fval = 0;
    std::vector<uint32_t> wval;
    std::vector<uint16_t> u16val;
};

class CompileError : public std::runtime_error {
public:
    int line;
    int col;
    CompileError(int line_, int col_, const std::string &message)
        : std::runtime_error(message), line(line_), col(col_) {}
};

class Lexer {
public:
    Lexer(std::string source, std::string filename);
    std::vector<Token> tokenize();

private:
    std::string src_;
    std::string file_;
    size_t pos_ = 0;
    int line_ = 1;
    int col_ = 1;
    bool pendingCFunction_ = false;

    char peek(size_t offset = 0) const;
    char advance();
    bool atEnd() const;
    bool matchText(const char *text);
    void skipTrivia();
    [[noreturn]] void fail(int line, int col, const std::string &message) const;

    Token make(Tok kind, std::string text, int line, int col) const;
    Token lexNumber();
    Token lexIdentifier();
    Token lexInlineAsmBody(int line, int col);
    Token lexCBody(int line, int col);
    Token lexString(bool wide, bool utf16);
    Token lexChar();
    uint32_t lexEscape(int line, int col);
};

} // namespace paper

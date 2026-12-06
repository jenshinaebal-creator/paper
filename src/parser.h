#pragma once

#include "ast.h"
#include "lexer.h"

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace paper {

class Parser {
public:
    Parser(std::vector<Token> tokens, std::string filename);

    std::shared_ptr<Program> parse();

private:
    std::vector<Token> tokens_;
    size_t pos_ = 0;
    std::string file_;
    int pendingTypeCloses_ = 0;
    std::set<std::string> structNames_;

    const Token &peek(size_t offset = 0) const;
    const Token &advanceToken();
    bool check(Tok kind) const;
    bool checkWord(const char *word) const;
    bool match(Tok kind);
    const Token &expect(Tok kind, const char *what);
    void expectStatementEnd(const char *what);
    [[noreturn]] void error(const Token &token, const std::string &message) const;

    static bool isTypeWord(const std::string &word);
    bool isTypeName(const std::string &word) const;
    bool looksLikeCast();
    TypePtr parseType();
    void expectTypeClose();
    static TypePtr typeFromWord(const std::string &word);

    void parseImport(Program &program);
    void parseCImport(Program &program);
    void parseCLib(Program &program);
    std::shared_ptr<ConstDecl> parseConst();
    std::shared_ptr<FunctionInfo> parseFunction();
    std::shared_ptr<FunctionInfo> parseCFunction();
    void parseStruct(Program &program, bool isClass);
    void scanTypeNames();
    std::shared_ptr<BlockStmt> parseBlock();
    StmtPtr parseStatement();
    StmtPtr parseVarDecl();
    StmtPtr parseIf();
    StmtPtr parseWhile();
    StmtPtr parseReturn();
    StmtPtr parseBreak();
    StmtPtr parseContinue();
    StmtPtr parseInlineAsm();
    StmtPtr parseExprStatement();

    ExprPtr parseExpression();
    ExprPtr parseAssignment();
    ExprPtr parseLogicalOr();
    ExprPtr parseLogicalAnd();
    ExprPtr parseBitwiseOr();
    ExprPtr parseBitwiseXor();
    ExprPtr parseBitwiseAnd();
    ExprPtr parseEquality();
    ExprPtr parseRelational();
    ExprPtr parseShift();
    ExprPtr parseAdditive();
    ExprPtr parseMultiplicative();
    ExprPtr parseUnary();
    ExprPtr parsePrimary();
    ExprPtr parsePostfix(ExprPtr expr);
    std::vector<ExprPtr> parseArguments();

    ExprPtr makeBinary(const std::string &op, ExprPtr lhs, ExprPtr rhs, const Token &at);
    ExprPtr makeUnary(const std::string &op, ExprPtr operand, const Token &at);
};

} // namespace paper

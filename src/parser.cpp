#include "parser.h"

#include <memory>

namespace paper {

Parser::Parser(std::vector<Token> tokens, std::string filename)
    : tokens_(std::move(tokens)), file_(std::move(filename)) {}

const Token &Parser::peek(size_t offset) const {
    size_t index = pos_ + offset;
    if (index >= tokens_.size()) return tokens_.back();
    return tokens_[index];
}

const Token &Parser::advanceToken() {
    const Token &t = peek();
    if (pos_ + 1 < tokens_.size()) pos_++;
    return t;
}

bool Parser::check(Tok kind) const { return peek().kind == kind; }

bool Parser::checkWord(const char *word) const {
    return peek().kind == Tok::Ident && peek().text == word;
}

bool Parser::match(Tok kind) {
    if (!check(kind)) return false;
    advanceToken();
    return true;
}

const Token &Parser::expect(Tok kind, const char *what) {
    if (!check(kind)) {
        std::string got = peek().kind == Tok::Eof ? "end of file" : "'" + peek().text + "'";
        error(peek(), std::string("expected ") + what + ", got " + got);
    }
    return advanceToken();
}

void Parser::error(const Token &token, const std::string &message) const {
    throw CompileError(token.line, token.col, message);
}

void Parser::expectStatementEnd(const char *what) {
    if (match(Tok::Semi)) return;
    // The reference examples use both `;`-terminated lines and plain lines.
    // A statement may end at a line boundary (the expression parser has already
    // stopped at a token that cannot continue it), at '}', or at EOF.
    if (check(Tok::RBrace) || check(Tok::Eof)) return;
    if (pos_ > 0 && tokens_[pos_ - 1].line < peek().line) return;
    std::string got = peek().kind == Tok::Eof ? "end of file" : "'" + peek().text + "'";
    error(peek(), std::string("expected ';' after ") + what + ", got " + got);
}

bool Parser::isTypeWord(const std::string &word) {
    return word == "void" || word == "bool" || word == "int" ||
           word == "int8" || word == "int16" || word == "int32" ||
           word == "int64" || word == "float" || word == "double" ||
           word == "string" || word == "wstring" || word == "strutf16" ||
           word == "char" || word == "dynamic" || word == "file" ||
           word == "bytes" || word == "Vector";
}

bool Parser::isTypeName(const std::string &word) const {
    return isTypeWord(word) || structNames_.count(word) != 0;
}

TypePtr Parser::typeFromWord(const std::string &word) {
    if (word == "void") return types::voidType();
    if (word == "bool") return types::boolType();
    if (word == "int" || word == "int64") return types::int64Type();
    if (word == "int8") return types::int8Type();
    if (word == "int16") return types::int16Type();
    if (word == "int32") return types::int32Type();
    if (word == "float") return types::float32Type();
    if (word == "double") return types::float64Type();
    if (word == "string") return types::stringType();
    if (word == "wstring") return types::wstringType();
    if (word == "strutf16") return types::utf16Type();
    if (word == "char") return types::charType();
    if (word == "dynamic") return types::dynamicType();
    if (word == "file") return types::fileType();
    if (word == "bytes") return types::bytesType();
    return nullptr;
}

bool Parser::looksLikeCast() {
    if (!(check(Tok::Ident) && isTypeName(peek().text))) return false;
    size_t saved = pos_;
    parseType();
    bool isCast = check(Tok::Colon);
    pos_ = saved;
    return isCast;
}

TypePtr Parser::parseType() {
    const Token &word = expect(Tok::Ident, "a type name");
    TypePtr type;
    if (word.text == "Vector") {
        expect(Tok::Lt, "'<' after 'Vector'");
        TypePtr element = parseType();
        if (element->kind == TypeKind::Void)
            error(word, "'Vector' element type cannot be void");
        expectTypeClose();
        type = types::vectorOf(element);
    } else {
        type = typeFromWord(word.text);
        // Anything that is not a builtin type is a struct/class name. The parser
        // cannot know every declaration yet, so it accepts any identifier here
        // and sema rejects names that were never declared.
        if (!type) type = types::structType(word.text);
    }
    while (match(Tok::Star)) type = types::pointerTo(type);
    return type;
}

void Parser::expectTypeClose() {
    // `Vector<Vector<int>>` lexes the final '>' pair as a single `>>` token.
    // Treat it as two closes without splicing the token vector (references
    // held by callers must stay valid).
    if (pendingTypeCloses_ > 0) {
        pendingTypeCloses_--;
        return;
    }
    if (check(Tok::Shr)) {
        Token &token = tokens_[pos_];
        token.kind = Tok::Gt;
        token.text = ">";
        pendingTypeCloses_ = 1;
        advanceToken();
        return;
    }
    expect(Tok::Gt, "'>' after Vector element type");
}

void Parser::parseImport(Program &program) {
    expect(Tok::ImportTag, "'<IMPORT>'");
    const Token &name = expect(Tok::Ident, "a library name");
    expect(Tok::ImportTag, "'<IMPORT>'");
    program.imports.push_back(ImportDecl{name.text, name.line, name.col});
}

void Parser::parseCImport(Program &program) {
    const Token &header = advanceToken();
    program.cImports.push_back(
        CImportDecl{header.text, header.line, header.col});
}

void Parser::parseCLib(Program &program) {
    const Token &name = advanceToken();
    program.cLibs.push_back(CLibDecl{name.text, name.line, name.col});
}

// `const int64 NAME = 123;` lives at top level, before or between functions.
// The initializer is a literal or a constant expression; sema evaluates it and
// inlines the value at every use.
std::shared_ptr<ConstDecl> Parser::parseConst() {
    const Token &start = advanceToken(); // const
    auto decl = std::make_shared<ConstDecl>();
    decl->line = start.line;
    decl->col = start.col;
    decl->type = parseType();
    const Token &name = expect(Tok::Ident, "a constant name");
    decl->name = name.text;
    expect(Tok::Assign, "'=' after the constant name");
    decl->init = parseExpression();
    expectStatementEnd("constant declaration");
    return decl;
}

std::shared_ptr<FunctionInfo> Parser::parseFunction() {
    const Token &start = expect(Tok::Ident, "'function'");
    expect(Tok::Lt, "'<' after 'function'");
    TypePtr ret = parseType();
    expectTypeClose();
    const Token &name = expect(Tok::Ident, "a function name");
    expect(Tok::LParen, "'(' after function name");

    std::vector<Param> params;
    if (!check(Tok::RParen)) {
        while (true) {
            TypePtr type = parseType();
            expect(Tok::Colon, "':' after parameter type");
            const Token &pname = expect(Tok::Ident, "a parameter name");
            params.push_back(Param{type, pname.text, nullptr});
            if (!match(Tok::Comma)) break;
        }
    }
    expect(Tok::RParen, "')' after parameter list");

    auto block = parseBlock();
    match(Tok::Semi); // the spec's `};` terminator is optional

    auto fn = std::make_shared<FunctionInfo>();
    fn->name = name.text;
    fn->ret = ret;
    fn->params = std::move(params);
    fn->body = block;
    fn->line = start.line;
    fn->col = start.col;
    return fn;
}

std::shared_ptr<FunctionInfo> Parser::parseCFunction() {
    const Token &start = advanceToken(); // __C__function
    expect(Tok::Lt, "'<' after '__C__function'");
    TypePtr ret = parseType();
    expectTypeClose();
    const Token &name = expect(Tok::Ident, "a C function name");
    expect(Tok::LParen, "'(' after C function name");

    std::vector<Param> params;
    if (!check(Tok::RParen)) {
        while (true) {
            TypePtr type = parseType();
            expect(Tok::Colon, "':' after C parameter type");
            const Token &pname = expect(Tok::Ident, "a C parameter name");
            params.push_back(Param{type, pname.text, nullptr});
            if (!match(Tok::Comma)) break;
        }
    }
    expect(Tok::RParen, "')' after C parameter list");

    auto fn = std::make_shared<FunctionInfo>();
    fn->name = name.text;
    fn->ret = ret;
    fn->params = std::move(params);
    fn->line = start.line;
    fn->col = start.col;
    fn->isC = true;

    if (check(Tok::CBody)) {
        const Token &body = advanceToken();
        fn->hasCBody = true;
        fn->cBody = body.text;
        match(Tok::Semi); // optional `;` after a C definition
    } else {
        expect(Tok::Semi, "';' after C function declaration");
    }
    return fn;
}

// Structs and classes are the same declaration; they differ only in the default
// member visibility (public for struct, private for class) and in whether
// `T.member` may be reached from outside a method.
void Parser::parseStruct(Program &program, bool isClass) {
    const Token &start = advanceToken(); // struct / class
    const Token &name = expect(Tok::Ident, "a struct or class name");
    if (isTypeWord(name.text))
        error(name, "'" + name.text + "' is a builtin type name");
    match(Tok::Assign); // `struct Mouse = {` is accepted
    expect(Tok::LBrace, "'{' after the struct or class name");

    auto info = std::make_shared<StructInfo>();
    info->name = name.text;
    info->isClass = isClass;
    info->line = start.line;
    info->col = start.col;

    bool isPrivate = isClass; // class defaults to private, struct to public
    while (!check(Tok::RBrace)) {
        if (check(Tok::Eof)) error(peek(), "unterminated struct; expected '}'");
        if (match(Tok::Semi)) continue;
        if (checkWord("public")) {
            advanceToken();
            isPrivate = false;
            match(Tok::Colon);
            continue;
        }
        if (checkWord("private")) {
            advanceToken();
            isPrivate = true;
            match(Tok::Colon);
            continue;
        }
        if (checkWord("function")) {
            auto fn = parseFunction();
            fn->owner = info->name;
            fn->isMethod = true;
            fn->isPrivate = isPrivate;
            fn->line = fn->line ? fn->line : start.line;
            program.functions.push_back(fn);
            continue;
        }
        FieldInfo field;
        field.type = parseType();
        const Token &fname = expect(Tok::Ident, "a field name");
        field.name = fname.text;
        field.isPrivate = isPrivate;
        field.line = fname.line;
        field.col = fname.col;
        if (match(Tok::Assign)) field.init = parseExpression();
        expectStatementEnd("field declaration");
        for (const auto &existing : info->fields) {
            if (existing.name == field.name)
                error(fname, "duplicate field '" + field.name + "'");
        }
        info->fields.push_back(field);
    }
    expect(Tok::RBrace, "'}' after struct body");
    match(Tok::Semi);

    for (const auto &existing : program.structs) {
        if (existing->name == info->name)
            error(name, "duplicate struct '" + info->name + "'");
    }
    program.structs.push_back(info);
    structNames_.insert(info->name);
}

// Variable declarations can start with a struct name, and a function may be
// declared before the struct it uses. Scanning the type names up front keeps
// statement dispatch from needing the declaration order.
void Parser::scanTypeNames() {
    for (size_t i = 0; i + 1 < tokens_.size(); ++i) {
        if (tokens_[i].kind != Tok::Ident) continue;
        if (tokens_[i].text != "struct" && tokens_[i].text != "class") continue;
        if (tokens_[i + 1].kind == Tok::Ident)
            structNames_.insert(tokens_[i + 1].text);
    }
}

std::shared_ptr<BlockStmt> Parser::parseBlock() {    const Token &open = expect(Tok::LBrace, "'{'");
    auto block = std::make_shared<BlockStmt>();
    block->line = open.line;
    block->col = open.col;
    while (!check(Tok::RBrace)) {
        if (check(Tok::Eof)) error(peek(), "unterminated block; expected '}'");
        if (match(Tok::Semi)) continue;
        pendingTypeCloses_ = 0;
        block->stmts.push_back(parseStatement());
    }
    expect(Tok::RBrace, "'}'");
    return block;
}

StmtPtr Parser::parseStatement() {
    if (check(Tok::LBrace)) return parseBlock();
    if (check(Tok::InlineAsm)) return parseInlineAsm();
    if (check(Tok::Ident)) {
        const std::string &word = peek().text;
        if (word == "if") return parseIf();
        if (word == "while") return parseWhile();
        if (word == "return") return parseReturn();
        if (word == "break") return parseBreak();
        if (word == "continue") return parseContinue();
        if (isTypeName(word) &&
            !(word == "file" && peek(1).kind == Tok::Dot))
            return parseVarDecl();
        // `Name Name` is never a valid expression, so it is a declaration even
        // when the type is not declared yet; sema reports the unknown type.
        if (peek(1).kind == Tok::Ident) return parseVarDecl();
    }
    return parseExprStatement();
}

StmtPtr Parser::parseVarDecl() {
    const Token &start = peek();
    TypePtr type = parseType();
    if (match(Tok::Colon)) {
        // TYPE: name = value;
    }
    const Token &name = expect(Tok::Ident, "a variable name");
    auto decl = std::make_shared<VarDeclStmt>();
    decl->line = start.line;
    decl->col = start.col;
    decl->declared = type;
    decl->name = name.text;
    if (match(Tok::Assign)) decl->init = parseExpression();
    expectStatementEnd("variable declaration");
    return decl;
}

StmtPtr Parser::parseIf() {
    const Token &start = advanceToken(); // if
    expect(Tok::LParen, "'(' after 'if'");
    ExprPtr cond = parseExpression();
    expect(Tok::RParen, "')' after if condition");

    auto stmt = std::make_shared<IfStmt>();
    stmt->line = start.line;
    stmt->col = start.col;
    stmt->cond = std::move(cond);
    stmt->thenBranch = parseStatement();
    if (checkWord("else")) {
        advanceToken();
        stmt->elseBranch = parseStatement();
    }
    return stmt;
}

StmtPtr Parser::parseWhile() {
    const Token &start = advanceToken(); // while
    expect(Tok::LParen, "'(' after 'while'");
    ExprPtr cond = parseExpression();
    expect(Tok::RParen, "')' after while condition");

    auto stmt = std::make_shared<WhileStmt>();
    stmt->line = start.line;
    stmt->col = start.col;
    stmt->cond = std::move(cond);
    stmt->body = parseStatement();
    return stmt;
}

StmtPtr Parser::parseReturn() {
    const Token &start = advanceToken(); // return
    auto stmt = std::make_shared<ReturnStmt>();
    stmt->line = start.line;
    stmt->col = start.col;

    if (check(Tok::Ident) && isTypeWord(peek().text) && looksLikeCast()) {
        stmt->annotation = parseType();
        expect(Tok::Colon, "':' after return type");
        ExprPtr value = parseExpression();
        auto cast = std::make_shared<Expr>(Expr::Kind::Cast);
        cast->line = start.line;
        cast->col = start.col;
        cast->castType = stmt->annotation;
        cast->a = value;
        stmt->value = cast;
    } else if (!check(Tok::Semi) && !check(Tok::RBrace) && !check(Tok::Eof)) {
        stmt->value = parseExpression();
    }
    expectStatementEnd("return statement");
    return stmt;
}

StmtPtr Parser::parseBreak() {
    const Token &start = advanceToken();
    expectStatementEnd("'break'");
    auto stmt = std::make_shared<BreakStmt>();
    stmt->line = start.line;
    stmt->col = start.col;
    return stmt;
}

StmtPtr Parser::parseContinue() {
    const Token &start = advanceToken();
    expectStatementEnd("'continue'");
    auto stmt = std::make_shared<ContinueStmt>();
    stmt->line = start.line;
    stmt->col = start.col;
    return stmt;
}

StmtPtr Parser::parseInlineAsm() {
    const Token &start = advanceToken();
    auto stmt = std::make_shared<InlineAsmStmt>();
    stmt->line = start.line;
    stmt->col = start.col;
    stmt->text = start.text;
    expectStatementEnd("inline assembly");
    return stmt;
}

StmtPtr Parser::parseExprStatement() {
    const Token &start = peek();
    ExprPtr expr = parseExpression();
    expectStatementEnd("expression");
    auto stmt = std::make_shared<ExprStmt>();
    stmt->line = start.line;
    stmt->col = start.col;
    stmt->expr = std::move(expr);
    return stmt;
}

ExprPtr Parser::makeBinary(const std::string &op, ExprPtr lhs, ExprPtr rhs,
                           const Token &at) {
    auto e = std::make_shared<Expr>(Expr::Kind::Binary);
    e->line = at.line;
    e->col = at.col;
    e->op = op;
    e->a = std::move(lhs);
    e->b = std::move(rhs);
    return e;
}

ExprPtr Parser::makeUnary(const std::string &op, ExprPtr operand, const Token &at) {
    auto e = std::make_shared<Expr>(Expr::Kind::Unary);
    e->line = at.line;
    e->col = at.col;
    e->op = op;
    e->a = std::move(operand);
    return e;
}

ExprPtr Parser::parseExpression() { return parseAssignment(); }

ExprPtr Parser::parseAssignment() {
    ExprPtr lhs = parseLogicalOr();
    Tok kind = peek().kind;
    std::string op;
    if (kind == Tok::Assign) op = "=";
    else if (kind == Tok::PlusEq) op = "+=";
    else if (kind == Tok::MinusEq) op = "-=";
    else if (kind == Tok::StarEq) op = "*=";
    else if (kind == Tok::SlashEq) op = "/=";
    else if (kind == Tok::PercentEq) op = "%=";
    else return lhs;

    const Token &at = peek();
    if (lhs->kind != Expr::Kind::Var && lhs->kind != Expr::Kind::Index &&
        lhs->kind != Expr::Kind::Member)
        error(at, "assignment target must be a variable, a field or a Vector element");
    advanceToken();
    ExprPtr rhs = parseAssignment();

    auto assign = std::make_shared<Expr>(Expr::Kind::Assign);
    assign->line = at.line;
    assign->col = at.col;
    assign->op = op;
    assign->a = lhs;
    assign->b = rhs;
    return assign;
}

ExprPtr Parser::parseLogicalOr() {
    ExprPtr lhs = parseLogicalAnd();
    while (check(Tok::OrOr)) {
        const Token &at = advanceToken();
        ExprPtr rhs = parseLogicalAnd();
        lhs = makeBinary("||", lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseLogicalAnd() {
    ExprPtr lhs = parseBitwiseOr();
    while (check(Tok::AndAnd)) {
        const Token &at = advanceToken();
        ExprPtr rhs = parseBitwiseOr();
        lhs = makeBinary("&&", lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseBitwiseOr() {
    ExprPtr lhs = parseBitwiseXor();
    while (check(Tok::Pipe)) {
        const Token &at = advanceToken();
        ExprPtr rhs = parseBitwiseXor();
        lhs = makeBinary("|", lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseBitwiseXor() {
    ExprPtr lhs = parseBitwiseAnd();
    while (check(Tok::Caret)) {
        const Token &at = advanceToken();
        ExprPtr rhs = parseBitwiseAnd();
        lhs = makeBinary("^", lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseBitwiseAnd() {
    ExprPtr lhs = parseEquality();
    while (check(Tok::Amp)) {
        const Token &at = advanceToken();
        ExprPtr rhs = parseEquality();
        lhs = makeBinary("&", lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseEquality() {
    ExprPtr lhs = parseRelational();
    while (check(Tok::EqEq) || check(Tok::NotEq)) {
        const Token &at = advanceToken();
        ExprPtr rhs = parseRelational();
        lhs = makeBinary(at.kind == Tok::EqEq ? "==" : "!=", lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseRelational() {
    ExprPtr lhs = parseShift();
    while (check(Tok::Lt) || check(Tok::Gt) || check(Tok::Le) || check(Tok::Ge)) {
        const Token &at = advanceToken();
        std::string op = at.text;
        ExprPtr rhs = parseShift();
        lhs = makeBinary(op, lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseShift() {
    ExprPtr lhs = parseAdditive();
    while (check(Tok::Shl) || check(Tok::Shr)) {
        const Token &at = advanceToken();
        ExprPtr rhs = parseAdditive();
        lhs = makeBinary(at.kind == Tok::Shl ? "<<" : ">>", lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseAdditive() {
    ExprPtr lhs = parseMultiplicative();
    while (check(Tok::Plus) || check(Tok::Minus)) {
        const Token &at = advanceToken();
        ExprPtr rhs = parseMultiplicative();
        lhs = makeBinary(at.kind == Tok::Plus ? "+" : "-", lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseMultiplicative() {
    ExprPtr lhs = parseUnary();
    while (check(Tok::Star) || check(Tok::Slash) || check(Tok::Percent)) {
        const Token &at = advanceToken();
        std::string op = at.text;
        ExprPtr rhs = parseUnary();
        lhs = makeBinary(op, lhs, rhs, at);
    }
    return lhs;
}

ExprPtr Parser::parseUnary() {
    if (check(Tok::Bang)) {
        const Token &at = advanceToken();
        return makeUnary("!", parseUnary(), at);
    }
    if (check(Tok::Minus)) {
        const Token &at = advanceToken();
        return makeUnary("-", parseUnary(), at);
    }
    if (check(Tok::Plus)) {
        const Token &at = advanceToken();
        return makeUnary("+", parseUnary(), at);
    }
    if (check(Tok::Tilde)) {
        const Token &at = advanceToken();
        return makeUnary("~", parseUnary(), at);
    }
    if (check(Tok::Ident) && isTypeWord(peek().text) && looksLikeCast()) {
        const Token &at = peek();
        TypePtr type = parseType();
        expect(Tok::Colon, "':' after cast type");
        auto cast = std::make_shared<Expr>(Expr::Kind::Cast);
        cast->line = at.line;
        cast->col = at.col;
        cast->castType = type;
        cast->a = parseUnary();
        return cast;
    }
    return parsePrimary();
}

ExprPtr Parser::parsePrimary() {
    const Token &token = peek();
    ExprPtr atom;

    if (token.kind == Tok::IntLit) {
        advanceToken();
        auto e = std::make_shared<Expr>(Expr::Kind::IntLit);
        e->line = token.line;
        e->col = token.col;
        e->ival = token.ival;
        atom = e;
    } else if (token.kind == Tok::FloatLit) {
        advanceToken();
        auto e = std::make_shared<Expr>(Expr::Kind::FloatLit);
        e->line = token.line;
        e->col = token.col;
        e->fval = token.fval;
        atom = e;
    } else if (token.kind == Tok::StringLit) {
        advanceToken();
        auto e = std::make_shared<Expr>(Expr::Kind::StringLit);
        e->line = token.line;
        e->col = token.col;
        e->sval = token.text;
        atom = e;
    } else if (token.kind == Tok::WStringLit) {
        advanceToken();
        auto e = std::make_shared<Expr>(Expr::Kind::WStringLit);
        e->line = token.line;
        e->col = token.col;
        e->wval = token.wval;
        atom = e;
    } else if (token.kind == Tok::Utf16Lit) {
        advanceToken();
        auto e = std::make_shared<Expr>(Expr::Kind::Utf16Lit);
        e->line = token.line;
        e->col = token.col;
        e->u16val = token.u16val;
        atom = e;
    } else if (token.kind == Tok::CharLit) {
        advanceToken();
        auto e = std::make_shared<Expr>(Expr::Kind::CharLit);
        e->line = token.line;
        e->col = token.col;
        e->ival = token.ival;
        atom = e;
    } else if (token.kind == Tok::Ident) {
        advanceToken();
        if (token.text == "true" || token.text == "false") {
            auto e = std::make_shared<Expr>(Expr::Kind::BoolLit);
            e->line = token.line;
            e->col = token.col;
            e->bval = token.text == "true";
            atom = e;
        } else {
            auto e = std::make_shared<Expr>(Expr::Kind::Var);
            e->line = token.line;
            e->col = token.col;
            e->name = token.text;
            if (check(Tok::LParen)) {
                auto call = std::make_shared<Expr>(Expr::Kind::Call);
                call->line = token.line;
                call->col = token.col;
                call->name = token.text;
                advanceToken(); // (
                call->args = parseArguments();
                atom = call;
            } else {
                atom = e;
            }
        }
    } else if (token.kind == Tok::LParen) {
        advanceToken();
        atom = parseExpression();
        expect(Tok::RParen, "')' after expression");
    } else {
        std::string got =
            token.kind == Tok::Eof ? "end of file" : "'" + token.text + "'";
        error(token, "expected an expression, got " + got);
    }

    return parsePostfix(std::move(atom));
}

ExprPtr Parser::parsePostfix(ExprPtr expr) {
    for (;;) {
        if (match(Tok::Dot)) {
            const Token &name = expect(Tok::Ident, "a field or method name");
            if (!check(Tok::LParen)) {
                auto member = std::make_shared<Expr>(Expr::Kind::Member);
                member->line = name.line;
                member->col = name.col;
                member->name = name.text;
                member->a = std::move(expr);
                expr = member;
                continue;
            }
            auto call = std::make_shared<Expr>(Expr::Kind::Call);
            call->line = name.line;
            call->col = name.col;
            call->name = name.text;
            call->receiver = std::move(expr);
            expect(Tok::LParen, "'(' after method name");
            call->args = parseArguments();
            expr = call;
            continue;
        }
        if (match(Tok::LBracket)) {
            const Token &open = tokens_[pos_ - 1];
            auto index = std::make_shared<Expr>(Expr::Kind::Index);
            index->line = open.line;
            index->col = open.col;
            index->a = std::move(expr);
            index->b = parseExpression();
            expect(Tok::RBracket, "']' after Vector index");
            expr = index;
            continue;
        }
        break;
    }
    return expr;
}

std::vector<ExprPtr> Parser::parseArguments() {
    std::vector<ExprPtr> args;
    if (check(Tok::RParen)) {
        advanceToken();
        return args;
    }
    while (true) {
        args.push_back(parseExpression());
        if (match(Tok::Comma)) continue;
        expect(Tok::RParen, "')' after arguments");
        break;
    }
    return args;
}

std::shared_ptr<Program> Parser::parse() {
    auto program = std::make_shared<Program>();
    scanTypeNames();
    while (!check(Tok::Eof)) {
        pendingTypeCloses_ = 0;
        if (check(Tok::Semi)) {
            advanceToken();
            continue;
        }
        if (check(Tok::ImportTag)) {
            parseImport(*program);
            continue;
        }
        if (check(Tok::CImport)) {
            parseCImport(*program);
            continue;
        }
        if (check(Tok::CLib)) {
            parseCLib(*program);
            continue;
        }
        if (checkWord("function")) {
            program->functions.push_back(parseFunction());
            continue;
        }
        if (checkWord("const")) {
            program->consts.push_back(parseConst());
            continue;
        }
        if (checkWord("__C__function")) {
            program->functions.push_back(parseCFunction());
            continue;
        }
        if (checkWord("struct")) {
            parseStruct(*program, false);
            continue;
        }
        if (checkWord("class")) {
            parseStruct(*program, true);
            continue;
        }
        error(peek(),
              "top-level statements are not allowed; put executable code inside "
              "'function<int> main(...)'");
    }
    return program;
}

} // namespace paper

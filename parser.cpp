/* ================================================================
   parser.cpp -- Recursive-descent parser and Intermediate Code
   Generator (ICG) for C--.
   Each function implements one nonterminal of the LL(1) grammar
   and emits Three-Address Code (TAC) while populating the
   Symbol Table (including functions, parameters, return values,
   and variable initializations).
   ================================================================ */

#include "parser.h"
#include <iostream>
#include <fstream>
#include <iomanip>
#include <cstdlib>
#include <cctype>

using namespace std;

Parser::Parser(Lexer& lexerRef)
    : lex(lexerRef), nextAddress(0), tempCount(0), labelCount(0), currentScope("global")
{
    advance();  // prime the one-token lookahead
}

void Parser::advance() {
    cur = lex.getNextToken();
}

void Parser::match(TokenType expected) {
    if (cur.type == expected) {
        advance();
    }
    else {
        error("expected " + tokenTypeName(expected) +
            " but found " + tokenTypeName(cur.type) +
            " ('" + cur.lexeme + "')");
    }
}

void Parser::error(const string& msg) {
    cerr << "Syntax error (line " << cur.line << "): " << msg << endl;
    exit(1);
}

// ---------------- Symbol Table & TAC Helpers ----------------

bool Parser::isLiteralValue(const string& s) {
    if (s.empty()) return false;
    if (s[0] == '\'') return true;
    if (isdigit(static_cast<unsigned char>(s[0]))) return true;
    if (s[0] == '-' && s.size() > 1 && isdigit(static_cast<unsigned char>(s[1]))) return true;
    return false;
}

int Parser::findSymbol(const string& name) const {
    for (int idx = 0; idx < (int)symbolTable.size(); idx++) {
        if (symbolTable[idx].name == name)
            return idx;
    }
    return -1;
}

void Parser::addSymbol(const string& name, const string& type, const string& initVal) {
    int existing = findSymbol(name);
    if (existing != -1) {
        if (!initVal.empty() &&
            (symbolTable[existing].initialValue == "0" || symbolTable[existing].initialValue == "'\\0'")) {
            symbolTable[existing].initialValue = initVal;
        }
        return; // already in symbol table
    }

    SymbolEntry entry;
    entry.name = name;
    entry.type = type;
    entry.scope = currentScope;

    if (type == "int") {
        entry.address = nextAddress;
        entry.initialValue = initVal.empty() ? "0" : initVal;
        nextAddress += 4;
    }
    else if (type == "char") {
        entry.address = nextAddress;
        entry.initialValue = initVal.empty() ? "'\\0'" : initVal;
        nextAddress += 1;
    }
    else {
        // Function identifier (e.g. "func (int)")
        entry.address = nextAddress;
        entry.initialValue = initVal.empty() ? "-" : initVal;
        entry.scope = "global";
    }

    symbolTable.push_back(entry);
}

string Parser::newTemp(const string& type, const string& initVal) {
    tempCount++;
    string tName = "t" + to_string(tempCount);
    addSymbol(tName, type, initVal);
    return tName;
}

string Parser::newLabel() {
    labelCount++;
    return "L" + to_string(labelCount);
}

void Parser::emit(const string& code) {
    tac.push_back("    " + code);
}

void Parser::emitLabel(const string& label) {
    tac.push_back(label + ":");
}

void Parser::writeTAC(const string& fileName) const {
    ofstream fout(fileName.c_str());
    if (!fout) {
        cerr << "Cannot open output file: " << fileName << endl;
        return;
    }
    fout << "==========================================================" << endl;
    fout << "                 THREE-ADDRESS CODE (TAC)                 " << endl;
    fout << "==========================================================" << endl;
    for (size_t k = 0; k < tac.size(); k++) {
        fout << setw(3) << (k + 1) << " | " << tac[k] << endl;
    }
    fout << "==========================================================" << endl;
    fout.close();
}

void Parser::writeSymbolTable(const string& fileName) const {
    ofstream fout(fileName.c_str());
    if (!fout) {
        cerr << "Cannot open output file: " << fileName << endl;
        return;
    }
    fout << "==================================================================" << endl;
    fout << "                           SYMBOL TABLE                           " << endl;
    fout << "==================================================================" << endl;
    fout << left
         << setw(18) << "Name"
         << setw(16) << "Type"
         << setw(14) << "Address"
         << setw(16) << "Initial Value" << endl;
    fout << "------------------------------------------------------------------" << endl;
    for (size_t k = 0; k < symbolTable.size(); k++) {
        fout << left
             << setw(18) << symbolTable[k].name
             << setw(16) << symbolTable[k].type
             << setw(14) << symbolTable[k].address
             << setw(16) << symbolTable[k].initialValue << endl;
    }
    fout << "==================================================================" << endl;
    fout.close();
}

void Parser::printTAC() const {
    cout << "\n==========================================================" << endl;
    cout << "                 THREE-ADDRESS CODE (TAC)                 " << endl;
    cout << "==========================================================" << endl;
    for (size_t k = 0; k < tac.size(); k++) {
        cout << setw(3) << (k + 1) << " | " << tac[k] << endl;
    }
    cout << "==========================================================" << endl;
}

void Parser::printSymbolTable() const {
    cout << "\n==================================================================" << endl;
    cout << "                           SYMBOL TABLE                           " << endl;
    cout << "==================================================================" << endl;
    cout << left
         << setw(18) << "Name"
         << setw(16) << "Type"
         << setw(14) << "Address"
         << setw(16) << "Initial Value" << endl;
    cout << "------------------------------------------------------------------" << endl;
    for (size_t k = 0; k < symbolTable.size(); k++) {
        cout << left
             << setw(18) << symbolTable[k].name
             << setw(16) << symbolTable[k].type
             << setw(14) << symbolTable[k].address
             << setw(16) << symbolTable[k].initialValue << endl;
    }
    cout << "==================================================================" << endl;
}

// ---------------- Token Classification Helpers ----------------

bool Parser::isRelop(TokenType t) const {
    return t == TokenType::LT || t == TokenType::LE ||
        t == TokenType::GT || t == TokenType::GE || t == TokenType::EQ;
}
bool Parser::isAddop(TokenType t) const {
    return t == TokenType::PLUS || t == TokenType::MINUS;
}
bool Parser::isMulop(TokenType t) const {
    return t == TokenType::STAR || t == TokenType::SLASH;
}
bool Parser::isTypeStart(TokenType t) const {
    return t == TokenType::KW_INT || t == TokenType::KW_CHAR;
}

// ---------------- Recursive-Descent Grammar + ICG ----------------

// Program -> DeclList
void Parser::parseProgram() {
    parseDeclList();
    if (cur.type != TokenType::TOK_EOF)
        error("unexpected token after end of program");
}

// DeclList -> Decl DeclList | eps     [FIRST(Decl) = { int, char }]
void Parser::parseDeclList() {
    while (isTypeStart(cur.type))
        parseDecl();
}

// Decl -> Type id Decl'
void Parser::parseDecl() {
    string type = parseType();
    string idName = cur.lexeme;
    match(TokenType::ID);
    parseDeclPrime(type, idName);
}

// Decl' -> ';' | '=' Expr ';' | '(' ParamList ')' Block
void Parser::parseDeclPrime(const string& type, const string& idName) {
    if (cur.type == TokenType::SEMI) {
        match(TokenType::SEMI);                 // uninitialized global variable
        addSymbol(idName, type);
    }
    else if (cur.type == TokenType::ASSIGN) {
        match(TokenType::ASSIGN);               // initialized global variable
        addSymbol(idName, type);
        string exprPlace = parseExpr();
        match(TokenType::SEMI);
        int idx = findSymbol(idName);
        if (idx != -1 && isLiteralValue(exprPlace)) {
            symbolTable[idx].initialValue = exprPlace;
        }
        emit(idName + " = " + exprPlace);
    }
    else if (cur.type == TokenType::LPAREN) {
        match(TokenType::LPAREN);
        addSymbol(idName, "func (" + type + ")", "-");
        string prevScope = currentScope;
        currentScope = idName;
        emitLabel("func " + idName);
        parseParamList();
        match(TokenType::RPAREN);
        parseBlock();                           // function declaration
        emit("endfunc " + idName);
        currentScope = prevScope;
    }
    else {
        error("expected ';', '=' or '(' after identifier in declaration");
    }
}

// ParamList -> Type id ParamListTail | eps
void Parser::parseParamList() {
    if (isTypeStart(cur.type)) {
        string pType = parseType();
        string pName = cur.lexeme;
        match(TokenType::ID);
        addSymbol(pName, pType);
        emit("param_in " + pName);
        parseParamListTail();
    }
}

// ParamListTail -> ',' Type id ParamListTail | eps
void Parser::parseParamListTail() {
    while (cur.type == TokenType::COMMA) {
        match(TokenType::COMMA);
        string pType = parseType();
        string pName = cur.lexeme;
        match(TokenType::ID);
        addSymbol(pName, pType);
        emit("param_in " + pName);
    }
}

// Type -> 'int' | 'char'
string Parser::parseType() {
    if (cur.type == TokenType::KW_INT) {
        match(TokenType::KW_INT);
        return "int";
    }
    else if (cur.type == TokenType::KW_CHAR) {
        match(TokenType::KW_CHAR);
        return "char";
    }
    else {
        error("expected type 'int' or 'char'");
    }
}

// Block -> '{' StmtList '}'
void Parser::parseBlock() {
    match(TokenType::LBRACE);
    parseStmtList();
    match(TokenType::RBRACE);
}

// StmtList -> Stmt StmtList | eps   [FIRST(Stmt) = {int,char,id,if,while,in,out,return}]
void Parser::parseStmtList() {
    while (isTypeStart(cur.type) ||
        cur.type == TokenType::ID ||
        cur.type == TokenType::KW_IF ||
        cur.type == TokenType::KW_WHILE ||
        cur.type == TokenType::KW_IN ||
        cur.type == TokenType::KW_OUT ||
        cur.type == TokenType::KW_RETURN)
    {
        parseStmt();
    }
}

// Stmt -> Type id VarDeclTail
//       | id IdStmtTail
//       | 'if' '(' Expr ')' Block ElsePart
//       | 'while' '(' Expr ')' Block
//       | 'in' id ';'
//       | 'out' id ';'
//       | 'return' Expr ';'
void Parser::parseStmt() {
    if (isTypeStart(cur.type)) {
        string type = parseType();
        string idName = cur.lexeme;
        match(TokenType::ID);
        parseVarDeclTail(type, idName);
    }
    else if (cur.type == TokenType::ID) {
        string idName = cur.lexeme;
        match(TokenType::ID);
        parseIdStmtTail(idName);
    }
    else if (cur.type == TokenType::KW_IF) {
        match(TokenType::KW_IF);
        match(TokenType::LPAREN);
        string condPlace = parseExpr();
        match(TokenType::RPAREN);

        string trueLabel = newLabel();
        string falseLabel = newLabel();

        emit("if " + condPlace + " goto " + trueLabel);
        emit("goto " + falseLabel);
        emitLabel(trueLabel);

        parseBlock();
        parseElsePart(falseLabel);
    }
    else if (cur.type == TokenType::KW_WHILE) {
        match(TokenType::KW_WHILE);
        string startLabel = newLabel();
        emitLabel(startLabel);

        match(TokenType::LPAREN);
        string condPlace = parseExpr();
        match(TokenType::RPAREN);

        string bodyLabel = newLabel();
        string exitLabel = newLabel();

        emit("if " + condPlace + " goto " + bodyLabel);
        emit("goto " + exitLabel);
        emitLabel(bodyLabel);

        parseBlock();

        emit("goto " + startLabel);
        emitLabel(exitLabel);
    }
    else if (cur.type == TokenType::KW_IN) {
        match(TokenType::KW_IN);
        string idName = cur.lexeme;
        match(TokenType::ID);
        if (findSymbol(idName) == -1) {
            addSymbol(idName, "int");
        }
        match(TokenType::SEMI);
        emit("in " + idName);
    }
    else if (cur.type == TokenType::KW_OUT) {
        match(TokenType::KW_OUT);
        string idName = cur.lexeme;
        match(TokenType::ID);
        if (findSymbol(idName) == -1) {
            addSymbol(idName, "int");
        }
        match(TokenType::SEMI);
        emit("out " + idName);
    }
    else if (cur.type == TokenType::KW_RETURN) {
        match(TokenType::KW_RETURN);
        string exprPlace = parseExpr();
        match(TokenType::SEMI);
        emit("return " + exprPlace);
    }
    else {
        error("expected a statement");
    }
}

// VarDeclTail -> ';' | '=' Expr ';'
void Parser::parseVarDeclTail(const string& type, const string& idName) {
    if (cur.type == TokenType::SEMI) {
        match(TokenType::SEMI);
        addSymbol(idName, type);
    }
    else if (cur.type == TokenType::ASSIGN) {
        match(TokenType::ASSIGN);
        addSymbol(idName, type);
        string exprPlace = parseExpr();
        match(TokenType::SEMI);
        int idx = findSymbol(idName);
        if (idx != -1 && isLiteralValue(exprPlace)) {
            symbolTable[idx].initialValue = exprPlace;
        }
        emit(idName + " = " + exprPlace);
    }
    else {
        error("expected ';' or '=' after variable declaration");
    }
}

// IdStmtTail -> '=' Expr ';' | '(' ArgList ')' ';'
void Parser::parseIdStmtTail(const string& idName) {
    if (cur.type == TokenType::ASSIGN) {
        if (findSymbol(idName) == -1) {
            addSymbol(idName, "int");
        }
        match(TokenType::ASSIGN);
        string exprPlace = parseExpr();
        match(TokenType::SEMI);

        // Update initialValue in symbol table if assigned a literal for the first time
        int idx = findSymbol(idName);
        if (idx != -1 && (symbolTable[idx].initialValue == "0" || symbolTable[idx].initialValue == "'\\0'")) {
            if (isLiteralValue(exprPlace)) {
                symbolTable[idx].initialValue = exprPlace;
            }
        }

        emit(idName + " = " + exprPlace);
    }
    else if (cur.type == TokenType::LPAREN) {
        // Standalone function call statement: id '(' ArgList ')' ';'
        match(TokenType::LPAREN);
        vector<string> args = parseArgList();
        match(TokenType::RPAREN);
        match(TokenType::SEMI);

        for (size_t k = 0; k < args.size(); k++) {
            emit("param " + args[k]);
        }
        emit("call " + idName + ", " + to_string(args.size()));
    }
    else {
        error("expected '=' or '(' after identifier in statement");
    }
}

// ElsePart -> 'else' Block | eps
void Parser::parseElsePart(const string& falseLabel) {
    if (cur.type == TokenType::KW_ELSE) {
        string endLabel = newLabel();
        emit("goto " + endLabel);
        emitLabel(falseLabel);
        match(TokenType::KW_ELSE);
        parseBlock();
        emitLabel(endLabel);
    }
    else {
        // eps: emit the falseLabel as the merge point
        emitLabel(falseLabel);
    }
}

// ArgList -> Expr ArgListTail | eps
vector<string> Parser::parseArgList() {
    vector<string> args;
    if (cur.type == TokenType::LPAREN ||
        cur.type == TokenType::ID ||
        cur.type == TokenType::NUM ||
        cur.type == TokenType::CHARLIT ||
        cur.type == TokenType::MINUS)
    {
        args.push_back(parseExpr());
        parseArgListTail(args);
    }
    return args;
}

// ArgListTail -> ',' Expr ArgListTail | eps
void Parser::parseArgListTail(vector<string>& args) {
    while (cur.type == TokenType::COMMA) {
        match(TokenType::COMMA);
        args.push_back(parseExpr());
    }
}

// Expr -> SimpleExpr Expr'
string Parser::parseExpr() {
    string leftPlace = parseSimpleExpr();
    return parseExprPrime(leftPlace);
}

// Expr' -> relop SimpleExpr | eps
string Parser::parseExprPrime(const string& leftPlace) {
    if (isRelop(cur.type)) {
        string op = cur.lexeme;
        advance();
        string rightPlace = parseSimpleExpr();
        string temp = newTemp("int", "0");
        emit(temp + " = " + leftPlace + " " + op + " " + rightPlace);
        return temp;
    }
    return leftPlace;
}

// SimpleExpr -> Term SimpleExpr'
string Parser::parseSimpleExpr() {
    string leftPlace = parseTerm();
    return parseSimpleExprPrime(leftPlace);
}

// SimpleExpr' -> addop Term SimpleExpr' | eps
string Parser::parseSimpleExprPrime(const string& leftPlace) {
    string curLeft = leftPlace;
    while (isAddop(cur.type)) {
        string op = cur.lexeme;
        advance();
        string rightPlace = parseTerm();
        string temp = newTemp("int", "0");
        emit(temp + " = " + curLeft + " " + op + " " + rightPlace);
        curLeft = temp;
    }
    return curLeft;
}

// Term -> Factor Term'
string Parser::parseTerm() {
    string leftPlace = parseFactor();
    return parseTermPrime(leftPlace);
}

// Term' -> mulop Factor Term' | eps
string Parser::parseTermPrime(const string& leftPlace) {
    string curLeft = leftPlace;
    while (isMulop(cur.type)) {
        string op = cur.lexeme;
        advance();
        string rightPlace = parseFactor();
        string temp = newTemp("int", "0");
        emit(temp + " = " + curLeft + " " + op + " " + rightPlace);
        curLeft = temp;
    }
    return curLeft;
}

// Factor -> '(' Expr ')' | id FactorIdTail | num | charlit | '-' Factor
string Parser::parseFactor() {
    if (cur.type == TokenType::LPAREN) {
        match(TokenType::LPAREN);
        string place = parseExpr();
        match(TokenType::RPAREN);
        return place;
    }
    else if (cur.type == TokenType::ID) {
        string idName = cur.lexeme;
        match(TokenType::ID);
        return parseFactorIdTail(idName);
    }
    else if (cur.type == TokenType::NUM) {
        string val = cur.lexeme;
        match(TokenType::NUM);
        return val;
    }
    else if (cur.type == TokenType::CHARLIT) {
        string val = cur.lexeme;
        match(TokenType::CHARLIT);
        return val;
    }
    else if (cur.type == TokenType::MINUS) {
        match(TokenType::MINUS);
        if (cur.type == TokenType::NUM) {
            string val = "-" + cur.lexeme;
            match(TokenType::NUM);
            return val;
        }
        string operand = parseFactor();
        string temp = newTemp("int", "0");
        emit(temp + " = 0 - " + operand);
        return temp;
    }
    else {
        error("expected an identifier, number, char constant, or '('");
    }
}

// FactorIdTail -> '(' ArgList ')' | eps
string Parser::parseFactorIdTail(const string& idName) {
    if (cur.type == TokenType::LPAREN) {
        match(TokenType::LPAREN);
        vector<string> args = parseArgList();
        match(TokenType::RPAREN);

        for (size_t k = 0; k < args.size(); k++) {
            emit("param " + args[k]);
        }

        string retType = "int";
        int idx = findSymbol(idName);
        if (idx != -1 && symbolTable[idx].type == "func (char)") {
            retType = "char";
        }

        string temp = newTemp(retType, (retType == "char") ? "'\\0'" : "0");
        emit(temp + " = call " + idName + ", " + to_string(args.size()));
        return temp;
    }
    else {
        if (findSymbol(idName) == -1) {
            addSymbol(idName, "int");
        }
        return idName;
    }
}

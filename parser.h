/* ================================================================
   parser.h -- Recursive-descent parser and Three-Address Code
   (ICG) generator for C--, one function per nonterminal of the
   LL(1) grammar, extended with syntax-directed translation for
   Three-Address Code and Symbol Table generation, including
   variable initializations, functions, parameters, and return values.
   ================================================================ */

#ifndef PARSER_H
#define PARSER_H

#include "lexer.h"
#include <string>
#include <vector>

struct SymbolEntry {
    std::string name;
    std::string type;
    int         address;
    std::string initialValue;
    std::string scope;
};

class Parser {
public:
    explicit Parser(Lexer& lexerRef);
    void parseProgram();   // entry point: Program -> DeclList

    // Output generators for TAC and Symbol Table
    void writeTAC(const std::string& fileName) const;
    void writeSymbolTable(const std::string& fileName) const;
    void printTAC() const;
    void printSymbolTable() const;

    // Accessors for the Virtual Machine
    const std::vector<SymbolEntry>& getSymbolTable() const { return symbolTable; }
    const std::vector<std::string>& getTAC() const { return tac; }

private:
    Lexer& lex;
    Token  cur;            // one token of lookahead

    std::vector<SymbolEntry> symbolTable;
    std::vector<std::string> tac;
    int nextAddress;
    int tempCount;
    int labelCount;
    std::string currentScope;

    void advance();                       // cur = lex.getNextToken()
    void match(TokenType expected);       // checks cur, then advance()
    [[noreturn]] void error(const std::string& msg);

    // ICG & Symbol Table helpers
    int         findSymbol(const std::string& name) const;
    void        addSymbol(const std::string& name, const std::string& type, const std::string& initVal = "");
    std::string newTemp(const std::string& type = "int", const std::string& initVal = "0");
    std::string newLabel();
    void        emit(const std::string& code);
    void        emitLabel(const std::string& label);
    static bool isLiteralValue(const std::string& s);

    // one function per nonterminal in the LL(1) grammar
    void        parseDeclList();
    void        parseDecl();
    void        parseDeclPrime(const std::string& type, const std::string& idName);
    void        parseParamList();
    void        parseParamListTail();
    std::string parseType();
    void        parseBlock();
    void        parseStmtList();
    void        parseStmt();
    void        parseVarDeclTail(const std::string& type, const std::string& idName);
    void        parseIdStmtTail(const std::string& idName);
    void        parseElsePart(const std::string& falseLabel);

    std::vector<std::string> parseArgList();
    void        parseArgListTail(std::vector<std::string>& args);

    std::string parseExpr();
    std::string parseExprPrime(const std::string& leftPlace);
    std::string parseSimpleExpr();
    std::string parseSimpleExprPrime(const std::string& leftPlace);
    std::string parseTerm();
    std::string parseTermPrime(const std::string& leftPlace);
    std::string parseFactor();
    std::string parseFactorIdTail(const std::string& idName);

    bool isRelop(TokenType t) const;
    bool isAddop(TokenType t) const;
    bool isMulop(TokenType t) const;
    bool isTypeStart(TokenType t) const;
};

#endif

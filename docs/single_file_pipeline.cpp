/* ================================================================
   icg.cpp -- Complete Single-File C-- Compiler & Virtual Machine:
              Lexer -> Recursive-Descent Parser -> Three-Address Code
              (ICG) & Symbol Table Generator -> Virtual Machine (VM)
              Interpreter/Executor.
   Contains the combined lexer.h, lexer.cpp, parser.h, parser.cpp,
   vm.h, vm.cpp, and main.cpp driver.
   ================================================================ */

#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <cstring>
#include <cctype>
#include <cstdlib>
#ifdef _WIN32
#include <io.h>
#include <cstdio>
#endif

// ======================== lexer.h ========================
/* ================================================================
   lexer.h -- the Assignment-1 lexical analyzer, repackaged as a
   reusable class instead of a program that prints to stdout.

   The DFA itself (state numbers, transitions, retract logic) is
   UNCHANGED from the corrected version: same case numbers, same
   edges. The only real difference is that an accepting state now
   builds and returns a Token object instead of calling print().
   Extended with TokenType::COMMA (',') in delimiter state 30 to
   support function parameters and call arguments.
   ================================================================ */



enum class TokenType {
    KW_INT, KW_CHAR, KW_IF, KW_ELSE, KW_WHILE, KW_IN, KW_OUT, KW_RETURN,
    ID, NUM, CHARLIT,
    LT, LE, GT, GE, EQ,                         // relop
    ASSIGN,                                     // ao
    PLUS, MINUS,                                // addop
    STAR, SLASH,                                // mulop
    SEMI, COMMA, LPAREN, RPAREN, LBRACE, RBRACE,// delim
    TOK_EOF
};

struct Token {
    TokenType   type;
    std::string lexeme;
    int         line;
};

// Human-readable name for a TokenType, used in parser error messages.
std::string tokenTypeName(TokenType t);

class Lexer {
public:
    explicit Lexer(const std::string& fileName);  // reads the whole file into src

    // Returns the next token from the input. Lexical errors
    // (unrecognized characters, unterminated comments) are reported
    // to cerr and skipped transparently -- getNextToken() always
    // returns a real token or TOK_EOF, never an error token.
    Token getNextToken();

private:
    std::string src;
    int n;
    int i;
    int start;
    int line;
    int state;

    char curChar() const;  // src[i], or '\0' past the end

    static bool isAlphaSafe(char c);
    static bool isDigitSafe(char c);
    static bool isAlnumSafe(char c);

    static TokenType keywordOrId(const std::string& s);
};


// ======================== parser.h ========================
/* ================================================================
   parser.h -- Recursive-descent parser and Three-Address Code
   (ICG) generator for C--, one function per nonterminal of the
   LL(1) grammar, extended with syntax-directed translation for
   Three-Address Code and Symbol Table generation, including
   variable initializations, functions, parameters, and return values.
   ================================================================ */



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


// ======================== vm.h ========================
/* ================================================================
   vm.h -- Virtual Machine (VM) to interpret and execute
   Three-Address Code (TAC) generated for C--.

   Supports:
     1. Memory initialization from Symbol Table byte addresses &
        initial values, plus global initialization statements
        (70 marks category)
     2. Copy, arithmetic (+, -, *, /), and relational (<, <=, >, >=, ==)
        assignments (70 marks category)
     3. Conditional (if-goto) and unconditional (goto) branches
        (70 marks category)
     4. Console input (in) and output (out) for int and char types
        (70 marks category)
     5. Parameterless functions and call/return control flow
        (15 marks category)
     6. Functions with parameters, activation records (call stack),
        local state preservation (supporting recursion), and
        return values (15 marks category)
   ================================================================ */



enum class OpCode {
    OP_NOP = 0,
    OP_FUNC = 1,        // func <name>:
    OP_ENDFUNC = 2,     // endfunc <name>
    OP_LABEL = 3,       // L<n>:
    OP_ASSIGN = 4,      // x = y
    OP_ADD = 5,         // z = x + y
    OP_SUB = 6,         // z = x - y
    OP_MUL = 7,         // z = x * y
    OP_DIV = 8,         // z = x / y
    OP_LT = 9,          // z = x < y
    OP_LE = 10,         // z = x <= y
    OP_GT = 11,         // z = x > y
    OP_GE = 12,         // z = x >= y
    OP_EQ = 13,         // z = x == y
    OP_GOTO = 14,       // goto L
    OP_IF_GOTO = 15,    // if cond goto L
    OP_IN = 16,         // in x
    OP_OUT = 17,        // out x
    OP_PARAM = 18,      // param actualArg
    OP_PARAM_IN = 19,   // param_in formalParam
    OP_CALL = 20,       // call f, n  OR  t = call f, n
    OP_RETURN = 21      // return expr
};

struct VMInstruction {
    int         lineNo;
    OpCode      op;
    std::string arg1;
    std::string arg2;
    std::string result;
    std::string rawText;
};

struct CallFrame {
    std::string                funcName;
    std::string                callerName;
    int                        returnPC;
    std::string                returnDest;
    std::vector<int>           args;
    int                        nextArgIdx;
    std::vector<unsigned char> savedMemory;
};

class VirtualMachine {
public:
    VirtualMachine(const std::vector<SymbolEntry>& symbols,
                   const std::vector<std::string>& tacLines);

    // Optional: load TAC and Symbol Table directly from generated text files
    static VirtualMachine fromFiles(const std::string& tacFile,
                                    const std::string& symFile);

    // Execute the loaded TAC program starting from global init -> main()
    int execute();

    // Reporting & output helpers
    void printInstructionTable() const;
    void printMemoryState(const std::string& title) const;
    void writeExecutionReport(const std::string& fileName) const;

private:
    std::vector<SymbolEntry>   symbolTable;
    std::vector<std::string>   rawTac;
    std::vector<VMInstruction> instructions;

    // Byte-addressable Virtual Machine memory (addresses match Symbol Table)
    std::vector<unsigned char> memory;
    std::vector<unsigned char> initialMemorySnapshot;

    // Lookup tables
    std::map<std::string, int> labelMap;   // label name -> instruction index
    std::map<std::string, int> funcMap;    // function name -> instruction index

    // Execution trace log for report generation
    std::vector<std::string>   executionLog;
    int                        mainReturnValue;
    bool                       hasExecuted;

    // Internal setup steps
    void initializeMemory();
    void decodeInstructions();
    VMInstruction parseTACLine(const std::string& line, int lineNo) const;

    // Memory & operand helpers
    int         findSymbolIndex(const std::string& name) const;
    int         readIntFromMem(const std::vector<unsigned char>& memBuf, int address) const;
    void        writeIntToMem(std::vector<unsigned char>& memBuf, int address, int val) const;
    char        readCharFromMem(const std::vector<unsigned char>& memBuf, int address) const;
    void        writeCharToMem(std::vector<unsigned char>& memBuf, int address, char val) const;

    int         evalOperand(const std::string& op) const;
    void        storeValue(const std::string& destName, int val);
    std::string formatSymbolValue(const SymbolEntry& sym, const std::vector<unsigned char>& memBuf) const;
    std::string formatOperandAddress(const std::string& op) const;

    static std::string trim(const std::string& s);
    static std::vector<std::string> tokenizeLine(const std::string& s);
    static bool isNumberLiteral(const std::string& s);
    static bool isCharLiteral(const std::string& s);
    static char parseCharLiteral(const std::string& s);
    static std::string opCodeName(OpCode op);
};


// ======================== lexer.cpp ========================
/* ================================================================
   lexer.cpp -- same DFA, same state numbers as Assignment 1's
   corrected lexer. See lexer.h for the class interface.

   State numbering (unchanged from Assignment 1):
     0            dispatch / start state
     1 -> 2       identifier / keyword
     3 -> 4       integer constant
     5,6 -> 7     char constant
     8,9,10       relop on '<'   (< , <=)
     11,12,13     relop on '>'   (> , >=)
     14,15,16     relop/assign on '='  (= , ==)
     20           addop (+ , -)
     21           mulop (*)
     22,23        '/' lookahead -> divop
     24,25,26     line comment   (//...)      -> discard
     27,28,29     block comment  (slash-star ... star-slash)  -> discard
     30           delimiter  ( semicolon, comma, parens, braces )
   ================================================================ */


using namespace std;

bool Lexer::isAlphaSafe(char c) { return isalpha(static_cast<unsigned char>(c)); }
bool Lexer::isDigitSafe(char c) { return isdigit(static_cast<unsigned char>(c)); }
bool Lexer::isAlnumSafe(char c) { return isalnum(static_cast<unsigned char>(c)); }

TokenType Lexer::keywordOrId(const string& s) {
    if (s == "int")    return TokenType::KW_INT;
    if (s == "char")   return TokenType::KW_CHAR;
    if (s == "if")     return TokenType::KW_IF;
    if (s == "else")   return TokenType::KW_ELSE;
    if (s == "while")  return TokenType::KW_WHILE;
    if (s == "in")     return TokenType::KW_IN;
    if (s == "out")    return TokenType::KW_OUT;
    if (s == "return") return TokenType::KW_RETURN;
    return TokenType::ID;
}

string tokenTypeName(TokenType t) {
    switch (t) {
    case TokenType::KW_INT:    return "'int'";
    case TokenType::KW_CHAR:   return "'char'";
    case TokenType::KW_IF:     return "'if'";
    case TokenType::KW_ELSE:   return "'else'";
    case TokenType::KW_WHILE:  return "'while'";
    case TokenType::KW_IN:     return "'in'";
    case TokenType::KW_OUT:    return "'out'";
    case TokenType::KW_RETURN: return "'return'";
    case TokenType::ID:        return "identifier";
    case TokenType::NUM:       return "number";
    case TokenType::CHARLIT:   return "char constant";
    case TokenType::LT:        return "'<'";
    case TokenType::LE:        return "'<='";
    case TokenType::GT:        return "'>'";
    case TokenType::GE:        return "'>='";
    case TokenType::EQ:        return "'=='";
    case TokenType::ASSIGN:    return "'='";
    case TokenType::PLUS:      return "'+'";
    case TokenType::MINUS:     return "'-'";
    case TokenType::STAR:      return "'*'";
    case TokenType::SLASH:     return "'/'";
    case TokenType::SEMI:      return "';'";
    case TokenType::COMMA:     return "','";
    case TokenType::LPAREN:    return "'('";
    case TokenType::RPAREN:    return "')'";
    case TokenType::LBRACE:    return "'{'";
    case TokenType::RBRACE:    return "'}'";
    case TokenType::TOK_EOF:   return "end of file";
    }
    return "?";
}

Lexer::Lexer(const string& fileName)
    : n(0), i(0), start(0), line(1), state(0)
{
    ifstream fin(fileName.c_str());
    if (!fin) {
        cerr << "Cannot open " << fileName << endl;
        exit(1);
    }

    string text;
    while (getline(fin, text)) src = src + text + "\n";
    fin.close();

    n = (int)src.length();
}

char Lexer::curChar() const {
    return (i < n) ? src[i] : '\0';
}

Token Lexer::getNextToken() {
    while (true) {
        char c = curChar();

        switch (state) {

        case 0:
            start = i;
            if (c == '\0')
                return Token{ TokenType::TOK_EOF, "", line };

            else if (c == '\n') { line++; i++; }
            else if (c == ' ' || c == '\t' || c == '\r') i++;

            else if (isAlphaSafe(c)) { i++; state = 1; }
            else if (isDigitSafe(c)) { i++; state = 3; }
            else if (c == '\'') { i++; state = 5; }
            else if (c == '<') { i++; state = 8; }
            else if (c == '>') { i++; state = 11; }
            else if (c == '=' ) { i++; state = 14; }
            else if (c == '+' || c == '-') { i++; state = 20; }
            else if (c == '*') { i++; state = 21; }
            else if (c == '/') { i++; state = 22; }
            else if (c == ';' || c == ',' || c == '(' || c == ')' || c == '{' || c == '}')
            {
                i++; state = 30;
            }

            else {
                cerr << "Lexical error (line " << line << "): unrecognized character '"
                    << c << "'" << endl;
                i++;
                state = 0;
            }
            break;

            // ---- identifier / keyword ----
        case 1:
            i++;
            if (isAlnumSafe(c)) state = 1;
            else                state = 2;
            break;

        case 2: {
            i--;
            string lex = src.substr(start, i - start);
            TokenType t = keywordOrId(lex);
            state = 0;
            return Token{ t, lex, line };
        }

              // ---- integer constant ----
        case 3:
            i++;
            if (isDigitSafe(c)) state = 3;
            else                state = 4;
            break;

        case 4: {
            i--;
            string lex = src.substr(start, i - start);
            state = 0;
            return Token{ TokenType::NUM, lex, line };
        }

              // ---- char constant ----
        case 5:
            i++;
            state = 6;
            break;

        case 6:
            i++;
            state = 7;
            break;

        case 7: {
            string lex = src.substr(start, i - start);
            state = 0;
            return Token{ TokenType::CHARLIT, lex, line };
        }

              // ---- relop on '<' ----
        case 8:
            i++;
            if (c == '=') state = 9;
            else          state = 10;
            break;

        case 9:
            state = 0;
            return Token{ TokenType::LE, "<=", line };

        case 10:
            i--;
            state = 0;
            return Token{ TokenType::LT, "<", line };

            // ---- relop on '>' ----
        case 11:
            i++;
            if (c == '=') state = 12;
            else          state = 13;
            break;

        case 12:
            state = 0;
            return Token{ TokenType::GE, ">=", line };

        case 13:
            i--;
            state = 0;
            return Token{ TokenType::GT, ">", line };

            // ---- relop/assign on '=' ----
        case 14:
            i++;
            if (c == '=') state = 15;
            else          state = 16;
            break;

        case 15:
            state = 0;
            return Token{ TokenType::EQ, "==", line };

        case 16:
            i--;
            state = 0;
            return Token{ TokenType::ASSIGN, "=", line };

            // ---- addop / mulop ----
        case 20: {
            string lex = src.substr(start, 1);
            state = 0;
            return Token{ (lex == "+") ? TokenType::PLUS : TokenType::MINUS, lex, line };
        }

        case 21:
            state = 0;
            return Token{ TokenType::STAR, "*", line };

            // ---- '/' : division or comment ----
        case 22:
            i++;
            if (c == '/')      state = 24;
            else if (c == '*') state = 27;
            else                state = 23;
            break;

        case 23:
            i--;
            state = 0;
            return Token{ TokenType::SLASH, "/", line };

            // ---- line comment ----
        case 24:
            if (c == '\n' || c == '\0') state = 26;
            else { i++; state = 25; }
            break;

        case 25:
            if (c == '\n' || c == '\0') state = 26;
            else { if (c == '\n') line++; i++; state = 25; }
            break;

        case 26:
            state = 0;
            break;

            // ---- block comment ----
        case 27:
            if (c == '\0') {
                cerr << "Lexical error (line " << line << "): unterminated block comment" << endl;
                state = 0;
            }
            else if (c == '*') { i++; state = 28; }
            else { if (c == '\n') line++; i++; state = 27; }
            break;

        case 28:
            if (c == '/') { i++; state = 29; }
            else if (c == '*') { i++; state = 28; }
            else if (c == '\0') {
                cerr << "Lexical error (line " << line << "): unterminated block comment" << endl;
                state = 0;
            }
            else { if (c == '\n') line++; i++; state = 27; }
            break;

        case 29:
            state = 0;
            break;

            // ---- delimiter ----
        case 30: {
            string lex = src.substr(start, 1);
            TokenType t;
            switch (lex[0]) {
            case ';': t = TokenType::SEMI;   break;
            case ',': t = TokenType::COMMA;  break;
            case '(': t = TokenType::LPAREN; break;
            case ')': t = TokenType::RPAREN; break;
            case '{': t = TokenType::LBRACE; break;
            default:  t = TokenType::RBRACE; break; // '}'
            }
            state = 0;
            return Token{ t, lex, line };
        }
        }
    }
}

// ======================== parser.cpp (with ICG) ========================
/* ================================================================
   parser.cpp -- Recursive-descent parser and Intermediate Code
   Generator (ICG) for C--.
   Each function implements one nonterminal of the LL(1) grammar
   and emits Three-Address Code (TAC) while populating the
   Symbol Table (including functions, parameters, return values,
   and variable initializations).
   ================================================================ */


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

// ======================== vm.cpp (Virtual Machine) ========================
/* ================================================================
   vm.cpp -- Virtual Machine (VM) implementation for C-- TAC.
   Interprets and executes Three-Address Code using byte-addressed
   memory mapped directly from the Symbol Table, supporting:
     - Variable initialization, arithmetic/relational assignments,
       conditional/unconditional branching, console in/out (70 marks)
     - Parameterless functions (15 marks)
     - Functions with parameters, activation records (call stack),
       recursion, and return values (15 marks)
   ================================================================ */


#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <cstring>
#include <cctype>
#include <cstdlib>
#ifdef _WIN32
#include <io.h>
#include <cstdio>
#endif

using namespace std;

// ---------------- String & Literal Parsing Helpers ----------------

string VirtualMachine::trim(const string& s) {
    size_t a = 0;
    while (a < s.size() && isspace(static_cast<unsigned char>(s[a]))) a++;
    size_t b = s.size();
    while (b > a && isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

vector<string> VirtualMachine::tokenizeLine(const string& s) {
    vector<string> tokens;
    int n = (int)s.size();
    int i = 0;
    while (i < n) {
        while (i < n && isspace(static_cast<unsigned char>(s[i]))) i++;
        if (i >= n) break;

        if (s[i] == '\'') {
            // Character literal token (e.g. 'a' or '\0')
            int start = i++;
            if (i < n && s[i] == '\\') i += 2;
            else if (i < n) i++;
            if (i < n && s[i] == '\'') i++;
            tokens.push_back(s.substr(start, i - start));
        }
        else {
            int start = i;
            while (i < n && !isspace(static_cast<unsigned char>(s[i]))) i++;
            string tok = s.substr(start, i - start);
            // Strip trailing comma if present (e.g. "call foo, 2")
            if (tok.size() > 1 && tok.back() == ',') {
                tok.pop_back();
            }
            if (tok != ",") {
                tokens.push_back(tok);
            }
        }
    }
    return tokens;
}

bool VirtualMachine::isNumberLiteral(const string& s) {
    if (s.empty()) return false;
    size_t i = 0;
    if (s[0] == '-' || s[0] == '+') {
        if (s.size() == 1) return false;
        i = 1;
    }
    for (; i < s.size(); i++) {
        if (!isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return true;
}

bool VirtualMachine::isCharLiteral(const string& s) {
    return s.size() >= 3 && s.front() == '\'' && s.back() == '\'';
}

char VirtualMachine::parseCharLiteral(const string& s) {
    if (!isCharLiteral(s)) return '\0';
    if (s[1] == '\\' && s.size() >= 4) {
        switch (s[2]) {
        case '0':  return '\0';
        case 'n':  return '\n';
        case 't':  return '\t';
        case 'r':  return '\r';
        case '\\': return '\\';
        case '\'': return '\'';
        default:   return s[2];
        }
    }
    return s[1];
}

string VirtualMachine::opCodeName(OpCode op) {
    switch (op) {
    case OpCode::OP_NOP:      return "NOP";
    case OpCode::OP_FUNC:     return "FUNC";
    case OpCode::OP_ENDFUNC:  return "ENDFUNC";
    case OpCode::OP_LABEL:    return "LABEL";
    case OpCode::OP_ASSIGN:   return "ASSIGN";
    case OpCode::OP_ADD:      return "ADD";
    case OpCode::OP_SUB:      return "SUB";
    case OpCode::OP_MUL:      return "MUL";
    case OpCode::OP_DIV:      return "DIV";
    case OpCode::OP_LT:       return "LT";
    case OpCode::OP_LE:       return "LE";
    case OpCode::OP_GT:       return "GT";
    case OpCode::OP_GE:       return "GE";
    case OpCode::OP_EQ:       return "EQ";
    case OpCode::OP_GOTO:     return "GOTO";
    case OpCode::OP_IF_GOTO:  return "IF_GOTO";
    case OpCode::OP_IN:       return "IN";
    case OpCode::OP_OUT:      return "OUT";
    case OpCode::OP_PARAM:    return "PARAM";
    case OpCode::OP_PARAM_IN: return "PARAM_IN";
    case OpCode::OP_CALL:     return "CALL";
    case OpCode::OP_RETURN:   return "RETURN";
    }
    return "UNKNOWN";
}

// ---------------- Constructors & File Loader ----------------

VirtualMachine::VirtualMachine(const vector<SymbolEntry>& symbols,
                               const vector<string>& tacLines)
    : symbolTable(symbols), rawTac(tacLines), mainReturnValue(0), hasExecuted(false)
{
    initializeMemory();
    decodeInstructions();
}

VirtualMachine VirtualMachine::fromFiles(const string& tacFile, const string& symFile) {
    vector<SymbolEntry> symbols;
    vector<string> tacLines;

    // 1. Parse symbol_table.txt
    ifstream fSym(symFile.c_str());
    if (!fSym) {
        cerr << "VM Error: Cannot open symbol table file: " << symFile << endl;
        exit(1);
    }
    string line;
    string curScope = "global";
    while (getline(fSym, line)) {
        string t = trim(line);
        if (t.empty() || t[0] == '=' || t[0] == '-') continue;
        if (t.find("Name") == 0 && t.find("Type") != string::npos) continue;

        istringstream iss(t);
        string name, typeTok1;
        if (!(iss >> name >> typeTok1)) continue;

        string fullType = typeTok1;
        if (typeTok1 == "func") {
            string retPart;
            iss >> retPart;
            fullType = typeTok1 + " " + retPart;
            curScope = name;
        }
        int addr = 0;
        string initVal;
        if (iss >> addr >> initVal) {
            SymbolEntry entry;
            entry.name = name;
            entry.type = fullType;
            entry.address = addr;
            entry.initialValue = initVal;
            entry.scope = (typeTok1 == "func") ? "global" : curScope;
            symbols.push_back(entry);
        }
    }
    fSym.close();

    // 2. Parse tac.txt
    ifstream fTac(tacFile.c_str());
    if (!fTac) {
        cerr << "VM Error: Cannot open TAC file: " << tacFile << endl;
        exit(1);
    }
    while (getline(fTac, line)) {
        string t = trim(line);
        if (t.empty() || t[0] == '=') continue;
        if (t.find("THREE-ADDRESS CODE") != string::npos) continue;

        size_t pipePos = line.find('|');
        if (pipePos != string::npos) {
            string codePart = line.substr(pipePos + 1);
            if (!codePart.empty() && codePart[0] == ' ')
                codePart = codePart.substr(1);
            tacLines.push_back(codePart);
        }
        else {
            tacLines.push_back(line);
        }
    }
    fTac.close();

    return VirtualMachine(symbols, tacLines);
}

// ---------------- Step 1: Memory Initialization ----------------

void VirtualMachine::initializeMemory() {
    int maxByteAddr = 0;
    for (size_t i = 0; i < symbolTable.size(); i++) {
        if (symbolTable[i].type == "int") {
            int endAddr = symbolTable[i].address + 4;
            if (endAddr > maxByteAddr) maxByteAddr = endAddr;
        }
        else if (symbolTable[i].type == "char") {
            int endAddr = symbolTable[i].address + 1;
            if (endAddr > maxByteAddr) maxByteAddr = endAddr;
        }
    }

    if (maxByteAddr < 4) maxByteAddr = 4;
    memory.assign(maxByteAddr, 0);

    // Populate initial values from Symbol Table into byte-addressed memory
    for (size_t i = 0; i < symbolTable.size(); i++) {
        const SymbolEntry& sym = symbolTable[i];
        if (sym.type == "int") {
            int initVal = 0;
            if (isNumberLiteral(sym.initialValue)) {
                initVal = stoi(sym.initialValue);
            }
            else if (isCharLiteral(sym.initialValue)) {
                initVal = static_cast<int>(static_cast<unsigned char>(parseCharLiteral(sym.initialValue)));
            }
            writeIntToMem(memory, sym.address, initVal);
        }
        else if (sym.type == "char") {
            char initCh = '\0';
            if (isCharLiteral(sym.initialValue)) {
                initCh = parseCharLiteral(sym.initialValue);
            }
            else if (isNumberLiteral(sym.initialValue)) {
                initCh = static_cast<char>(stoi(sym.initialValue));
            }
            writeCharToMem(memory, sym.address, initCh);
        }
    }

    initialMemorySnapshot = memory;
}

// ---------------- Step 2: TAC Decoding & Label Resolution ----------------

VMInstruction VirtualMachine::parseTACLine(const string& line, int lineNo) const {
    VMInstruction instr;
    instr.lineNo = lineNo;
    instr.op = OpCode::OP_NOP;
    instr.rawText = trim(line);

    if (instr.rawText.empty()) return instr;

    // Check if it is a function entry label: "func <name>:"
    if (instr.rawText.rfind("func ", 0) == 0 && instr.rawText.back() == ':') {
        string fName = trim(instr.rawText.substr(5, instr.rawText.size() - 6));
        instr.op = OpCode::OP_FUNC;
        instr.result = fName;
        return instr;
    }

    // Check if it is a branch target label: "L1:"
    if (instr.rawText.back() == ':') {
        string lbl = trim(instr.rawText.substr(0, instr.rawText.size() - 1));
        instr.op = OpCode::OP_LABEL;
        instr.result = lbl;
        return instr;
    }

    vector<string> tok = tokenizeLine(instr.rawText);
    if (tok.empty()) return instr;

    // 1. "endfunc <name>"
    if (tok[0] == "endfunc" && tok.size() >= 2) {
        instr.op = OpCode::OP_ENDFUNC;
        instr.result = tok[1];
    }
    // 2. "goto <label>"
    else if (tok[0] == "goto" && tok.size() >= 2) {
        instr.op = OpCode::OP_GOTO;
        instr.result = tok[1];
    }
    // 3. "if <cond> goto <label>"
    else if (tok[0] == "if" && tok.size() >= 4 && tok[2] == "goto") {
        instr.op = OpCode::OP_IF_GOTO;
        instr.arg1 = tok[1];
        instr.result = tok[3];
    }
    // 4. "in <id>"
    else if (tok[0] == "in" && tok.size() >= 2) {
        instr.op = OpCode::OP_IN;
        instr.result = tok[1];
    }
    // 5. "out <id/operand>"
    else if (tok[0] == "out" && tok.size() >= 2) {
        instr.op = OpCode::OP_OUT;
        instr.arg1 = tok[1];
    }
    // 6. "param <arg>"
    else if (tok[0] == "param" && tok.size() >= 2) {
        instr.op = OpCode::OP_PARAM;
        instr.arg1 = tok[1];
    }
    // 7. "param_in <id>"
    else if (tok[0] == "param_in" && tok.size() >= 2) {
        instr.op = OpCode::OP_PARAM_IN;
        instr.result = tok[1];
    }
    // 8. "call <func>, <numArgs>" (standalone call)
    else if (tok[0] == "call" && tok.size() >= 2) {
        instr.op = OpCode::OP_CALL;
        instr.arg1 = tok[1];
        instr.arg2 = (tok.size() >= 3) ? tok[2] : "0";
        instr.result = "";
    }
    // 9. "return <expr>"
    else if (tok[0] == "return") {
        instr.op = OpCode::OP_RETURN;
        instr.arg1 = (tok.size() >= 2) ? tok[1] : "0";
    }
    // 10. Assignments & expression evaluations containing "="
    else if (tok.size() >= 3 && tok[1] == "=") {
        instr.result = tok[0];

        // Case A: "<dest> = call <func>, <numArgs>"
        if (tok[2] == "call" && tok.size() >= 4) {
            instr.op = OpCode::OP_CALL;
            instr.arg1 = tok[3];
            instr.arg2 = (tok.size() >= 5) ? tok[4] : "0";
        }
        // Case B: "<dest> = <left> <op> <right>"
        else if (tok.size() >= 5) {
            instr.arg1 = tok[2];
            string opStr = tok[3];
            instr.arg2 = tok[4];

            if (opStr == "+")       instr.op = OpCode::OP_ADD;
            else if (opStr == "-")  instr.op = OpCode::OP_SUB;
            else if (opStr == "*")  instr.op = OpCode::OP_MUL;
            else if (opStr == "/")  instr.op = OpCode::OP_DIV;
            else if (opStr == "<")  instr.op = OpCode::OP_LT;
            else if (opStr == "<=") instr.op = OpCode::OP_LE;
            else if (opStr == ">")  instr.op = OpCode::OP_GT;
            else if (opStr == ">=") instr.op = OpCode::OP_GE;
            else if (opStr == "==") instr.op = OpCode::OP_EQ;
        }
        // Case C: "<dest> = <src>"
        else {
            instr.op = OpCode::OP_ASSIGN;
            instr.arg1 = tok[2];
        }
    }

    return instr;
}

void VirtualMachine::decodeInstructions() {
    instructions.clear();
    labelMap.clear();
    funcMap.clear();

    for (size_t i = 0; i < rawTac.size(); i++) {
        VMInstruction instr = parseTACLine(rawTac[i], (int)(i + 1));
        int idx = (int)instructions.size();
        instructions.push_back(instr);

        if (instr.op == OpCode::OP_LABEL) {
            labelMap[instr.result] = idx;
        }
        else if (instr.op == OpCode::OP_FUNC) {
            funcMap[instr.result] = idx;
            labelMap["func " + instr.result] = idx;
        }
    }
}

// ---------------- Memory & Operand Helpers ----------------

int VirtualMachine::findSymbolIndex(const string& name) const {
    for (int i = 0; i < (int)symbolTable.size(); i++) {
        if (symbolTable[i].name == name) return i;
    }
    return -1;
}

int VirtualMachine::readIntFromMem(const vector<unsigned char>& memBuf, int address) const {
    if (address < 0 || address + 4 > (int)memBuf.size()) return 0;
    int val = 0;
    memcpy(&val, &memBuf[address], sizeof(int));
    return val;
}

void VirtualMachine::writeIntToMem(vector<unsigned char>& memBuf, int address, int val) const {
    if (address < 0 || address + 4 > (int)memBuf.size()) return;
    memcpy(&memBuf[address], &val, sizeof(int));
}

char VirtualMachine::readCharFromMem(const vector<unsigned char>& memBuf, int address) const {
    if (address < 0 || address + 1 > (int)memBuf.size()) return '\0';
    return static_cast<char>(memBuf[address]);
}

void VirtualMachine::writeCharToMem(vector<unsigned char>& memBuf, int address, char val) const {
    if (address < 0 || address + 1 > (int)memBuf.size()) return;
    memBuf[address] = static_cast<unsigned char>(val);
}

int VirtualMachine::evalOperand(const string& op) const {
    if (op.empty()) return 0;
    if (isNumberLiteral(op)) {
        return stoi(op);
    }
    if (isCharLiteral(op)) {
        return static_cast<int>(static_cast<unsigned char>(parseCharLiteral(op)));
    }

    int idx = findSymbolIndex(op);
    if (idx == -1) {
        cerr << "VM Runtime Error: Undefined symbol '" << op << "'" << endl;
        exit(1);
    }

    const SymbolEntry& sym = symbolTable[idx];
    if (sym.type == "int") {
        return readIntFromMem(memory, sym.address);
    }
    else if (sym.type == "char") {
        return static_cast<int>(static_cast<unsigned char>(readCharFromMem(memory, sym.address)));
    }
    return 0;
}

void VirtualMachine::storeValue(const string& destName, int val) {
    int idx = findSymbolIndex(destName);
    if (idx == -1) {
        cerr << "VM Runtime Error: Undefined destination symbol '" << destName << "'" << endl;
        exit(1);
    }

    const SymbolEntry& sym = symbolTable[idx];
    if (sym.type == "int") {
        writeIntToMem(memory, sym.address, val);
    }
    else if (sym.type == "char") {
        writeCharToMem(memory, sym.address, static_cast<char>(val));
    }
}

string VirtualMachine::formatSymbolValue(const SymbolEntry& sym, const vector<unsigned char>& memBuf) const {
    if (sym.type == "int") {
        return to_string(readIntFromMem(memBuf, sym.address));
    }
    else if (sym.type == "char") {
        char c = readCharFromMem(memBuf, sym.address);
        if (c == '\0') return "'\\0'";
        if (c == '\n') return "'\\n'";
        if (c == '\t') return "'\\t'";
        string s = "'";
        s += c;
        s += "'";
        return s;
    }
    return "-";
}

string VirtualMachine::formatOperandAddress(const string& op) const {
    if (op.empty()) return "-";
    if (isNumberLiteral(op) || isCharLiteral(op)) {
        return op + " (const)";
    }
    auto itLbl = labelMap.find(op);
    if (itLbl != labelMap.end()) {
        return op + " (line " + to_string(itLbl->second + 1) + ")";
    }
    auto itFunc = funcMap.find(op);
    if (itFunc != funcMap.end()) {
        return op + " (line " + to_string(itFunc->second + 1) + ")";
    }
    int idx = findSymbolIndex(op);
    if (idx != -1) {
        return op + " [@" + to_string(symbolTable[idx].address) + "]";
    }
    return op;
}

// ---------------- Step 3 & 4: Fetch-Decode-Execute Engine ----------------

int VirtualMachine::execute() {
    executionLog.clear();
    initializeMemory();

    cout << "\n==================================================================" << endl;
    cout << "             VIRTUAL MACHINE EXECUTION (CONSOLE I/O)              " << endl;
    cout << "==================================================================" << endl;

    // 1. Execute any top-level global initialization instructions before the first function
    int firstFuncPC = -1;
    for (int i = 0; i < (int)instructions.size(); i++) {
        if (instructions[i].op == OpCode::OP_FUNC) {
            firstFuncPC = i;
            break;
        }
    }

    int limitGlobalInit = (firstFuncPC == -1) ? 0 : firstFuncPC;
    for (int gpc = 0; gpc < limitGlobalInit; gpc++) {
        const VMInstruction& ins = instructions[gpc];
        if (ins.op == OpCode::OP_ASSIGN) {
            int v = evalOperand(ins.arg1);
            storeValue(ins.result, v);
            executionLog.push_back("[GLOBAL INIT] " + ins.result + " = " + to_string(v));
        }
        else if (ins.op == OpCode::OP_ADD) {
            storeValue(ins.result, evalOperand(ins.arg1) + evalOperand(ins.arg2));
        }
        else if (ins.op == OpCode::OP_SUB) {
            storeValue(ins.result, evalOperand(ins.arg1) - evalOperand(ins.arg2));
        }
        else if (ins.op == OpCode::OP_MUL) {
            storeValue(ins.result, evalOperand(ins.arg1) * evalOperand(ins.arg2));
        }
        else if (ins.op == OpCode::OP_DIV) {
            int r = evalOperand(ins.arg2);
            if (r == 0) { cerr << "VM Runtime Error: Division by zero" << endl; exit(1); }
            storeValue(ins.result, evalOperand(ins.arg1) / r);
        }
    }

    // Update initialMemorySnapshot after global initialization statements
    initialMemorySnapshot = memory;

    // 2. Locate entry point: "func main:" (or instruction 0 if no functions exist)
    int pc = 0;
    auto mainIt = funcMap.find("main");
    if (mainIt != funcMap.end()) {
        pc = mainIt->second;
    }

    vector<CallFrame> callStack;
    CallFrame mainFrame;
    mainFrame.funcName = "main";
    mainFrame.callerName = "";
    mainFrame.returnPC = (int)instructions.size();
    mainFrame.returnDest = "";
    mainFrame.nextArgIdx = 0;
    mainFrame.savedMemory = memory;
    callStack.push_back(mainFrame);

    vector<int> pendingParams;
    bool halted = false;
    mainReturnValue = 0;

    while (pc >= 0 && pc < (int)instructions.size() && !halted) {
        const VMInstruction& instr = instructions[pc];

        switch (instr.op) {
        case OpCode::OP_NOP:
        case OpCode::OP_FUNC:
        case OpCode::OP_LABEL:
            pc++;
            break;

        case OpCode::OP_ASSIGN: {
            int val = evalOperand(instr.arg1);
            storeValue(instr.result, val);
            pc++;
            break;
        }

        case OpCode::OP_ADD: {
            int res = evalOperand(instr.arg1) + evalOperand(instr.arg2);
            storeValue(instr.result, res);
            pc++;
            break;
        }

        case OpCode::OP_SUB: {
            int res = evalOperand(instr.arg1) - evalOperand(instr.arg2);
            storeValue(instr.result, res);
            pc++;
            break;
        }

        case OpCode::OP_MUL: {
            int res = evalOperand(instr.arg1) * evalOperand(instr.arg2);
            storeValue(instr.result, res);
            pc++;
            break;
        }

        case OpCode::OP_DIV: {
            int left = evalOperand(instr.arg1);
            int right = evalOperand(instr.arg2);
            if (right == 0) {
                cerr << "VM Runtime Error (line " << instr.lineNo << "): Division by zero" << endl;
                exit(1);
            }
            storeValue(instr.result, left / right);
            pc++;
            break;
        }

        case OpCode::OP_LT: {
            int res = (evalOperand(instr.arg1) < evalOperand(instr.arg2)) ? 1 : 0;
            storeValue(instr.result, res);
            pc++;
            break;
        }

        case OpCode::OP_LE: {
            int res = (evalOperand(instr.arg1) <= evalOperand(instr.arg2)) ? 1 : 0;
            storeValue(instr.result, res);
            pc++;
            break;
        }

        case OpCode::OP_GT: {
            int res = (evalOperand(instr.arg1) > evalOperand(instr.arg2)) ? 1 : 0;
            storeValue(instr.result, res);
            pc++;
            break;
        }

        case OpCode::OP_GE: {
            int res = (evalOperand(instr.arg1) >= evalOperand(instr.arg2)) ? 1 : 0;
            storeValue(instr.result, res);
            pc++;
            break;
        }

        case OpCode::OP_EQ: {
            int res = (evalOperand(instr.arg1) == evalOperand(instr.arg2)) ? 1 : 0;
            storeValue(instr.result, res);
            pc++;
            break;
        }

        case OpCode::OP_GOTO: {
            auto it = labelMap.find(instr.result);
            if (it == labelMap.end()) {
                cerr << "VM Runtime Error: Undefined label '" << instr.result << "'" << endl;
                exit(1);
            }
            pc = it->second;
            break;
        }

        case OpCode::OP_IF_GOTO: {
            int cond = evalOperand(instr.arg1);
            if (cond != 0) {
                auto it = labelMap.find(instr.result);
                if (it == labelMap.end()) {
                    cerr << "VM Runtime Error: Undefined label '" << instr.result << "'" << endl;
                    exit(1);
                }
                pc = it->second;
            }
            else {
                pc++;
            }
            break;
        }

        case OpCode::OP_IN: {
            int symIdx = findSymbolIndex(instr.result);
            if (symIdx == -1) {
                cerr << "VM Runtime Error: Undefined variable in 'in " << instr.result << "'" << endl;
                exit(1);
            }
            const SymbolEntry& sym = symbolTable[symIdx];
            if (sym.type == "char") {
                cout << "[IN]  Enter char for " << sym.name << " [@" << sym.address << "]: ";
                char ch = '\0';
                if (!(cin >> ch)) {
                    cerr << "VM Runtime Error: Failed to read char input for '" << sym.name << "'" << endl;
                    exit(1);
                }
#ifdef _WIN32
                if (!_isatty(0)) cout << ch << endl;
#endif
                writeCharToMem(memory, sym.address, ch);
                string logMsg = "[IN]  " + sym.name + " [@" + to_string(sym.address) + "] <= '" + string(1, ch) + "'";
                executionLog.push_back(logMsg);
            }
            else {
                cout << "[IN]  Enter int for " << sym.name << " [@" << sym.address << "]: ";
                int val = 0;
                if (!(cin >> val)) {
                    cerr << "VM Runtime Error: Failed to read int input for '" << sym.name << "'" << endl;
                    exit(1);
                }
#ifdef _WIN32
                if (!_isatty(0)) cout << val << endl;
#endif
                writeIntToMem(memory, sym.address, val);
                string logMsg = "[IN]  " + sym.name + " [@" + to_string(sym.address) + "] <= " + to_string(val);
                executionLog.push_back(logMsg);
            }
            pc++;
            break;
        }

        case OpCode::OP_OUT: {
            int symIdx = findSymbolIndex(instr.arg1);
            if (symIdx != -1 && symbolTable[symIdx].type == "char") {
                char ch = readCharFromMem(memory, symbolTable[symIdx].address);
                cout << "[OUT] " << instr.arg1 << " [@" << symbolTable[symIdx].address << "] => " << ch << endl;
                executionLog.push_back("[OUT] " + instr.arg1 + " [@" + to_string(symbolTable[symIdx].address) + "] => '" + string(1, ch) + "'");
            }
            else if (isCharLiteral(instr.arg1)) {
                char ch = parseCharLiteral(instr.arg1);
                cout << "[OUT] " << ch << endl;
                executionLog.push_back("[OUT] '" + string(1, ch) + "'");
            }
            else {
                int val = evalOperand(instr.arg1);
                if (symIdx != -1) {
                    cout << "[OUT] " << instr.arg1 << " [@" << symbolTable[symIdx].address << "] => " << val << endl;
                    executionLog.push_back("[OUT] " + instr.arg1 + " [@" + to_string(symbolTable[symIdx].address) + "] => " + to_string(val));
                }
                else {
                    cout << "[OUT] " << val << endl;
                    executionLog.push_back("[OUT] " + to_string(val));
                }
            }
            pc++;
            break;
        }

        case OpCode::OP_PARAM: {
            int argVal = evalOperand(instr.arg1);
            pendingParams.push_back(argVal);
            pc++;
            break;
        }

        case OpCode::OP_CALL: {
            auto fIt = funcMap.find(instr.arg1);
            if (fIt == funcMap.end()) {
                cerr << "VM Runtime Error: Undefined function '" << instr.arg1 << "'" << endl;
                exit(1);
            }

            int numArgs = instr.arg2.empty() ? 0 : stoi(instr.arg2);
            if ((int)pendingParams.size() < numArgs) {
                cerr << "VM Runtime Error: Not enough parameters pushed for call to '"
                     << instr.arg1 << "'" << endl;
                exit(1);
            }

            CallFrame frame;
            frame.funcName = instr.arg1;
            frame.callerName = callStack.empty() ? "" : callStack.back().funcName;
            frame.returnPC = pc + 1;
            frame.returnDest = instr.result;
            frame.nextArgIdx = 0;
            frame.savedMemory = memory;

            int startIdx = (int)pendingParams.size() - numArgs;
            for (int k = startIdx; k < (int)pendingParams.size(); k++) {
                frame.args.push_back(pendingParams[k]);
            }
            pendingParams.resize(startIdx);

            // Log function call
            ostringstream callLog;
            callLog << "[CALL] " << frame.funcName << "(";
            for (size_t k = 0; k < frame.args.size(); k++) {
                if (k > 0) callLog << ", ";
                callLog << frame.args[k];
            }
            callLog << ")";
            executionLog.push_back(callLog.str());

            callStack.push_back(frame);
            pc = fIt->second;
            break;
        }

        case OpCode::OP_PARAM_IN: {
            if (callStack.empty()) {
                cerr << "VM Runtime Error: 'param_in' outside active function call" << endl;
                exit(1);
            }
            CallFrame& curFrame = callStack.back();
            int argVal = 0;
            if (curFrame.nextArgIdx < (int)curFrame.args.size()) {
                argVal = curFrame.args[curFrame.nextArgIdx++];
            }
            storeValue(instr.result, argVal);
            pc++;
            break;
        }

        case OpCode::OP_RETURN: {
            int retVal = evalOperand(instr.arg1);

            if (callStack.size() <= 1) {
                mainReturnValue = retVal;
                executionLog.push_back("[RET]  main returned " + to_string(retVal));
                cout << "[RET] Program exited from main() with return value = " << retVal << endl;
                halted = true;
            }
            else {
                CallFrame frame = callStack.back();
                callStack.pop_back();

                // Restore caller's local symbols so recursive or nested calls preserve caller state
                for (size_t s = 0; s < symbolTable.size(); s++) {
                    const SymbolEntry& sym = symbolTable[s];
                    if (sym.scope == frame.callerName && sym.scope != "global") {
                        int sz = (sym.type == "int") ? 4 : ((sym.type == "char") ? 1 : 0);
                        if (sz > 0 && sym.address + sz <= (int)memory.size()) {
                            memcpy(&memory[sym.address], &frame.savedMemory[sym.address], sz);
                        }
                    }
                }

                if (!frame.returnDest.empty()) {
                    storeValue(frame.returnDest, retVal);
                }

                executionLog.push_back("[RET]  " + frame.funcName + " returned " + to_string(retVal) +
                    (frame.returnDest.empty() ? "" : (" -> " + frame.returnDest)));

                pc = frame.returnPC;
            }
            break;
        }

        case OpCode::OP_ENDFUNC: {
            if (callStack.size() <= 1) {
                mainReturnValue = 0;
                executionLog.push_back("[RET]  main finished (endfunc)");
                halted = true;
            }
            else {
                CallFrame frame = callStack.back();
                callStack.pop_back();

                for (size_t s = 0; s < symbolTable.size(); s++) {
                    const SymbolEntry& sym = symbolTable[s];
                    if (sym.scope == frame.callerName && sym.scope != "global") {
                        int sz = (sym.type == "int") ? 4 : ((sym.type == "char") ? 1 : 0);
                        if (sz > 0 && sym.address + sz <= (int)memory.size()) {
                            memcpy(&memory[sym.address], &frame.savedMemory[sym.address], sz);
                        }
                    }
                }

                if (!frame.returnDest.empty()) {
                    storeValue(frame.returnDest, 0);
                }
                pc = frame.returnPC;
            }
            break;
        }
        }
    }

    cout << "==================================================================" << endl;
    hasExecuted = true;
    return mainReturnValue;
}

// ---------------- Reporting & Output Generators ----------------

void VirtualMachine::printInstructionTable() const {
    cout << "\n======================================================================================" << endl;
    cout << "                   VIRTUAL MACHINE QUADRUPLE / INSTRUCTION TABLE                      " << endl;
    cout << "======================================================================================" << endl;
    cout << left
         << setw(6)  << "Line"
         << setw(8)  << "OpID"
         << setw(12) << "Mnemonic"
         << setw(24) << "Arg1"
         << setw(16) << "Arg2"
         << setw(24) << "Result / Target" << endl;
    cout << "--------------------------------------------------------------------------------------" << endl;
    for (size_t i = 0; i < instructions.size(); i++) {
        const VMInstruction& ins = instructions[i];
        cout << left
             << setw(6)  << ins.lineNo
             << setw(8)  << static_cast<int>(ins.op)
             << setw(12) << opCodeName(ins.op)
             << setw(24) << formatOperandAddress(ins.arg1)
             << setw(16) << formatOperandAddress(ins.arg2)
             << setw(24) << formatOperandAddress(ins.result) << endl;
    }
    cout << "======================================================================================" << endl;
}

void VirtualMachine::printMemoryState(const string& title) const {
    cout << "\n==================================================================================" << endl;
    cout << "  " << title << endl;
    cout << "==================================================================================" << endl;
    cout << left
         << setw(16) << "Name"
         << setw(14) << "Scope"
         << setw(14) << "Type"
         << setw(12) << "Address"
         << setw(14) << "Init Value"
         << setw(14) << "Current Mem" << endl;
    cout << "----------------------------------------------------------------------------------" << endl;
    for (size_t i = 0; i < symbolTable.size(); i++) {
        const SymbolEntry& sym = symbolTable[i];
        cout << left
             << setw(16) << sym.name
             << setw(14) << (sym.scope.empty() ? "global" : sym.scope)
             << setw(14) << sym.type
             << setw(12) << sym.address
             << setw(14) << sym.initialValue
             << setw(14) << formatSymbolValue(sym, memory) << endl;
    }
    cout << "==================================================================================" << endl;
}

void VirtualMachine::writeExecutionReport(const string& fileName) const {
    ofstream fout(fileName.c_str());
    if (!fout) {
        cerr << "Cannot open VM report output file: " << fileName << endl;
        return;
    }

    fout << "======================================================================================" << endl;
    fout << "                   VIRTUAL MACHINE QUADRUPLE / INSTRUCTION TABLE                      " << endl;
    fout << "======================================================================================" << endl;
    fout << left
         << setw(6)  << "Line"
         << setw(8)  << "OpID"
         << setw(12) << "Mnemonic"
         << setw(24) << "Arg1"
         << setw(16) << "Arg2"
         << setw(24) << "Result / Target" << endl;
    fout << "--------------------------------------------------------------------------------------" << endl;
    for (size_t i = 0; i < instructions.size(); i++) {
        const VMInstruction& ins = instructions[i];
        fout << left
             << setw(6)  << ins.lineNo
             << setw(8)  << static_cast<int>(ins.op)
             << setw(12) << opCodeName(ins.op)
             << setw(24) << formatOperandAddress(ins.arg1)
             << setw(16) << formatOperandAddress(ins.arg2)
             << setw(24) << formatOperandAddress(ins.result) << endl;
    }
    fout << "======================================================================================" << endl;

    fout << "\n==================================================================================" << endl;
    fout << "                            EXECUTION TRACE & I/O LOG                             " << endl;
    fout << "==================================================================================" << endl;
    for (size_t i = 0; i < executionLog.size(); i++) {
        fout << "  " << executionLog[i] << endl;
    }
    fout << "----------------------------------------------------------------------------------" << endl;
    fout << "  Program Exit Status (main return value): " << mainReturnValue << endl;
    fout << "==================================================================================" << endl;

    fout << "\n==================================================================================" << endl;
    fout << "                    VIRTUAL MACHINE MEMORY STATE (POST-EXECUTION)                 " << endl;
    fout << "==================================================================================" << endl;
    fout << left
         << setw(16) << "Name"
         << setw(14) << "Scope"
         << setw(14) << "Type"
         << setw(12) << "Address"
         << setw(14) << "Init Value"
         << setw(14) << "Final Memory" << endl;
    fout << "----------------------------------------------------------------------------------" << endl;
    for (size_t i = 0; i < symbolTable.size(); i++) {
        const SymbolEntry& sym = symbolTable[i];
        fout << left
             << setw(16) << sym.name
             << setw(14) << (sym.scope.empty() ? "global" : sym.scope)
             << setw(14) << sym.type
             << setw(12) << sym.address
             << setw(14) << sym.initialValue
             << setw(14) << formatSymbolValue(sym, memory) << endl;
    }
    fout << "==================================================================================" << endl;
    fout.close();
}

// ======================== main.cpp ========================
/* ================================================================
   main.cpp -- Compiler & Virtual Machine Driver.
   Reads a .cmm source program, runs it through:
     Phase 1: Lexical Analyzer (Assignment 1)
     Phase 2: Recursive-Descent LL(1) Parser (Assignment 2)
     Phase 3: Three-Address Code & Symbol Table ICG (Assignment 3)
     Phase 4: Virtual Machine (VM) TAC Interpreter/Executor (Assignment 4)
   Generates three output files:
     1. tac.txt          (Three-Address Code)
     2. symbol_table.txt (Symbol Table)
     3. vm_output.txt    (VM Quadruple Table, Execution Log & Memory State)
   ================================================================ */


using namespace std;

int main(int argc, char* argv[]) {
    string fileName  = "valid.cmm";
    string tacFile   = "tac.txt";
    string symFile   = "symbol_table.txt";
    string vmOutFile = "vm_output.txt";

    if (argc > 1) fileName  = argv[1];
    if (argc > 2) tacFile   = argv[2];
    if (argc > 3) symFile   = argv[3];
    if (argc > 4) vmOutFile = argv[4];

    // Phase 1-3: Lexing, Parsing, and Intermediate Code Generation
    Lexer lexer(fileName);
    Parser parser(lexer);

    parser.parseProgram();

    cout << "Parsing and Intermediate Code Generation completed successfully for \""
         << fileName << "\"." << endl;

    parser.writeTAC(tacFile);
    parser.writeSymbolTable(symFile);

    parser.printTAC();
    parser.printSymbolTable();

    // Phase 4: Virtual Machine Execution of Three-Address Code
    VirtualMachine vm(parser.getSymbolTable(), parser.getTAC());
    vm.printInstructionTable();
    vm.execute();
    vm.printMemoryState("VIRTUAL MACHINE MEMORY STATE (POST-EXECUTION)");
    vm.writeExecutionReport(vmOutFile);

    cout << "\nOutput files generated:" << endl;
    cout << "  1. Three-Address Code : " << tacFile << endl;
    cout << "  2. Symbol Table       : " << symFile << endl;
    cout << "  3. VM Execution Report: " << vmOutFile << endl;

    return 0;
}



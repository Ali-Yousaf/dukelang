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

#ifndef LEXER_H
#define LEXER_H

#include <string>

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

#endif

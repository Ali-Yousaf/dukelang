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

#include "lexer.h"
#include <fstream>
#include <iostream>
#include <cctype>
#include <cstdlib>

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

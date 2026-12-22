/* ================================================================
   lexer.js -- DukeLang Phase 1: Lexical Analyzer (DFA)
   Direct port of the C++ C-- DFA Lexer (lexer.h / lexer.cpp)
   adapted for DukeLang.

   DFA State Table (preserved from lexer.cpp + DukeLang extensions):
     0            dispatch / start state
     1 -> 2       identifier / keyword
     3 -> 4       integer constant
     5,6 -> 7     char constant ('a', '\n')
     8,9,10       relop on '<'   (< , <=)
     11,12,13     relop on '>'   (> , >=)
     14,15,16     relop/assign on '=' (= , ==)
     17,18        relop on '!'   (!=)
     20           addop (+ , -)
     21           mulop (* , %)
     22,23        '/' lookahead -> divop
     24,25,26     line comment   (//...)      -> discard
     27,28,29     block comment  (/* ... *\/) -> discard
     30           delimiter      (; , ( ) { })
     31,32        string literal ("...")
   ================================================================ */

(function (root) {
  const DukeLang = (root.DukeLang = root.DukeLang || {});

  const TokenType = Object.freeze({
    KW_DUKE: "KW_DUKE",     // duke (entry point)
    KW_INT: "KW_INT",       // num
    KW_CHAR: "KW_CHAR",     // ch
    KW_IF: "KW_IF",         // when
    KW_ELSE: "KW_ELSE",     // else
    KW_WHILE: "KW_WHILE",   // loop
    KW_FOR: "KW_FOR",       // for
    KW_IN: "KW_IN",         // ask
    KW_OUT: "KW_OUT",       // say
    KW_RETURN: "KW_RETURN", // give
    KW_TRUE: "KW_TRUE",     // true
    KW_FALSE: "KW_FALSE",   // false

    ID: "ID",
    NUM: "NUM",
    CHARLIT: "CHARLIT",
    STRLIT: "STRLIT",

    LT: "LT",
    LE: "LE",
    GT: "GT",
    GE: "GE",
    EQ: "EQ",
    NEQ: "NEQ",

    ASSIGN: "ASSIGN",
    PLUS: "PLUS",
    MINUS: "MINUS",
    STAR: "STAR",
    SLASH: "SLASH",
    MOD: "MOD",

    SEMI: "SEMI",
    COMMA: "COMMA",
    LPAREN: "LPAREN",
    RPAREN: "RPAREN",
    LBRACE: "LBRACE",
    RBRACE: "RBRACE",

    TOK_EOF: "TOK_EOF",
  });

  const KEYWORDS = Object.freeze({
    duke: TokenType.KW_DUKE,
    num: TokenType.KW_INT,
    ch: TokenType.KW_CHAR,
    when: TokenType.KW_IF,
    else: TokenType.KW_ELSE,
    loop: TokenType.KW_WHILE,
    for: TokenType.KW_FOR,
    ask: TokenType.KW_IN,
    say: TokenType.KW_OUT,
    give: TokenType.KW_RETURN,
    true: TokenType.KW_TRUE,
    false: TokenType.KW_FALSE,
  });

  function tokenTypeName(t) {
    const names = {
      [TokenType.KW_DUKE]: "'duke'",
      [TokenType.KW_INT]: "'num'",
      [TokenType.KW_CHAR]: "'ch'",
      [TokenType.KW_IF]: "'when'",
      [TokenType.KW_ELSE]: "'else'",
      [TokenType.KW_WHILE]: "'loop'",
      [TokenType.KW_FOR]: "'for'",
      [TokenType.KW_IN]: "'ask'",
      [TokenType.KW_OUT]: "'say'",
      [TokenType.KW_RETURN]: "'give'",
      [TokenType.KW_TRUE]: "'true'",
      [TokenType.KW_FALSE]: "'false'",
      [TokenType.ID]: "identifier",
      [TokenType.NUM]: "number",
      [TokenType.CHARLIT]: "char literal",
      [TokenType.STRLIT]: "string literal",
      [TokenType.LT]: "'<'",
      [TokenType.LE]: "'<='",
      [TokenType.GT]: "'>'",
      [TokenType.GE]: "'>='",
      [TokenType.EQ]: "'=='",
      [TokenType.NEQ]: "'!='",
      [TokenType.ASSIGN]: "'='",
      [TokenType.PLUS]: "'+'",
      [TokenType.MINUS]: "'-'",
      [TokenType.STAR]: "'*'",
      [TokenType.SLASH]: "'/'",
      [TokenType.MOD]: "'%'",
      [TokenType.SEMI]: "';'",
      [TokenType.COMMA]: "','",
      [TokenType.LPAREN]: "'('",
      [TokenType.RPAREN]: "')'",
      [TokenType.LBRACE]: "'{'",
      [TokenType.RBRACE]: "'}'",
      [TokenType.TOK_EOF]: "end of file",
    };
    return names[t] || "?";
  }

  function isAlphaSafe(c) {
    return (c >= "a" && c <= "z") || (c >= "A" && c <= "Z") || c === "_";
  }

  function isDigitSafe(c) {
    return c >= "0" && c <= "9";
  }

  function isAlnumSafe(c) {
    return isAlphaSafe(c) || isDigitSafe(c);
  }

  class Lexer {
    constructor(source) {
      this.src = (source || "").replace(/\r\n/g, "\n") + "\n";
      this.n = this.src.length;
      this.i = 0;
      this.start = 0;
      this.line = 1;
      this.state = 0;
      this.errors = [];
      this.emittedTokens = [];
    }

    curChar() {
      return this.i < this.n ? this.src[this.i] : "\0";
    }

    static keywordOrId(s) {
      return Object.prototype.hasOwnProperty.call(KEYWORDS, s)
        ? KEYWORDS[s]
        : TokenType.ID;
    }

    recordAndReturn(tok) {
      if (tok.type !== TokenType.TOK_EOF) {
        this.emittedTokens.push(tok);
      }
      return tok;
    }

    getNextToken() {
      let path = [0];

      while (true) {
        const c = this.curChar();

        switch (this.state) {
          case 0:
            this.start = this.i;
            path = [0];

            if (c === "\0") {
              return {
                type: TokenType.TOK_EOF,
                lexeme: "",
                line: this.line,
                dfaPath: "0 (EOF)",
              };
            } else if (c === "\n") {
              this.line++;
              this.i++;
            } else if (c === " " || c === "\t" || c === "\r") {
              this.i++;
            } else if (isAlphaSafe(c)) {
              this.i++;
              this.state = 1;
              path.push(1);
            } else if (isDigitSafe(c)) {
              this.i++;
              this.state = 3;
              path.push(3);
            } else if (c === "'") {
              this.i++;
              this.state = 5;
              path.push(5);
            } else if (c === '"') {
              this.i++;
              this.state = 31;
              path.push(31);
            } else if (c === "<") {
              this.i++;
              this.state = 8;
              path.push(8);
            } else if (c === ">") {
              this.i++;
              this.state = 11;
              path.push(11);
            } else if (c === "=") {
              this.i++;
              this.state = 14;
              path.push(14);
            } else if (c === "!") {
              this.i++;
              this.state = 17;
              path.push(17);
            } else if (c === "+" || c === "-") {
              this.i++;
              this.state = 20;
              path.push(20);
            } else if (c === "*" || c === "%") {
              this.i++;
              this.state = 21;
              path.push(21);
            } else if (c === "/") {
              this.i++;
              this.state = 22;
              path.push(22);
            } else if (
              c === ";" ||
              c === "," ||
              c === "(" ||
              c === ")" ||
              c === "{" ||
              c === "}"
            ) {
              this.i++;
              this.state = 30;
              path.push(30);
            } else {
              this.errors.push({
                phase: "Lexer",
                line: this.line,
                message: `Unrecognized character '${c}'`,
              });
              this.i++;
              this.state = 0;
            }
            break;

          case 1:
            this.i++;
            if (isAlnumSafe(c)) {
              this.state = 1;
            } else {
              this.state = 2;
              path.push(2);
            }
            break;

          case 2: {
            this.i--;
            const lex = this.src.slice(this.start, this.i);
            const t = Lexer.keywordOrId(lex);
            this.state = 0;
            return this.recordAndReturn({
              type: t,
              lexeme: lex,
              line: this.line,
              dfaPath: path.join(" → "),
            });
          }

          case 3:
            this.i++;
            if (isDigitSafe(c)) {
              this.state = 3;
            } else {
              this.state = 4;
              path.push(4);
            }
            break;

          case 4: {
            this.i--;
            const lex = this.src.slice(this.start, this.i);
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.NUM,
              lexeme: lex,
              line: this.line,
              dfaPath: path.join(" → "),
            });
          }

          case 5:
            if (c === "\\" && this.i + 1 < this.n) {
              this.i += 2;
              this.state = 6;
              path.push(6);
            } else if (c === "\0" || c === "\n") {
              this.errors.push({
                phase: "Lexer",
                line: this.line,
                message: "Unterminated char literal",
              });
              this.state = 0;
            } else {
              this.i++;
              this.state = 6;
              path.push(6);
            }
            break;

          case 6:
            if (c === "'") {
              this.i++;
              this.state = 7;
              path.push(7);
            } else {
              this.errors.push({
                phase: "Lexer",
                line: this.line,
                message: "Expected closing quote (') in char literal",
              });
              this.state = 0;
            }
            break;

          case 7: {
            const lex = this.src.slice(this.start, this.i);
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.CHARLIT,
              lexeme: lex,
              line: this.line,
              dfaPath: path.join(" → "),
            });
          }

          case 31:
            if (c === "\0" || c === "\n") {
              this.errors.push({
                phase: "Lexer",
                line: this.line,
                message: "Unterminated string literal",
              });
              this.state = 0;
            } else if (c === "\\" && this.i + 1 < this.n) {
              this.i += 2;
              this.state = 31;
            } else if (c === '"') {
              this.i++;
              this.state = 32;
              path.push(32);
            } else {
              this.i++;
              this.state = 31;
            }
            break;

          case 32: {
            const lex = this.src.slice(this.start, this.i);
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.STRLIT,
              lexeme: lex,
              line: this.line,
              dfaPath: path.join(" → "),
            });
          }

          case 8:
            this.i++;
            if (c === "=") {
              this.state = 9;
              path.push(9);
            } else {
              this.state = 10;
              path.push(10);
            }
            break;

          case 9:
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.LE,
              lexeme: "<=",
              line: this.line,
              dfaPath: path.join(" → "),
            });

          case 10:
            this.i--;
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.LT,
              lexeme: "<",
              line: this.line,
              dfaPath: path.join(" → "),
            });

          case 11:
            this.i++;
            if (c === "=") {
              this.state = 12;
              path.push(12);
            } else {
              this.state = 13;
              path.push(13);
            }
            break;

          case 12:
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.GE,
              lexeme: ">=",
              line: this.line,
              dfaPath: path.join(" → "),
            });

          case 13:
            this.i--;
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.GT,
              lexeme: ">",
              line: this.line,
              dfaPath: path.join(" → "),
            });

          case 14:
            this.i++;
            if (c === "=") {
              this.state = 15;
              path.push(15);
            } else {
              this.state = 16;
              path.push(16);
            }
            break;

          case 15:
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.EQ,
              lexeme: "==",
              line: this.line,
              dfaPath: path.join(" → "),
            });

          case 16:
            this.i--;
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.ASSIGN,
              lexeme: "=",
              line: this.line,
              dfaPath: path.join(" → "),
            });

          case 17:
            if (c === "=") {
              this.i++;
              this.state = 18;
              path.push(18);
            } else {
              this.errors.push({
                phase: "Lexer",
                line: this.line,
                message: "Expected '=' after '!' (use '!=' for not-equal)",
              });
              this.state = 0;
            }
            break;

          case 18:
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.NEQ,
              lexeme: "!=",
              line: this.line,
              dfaPath: path.join(" → "),
            });

          case 20: {
            const lex = this.src.slice(this.start, this.start + 1);
            this.state = 0;
            return this.recordAndReturn({
              type: lex === "+" ? TokenType.PLUS : TokenType.MINUS,
              lexeme: lex,
              line: this.line,
              dfaPath: path.join(" → "),
            });
          }

          case 21: {
            const lex = this.src.slice(this.start, this.start + 1);
            this.state = 0;
            return this.recordAndReturn({
              type: lex === "*" ? TokenType.STAR : TokenType.MOD,
              lexeme: lex,
              line: this.line,
              dfaPath: path.join(" → "),
            });
          }

          case 22:
            this.i++;
            if (c === "/") {
              this.state = 24;
            } else if (c === "*") {
              this.state = 27;
            } else {
              this.state = 23;
              path.push(23);
            }
            break;

          case 23:
            this.i--;
            this.state = 0;
            return this.recordAndReturn({
              type: TokenType.SLASH,
              lexeme: "/",
              line: this.line,
              dfaPath: path.join(" → "),
            });

          case 24:
            if (c === "\n" || c === "\0") this.state = 26;
            else {
              this.i++;
              this.state = 25;
            }
            break;

          case 25:
            if (c === "\n" || c === "\0") this.state = 26;
            else {
              this.i++;
              this.state = 25;
            }
            break;

          case 26:
            this.state = 0;
            break;

          case 27:
            if (c === "\0") {
              this.errors.push({
                phase: "Lexer",
                line: this.line,
                message: "Unterminated block comment (missing '*/')",
              });
              this.state = 0;
            } else if (c === "*") {
              this.i++;
              this.state = 28;
            } else {
              if (c === "\n") this.line++;
              this.i++;
              this.state = 27;
            }
            break;

          case 28:
            if (c === "/") {
              this.i++;
              this.state = 29;
            } else if (c === "*") {
              this.i++;
              this.state = 28;
            } else if (c === "\0") {
              this.errors.push({
                phase: "Lexer",
                line: this.line,
                message: "Unterminated block comment (missing '*/')",
              });
              this.state = 0;
            } else {
              if (c === "\n") this.line++;
              this.i++;
              this.state = 27;
            }
            break;

          case 29:
            this.state = 0;
            break;

          case 30: {
            const lex = this.src.slice(this.start, this.start + 1);
            let t;
            switch (lex) {
              case ";": t = TokenType.SEMI; break;
              case ",": t = TokenType.COMMA; break;
              case "(": t = TokenType.LPAREN; break;
              case ")": t = TokenType.RPAREN; break;
              case "{": t = TokenType.LBRACE; break;
              default: t = TokenType.RBRACE; break;
            }
            this.state = 0;
            return this.recordAndReturn({
              type: t,
              lexeme: lex,
              line: this.line,
              dfaPath: path.join(" → "),
            });
          }
        }
      }
    }
  }

  DukeLang.TokenType = TokenType;
  DukeLang.KEYWORDS = KEYWORDS;
  DukeLang.tokenTypeName = tokenTypeName;
  DukeLang.Lexer = Lexer;
})(window);

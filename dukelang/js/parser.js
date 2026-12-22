/* ================================================================
   parser.js -- DukeLang Phases 2 & 3:
   Recursive-Descent LL(1) Parser + Three-Address Code (TAC) &
   Byte-Addressed Symbol Table Generator.

   Direct port of parser.h / parser.cpp from the C++ C-- compiler,
   adapted for DukeLang's clean syntax:
     - `duke { ... }` entry block (compiles to `func main:`)
     - `num` (4-byte int), `ch` (1-byte char)
     - `when (...) { ... } else when (...) { ... } else { ... }`
     - `loop (...) { ... }` (while) & `for (init; cond; step) { ... }`
     - `say <expr | "str">;`, `ask <id>;`, `give <expr>;`
     - `true` (1) / `false` (0), `!=`, `%`, functions & recursion
   ================================================================ */

(function (root) {
  const DukeLang = (root.DukeLang = root.DukeLang || {});

  class CompileError extends Error {
    constructor(phase, line, message) {
      super(`${phase} error (line ${line}): ${message}`);
      this.name = "CompileError";
      this.phase = phase;
      this.line = line;
      this.rawMessage = message;
    }
  }

  class Parser {
    constructor(lexer) {
      this.lex = lexer;
      this.cur = null;

      this.symbolTable = [];
      this.tac = [];
      this.nextAddress = 0;
      this.tempCount = 0;
      this.labelCount = 0;
      this.currentScope = "global";

      this.advance();
    }

    advance() {
      this.cur = this.lex.getNextToken();
    }

    match(expected) {
      const { tokenTypeName } = DukeLang;
      if (this.cur.type === expected) {
        this.advance();
      } else {
        const foundStr = this.cur.lexeme ? ` ('${this.cur.lexeme}')` : "";
        this.error(
          `Expected ${tokenTypeName(expected)} but found ${tokenTypeName(this.cur.type)}${foundStr}`
        );
      }
    }

    error(msg) {
      throw new CompileError("Syntax", this.cur.line, msg);
    }

    // ---------------- Symbol Table & TAC Helpers ----------------

    static isLiteralValue(s) {
      if (!s) return false;
      if (s[0] === "'" || s[0] === '"') return true;
      if (s[0] >= "0" && s[0] <= "9") return true;
      if (s[0] === "-" && s.length > 1 && s[1] >= "0" && s[1] <= "9") return true;
      return false;
    }

    findSymbol(name, scope = this.currentScope) {
      for (let idx = 0; idx < this.symbolTable.length; idx++) {
        if (this.symbolTable[idx].name === name && this.symbolTable[idx].scope === scope) {
          return idx;
        }
      }
      for (let idx = 0; idx < this.symbolTable.length; idx++) {
        if (this.symbolTable[idx].name === name && this.symbolTable[idx].scope === "global") {
          return idx;
        }
      }
      return -1;
    }

    findSymbolInExactScope(name, scope) {
      for (let idx = 0; idx < this.symbolTable.length; idx++) {
        if (this.symbolTable[idx].name === name && this.symbolTable[idx].scope === scope) {
          return idx;
        }
      }
      return -1;
    }

    addSymbol(name, type, initVal = "") {
      const targetScope = type.startsWith("func") ? "global" : this.currentScope;
      const existing = this.findSymbolInExactScope(name, targetScope);
      if (existing !== -1) {
        if (
          initVal &&
          (this.symbolTable[existing].initialValue === "0" ||
            this.symbolTable[existing].initialValue === "'\\0'")
        ) {
          this.symbolTable[existing].initialValue = initVal;
        }
        return existing;
      }

      const entry = {
        name,
        type, // "int", "char", "func (int)", "func (char)"
        dukeType:
          type === "int"
            ? "num"
            : type === "char"
            ? "ch"
            : type === "func (int)"
            ? "fn (num)"
            : type === "func (char)"
            ? "fn (ch)"
            : type,
        address: this.nextAddress,
        initialValue: "",
        scope: targetScope,
      };

      if (type === "int") {
        entry.initialValue = initVal || "0";
        this.nextAddress += 4;
      } else if (type === "char") {
        entry.initialValue = initVal || "'\\0'";
        this.nextAddress += 1;
      } else {
        entry.initialValue = initVal || "-";
      }

      this.symbolTable.push(entry);
      return this.symbolTable.length - 1;
    }

    newTemp(type = "int", initVal = "0") {
      this.tempCount++;
      const tName = "t" + this.tempCount;
      this.addSymbol(tName, type, initVal);
      return tName;
    }

    newLabel() {
      this.labelCount++;
      return "L" + this.labelCount;
    }

    emit(code) {
      this.tac.push("    " + code);
    }

    emitLabel(label) {
      this.tac.push(label + ":");
    }

    // ---------------- Token Classification Helpers ----------------

    isRelop(t) {
      const { TokenType } = DukeLang;
      return (
        t === TokenType.LT ||
        t === TokenType.LE ||
        t === TokenType.GT ||
        t === TokenType.GE ||
        t === TokenType.EQ ||
        t === TokenType.NEQ
      );
    }

    isAddop(t) {
      const { TokenType } = DukeLang;
      return t === TokenType.PLUS || t === TokenType.MINUS;
    }

    isMulop(t) {
      const { TokenType } = DukeLang;
      return t === TokenType.STAR || t === TokenType.SLASH || t === TokenType.MOD;
    }

    isTypeStart(t) {
      const { TokenType } = DukeLang;
      return t === TokenType.KW_INT || t === TokenType.KW_CHAR;
    }

    isStmtStart(t) {
      const { TokenType } = DukeLang;
      return (
        this.isTypeStart(t) ||
        t === TokenType.ID ||
        t === TokenType.KW_IF ||
        t === TokenType.KW_WHILE ||
        t === TokenType.KW_FOR ||
        t === TokenType.KW_IN ||
        t === TokenType.KW_OUT ||
        t === TokenType.KW_RETURN
      );
    }

    // ---------------- Recursive-Descent Grammar + ICG ----------------

    parseProgram() {
      const { TokenType } = DukeLang;
      while (this.cur.type !== TokenType.TOK_EOF) {
        if (this.cur.type === TokenType.KW_DUKE) {
          this.parseDukeEntry();
        } else if (this.isTypeStart(this.cur.type)) {
          this.parseDecl();
        } else if (this.isStmtStart(this.cur.type)) {
          this.parseStmt();
        } else {
          this.error(
            `Unexpected token '${this.cur.lexeme}' (expected 'duke', 'num', 'ch', or a statement)`
          );
        }
      }
      return {
        tac: this.tac,
        symbolTable: this.symbolTable,
        tokens: this.lex.emittedTokens,
        lexErrors: this.lex.errors,
      };
    }

    // DukeEntry -> 'duke' Block  (compiles directly to `func main:`)
    parseDukeEntry() {
      const { TokenType } = DukeLang;
      this.match(TokenType.KW_DUKE);
      this.addSymbol("main", "func (int)", "-");
      const prevScope = this.currentScope;
      this.currentScope = "main";
      this.emitLabel("func main");
      this.parseBlock();
      this.emit("endfunc main");
      this.currentScope = prevScope;
    }

    // Decl -> Type id Decl'
    parseDecl() {
      const { TokenType } = DukeLang;
      const type = this.parseType();
      const idName = this.cur.lexeme;
      this.match(TokenType.ID);
      this.parseDeclPrime(type, idName);
    }

    // Decl' -> ';' | '=' Expr ';' | '(' ParamList ')' Block
    parseDeclPrime(type, idName) {
      const { TokenType } = DukeLang;
      if (this.cur.type === TokenType.SEMI) {
        this.match(TokenType.SEMI);
        this.addSymbol(idName, type);
      } else if (this.cur.type === TokenType.ASSIGN) {
        this.match(TokenType.ASSIGN);
        const idx = this.addSymbol(idName, type);
        const exprPlace = this.parseExpr();
        this.match(TokenType.SEMI);
        if (idx !== -1 && Parser.isLiteralValue(exprPlace)) {
          this.symbolTable[idx].initialValue = exprPlace;
        }
        this.emit(`${idName} = ${exprPlace}`);
      } else if (this.cur.type === TokenType.LPAREN) {
        this.match(TokenType.LPAREN);
        this.addSymbol(idName, `func (${type})`, "-");
        const prevScope = this.currentScope;
        this.currentScope = idName;
        this.emitLabel(`func ${idName}`);
        this.parseParamList();
        this.match(TokenType.RPAREN);
        this.parseBlock();
        this.emit(`endfunc ${idName}`);
        this.currentScope = prevScope;
      } else {
        this.error("Expected ';', '=' or '(' after identifier in declaration");
      }
    }

    parseParamList() {
      const { TokenType } = DukeLang;
      if (this.isTypeStart(this.cur.type)) {
        const pType = this.parseType();
        const pName = this.cur.lexeme;
        this.match(TokenType.ID);
        this.addSymbol(pName, pType);
        this.emit(`param_in ${pName}`);
        this.parseParamListTail();
      }
    }

    parseParamListTail() {
      const { TokenType } = DukeLang;
      while (this.cur.type === TokenType.COMMA) {
        this.match(TokenType.COMMA);
        const pType = this.parseType();
        const pName = this.cur.lexeme;
        this.match(TokenType.ID);
        this.addSymbol(pName, pType);
        this.emit(`param_in ${pName}`);
      }
    }

    parseType() {
      const { TokenType } = DukeLang;
      if (this.cur.type === TokenType.KW_INT) {
        this.match(TokenType.KW_INT);
        return "int";
      } else if (this.cur.type === TokenType.KW_CHAR) {
        this.match(TokenType.KW_CHAR);
        return "char";
      } else {
        this.error("Expected type 'num' or 'ch'");
      }
    }

    parseBlock() {
      const { TokenType } = DukeLang;
      this.match(TokenType.LBRACE);
      this.parseStmtList();
      this.match(TokenType.RBRACE);
    }

    parseStmtList() {
      while (this.isStmtStart(this.cur.type)) {
        this.parseStmt();
      }
    }

    parseIfStmt() {
      const { TokenType } = DukeLang;
      this.match(TokenType.KW_IF);
      this.match(TokenType.LPAREN);
      const condPlace = this.parseExpr();
      this.match(TokenType.RPAREN);

      const trueLabel = this.newLabel();
      const falseLabel = this.newLabel();

      this.emit(`if ${condPlace} goto ${trueLabel}`);
      this.emit(`goto ${falseLabel}`);
      this.emitLabel(trueLabel);

      this.parseBlock();
      this.parseElsePart(falseLabel);
    }

    parseStmt() {
      const { TokenType } = DukeLang;

      if (this.isTypeStart(this.cur.type)) {
        const type = this.parseType();
        const idName = this.cur.lexeme;
        this.match(TokenType.ID);
        this.parseVarDeclTail(type, idName);
      } else if (this.cur.type === TokenType.ID) {
        const idName = this.cur.lexeme;
        this.match(TokenType.ID);
        this.parseIdStmtTail(idName);
      } else if (this.cur.type === TokenType.KW_IF) {
        this.parseIfStmt();
      } else if (this.cur.type === TokenType.KW_WHILE) {
        // loop (cond) { body }
        this.match(TokenType.KW_WHILE);
        const startLabel = this.newLabel();
        this.emitLabel(startLabel);

        this.match(TokenType.LPAREN);
        const condPlace = this.parseExpr();
        this.match(TokenType.RPAREN);

        const bodyLabel = this.newLabel();
        const exitLabel = this.newLabel();

        this.emit(`if ${condPlace} goto ${bodyLabel}`);
        this.emit(`goto ${exitLabel}`);
        this.emitLabel(bodyLabel);

        this.parseBlock();

        this.emit(`goto ${startLabel}`);
        this.emitLabel(exitLabel);
      } else if (this.cur.type === TokenType.KW_FOR) {
        // for (init; cond; step) { body }
        this.match(TokenType.KW_FOR);
        this.match(TokenType.LPAREN);

        if (this.isTypeStart(this.cur.type)) {
          const type = this.parseType();
          const idName = this.cur.lexeme;
          this.match(TokenType.ID);
          this.parseVarDeclTail(type, idName);
        } else if (this.cur.type === TokenType.ID) {
          const idName = this.cur.lexeme;
          this.match(TokenType.ID);
          this.parseIdStmtTail(idName);
        } else {
          this.match(TokenType.SEMI);
        }

        const startLabel = this.newLabel();
        this.emitLabel(startLabel);

        let condPlace = "1";
        if (this.cur.type !== TokenType.SEMI) {
          condPlace = this.parseExpr();
        }
        this.match(TokenType.SEMI);

        const savedTac = this.tac;
        this.tac = [];
        if (this.cur.type === TokenType.ID) {
          const stepId = this.cur.lexeme;
          this.match(TokenType.ID);
          if (this.findSymbol(stepId) === -1) {
            this.addSymbol(stepId, "int");
          }
          this.match(TokenType.ASSIGN);
          const stepExpr = this.parseExpr();
          this.emit(`${stepId} = ${stepExpr}`);
        }
        const stepTac = this.tac;
        this.tac = savedTac;

        this.match(TokenType.RPAREN);

        const bodyLabel = this.newLabel();
        const exitLabel = this.newLabel();

        this.emit(`if ${condPlace} goto ${bodyLabel}`);
        this.emit(`goto ${exitLabel}`);
        this.emitLabel(bodyLabel);

        this.parseBlock();

        for (const line of stepTac) {
          this.tac.push(line);
        }
        this.emit(`goto ${startLabel}`);
        this.emitLabel(exitLabel);
      } else if (this.cur.type === TokenType.KW_IN) {
        this.match(TokenType.KW_IN);
        const idName = this.cur.lexeme;
        this.match(TokenType.ID);
        if (this.findSymbol(idName) === -1) {
          this.addSymbol(idName, "int");
        }
        this.match(TokenType.SEMI);
        this.emit(`in ${idName}`);
      } else if (this.cur.type === TokenType.KW_OUT) {
        this.match(TokenType.KW_OUT);
        if (this.cur.type === TokenType.STRLIT) {
          const strVal = this.cur.lexeme;
          this.match(TokenType.STRLIT);
          this.match(TokenType.SEMI);
          this.emit(`out ${strVal}`);
        } else {
          const place = this.parseExpr();
          this.match(TokenType.SEMI);
          this.emit(`out ${place}`);
        }
      } else if (this.cur.type === TokenType.KW_RETURN) {
        this.match(TokenType.KW_RETURN);
        const exprPlace = this.parseExpr();
        this.match(TokenType.SEMI);
        this.emit(`return ${exprPlace}`);
      } else {
        this.error("Expected a statement");
      }
    }

    parseVarDeclTail(type, idName) {
      const { TokenType } = DukeLang;
      if (this.cur.type === TokenType.SEMI) {
        this.match(TokenType.SEMI);
        this.addSymbol(idName, type);
      } else if (this.cur.type === TokenType.ASSIGN) {
        this.match(TokenType.ASSIGN);
        const idx = this.addSymbol(idName, type);
        const exprPlace = this.parseExpr();
        this.match(TokenType.SEMI);
        if (idx !== -1 && Parser.isLiteralValue(exprPlace)) {
          this.symbolTable[idx].initialValue = exprPlace;
        }
        this.emit(`${idName} = ${exprPlace}`);
      } else {
        this.error("Expected ';' or '=' after variable declaration");
      }
    }

    parseIdStmtTail(idName) {
      const { TokenType } = DukeLang;
      if (this.cur.type === TokenType.ASSIGN) {
        if (this.findSymbol(idName) === -1) {
          this.addSymbol(idName, "int");
        }
        this.match(TokenType.ASSIGN);
        const exprPlace = this.parseExpr();
        this.match(TokenType.SEMI);

        const idx = this.findSymbol(idName);
        if (
          idx !== -1 &&
          (this.symbolTable[idx].initialValue === "0" ||
            this.symbolTable[idx].initialValue === "'\\0'")
        ) {
          if (Parser.isLiteralValue(exprPlace)) {
            this.symbolTable[idx].initialValue = exprPlace;
          }
        }
        this.emit(`${idName} = ${exprPlace}`);
      } else if (this.cur.type === TokenType.LPAREN) {
        this.match(TokenType.LPAREN);
        const args = this.parseArgList();
        this.match(TokenType.RPAREN);
        this.match(TokenType.SEMI);

        for (const a of args) {
          this.emit(`param ${a}`);
        }
        this.emit(`call ${idName}, ${args.length}`);
      } else {
        this.error("Expected '=' or '(' after identifier in statement");
      }
    }

    parseElsePart(falseLabel) {
      const { TokenType } = DukeLang;
      if (this.cur.type === TokenType.KW_ELSE) {
        const endLabel = this.newLabel();
        this.emit(`goto ${endLabel}`);
        this.emitLabel(falseLabel);
        this.match(TokenType.KW_ELSE);
        if (this.cur.type === TokenType.KW_IF) {
          this.parseIfStmt();
        } else {
          this.parseBlock();
        }
        this.emitLabel(endLabel);
      } else {
        this.emitLabel(falseLabel);
      }
    }

    parseArgList() {
      const { TokenType } = DukeLang;
      const args = [];
      if (
        this.cur.type === TokenType.LPAREN ||
        this.cur.type === TokenType.ID ||
        this.cur.type === TokenType.NUM ||
        this.cur.type === TokenType.CHARLIT ||
        this.cur.type === TokenType.KW_TRUE ||
        this.cur.type === TokenType.KW_FALSE ||
        this.cur.type === TokenType.MINUS
      ) {
        args.push(this.parseExpr());
        this.parseArgListTail(args);
      }
      return args;
    }

    parseArgListTail(args) {
      const { TokenType } = DukeLang;
      while (this.cur.type === TokenType.COMMA) {
        this.match(TokenType.COMMA);
        args.push(this.parseExpr());
      }
    }

    parseExpr() {
      const leftPlace = this.parseSimpleExpr();
      return this.parseExprPrime(leftPlace);
    }

    parseExprPrime(leftPlace) {
      if (this.isRelop(this.cur.type)) {
        const op = this.cur.lexeme;
        this.advance();
        const rightPlace = this.parseSimpleExpr();
        const temp = this.newTemp("int", "0");
        this.emit(`${temp} = ${leftPlace} ${op} ${rightPlace}`);
        return temp;
      }
      return leftPlace;
    }

    parseSimpleExpr() {
      const leftPlace = this.parseTerm();
      return this.parseSimpleExprPrime(leftPlace);
    }

    parseSimpleExprPrime(leftPlace) {
      let curLeft = leftPlace;
      while (this.isAddop(this.cur.type)) {
        const op = this.cur.lexeme;
        this.advance();
        const rightPlace = this.parseTerm();
        const temp = this.newTemp("int", "0");
        this.emit(`${temp} = ${curLeft} ${op} ${rightPlace}`);
        curLeft = temp;
      }
      return curLeft;
    }

    parseTerm() {
      const leftPlace = this.parseFactor();
      return this.parseTermPrime(leftPlace);
    }

    parseTermPrime(leftPlace) {
      let curLeft = leftPlace;
      while (this.isMulop(this.cur.type)) {
        const op = this.cur.lexeme;
        this.advance();
        const rightPlace = this.parseFactor();
        const temp = this.newTemp("int", "0");
        this.emit(`${temp} = ${curLeft} ${op} ${rightPlace}`);
        curLeft = temp;
      }
      return curLeft;
    }

    parseFactor() {
      const { TokenType } = DukeLang;
      if (this.cur.type === TokenType.LPAREN) {
        this.match(TokenType.LPAREN);
        const place = this.parseExpr();
        this.match(TokenType.RPAREN);
        return place;
      } else if (this.cur.type === TokenType.ID) {
        const idName = this.cur.lexeme;
        this.match(TokenType.ID);
        return this.parseFactorIdTail(idName);
      } else if (this.cur.type === TokenType.NUM) {
        const val = this.cur.lexeme;
        this.match(TokenType.NUM);
        return val;
      } else if (this.cur.type === TokenType.CHARLIT) {
        const val = this.cur.lexeme;
        this.match(TokenType.CHARLIT);
        return val;
      } else if (this.cur.type === TokenType.KW_TRUE) {
        this.match(TokenType.KW_TRUE);
        return "1";
      } else if (this.cur.type === TokenType.KW_FALSE) {
        this.match(TokenType.KW_FALSE);
        return "0";
      } else if (this.cur.type === TokenType.MINUS) {
        this.match(TokenType.MINUS);
        if (this.cur.type === TokenType.NUM) {
          const val = "-" + this.cur.lexeme;
          this.match(TokenType.NUM);
          return val;
        }
        const operand = this.parseFactor();
        const temp = this.newTemp("int", "0");
        this.emit(`${temp} = 0 - ${operand}`);
        return temp;
      } else {
        this.error("Expected an identifier, number, char, 'true'/'false', or '('");
      }
    }

    parseFactorIdTail(idName) {
      const { TokenType } = DukeLang;
      if (this.cur.type === TokenType.LPAREN) {
        this.match(TokenType.LPAREN);
        const args = this.parseArgList();
        this.match(TokenType.RPAREN);

        for (const a of args) {
          this.emit(`param ${a}`);
        }

        let retType = "int";
        const idx = this.findSymbol(idName, "global");
        if (idx !== -1 && this.symbolTable[idx].type === "func (char)") {
          retType = "char";
        }

        const temp = this.newTemp(retType, retType === "char" ? "'\\0'" : "0");
        this.emit(`${temp} = call ${idName}, ${args.length}`);
        return temp;
      } else {
        if (this.findSymbol(idName) === -1) {
          this.addSymbol(idName, "int");
        }
        return idName;
      }
    }
  }

  DukeLang.CompileError = CompileError;
  DukeLang.Parser = Parser;
})(window);

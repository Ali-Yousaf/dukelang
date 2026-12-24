/* ================================================================
   vm.js -- DukeLang Phase 4: Byte-Addressed Virtual Machine
   Direct port of vm.h / vm.cpp from the C-- Assignment 4 VM.

   Features preserved & enhanced for interactive browser execution:
     1. Byte-addressable memory (Uint8Array + DataView, 4B aura / 1B vibe)
        mapped directly from Symbol Table addresses & initial values.
     2. Quadruple Instruction Table (OpIDs 0..23) decoded from TAC.
     3. Global initialization statements before main() (or script mode).
     4. Arithmetic (+, -, *, /, %), relational (<, <=, >, >=, ==, !=),
        and conditional/unconditional branching (if-goto, goto).
     5. Functions with & without parameters, call stack activation
        records preserving caller local memory (full recursion support).
     6. Non-blocking interactive `spill` (in) & `yap` (out) plus
        step-by-step execution mode for the live debugger!
   ================================================================ */

(function (root) {
  const DukeLang = (root.DukeLang = root.DukeLang || {});

  const OpCode = Object.freeze({
    OP_NOP: 0,
    OP_FUNC: 1,
    OP_ENDFUNC: 2,
    OP_LABEL: 3,
    OP_ASSIGN: 4,
    OP_ADD: 5,
    OP_SUB: 6,
    OP_MUL: 7,
    OP_DIV: 8,
    OP_LT: 9,
    OP_LE: 10,
    OP_GT: 11,
    OP_GE: 12,
    OP_EQ: 13,
    OP_GOTO: 14,
    OP_IF_GOTO: 15,
    OP_IN: 16,
    OP_OUT: 17,
    OP_PARAM: 18,
    OP_PARAM_IN: 19,
    OP_CALL: 20,
    OP_RETURN: 21,
    OP_NEQ: 22,
    OP_MOD: 23,
  });

  const OPCODE_NAMES = Object.freeze({
    0: "NOP",
    1: "FUNC",
    2: "ENDFUNC",
    3: "LABEL",
    4: "ASSIGN",
    5: "ADD",
    6: "SUB",
    7: "MUL",
    8: "DIV",
    9: "LT",
    10: "LE",
    11: "GT",
    12: "GE",
    13: "EQ",
    14: "GOTO",
    15: "IF_GOTO",
    16: "IN",
    17: "OUT",
    18: "PARAM",
    19: "PARAM_IN",
    20: "CALL",
    21: "RETURN",
    22: "NEQ",
    23: "MOD",
  });

  class VMRuntimeError extends Error {
    constructor(lineNo, message) {
      super(`VM Runtime Error${lineNo ? ` (TAC #${lineNo})` : ""}: ${message}`);
      this.name = "VMRuntimeError";
      this.lineNo = lineNo;
      this.rawMessage = message;
    }
  }

  class VirtualMachine {
    constructor(symbolTable, tacLines, options = {}) {
      this.symbolTable = symbolTable.map((s) => ({ ...s }));
      this.rawTac = [...tacLines];
      this.maxSteps = options.maxSteps || 100000;
      this.maxCallDepth = options.maxCallDepth || 500;
      this.maxOutputLines = options.maxOutputLines || 500;
      this.maxStagnantHits = options.maxStagnantHits || 25;

      this.instructions = [];
      this.labelMap = new Map();
      this.funcMap = new Map();

      this.memory = new Uint8Array(4);
      this.view = new DataView(this.memory.buffer);
      this.initialMemorySnapshot = new Uint8Array(4);

      this.executionLog = [];
      this.consoleOutput = [];
      this.outputTruncatedCount = 0;
      this.mainReturnValue = 0;

      // Live execution state (supports run-to-end, chunked async, and step-by-step)
      this.pc = 0;
      this.callStack = [];
      this.pendingParams = [];
      this.inputQueue = [];
      this.stepsExecuted = 0;
      this.status = "READY"; // READY | RUNNING | WAITING_INPUT | HALTED | STOPPED | ERROR
      this.waitingForInput = null;
      this.lastExecutedPC = -1;
      this.lastModifiedAddresses = new Set();
      this.lastLoopKey = "";
      this.stagnantLoopHits = 0;

      this.initializeMemory();
      this.decodeInstructions();
      this.resetExecution([]);
    }

    // ---------------- Static Parsing Helpers ----------------

    static isNumberLiteral(s) {
      if (!s) return false;
      return /^[+-]?\d+$/.test(s);
    }

    static isCharLiteral(s) {
      return typeof s === "string" && s.length >= 3 && s[0] === "'" && s[s.length - 1] === "'";
    }

    static isStringLiteral(s) {
      return typeof s === "string" && s.length >= 2 && s[0] === '"' && s[s.length - 1] === '"';
    }

    static parseCharLiteral(s) {
      if (!VirtualMachine.isCharLiteral(s)) return 0;
      if (s[1] === "\\" && s.length >= 4) {
        switch (s[2]) {
          case "0": return 0;
          case "n": return 10;
          case "t": return 9;
          case "r": return 13;
          case "\\": return 92;
          case "'": return 39;
          default: return s.charCodeAt(2) & 0xff;
        }
      }
      return s.charCodeAt(1) & 0xff;
    }

    static parseStringLiteral(s) {
      if (!VirtualMachine.isStringLiteral(s)) return s;
      const inner = s.slice(1, -1);
      return inner.replace(/\\(n|t|r|"|\\)/g, (_, ch) => {
        if (ch === "n") return "\n";
        if (ch === "t") return "\t";
        if (ch === "r") return "\r";
        return ch;
      });
    }

    static tokenizeLine(s) {
      const tokens = [];
      const n = s.length;
      let i = 0;
      while (i < n) {
        while (i < n && /\s/.test(s[i])) i++;
        if (i >= n) break;

        if (s[i] === "'") {
          const start = i++;
          if (i < n && s[i] === "\\") i += 2;
          else if (i < n) i++;
          if (i < n && s[i] === "'") i++;
          tokens.push(s.slice(start, i));
        } else if (s[i] === '"') {
          const start = i++;
          while (i < n && s[i] !== '"') {
            if (s[i] === "\\" && i + 1 < n) i += 2;
            else i++;
          }
          if (i < n && s[i] === '"') i++;
          tokens.push(s.slice(start, i));
        } else {
          const start = i;
          while (i < n && !/\s/.test(s[i])) i++;
          let tok = s.slice(start, i);
          if (tok.length > 1 && tok.endsWith(",")) {
            tok = tok.slice(0, -1);
          }
          if (tok !== ",") {
            tokens.push(tok);
          }
        }
      }
      return tokens;
    }

    static opCodeName(op) {
      return OPCODE_NAMES[op] || "UNKNOWN";
    }

    // ---------------- Step 1: Memory Initialization ----------------

    initializeMemory() {
      let maxByteAddr = 0;
      for (const sym of this.symbolTable) {
        if (sym.type === "int") {
          maxByteAddr = Math.max(maxByteAddr, sym.address + 4);
        } else if (sym.type === "char") {
          maxByteAddr = Math.max(maxByteAddr, sym.address + 1);
        }
      }
      if (maxByteAddr < 4) maxByteAddr = 4;

      this.memory = new Uint8Array(maxByteAddr);
      this.view = new DataView(this.memory.buffer);

      for (const sym of this.symbolTable) {
        if (sym.type === "int") {
          let initVal = 0;
          if (VirtualMachine.isNumberLiteral(sym.initialValue)) {
            initVal = parseInt(sym.initialValue, 10) | 0;
          } else if (VirtualMachine.isCharLiteral(sym.initialValue)) {
            initVal = VirtualMachine.parseCharLiteral(sym.initialValue);
          }
          this.writeIntToMem(this.memory, sym.address, initVal);
        } else if (sym.type === "char") {
          let initCh = 0;
          if (VirtualMachine.isCharLiteral(sym.initialValue)) {
            initCh = VirtualMachine.parseCharLiteral(sym.initialValue);
          } else if (VirtualMachine.isNumberLiteral(sym.initialValue)) {
            initCh = parseInt(sym.initialValue, 10) & 0xff;
          }
          this.writeCharToMem(this.memory, sym.address, initCh);
        }
      }

      this.initialMemorySnapshot = new Uint8Array(this.memory);
    }

    // ---------------- Step 2: TAC Decoding & Label Resolution ----------------

    parseTACLine(line, lineNo) {
      const rawText = line.trim();
      const instr = {
        lineNo,
        op: OpCode.OP_NOP,
        arg1: "",
        arg2: "",
        result: "",
        rawText,
      };

      if (!rawText) return instr;

      if (rawText.startsWith("func ") && rawText.endsWith(":")) {
        instr.op = OpCode.OP_FUNC;
        instr.result = rawText.slice(5, -1).trim();
        return instr;
      }

      if (rawText.endsWith(":")) {
        instr.op = OpCode.OP_LABEL;
        instr.result = rawText.slice(0, -1).trim();
        return instr;
      }

      const tok = VirtualMachine.tokenizeLine(rawText);
      if (tok.length === 0) return instr;

      if (tok[0] === "endfunc" && tok.length >= 2) {
        instr.op = OpCode.OP_ENDFUNC;
        instr.result = tok[1];
      } else if (tok[0] === "goto" && tok.length >= 2) {
        instr.op = OpCode.OP_GOTO;
        instr.result = tok[1];
      } else if (tok[0] === "if" && tok.length >= 4 && tok[2] === "goto") {
        instr.op = OpCode.OP_IF_GOTO;
        instr.arg1 = tok[1];
        instr.result = tok[3];
      } else if (tok[0] === "in" && tok.length >= 2) {
        instr.op = OpCode.OP_IN;
        instr.result = tok[1];
      } else if (tok[0] === "out" && tok.length >= 2) {
        instr.op = OpCode.OP_OUT;
        instr.arg1 = tok[1];
      } else if (tok[0] === "param" && tok.length >= 2) {
        instr.op = OpCode.OP_PARAM;
        instr.arg1 = tok[1];
      } else if (tok[0] === "param_in" && tok.length >= 2) {
        instr.op = OpCode.OP_PARAM_IN;
        instr.result = tok[1];
      } else if (tok[0] === "call" && tok.length >= 2) {
        instr.op = OpCode.OP_CALL;
        instr.arg1 = tok[1];
        instr.arg2 = tok.length >= 3 ? tok[2] : "0";
        instr.result = "";
      } else if (tok[0] === "return") {
        instr.op = OpCode.OP_RETURN;
        instr.arg1 = tok.length >= 2 ? tok[1] : "0";
      } else if (tok.length >= 3 && tok[1] === "=") {
        instr.result = tok[0];

        if (tok[2] === "call" && tok.length >= 4) {
          instr.op = OpCode.OP_CALL;
          instr.arg1 = tok[3];
          instr.arg2 = tok.length >= 5 ? tok[4] : "0";
        } else if (tok.length >= 5) {
          instr.arg1 = tok[2];
          const opStr = tok[3];
          instr.arg2 = tok[4];

          switch (opStr) {
            case "+": instr.op = OpCode.OP_ADD; break;
            case "-": instr.op = OpCode.OP_SUB; break;
            case "*": instr.op = OpCode.OP_MUL; break;
            case "/": instr.op = OpCode.OP_DIV; break;
            case "%": instr.op = OpCode.OP_MOD; break;
            case "<": instr.op = OpCode.OP_LT; break;
            case "<=": instr.op = OpCode.OP_LE; break;
            case ">": instr.op = OpCode.OP_GT; break;
            case ">=": instr.op = OpCode.OP_GE; break;
            case "==": instr.op = OpCode.OP_EQ; break;
            case "!=": instr.op = OpCode.OP_NEQ; break;
          }
        } else {
          instr.op = OpCode.OP_ASSIGN;
          instr.arg1 = tok[2];
        }
      }

      return instr;
    }

    decodeInstructions() {
      this.instructions = [];
      this.labelMap.clear();
      this.funcMap.clear();

      for (let i = 0; i < this.rawTac.length; i++) {
        const instr = this.parseTACLine(this.rawTac[i], i + 1);
        const idx = this.instructions.length;
        this.instructions.push(instr);

        if (instr.op === OpCode.OP_LABEL) {
          this.labelMap.set(instr.result, idx);
        } else if (instr.op === OpCode.OP_FUNC) {
          this.funcMap.set(instr.result, idx);
          this.labelMap.set("func " + instr.result, idx);
        }
      }
    }

    // ---------------- Memory & Operand Helpers ----------------

    currentScopeName() {
      if (this.callStack.length === 0) return "global";
      return this.callStack[this.callStack.length - 1].funcName;
    }

    findSymbolIndex(name, preferredScope = this.currentScopeName()) {
      for (let i = 0; i < this.symbolTable.length; i++) {
        if (this.symbolTable[i].name === name && this.symbolTable[i].scope === preferredScope) {
          return i;
        }
      }
      for (let i = 0; i < this.symbolTable.length; i++) {
        if (this.symbolTable[i].name === name && this.symbolTable[i].scope === "global") {
          return i;
        }
      }
      for (let i = 0; i < this.symbolTable.length; i++) {
        if (this.symbolTable[i].name === name) {
          return i;
        }
      }
      return -1;
    }

    readIntFromMem(memBuf, address) {
      if (address < 0 || address + 4 > memBuf.length) return 0;
      const dv = new DataView(memBuf.buffer, memBuf.byteOffset, memBuf.byteLength);
      return dv.getInt32(address, true);
    }

    writeIntToMem(memBuf, address, val) {
      if (address < 0 || address + 4 > memBuf.length) return;
      const dv = new DataView(memBuf.buffer, memBuf.byteOffset, memBuf.byteLength);
      dv.setInt32(address, val | 0, true);
    }

    readCharFromMem(memBuf, address) {
      if (address < 0 || address + 1 > memBuf.length) return 0;
      return memBuf[address];
    }

    writeCharToMem(memBuf, address, val) {
      if (address < 0 || address + 1 > memBuf.length) return;
      memBuf[address] = val & 0xff;
    }

    evalOperand(op, lineNo = 0) {
      if (!op) return 0;
      if (VirtualMachine.isNumberLiteral(op)) {
        return parseInt(op, 10) | 0;
      }
      if (VirtualMachine.isCharLiteral(op)) {
        return VirtualMachine.parseCharLiteral(op);
      }

      const idx = this.findSymbolIndex(op);
      if (idx === -1) {
        throw new VMRuntimeError(lineNo, `Undefined symbol '${op}'`);
      }

      const sym = this.symbolTable[idx];
      if (sym.type === "int") {
        return this.readIntFromMem(this.memory, sym.address);
      } else if (sym.type === "char") {
        return this.readCharFromMem(this.memory, sym.address);
      }
      return 0;
    }

    storeValue(destName, val, lineNo = 0) {
      const idx = this.findSymbolIndex(destName);
      if (idx === -1) {
        throw new VMRuntimeError(lineNo, `Undefined destination symbol '${destName}'`);
      }

      const sym = this.symbolTable[idx];
      if (sym.type === "int") {
        this.writeIntToMem(this.memory, sym.address, val);
        this.lastModifiedAddresses.add(sym.address);
      } else if (sym.type === "char") {
        this.writeCharToMem(this.memory, sym.address, val);
        this.lastModifiedAddresses.add(sym.address);
      }
    }

    formatSymbolValue(sym, memBuf = this.memory) {
      if (sym.type === "int") {
        return String(this.readIntFromMem(memBuf, sym.address));
      } else if (sym.type === "char") {
        const code = this.readCharFromMem(memBuf, sym.address);
        if (code === 0) return "'\\0'";
        if (code === 10) return "'\\n'";
        if (code === 9) return "'\\t'";
        return `'${String.fromCharCode(code)}'`;
      }
      return "-";
    }

    formatOperandAddress(op) {
      if (!op) return "-";
      if (
        VirtualMachine.isNumberLiteral(op) ||
        VirtualMachine.isCharLiteral(op) ||
        VirtualMachine.isStringLiteral(op)
      ) {
        return `${op} (const)`;
      }
      if (this.labelMap.has(op)) {
        return `${op} (line ${this.labelMap.get(op) + 1})`;
      }
      if (this.funcMap.has(op)) {
        return `${op} (line ${this.funcMap.get(op) + 1})`;
      }
      const idx = this.findSymbolIndex(op, "global");
      if (idx !== -1) {
        return `${op} [@${this.symbolTable[idx].address}]`;
      }
      return op;
    }

    // ---------------- Execution Setup & Step Engine ----------------

    resetExecution(inputTokens = []) {
      this.initializeMemory();
      this.executionLog = [];
      this.consoleOutput = [];
      this.outputTruncatedCount = 0;
      this.mainReturnValue = 0;
      this.pendingParams = [];
      this.inputQueue = [...inputTokens];
      this.stepsExecuted = 0;
      this.waitingForInput = null;
      this.lastExecutedPC = -1;
      this.lastModifiedAddresses = new Set();
      this.lastLoopKey = "";
      this.stagnantLoopHits = 0;

      // 1. Run global initialization instructions before first function (only if main exists)
      const hasMain = this.funcMap.has("main");
      if (hasMain) {
        let firstFuncPC = -1;
        for (let i = 0; i < this.instructions.length; i++) {
          if (this.instructions[i].op === OpCode.OP_FUNC) {
            firstFuncPC = i;
            break;
          }
        }

        const limitGlobalInit = firstFuncPC === -1 ? 0 : firstFuncPC;
        this.callStack = [];
        for (let gpc = 0; gpc < limitGlobalInit; gpc++) {
          const ins = this.instructions[gpc];
          if (ins.op === OpCode.OP_ASSIGN) {
            const v = this.evalOperand(ins.arg1, ins.lineNo);
            this.storeValue(ins.result, v, ins.lineNo);
            this.executionLog.push(`[GLOBAL INIT] ${ins.result} = ${v}`);
          } else if (ins.op === OpCode.OP_ADD) {
            this.storeValue(ins.result, this.evalOperand(ins.arg1, ins.lineNo) + this.evalOperand(ins.arg2, ins.lineNo), ins.lineNo);
          } else if (ins.op === OpCode.OP_SUB) {
            this.storeValue(ins.result, this.evalOperand(ins.arg1, ins.lineNo) - this.evalOperand(ins.arg2, ins.lineNo), ins.lineNo);
          } else if (ins.op === OpCode.OP_MUL) {
            this.storeValue(ins.result, this.evalOperand(ins.arg1, ins.lineNo) * this.evalOperand(ins.arg2, ins.lineNo), ins.lineNo);
          } else if (ins.op === OpCode.OP_DIV) {
            const r = this.evalOperand(ins.arg2, ins.lineNo);
            if (r === 0) throw new VMRuntimeError(ins.lineNo, "Division by zero in global init");
            this.storeValue(ins.result, Math.trunc(this.evalOperand(ins.arg1, ins.lineNo) / r), ins.lineNo);
          } else if (ins.op === OpCode.OP_MOD) {
            const r = this.evalOperand(ins.arg2, ins.lineNo);
            if (r === 0) throw new VMRuntimeError(ins.lineNo, "Modulo by zero in global init");
            this.storeValue(ins.result, this.evalOperand(ins.arg1, ins.lineNo) % r, ins.lineNo);
          }
        }
        this.initialMemorySnapshot = new Uint8Array(this.memory);
        this.pc = this.funcMap.get("main");
      } else {
        // Script mode: start from instruction 0
        this.initialMemorySnapshot = new Uint8Array(this.memory);
        this.pc = 0;
      }

      this.callStack = [
        {
          funcName: hasMain ? "main" : "global",
          callerName: "",
          returnPC: this.instructions.length,
          returnDest: "",
          args: [],
          nextArgIdx: 0,
          savedMemory: new Uint8Array(this.memory),
        },
      ];

      this.status = this.instructions.length > 0 ? "READY" : "HALTED";
    }

    provideInput(rawValue) {
      if (this.status !== "WAITING_INPUT" || !this.waitingForInput) return;
      this.inputQueue.unshift(String(rawValue).trim());
      this.waitingForInput = null;
      this.status = "RUNNING";
    }

    restoreCallerLocals(frame) {
      if (!frame.callerName || frame.callerName === "global") return;
      for (const sym of this.symbolTable) {
        if (sym.scope === frame.callerName) {
          const sz = sym.type === "int" ? 4 : sym.type === "char" ? 1 : 0;
          if (sz > 0 && sym.address + sz <= this.memory.length) {
            for (let b = 0; b < sz; b++) {
              this.memory[sym.address + b] = frame.savedMemory[sym.address + b];
            }
          }
        }
      }
    }

    pushConsoleOutput(entry) {
      if (this.consoleOutput.length < this.maxOutputLines) {
        this.consoleOutput.push(entry);
      } else {
        this.outputTruncatedCount++;
      }
    }

    pushExecutionLog(entry) {
      if (this.executionLog.length < 1000) {
        this.executionLog.push(entry);
      }
    }

    computeStateFingerprint(targetPC) {
      let hash = 2166136261 >>> 0;
      for (let i = 0; i < this.memory.length; i++) {
        hash ^= this.memory[i];
        hash = Math.imul(hash, 16777619) >>> 0;
      }
      return `${targetPC}:${this.callStack.length}:${hash}`;
    }

    checkBackwardJump(targetPC, lineNo) {
      if (targetPC > this.pc) return;
      const key = this.computeStateFingerprint(targetPC);
      if (key === this.lastLoopKey) {
        this.stagnantLoopHits++;
        if (this.stagnantLoopHits >= this.maxStagnantHits) {
          this.status = "ERROR";
          throw new VMRuntimeError(
            lineNo,
            "Infinite loop detected — loop variables and memory state are not changing. Check your loop condition or counter update."
          );
        }
      } else {
        this.lastLoopKey = key;
        this.stagnantLoopHits = 1;
      }
    }

    stop() {
      if (this.status === "RUNNING" || this.status === "READY" || this.status === "WAITING_INPUT") {
        this.waitingForInput = null;
        this.status = "STOPPED";
      }
      return this.getSnapshot();
    }

    step() {
      if (this.status === "HALTED" || this.status === "STOPPED" || this.status === "ERROR") {
        return this.getSnapshot();
      }
      if (this.status === "WAITING_INPUT") {
        return this.getSnapshot();
      }

      if (this.pc < 0 || this.pc >= this.instructions.length) {
        this.status = "HALTED";
        return this.getSnapshot();
      }

      if (this.stepsExecuted >= this.maxSteps) {
        this.status = "ERROR";
        throw new VMRuntimeError(
          this.instructions[this.pc].lineNo,
          `Infinite loop detected (exceeded ${this.maxSteps.toLocaleString()} VM steps).`
        );
      }

      this.status = "RUNNING";
      this.lastModifiedAddresses = new Set();
      const instr = this.instructions[this.pc];
      this.lastExecutedPC = this.pc;
      this.stepsExecuted++;

      // In script mode (no main), skip over user-defined function bodies when encountered sequentially
      if (
        instr.op === OpCode.OP_FUNC &&
        this.callStack.length === 1 &&
        this.callStack[0].funcName === "global"
      ) {
        const fName = instr.result;
        let scan = this.pc + 1;
        while (scan < this.instructions.length) {
          if (
            this.instructions[scan].op === OpCode.OP_ENDFUNC &&
            this.instructions[scan].result === fName
          ) {
            this.pc = scan + 1;
            if (this.pc >= this.instructions.length) this.status = "HALTED";
            return this.getSnapshot();
          }
          scan++;
        }
      }

      switch (instr.op) {
        case OpCode.OP_NOP:
        case OpCode.OP_FUNC:
        case OpCode.OP_LABEL:
          this.pc++;
          break;

        case OpCode.OP_ASSIGN: {
          const val = this.evalOperand(instr.arg1, instr.lineNo);
          this.storeValue(instr.result, val, instr.lineNo);
          this.pc++;
          break;
        }

        case OpCode.OP_ADD: {
          const res = (this.evalOperand(instr.arg1, instr.lineNo) + this.evalOperand(instr.arg2, instr.lineNo)) | 0;
          this.storeValue(instr.result, res, instr.lineNo);
          this.pc++;
          break;
        }

        case OpCode.OP_SUB: {
          const res = (this.evalOperand(instr.arg1, instr.lineNo) - this.evalOperand(instr.arg2, instr.lineNo)) | 0;
          this.storeValue(instr.result, res, instr.lineNo);
          this.pc++;
          break;
        }

        case OpCode.OP_MUL: {
          const res = Math.imul(this.evalOperand(instr.arg1, instr.lineNo), this.evalOperand(instr.arg2, instr.lineNo));
          this.storeValue(instr.result, res, instr.lineNo);
          this.pc++;
          break;
        }

        case OpCode.OP_DIV: {
          const left = this.evalOperand(instr.arg1, instr.lineNo);
          const right = this.evalOperand(instr.arg2, instr.lineNo);
          if (right === 0) {
            this.status = "ERROR";
            throw new VMRuntimeError(instr.lineNo, "Division by zero");
          }
          this.storeValue(instr.result, Math.trunc(left / right), instr.lineNo);
          this.pc++;
          break;
        }

        case OpCode.OP_MOD: {
          const left = this.evalOperand(instr.arg1, instr.lineNo);
          const right = this.evalOperand(instr.arg2, instr.lineNo);
          if (right === 0) {
            this.status = "ERROR";
            throw new VMRuntimeError(instr.lineNo, "Modulo by zero");
          }
          this.storeValue(instr.result, left % right, instr.lineNo);
          this.pc++;
          break;
        }

        case OpCode.OP_LT:
          this.storeValue(instr.result, this.evalOperand(instr.arg1, instr.lineNo) < this.evalOperand(instr.arg2, instr.lineNo) ? 1 : 0, instr.lineNo);
          this.pc++;
          break;

        case OpCode.OP_LE:
          this.storeValue(instr.result, this.evalOperand(instr.arg1, instr.lineNo) <= this.evalOperand(instr.arg2, instr.lineNo) ? 1 : 0, instr.lineNo);
          this.pc++;
          break;

        case OpCode.OP_GT:
          this.storeValue(instr.result, this.evalOperand(instr.arg1, instr.lineNo) > this.evalOperand(instr.arg2, instr.lineNo) ? 1 : 0, instr.lineNo);
          this.pc++;
          break;

        case OpCode.OP_GE:
          this.storeValue(instr.result, this.evalOperand(instr.arg1, instr.lineNo) >= this.evalOperand(instr.arg2, instr.lineNo) ? 1 : 0, instr.lineNo);
          this.pc++;
          break;

        case OpCode.OP_EQ:
          this.storeValue(instr.result, this.evalOperand(instr.arg1, instr.lineNo) === this.evalOperand(instr.arg2, instr.lineNo) ? 1 : 0, instr.lineNo);
          this.pc++;
          break;

        case OpCode.OP_NEQ:
          this.storeValue(instr.result, this.evalOperand(instr.arg1, instr.lineNo) !== this.evalOperand(instr.arg2, instr.lineNo) ? 1 : 0, instr.lineNo);
          this.pc++;
          break;

        case OpCode.OP_GOTO: {
          if (!this.labelMap.has(instr.result)) {
            this.status = "ERROR";
            throw new VMRuntimeError(instr.lineNo, `Undefined label '${instr.result}'`);
          }
          const targetPC = this.labelMap.get(instr.result);
          this.checkBackwardJump(targetPC, instr.lineNo);
          this.pc = targetPC;
          break;
        }

        case OpCode.OP_IF_GOTO: {
          const cond = this.evalOperand(instr.arg1, instr.lineNo);
          if (cond !== 0) {
            if (!this.labelMap.has(instr.result)) {
              this.status = "ERROR";
              throw new VMRuntimeError(instr.lineNo, `Undefined label '${instr.result}'`);
            }
            const targetPC = this.labelMap.get(instr.result);
            this.checkBackwardJump(targetPC, instr.lineNo);
            this.pc = targetPC;
          } else {
            this.pc++;
          }
          break;
        }

        case OpCode.OP_IN: {
          const symIdx = this.findSymbolIndex(instr.result);
          if (symIdx === -1) {
            this.status = "ERROR";
            throw new VMRuntimeError(instr.lineNo, `Undefined variable in 'ask ${instr.result}'`);
          }
          const sym = this.symbolTable[symIdx];

          if (this.inputQueue.length === 0) {
            this.status = "WAITING_INPUT";
            this.waitingForInput = {
              varName: sym.name,
              varType: sym.dukeType,
              cType: sym.type,
              address: sym.address,
            };
            // Don't advance PC — we will re-execute OP_IN once input arrives
            return this.getSnapshot();
          }

          const rawInput = this.inputQueue.shift();
          this.lastLoopKey = "";
          this.stagnantLoopHits = 0;
          if (sym.type === "char") {
            const ch = rawInput.length > 0 ? rawInput[0] : "\0";
            this.writeCharToMem(this.memory, sym.address, ch.charCodeAt(0));
            this.lastModifiedAddresses.add(sym.address);
            const msg = `[ASK] ${sym.name} [@${sym.address}] <= '${ch}'`;
            this.pushExecutionLog(msg);
            this.pushConsoleOutput({ kind: "input", text: `${sym.name} = '${ch}'` });
          } else {
            const val = parseInt(rawInput, 10);
            if (Number.isNaN(val)) {
              this.status = "ERROR";
              throw new VMRuntimeError(
                instr.lineNo,
                `Expected a number (num) for '${sym.name}', got '${rawInput}'`
              );
            }
            this.writeIntToMem(this.memory, sym.address, val);
            this.lastModifiedAddresses.add(sym.address);
            const msg = `[ASK] ${sym.name} [@${sym.address}] <= ${val}`;
            this.pushExecutionLog(msg);
            this.pushConsoleOutput({ kind: "input", text: `${sym.name} = ${val}` });
          }
          this.pc++;
          break;
        }

        case OpCode.OP_OUT: {
          if (VirtualMachine.isStringLiteral(instr.arg1)) {
            const text = VirtualMachine.parseStringLiteral(instr.arg1);
            this.pushConsoleOutput({ kind: "output", text });
            this.pushExecutionLog(`[SAY] "${text}"`);
          } else if (VirtualMachine.isCharLiteral(instr.arg1)) {
            const ch = String.fromCharCode(VirtualMachine.parseCharLiteral(instr.arg1));
            this.pushConsoleOutput({ kind: "output", text: ch });
            this.pushExecutionLog(`[SAY] '${ch}'`);
          } else {
            const symIdx = this.findSymbolIndex(instr.arg1);
            if (symIdx !== -1 && this.symbolTable[symIdx].type === "char") {
              const code = this.readCharFromMem(this.memory, this.symbolTable[symIdx].address);
              const ch = String.fromCharCode(code);
              this.pushConsoleOutput({ kind: "output", text: ch });
              this.pushExecutionLog(
                `[SAY] ${instr.arg1} [@${this.symbolTable[symIdx].address}] => '${ch}'`
              );
            } else {
              const val = this.evalOperand(instr.arg1, instr.lineNo);
              this.pushConsoleOutput({ kind: "output", text: String(val) });
              if (symIdx !== -1) {
                this.pushExecutionLog(
                  `[SAY] ${instr.arg1} [@${this.symbolTable[symIdx].address}] => ${val}`
                );
              } else {
                this.pushExecutionLog(`[SAY] ${val}`);
              }
            }
          }
          this.pc++;
          break;
        }

        case OpCode.OP_PARAM: {
          const argVal = this.evalOperand(instr.arg1, instr.lineNo);
          this.pendingParams.push(argVal);
          this.pc++;
          break;
        }

        case OpCode.OP_CALL: {
          if (!this.funcMap.has(instr.arg1)) {
            this.status = "ERROR";
            throw new VMRuntimeError(instr.lineNo, `Undefined function '${instr.arg1}'`);
          }
          if (this.callStack.length >= this.maxCallDepth) {
            this.status = "ERROR";
            throw new VMRuntimeError(
              instr.lineNo,
              `Stack overflow: max recursion depth (${this.maxCallDepth}) exceeded in '${instr.arg1}()'.`
            );
          }
          const numArgs = instr.arg2 ? parseInt(instr.arg2, 10) : 0;
          if (this.pendingParams.length < numArgs) {
            this.status = "ERROR";
            throw new VMRuntimeError(
              instr.lineNo,
              `Not enough arguments pushed for '${instr.arg1}'`
            );
          }

          const startIdx = this.pendingParams.length - numArgs;
          const callArgs = this.pendingParams.slice(startIdx);
          this.pendingParams.length = startIdx;

          const frame = {
            funcName: instr.arg1,
            callerName: this.currentScopeName(),
            returnPC: this.pc + 1,
            returnDest: instr.result,
            args: callArgs,
            nextArgIdx: 0,
            savedMemory: new Uint8Array(this.memory),
          };

          this.executionLog.push(`[CALL] ${frame.funcName}(${callArgs.join(", ")})`);
          this.callStack.push(frame);
          this.pc = this.funcMap.get(instr.arg1);
          break;
        }

        case OpCode.OP_PARAM_IN: {
          if (this.callStack.length === 0) {
            this.status = "ERROR";
            throw new VMRuntimeError(instr.lineNo, "'param_in' outside active function call");
          }
          const curFrame = this.callStack[this.callStack.length - 1];
          const argVal =
            curFrame.nextArgIdx < curFrame.args.length
              ? curFrame.args[curFrame.nextArgIdx++]
              : 0;
          this.storeValue(instr.result, argVal, instr.lineNo);
          this.pc++;
          break;
        }

        case OpCode.OP_RETURN: {
          const retVal = this.evalOperand(instr.arg1, instr.lineNo);
          if (this.callStack.length <= 1) {
            this.mainReturnValue = retVal;
            this.executionLog.push(`[GIVE] main returned ${retVal}`);
            this.status = "HALTED";
          } else {
            const frame = this.callStack.pop();
            this.restoreCallerLocals(frame);
            if (frame.returnDest) {
              this.storeValue(frame.returnDest, retVal, instr.lineNo);
            }
            this.executionLog.push(
              `[GIVE] ${frame.funcName} returned ${retVal}${
                frame.returnDest ? ` -> ${frame.returnDest}` : ""
              }`
            );
            this.pc = frame.returnPC;
          }
          break;
        }

        case OpCode.OP_ENDFUNC: {
          if (this.callStack.length <= 1) {
            this.mainReturnValue = 0;
            this.executionLog.push("[RET] main finished");
            this.status = "HALTED";
          } else {
            const frame = this.callStack.pop();
            this.restoreCallerLocals(frame);
            if (frame.returnDest) {
              this.storeValue(frame.returnDest, 0, instr.lineNo);
            }
            this.pc = frame.returnPC;
          }
          break;
        }
      }

      if (this.pc >= this.instructions.length && this.status !== "HALTED") {
        this.status = "HALTED";
      }

      return this.getSnapshot();
    }

    runChunk(stepBudget = 2500) {
      let ran = 0;
      while (
        ran < stepBudget &&
        this.status !== "HALTED" &&
        this.status !== "STOPPED" &&
        this.status !== "WAITING_INPUT" &&
        this.status !== "ERROR"
      ) {
        this.step();
        ran++;
      }
      return this.getSnapshot();
    }

    runToPauseOrEnd() {
      while (
        this.status !== "HALTED" &&
        this.status !== "STOPPED" &&
        this.status !== "WAITING_INPUT" &&
        this.status !== "ERROR"
      ) {
        this.step();
      }
      return this.getSnapshot();
    }

    getMemoryRows() {
      return this.symbolTable.map((sym) => ({
        name: sym.name,
        scope: sym.scope || "global",
        type: sym.type,
        dukeType: sym.dukeType,
        address: sym.address,
        size: sym.type === "int" ? 4 : sym.type === "char" ? 1 : 0,
        initialValue: sym.initialValue,
        currentValue: this.formatSymbolValue(sym, this.memory),
        changed: this.lastModifiedAddresses.has(sym.address),
      }));
    }

    getSnapshot() {
      return {
        status: this.status,
        pc: this.pc,
        lastExecutedPC: this.lastExecutedPC,
        stepsExecuted: this.stepsExecuted,
        mainReturnValue: this.mainReturnValue,
        waitingForInput: this.waitingForInput,
        consoleOutput: [...this.consoleOutput],
        outputTruncatedCount: this.outputTruncatedCount,
        executionLog: [...this.executionLog],
        callStack: this.callStack.map((f) => f.funcName),
        memoryRows: this.getMemoryRows(),
      };
    }
  }

  DukeLang.OpCode = OpCode;
  DukeLang.VMRuntimeError = VMRuntimeError;
  DukeLang.VirtualMachine = VirtualMachine;
})(window);

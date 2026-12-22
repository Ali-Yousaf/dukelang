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

#include "vm.h"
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

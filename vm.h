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

#ifndef VM_H
#define VM_H

#include "parser.h"
#include <string>
#include <vector>
#include <map>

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

#endif

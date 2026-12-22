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

#include "lexer.h"
#include "parser.h"
#include "vm.h"
#include <iostream>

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

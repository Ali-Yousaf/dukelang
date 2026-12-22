# DukeLang

A minimal toy programming language and browser playground powered by a real **4-phase C++ compiler & byte-addressed Virtual Machine** (originally built for a Compiler Construction C-- project).

## Live Playground
Once GitHub Pages finishes deploying, try it directly in your browser:
**https://ali-yousaf.github.io/dukelang/**

Or open [`dukelang/index.html`](dukelang/index.html) locally in any browser — zero build step required.

## Language Syntax

| DukeLang | Equivalent | Description |
|---|---|---|
| `duke { ... }` | `int main()` | Program entry point |
| `num` | `int` (4 bytes) | Signed 32-bit integer |
| `ch` | `char` (1 byte) | Single ASCII character |
| `when` / `else when` / `else` | `if` / `else if` / `else` | Conditional branching |
| `loop (...) { ... }` | `while` | While loop |
| `for (init; cond; step) { ... }` | `for` | Counted for loop |
| `say` | `out` / print | Print string, variable, or expression |
| `ask` | `in` / input | Read user input into a variable |
| `give` | `return` | Return a value from a function |
| `true` / `false` | `1` / `0` | Boolean literals |

### Example
```c
num fact(num n) {
    when (n <= 1) {
        give 1;
    }
    give n * fact(n - 1);
}

duke {
    say "Hello from DukeLang!";

    num x = 1;
    loop (x <= 5) {
        when (x == 3) {
            say "halfway there";
        } else {
            say x;
        }
        x = x + 1;
    }

    say fact(5);
}
```

## Architecture (4-Phase Compiler Pipeline)

Both the original C++ implementation and the JavaScript browser port share the exact same 4 phases:
1. **Lexical Analyzer (`lexer.cpp` / `dukelang/js/lexer.js`)** — Deterministic Finite Automaton (DFA) with explicit state transitions.
2. **Syntax Analyzer (`parser.cpp` / `dukelang/js/parser.js`)** — Recursive-descent LL(1) parser.
3. **Intermediate Code Generation (`parser.cpp` / `dukelang/js/parser.js`)** — Generates Three-Address Code (TAC) and a byte-addressed Symbol Table.
4. **Virtual Machine (`vm.cpp` / `dukelang/js/vm.js`)** — Decodes TAC into quadruples and executes on byte-addressable memory with call-stack activation records supporting recursion.

## Repository Structure

```
├── dukelang/              # Minimal DukeLang web playground
│   ├── index.html
│   ├── styles.css
│   └── js/
│       ├── lexer.js       # Phase 1: DFA Lexer
│       ├── parser.js      # Phase 2–3: LL(1) Parser & TAC Generator
│       ├── vm.js          # Phase 4: Byte-Addressed Virtual Machine
│       └── app.js         # Playground UI controller
├── lexer.h / lexer.cpp    # Original C++ Phase 1 Lexer
├── parser.h / parser.cpp  # Original C++ Phase 2–3 Parser & ICG
├── vm.h / vm.cpp          # Original C++ Phase 4 Virtual Machine
├── main.cpp               # Original C++ Compiler & VM driver
├── valid.cmm              # Sample C-- input program
└── docs/                  # Compiler specs and single-file pipeline
```

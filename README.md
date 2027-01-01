# pyvorc — native Pyvor compiler

The C++ implementation of the Pyvor compiler (single binary, no Python
dependency, Linux + Windows). It implements the full language — lexer,
parser, checker (inference, definite assignment, modules, generics,
enums/match, traits), codegen (C, LLVM IR, WASM), CLI, package manager,
formatter, and LSP — and is verified to produce output identical to the
Python bootstrap compiler (`pyvor.py`) in the main Pyvor project.

## Build

```sh
g++ -std=c++17 -O2 -o pyvorc main.cc
```

Requires a C++17 compiler. No other dependencies.

## Use

```sh
./pyvorc run hello.pv
./pyvorc build hello.pv -o hello -O3
./pyvorc check hello.pv --json
./pyvorc test
./pyvorc lsp
```

See the main Pyvor repository for the language specification (`SPEC.md`),
examples, and documentation.

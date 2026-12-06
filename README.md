# CS240_Final_Project
- CG-ASM is a 16-bit custom assembly language with eight registers (R0–`R7`), 256 memory locations, labels, arithmetic, logic, branching, memory, and console I/O.

# To run code
- Use this: g++ -std=c++17 -Wall -Wextra -pedantic Final_Project.cpp -o Final_Project
  ./Final_Project --test
# Use these to run examples: 
- ./Final_Project addition.cga
- ./Final_Project loop.cga
- ./Final_Project memory.cga
# Automated Tests
- The test suite currently contains 16 tests, including tests for invalid instructions, registers, labels, operands, immediate values, and missing HALT instructions.
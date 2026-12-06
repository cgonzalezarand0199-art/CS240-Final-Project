#include <array>
#include <bitset>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

using namespace std;

class AsmError : public runtime_error {
public:
    explicit AsmError(const string& message) : runtime_error(message) {}
};

struct Instruction {
    string op;
    vector<string> args;
    int lineNumber{};
    string source;
};

class Simulator {
private:
    array<int, 8> registers{};
    array<int, 256> memory{};
    vector<Instruction> program;
    unordered_map<string, int> labels;
    int pc = 0;
    bool halted = false;

    static string upper(string value) {
        for (char& c : value) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
        return value;
    }

    static vector<string> tokenize(string line) {
        const size_t comment = line.find('#');
        if (comment != string::npos) line.erase(comment);
        for (char& c : line) {
            if (c == ',' || c == '(' || c == ')') c = ' ';
        }
        stringstream input(line);
        vector<string> tokens;
        string token;
        while (input >> token) tokens.push_back(token);
        return tokens;
    }

    static int parseRegister(const string& token, int line) {
        if (token.size() != 2 || (token[0] != 'R' && token[0] != 'r') ||
            token[1] < '0' || token[1] > '7') {
            throw AsmError("ERROR line " + to_string(line) + ": Invalid register");
        }
        return token[1] - '0';
    }

    static int parseInteger(const string& token, int line) {
        try {
            size_t used = 0;
            int value = stoi(token, &used, 0);
            if (used != token.size()) throw invalid_argument("extra characters");
            return value;
        } catch (...) {
            throw AsmError("ERROR line " + to_string(line) + ": Invalid integer");
        }
    }

    static void requireArgs(const Instruction& instruction, size_t count) {
        if (instruction.args.size() < count) {
            throw AsmError("ERROR line " + to_string(instruction.lineNumber) + ": Missing operand");
        }
        if (instruction.args.size() > count) {
            throw AsmError("ERROR line " + to_string(instruction.lineNumber) + ": Too many operands");
        }
    }

    int resolveAddress(const string& token, int line) const {
        auto found = labels.find(token);
        if (found == labels.end()) {
            throw AsmError("ERROR line " + to_string(line) + ": Undefined label");
        }
        return found->second;
    }

    static void checkSigned(int value, int min, int max, int line, const string& kind) {
        if (value < min || value > max) {
            throw AsmError("ERROR line " + to_string(line) + ": " + kind + " out of range");
        }
    }

    static int opcode(const string& op, int line) {
        static const unordered_map<string, int> codes = {
            {"ADD", 0}, {"SUB", 1}, {"AND", 2}, {"OR", 3}, {"XOR", 4},
            {"NOT", 5}, {"LI", 6}, {"LD", 7}, {"ST", 8}, {"BEQZ", 9},
            {"BNEZ", 10}, {"JMP", 11}, {"IN", 12}, {"OUT", 13},
            {"HALT", 14}, {"NOP", 15}
        };
        auto found = codes.find(op);
        if (found == codes.end()) {
            throw AsmError("ERROR line " + to_string(line) + ": Unknown instruction");
        }
        return found->second;
    }

public:
    void assemble(istream& input) {
        program.clear();
        labels.clear();
        string line;
        int lineNumber = 0;
        bool hasHalt = false;

        while (getline(input, line)) {
            ++lineNumber;
            const size_t comment = line.find('#');
            string withoutComment = line.substr(0, comment == string::npos ? line.size() : comment);
            size_t colon = withoutComment.find(':');
            if (colon != string::npos) {
                string label = withoutComment.substr(0, colon);
                while (!label.empty() && isspace(static_cast<unsigned char>(label.back()))) label.pop_back();
                while (!label.empty() && isspace(static_cast<unsigned char>(label.front()))) label.erase(label.begin());
                if (label.empty()) throw AsmError("ERROR line " + to_string(lineNumber) + ": Invalid label");
                if (labels.count(label)) throw AsmError("ERROR line " + to_string(lineNumber) + ": Duplicate label");
                labels[label] = static_cast<int>(program.size());
                withoutComment = withoutComment.substr(colon + 1);
            }

            vector<string> tokens = tokenize(withoutComment);
            if (tokens.empty()) continue;
            Instruction instruction;
            instruction.op = upper(tokens.front());
            instruction.args.assign(tokens.begin() + 1, tokens.end());
            instruction.lineNumber = lineNumber;
            instruction.source = line;
            opcode(instruction.op, lineNumber);
            if (instruction.op == "HALT") hasHalt = true;
            program.push_back(instruction);
        }

        if (!hasHalt) throw AsmError("ERROR: Program must contain HALT");
        for (const Instruction& instruction : program) {
            encode(instruction, static_cast<int>(program.size()) - 1);
        }
    }

    uint16_t encode(const Instruction& instruction, int instructionIndex = -1) const {
        const int code = opcode(instruction.op, instruction.lineNumber);
        auto reg = [&](size_t index) { return parseRegister(instruction.args.at(index), instruction.lineNumber); };
        auto imm = [&](size_t index, int min, int max, const string& name) {
            int value = parseInteger(instruction.args.at(index), instruction.lineNumber);
            checkSigned(value, min, max, instruction.lineNumber, name);
            return value;
        };
        uint16_t word = static_cast<uint16_t>(code << 12);

        if (instruction.op == "ADD" || instruction.op == "SUB" || instruction.op == "AND" ||
            instruction.op == "OR" || instruction.op == "XOR") {
            requireArgs(instruction, 3);
            return static_cast<uint16_t>(word | (reg(0) << 9) | (reg(1) << 6) | (reg(2) << 3));
        }
        if (instruction.op == "NOT") {
            requireArgs(instruction, 2);
            return static_cast<uint16_t>(word | (reg(0) << 9) | (reg(1) << 6));
        }
        if (instruction.op == "LI") {
            requireArgs(instruction, 2);
            int value = imm(1, -256, 255, "Immediate value");
            return static_cast<uint16_t>(word | (reg(0) << 9) | (value & 0x1FF));
        }
        if (instruction.op == "LD" || instruction.op == "ST") {
            requireArgs(instruction, 3);
            int offset = imm(1, -32, 31, "Memory offset");
            return static_cast<uint16_t>(word | (reg(0) << 9) | (reg(2) << 6) | (offset & 0x3F));
        }
        if (instruction.op == "BEQZ" || instruction.op == "BNEZ") {
            requireArgs(instruction, 2);
            int target = resolveAddress(instruction.args[1], instruction.lineNumber);
            int offset = instructionIndex < 0 ? 0 : target - (instructionIndex + 1);
            checkSigned(offset, -256, 255, instruction.lineNumber, "Branch offset");
            return static_cast<uint16_t>(word | (reg(0) << 9) | (offset & 0x1FF));
        }
        if (instruction.op == "JMP") {
            requireArgs(instruction, 1);
            int address = resolveAddress(instruction.args[0], instruction.lineNumber);
            checkSigned(address, 0, 4095, instruction.lineNumber, "Jump address");
            return static_cast<uint16_t>(word | address);
        }
        if (instruction.op == "IN" || instruction.op == "OUT") {
            requireArgs(instruction, 1);
            return static_cast<uint16_t>(word | (reg(0) << 9));
        }
        requireArgs(instruction, 0);
        return word;
    }

    void run(istream& input, ostream& output) {
        array<int, 8> freshRegisters{};
        array<int, 256> freshMemory{};
        registers = freshRegisters;
        memory = freshMemory;
        pc = 0;
        halted = false;
        int steps = 0;

        while (!halted) {
            if (pc < 0 || pc >= static_cast<int>(program.size())) {
                throw AsmError("ERROR: Program counter out of range");
            }
            if (++steps > 100000) throw AsmError("ERROR: Execution limit exceeded");
            const Instruction& instruction = program[pc];
            const string& op = instruction.op;
            auto r = [&](size_t index) { return parseRegister(instruction.args.at(index), instruction.lineNumber); };
            int next = pc + 1;

            if (op == "ADD" || op == "SUB" || op == "AND" || op == "OR" || op == "XOR") {
                requireArgs(instruction, 3);
                int a = registers[r(1)], b = registers[r(2)], destination = r(0);
                if (op == "ADD") registers[destination] = a + b;
                else if (op == "SUB") registers[destination] = a - b;
                else if (op == "AND") registers[destination] = a & b;
                else if (op == "OR") registers[destination] = a | b;
                else registers[destination] = a ^ b;
            } else if (op == "NOT") {
                requireArgs(instruction, 2);
                registers[r(0)] = ~registers[r(1)];
            } else if (op == "LI") {
                requireArgs(instruction, 2);
                registers[r(0)] = parseInteger(instruction.args[1], instruction.lineNumber);
                checkSigned(registers[r(0)], -256, 255, instruction.lineNumber, "Immediate value");
            } else if (op == "LD" || op == "ST") {
                requireArgs(instruction, 3);
                int offset = parseInteger(instruction.args[1], instruction.lineNumber);
                checkSigned(offset, -32, 31, instruction.lineNumber, "Memory offset");
                int address = registers[r(2)] + offset;
                if (address < 0 || address >= 256) throw AsmError("ERROR: Invalid memory address");
                if (op == "LD") registers[r(0)] = memory[address];
                else memory[address] = registers[r(0)];
            } else if (op == "BEQZ" || op == "BNEZ") {
                requireArgs(instruction, 2);
                bool condition = registers[r(0)] == 0;
                if (op == "BNEZ") condition = !condition;
                if (condition) next = resolveAddress(instruction.args[1], instruction.lineNumber);
            } else if (op == "JMP") {
                requireArgs(instruction, 1);
                next = resolveAddress(instruction.args[0], instruction.lineNumber);
            } else if (op == "IN") {
                requireArgs(instruction, 1);
                int value;
                if (!(input >> value)) throw AsmError("ERROR: Invalid input");
                registers[r(0)] = value;
            } else if (op == "OUT") {
                requireArgs(instruction, 1);
                output << registers[r(0)] << '\n';
            } else if (op == "HALT") {
                requireArgs(instruction, 0);
                halted = true;
            } else if (op == "NOP") {
                requireArgs(instruction, 0);
            } else {
                throw AsmError("ERROR line " + to_string(instruction.lineNumber) + ": Unknown instruction");
            }
            pc = next;
        }
    }

    void dumpBinary(ostream& output) const {
        for (size_t i = 0; i < program.size(); ++i) {
            output << i << ": " << bitset<16>(encode(program[i], static_cast<int>(i))) << "  " << program[i].source << '\n';
        }
    }
};

struct TestResult {
    string name;
    bool passed;
};

static TestResult validTest(const string& name, const string& source,
                            const string& expected, const string& input = "") {
    try {
        Simulator simulator;
        istringstream program(source);
        istringstream inputStream(input);
        ostringstream output;
        simulator.assemble(program);
        simulator.run(inputStream, output);
        return {name, output.str() == expected};
    } catch (...) {
        return {name, false};
    }
}

static TestResult invalidTest(const string& name, const string& source,
                              const string& expectedMessage) {
    try {
        Simulator simulator;
        istringstream program(source);
        simulator.assemble(program);
        return {name, false};
    } catch (const exception& error) {
        return {name, string(error.what()).find(expectedMessage) != string::npos};
    }
}

static int runTests() {
    const vector<TestResult> results = {
        validTest("addition", "LI R1, 7\nLI R2, 5\nADD R3, R1, R2\nOUT R3\nHALT\n", "12\n"),
        validTest("subtraction", "LI R1, 9\nLI R2, 4\nSUB R3, R1, R2\nOUT R3\nHALT\n", "5\n"),
        validTest("and", "LI R1, 6\nLI R2, 3\nAND R3, R1, R2\nOUT R3\nHALT\n", "2\n"),
        validTest("or", "LI R1, 4\nLI R2, 1\nOR R3, R1, R2\nOUT R3\nHALT\n", "5\n"),
        validTest("xor", "LI R1, 7\nLI R2, 3\nXOR R3, R1, R2\nOUT R3\nHALT\n", "4\n"),
        validTest("not", "LI R1, 0\nNOT R2, R1\nOUT R2\nHALT\n", "-1\n"),
        validTest("branch", "LI R1, 0\nBEQZ R1, yes\nLI R2, 9\nyes:\nLI R2, 4\nOUT R2\nHALT\n", "4\n"),
        validTest("memory", "LI R1, 42\nLI R2, 10\nST R1, 0(R2)\nLD R3, 0(R2)\nOUT R3\nHALT\n", "42\n"),
        validTest("input", "IN R1\nOUT R1\nHALT\n", "17\n", "17\n"),
        validTest("jump", "JMP target\nLI R1, 99\ntarget:\nLI R1, 8\nOUT R1\nHALT\n", "8\n"),
        invalidTest("unknown instruction", "BOGUS R1\nHALT\n", "Unknown instruction"),
        invalidTest("invalid register", "LI R8, 1\nHALT\n", "Invalid register"),
        invalidTest("undefined label", "JMP missing\nHALT\n", "Undefined label"),
        invalidTest("missing operand", "ADD R1, R2\nHALT\n", "Missing operand"),
        invalidTest("immediate range", "LI R1, 300\nHALT\n", "Immediate value out of range"),
        invalidTest("no halt", "LI R1, 1\nOUT R1\n", "must contain HALT")
    };

    int passed = 0;
    for (const TestResult& result : results) {
        cout << (result.passed ? "PASS" : "FAIL") << ": " << result.name << '\n';
        if (result.passed) ++passed;
    }
    cout << passed << "/" << results.size() << " tests passed\n";
    return passed == static_cast<int>(results.size()) ? 0 : 1;
}

int main(int argc, char* argv[]) {
    if (argc == 2 && string(argv[1]) == "--test") return runTests();
    if (argc < 2 || argc > 3) {
        cerr << "Usage: cgasm <program.cga> [--dump]\n"
             << "       cgasm --test\n";
        return 1;
    }
    ifstream file(argv[1]);
    if (!file) {
        cerr << "ERROR: Cannot open program file\n";
        return 1;
    }
    try {
        Simulator simulator;
        simulator.assemble(file);
        if (argc == 3 && string(argv[2]) == "--dump") simulator.dumpBinary(cout);
        else simulator.run(cin, cout);
        return 0;
    } catch (const exception& error) {
        cerr << error.what() << '\n';
        return 1;
    }
}
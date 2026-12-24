#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/IR/Verifier.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/TargetParser/Triple.h>
#include <llvm/ADT/APInt.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/IR/Constants.h>
#include <iostream>
#include <vector>
#include <string>
#include <iomanip>
#include <filesystem>
#include <fstream>
#include <functional>
#include <unordered_map>
#include <cstdlib>
#include <unistd.h>
#include <sys/wait.h>

void error(size_t line, std::string msg) {
    if (line)
        std::cout << "\033[41m[Line " << line << "] Error: " << msg << "\033[0m\n";
    else
        std::cout << "\033[41mError: " << msg << "\033[0m\n";
}

void warn(size_t line, std::string msg) {
    if (line)
        std::cout << "\033[30;43m[Line " << line << "] Warning: " << msg << "\033[0m\n";
    else
        std::cout << "\033[30;43mWarning: " << msg << "\033[0m\n";
}

int build(std::string inputst, std::string outputst) {
    { // Checks if inputst does exist
        std::filesystem::path path = inputst;
        if (!std::filesystem::exists(path) || !std::filesystem::is_regular_file(path)) {
            error(0, "File `" + inputst + "` does not exist. Use -help.");
            return 1;
        }
    }

    std::ifstream inp(inputst);

    std::vector<std::string> fixed_lines = {}; // The trimmed and connected backslash lines
    std::vector<size_t> fl_num = {}; // The fixed_lines line number

    auto trim = [](const std::string& str) -> std::string {
        const std::string whitespace = " \t\n\r\f\v";
        
        size_t first = str.find_first_not_of(whitespace);
        if (first == std::string::npos) {
            return "";
        }
        
        size_t last = str.find_last_not_of(whitespace);
        return str.substr(first, last - first + 1);
    };

    llvm::LLVMContext context;
    llvm::Module module("compilation", context);
    llvm::IRBuilder<> builder(context);
    llvm::Function *printF = nullptr;
    std::unordered_map<std::string, llvm::Function *> udfuncs = {}; // user-defined functions
    const std::unordered_map<std::string, llvm::Type *> types = {
        {"bool", builder.getInt1Ty()},
        {"bit", builder.getInt1Ty()},
        {"i1", builder.getInt1Ty()},
        {"char", builder.getInt8Ty()},
        {"byte", builder.getInt8Ty()},
        {"i8", builder.getInt8Ty()},
        {"small", builder.getInt16Ty()},
        {"i16", builder.getInt16Ty()},
        {"int", builder.getInt32Ty()},
        {"i32", builder.getInt32Ty()},
        {"large", builder.getInt64Ty()},
        {"i64", builder.getInt64Ty()},
        {"extra", builder.getInt128Ty()},
        {"i128", builder.getInt128Ty()},
        {"void", builder.getVoidTy()}
    };
    std::unordered_map<std::string, llvm::AllocaInst*> vars = {};

    std::string line;
    std::string full;
    size_t num = 1;
    while (getline(inp, line)) {
        std::string trmd = trim(line);

        if (!trmd.empty() && trmd.back() == '\\') {
            trmd.pop_back();
            full += trmd + " ";
        } else {
            fixed_lines.push_back(full + trmd);
            full.clear();
            fl_num.push_back(num);
        }
        num++;
    }

    bool printfsw = false;
    bool mainsw = false;
    enum class ContextType {
        Function,
        If,
        Else,
        While,
        For
    };
    struct Context {
        ContextType type;
        llvm::BasicBlock *block;
        llvm::BasicBlock *merge;
    };
    std::vector<Context> contexts;

    std::unordered_map<std::string, std::function<int(std::vector<std::string>)>> opcode = {
        {"print", [&](std::vector<std::string> args){
            if (!mainsw) { // Stops operations when there's no main function
                error(0, "No main function was declared in the source code.");
                return 1;
            }
            args.erase(args.begin()); // Removes the opcode "print"
            if (!printfsw) { // Declares the printf function if it was used the first time
                printfsw = true;
                printF = llvm::Function::Create(
                    llvm::FunctionType::get(
                        builder.getInt32Ty(), llvm::PointerType::get(context, 0), true
                    ),
                    llvm::Function::ExternalLinkage,
                    "printf",
                    module
                );
            }
            
            std::vector<llvm::Value *> buffer; // inputs
            std::string format; // fmt

            for (std::string &a : args) {
                if (!a.empty() && (a[0] == '\'' || a[0] == '"') && a[0] == a.back()) { // Means it's a string
                    format += "%s";
                    buffer.push_back(builder.CreateGlobalString(a.substr(1, a.size() - 2)));
                } else if (!a.empty()) { // Means it's a variable
                    auto it = vars.find(a);
                    if (it == vars.end()) {
                        error(fl_num[num], "Undeclared variable: `" + a + "`.");
                        return 1;
                    }
                    
                    auto sw = it->second->getAllocatedType();
                    if (sw == builder.getInt1Ty() || sw == builder.getInt32Ty()) {
                        format += "%d";
                        llvm::Value* value = builder.CreateLoad(sw, it->second);
                        buffer.push_back(value);
                    } else if (sw == builder.getInt8Ty()) {
                        format += "%hhd";
                        llvm::Value* value = builder.CreateLoad(sw, it->second);
                        buffer.push_back(value);
                    } else if (sw == builder.getInt16Ty()) {
                        format += "%hd";
                        llvm::Value* value = builder.CreateLoad(sw, it->second);
                        buffer.push_back(value);
                    } else if (sw == builder.getInt64Ty()) {
                        format += "%ld";
                        llvm::Value* value = builder.CreateLoad(sw, it->second);
                        buffer.push_back(value);
                    } else if (sw == builder.getInt128Ty()) {
                        format += "%s";
                        // How
                    }
                }
            }
            llvm::Value *fmt = builder.CreateGlobalString(format);
            buffer.insert(buffer.begin(), fmt);
            builder.CreateCall(printF, buffer);
            
            return 0;
        }},

        {"fn", [&](std::vector<std::string> args){
            if (args.size() < 3) {
                error(fl_num[num], "Invalid function declaration.");
                return 1;
            }

            args.erase(args.begin());

            auto it = types.find(args[0]);
            if (it == types.end()) {
                error(fl_num[num], "Unknown variable type: `" + args[0] + "`.");
                return 1;
            }
            std::vector<llvm::Type *> params;
            for (int i = 2; i < args.size(); i += 2) {
                auto iit = types.find(args[i]);
                if (iit == types.end()) {
                    error(fl_num[num], "Unknown variable type: `" + args[0] + "`.");
                    return 1;
                }
                params.push_back(iit->second);
            }

            auto *func = llvm::Function::Create(
                llvm::FunctionType::get(
                    it->second,
                    params,
                    false
                ),
                llvm::Function::ExternalLinkage,
                args[1],
                module
            );

            udfuncs[args[1]] = func;
            auto *block = llvm::BasicBlock::Create(
                context,
                "entry",
                func
            );

            builder.SetInsertPoint(block);
            contexts.push_back({ContextType::Function, block, nullptr});

            if (args[1] == "main") {
                mainsw = true;
            }

            return 0;
        }},

        {"return", [&](std::vector<std::string> args){
            if (contexts.empty() || contexts.back().type != ContextType::Function) {
                error(fl_num[num], "`return` must be inside a function.");
                return 1;
            }

            if (args.size() == 1) {
                if (!builder.GetInsertBlock()->getParent()->getReturnType()->isVoidTy()) {
                    error(fl_num[num], "Missing return value.");
                    return 1;
                }
                builder.CreateRetVoid();
                return 0;
            }

            if (builder.GetInsertBlock()->getParent()->getReturnType()->isVoidTy()) {
                error(fl_num[num], "Cannot return a void function.");
                return 1;
            }

            {
                llvm::APInt number(builder.GetInsertBlock()->getParent()->getReturnType()->getIntegerBitWidth(), 0);

                if (llvm::StringRef(args[1]).getAsInteger(10, number)) {
                    error(fl_num[num], "Invalid integer literal.");
                    return 1;
                }

                
                auto *constant = llvm::ConstantInt::get(context, number);

                constant = llvm::cast<llvm::ConstantInt>(
                    llvm::ConstantExpr::getTrunc(constant, builder.GetInsertBlock()->getParent()->getReturnType())
                );

                builder.CreateRet(constant);
                
            }

            return 0;
        }},

        {"end", [&](std::vector<std::string> args){
            if (contexts.empty()) {
                error(fl_num[num], "Unexpected `end`.");
                return 1;
            }
            
            Context current = contexts.back();
            contexts.pop_back();

            if (current.type == ContextType::Function) {
                if (!builder.GetInsertBlock()->hasTerminator()) {
                    if (builder.GetInsertBlock()->getParent()->getReturnType()->isVoidTy()) {
                        if (builder.GetInsertBlock()->getParent()->getName() == "main")
                            warn(0, "The main function in the source code was defined to return void, which is STRONGLY DISCOURAGED to prevent undefined exit codes.");

                        builder.CreateRetVoid();
                    } else {
                        error(fl_num[num], "Missing return value.");
                        return 1;
                    }
                }

                builder.ClearInsertionPoint();
            }
            return 0;
        }},

        {"let", [&](std::vector<std::string> args){
            if (args.size() < 3) {
                error(fl_num[num], "Invalid variable declaration.");
                return 1;
            } else if (args.size() == 3) {
                auto it = types.find(args[1]);

                if (it == types.end()) {
                    error(fl_num[num], "Unknown variable type: `" + args[1] + "`.");
                    return 1;
                }

                llvm::AllocaInst* var = builder.CreateAlloca(
                    it->second,
                    nullptr,
                    args[2]
                );

                vars[args[2]] = var;
            } else if (args.size() == 4) {
                auto it = types.find(args[1]);

                if (it == types.end()) {
                    error(fl_num[num], "Unknown variable type: `" + args[1] + "`.");
                    return 1;
                }
                
                llvm::APInt number(builder.GetInsertBlock()->getParent()->getReturnType()->getIntegerBitWidth(), 0);

                if (llvm::StringRef(args[3]).getAsInteger(10, number)) {
                    error(fl_num[num], "Invalid integer literal.");
                    return 1;
                }

                llvm::AllocaInst* var = builder.CreateAlloca(it->second, nullptr, args[2]);
                vars[args[2]] = var;
                builder.CreateStore(llvm::ConstantInt::get(it->second, number), var);
            }

            return 0;
        }},

        {"set", [&](std::vector<std::string> args){
            if (args.size() != 3) {
                error(fl_num[num], "Invalid usage of `set`.");
                return 1;
            }

            auto it = vars.find(args[1]);
            if (it == vars.end()) {
                error(fl_num[num], "Cannot set a value to the undeclared variable: `" + args[1] + "`.");
                return 1;
            }

            llvm::APInt number(it->second->getAllocatedType()->getIntegerBitWidth(), 0);

            if (llvm::StringRef(args[2]).getAsInteger(10, number)) {
                error(fl_num[num], "Invalid integer literal.");
                return 1;
            }

            builder.CreateStore(llvm::ConstantInt::get(it->second->getAllocatedType(), number), it->second);
            return 0;
        }}
    };


    num = 0;
    for (std::string ln : fixed_lines) {
        bool instr = false;
        std::vector<std::string> toks = {};
        std::string t = "";
        char q = 0;
        size_t i = 0;
        bool esc = false;
        for (char c : ln) {
            if (esc) {
                esc = false;
                continue;
            }
            if (!t.empty() && !instr && c == ' ') {
                toks.push_back(t);
                t.clear();
            } else if (c == '"' || c == '\'') {
                if (c == q) {
                    instr = false;
                    q = 0;
                } else if (q == 0) {
                    instr = true;
                    q = c;
                }
                t += c;
            } else if (instr && c == '\\' && i + 1 < ln.size()) {
                switch(ln[++i]) {
                    case '0':
                        t += '\0';
                        break;
                    case 't':
                        t += '\t';
                        break;
                    case 'n':
                        t += '\n';
                        break;
                    case 'r':
                        t += '\r';
                        break;
                    case '"':
                        t += '\"';
                        break;
                    case '\'':
                        t += '\'';
                        break;
                    case '\\':
                        t += '\\';
                        break;
                    default:
                        warn(fl_num[num], "Unknown escape code: `" + std::string(1, c) + std::string(1, ln[i+1]) + "`.");
                }
                esc = true;
                continue;
            } else if (instr || (c != ',' && c != ';')) {
                t += c;
            }
            i++;
        }

        if (!t.empty()) {
            toks.push_back(t);
            t.clear();
        }

        if (toks.empty()) {
            num++;
            continue;
        }

        if (builder.GetInsertBlock() && builder.GetInsertBlock()->hasTerminator() && toks[0] != "end") {
            warn(fl_num[num], "Unreachable code.");
            num++;
            continue;
        }

        
        auto it = opcode.find(toks[0]);

        if (it == opcode.end()) {
            error(fl_num[num], "Unknown opcode: `" + toks[0] + "`.");
            return 1;
        }

        if (!builder.GetInsertBlock() && toks[0] != "fn" && toks[0] != "let") {
            error(fl_num[num], "`" + toks[0] + "` must be inside a function.");
            return 1;
        }
        int excode = it->second(toks);
        if (excode)
            return excode;

        num++;
    }

    module.setTargetTriple(
        llvm::Triple(llvm::sys::getDefaultTargetTriple())
    );

    std::string irpath = inputst + ".ll";

    std::error_code EC;
    llvm::raw_fd_ostream out(irpath, EC);

    if (EC) {
        error(0, "Could not open output file.");
        return 1;
    }

    if (llvm::verifyModule(module, &llvm::errs())) {
        std::cout << '\n';
        error(0, "Generated invalid LLVM IR. An error messaged popped up from above. ^");
        return 1;
    }

    module.print(out, nullptr);
    out.flush();

    pid_t pid = fork();

    if (pid < 0) {
        error(0, "Failed to create compiler process.");
        return 1;
    }

    if (pid == 0) {
        char *args[] = {
            (char*)"clang",
            irpath.data(),
            (char*)"-o",
            outputst.data(),
            nullptr
        };

        execvp("clang", args);

        perror("execvp");
        _exit(127);
    }

    int status;
    if (waitpid(pid, &status, 0) < 0) {
        error(0, "Failed to wait for Clang.");
        return 1;
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        error(0, "Clang compilation failed.");
        return 1;
    }

    return 0;
}

int main(int argc, char* argv[]) {
    if (argc == 1) {
        error(0, "No command was provided. Use -help.");
        return 1;
    }
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        std::cout << std::left;
        if (arg == "-help") {
            std::cout
                << std::setw(20) << "Usage:" << argv[0] << " [command] [arg1] [arg2]\n\n"
                << std::setw(20) << "-help" << "Displays this\n"
                << std::setw(20) << "-build" << "Build the file from [arg1] and outputs [arg2]\n";
        } else if (arg == "-build") {
            if (i + 3 > argc) {
                error(0, "Insufficient arguments provided. Use -help.");
                return 1;
            }
            int excode = build(argv[i+1], argv[i+2]);
            i += 2;
            if (excode)
                return excode;
        }
    }
    return 0;
}

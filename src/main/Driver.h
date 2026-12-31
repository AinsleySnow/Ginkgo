#ifndef _DRIVER_H_
#define _DRIVER_H_

#include "ast/Statement.h"
#include "IR/Value.h"
#include <memory>
#include <string>
#include <vector>

class Pipeline;
class TokenSeq;


enum class OutputType
{
    binary,
    assembly,
    intermediate
};

class Driver
{
public:
    Driver(const char* e);
    ~Driver();

    void AddIncludeDir(const std::string& d) { extrainclude_ += "-I" + d + ' '; }
    void SetOutputType(OutputType ty) { outputype_ = ty; }
    void SetLink2Ginkgo(bool l) { link2gk_ = l; }
    void AddInputName(const std::string& n) { inputnames_.push_back(n); }
    void SetOutputName(const std::string& n) { outputname_ = n; }

    void SetSummaryFlag() { summaryflag_ = true; }
    void SetSummaryStream(const std::string& o) { passtream_ = o; }
    void AddModulePass2Print(int p) { modpassprint_.push_back(p); }
    void AddFuncPass2Print(int p) { funcpassprint_.push_back(p); }

    void Run();

private:
    std::string GetRandom() const;
    std::string Path2Temp(const std::string&, char) const;

    void Prologue();
    std::string Preprocess(const std::string&);
    void Parse(const std::string&);
    void CompileToIR(const std::string&);
    std::string CompileToObject(const std::string&);
    const auto& GetAST();
    bool CheckAST();
    void GenerateIR(const std::string&);
    Pipeline InitPipeline();
    void GenerateAsm(const std::string&);
    std::string Assemble(const std::string&);
    void Link(const std::vector<std::string>&);

    void EmitBinary();
    void EmitAssembly();
    void EmitIntermediate();

    OutputType outputype_{};
    std::string cppath_{};
    std::string libpath_{};
    std::string libc23path_{};
    std::string includepath_{};
    std::string extrainclude_{};

    bool link2gk_{};
    std::vector<std::string> inputnames_{};
    std::string outputname_{};

    bool summaryflag_{};
    std::string passtream_{};
    std::vector<int> modpassprint_{};
    std::vector<int> funcpassprint_{};

    std::unique_ptr<TokenSeq> tokenseq_{};
    std::unique_ptr<TransUnit> transunit_{};
    std::unique_ptr<Module> module_{};
};

#endif // _DRIVER_H_

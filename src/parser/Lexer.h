#ifndef _LEXER_H_
#define _LEXER_H_

#include "parser/Token.h"
#include <deque>
#include <fstream>
#include <string>

class TokenSeq;

class Lexer
{
public:
    Lexer(std::ifstream* f, const std::string* fn, TokenSeq* ts);
    Token* Scan(bool ws = false);

private:
    friend class TokenSeq;

    struct LogicalChar
    {
        int c_;
        SrcLoc loc_;
        SrcLoc after_;
    };

    bool Fill();
    void Ensure(std::size_t n);
    int Peek();
    int PeekAt(std::size_t n);
    int Next();
    void Next(int offset);
    bool Try(int c);
    void Mark();

    void SkipComment();

    Token* ScanIdentifier();
    Token* ScanNumber();
    Token* ScanStringLiteral();
    Token* ScanCharacterConstant();

    bool ScanStringBody();
    bool AtStringLiteral();
    bool AtCharacterConstant();
    bool AtIdentifierStart();
    bool IsUcnAt(std::size_t);
    void ConsumeUcn();
    int Utf8LengthAt();
    void ConsumeDigits(int base);
    bool IsExponent(int base);
    void ConsumeExponent(int base);
    void ScanIntegerSuffix();

    Token* MakeToken(int tag);
    Token* MakeNewLine();

    std::deque<LogicalChar> pending_{};
    SrcLoc rawLoc_{};
    SrcLoc loc_{};

    bool eof_{ false };
    bool inpreprocess_{ false };
    bool recording_{ false };

    std::string lexeme_{};
    Token tok_{};
    TokenSeq* seq_{};
    std::ifstream* file_{};
};

#endif // _LEXER_H_

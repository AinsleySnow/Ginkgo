#ifndef _LEXER_H_
#define _LEXER_H_

#include "messages/Msg.h"
#include "parser/Token.h"
#include "parser/Encoding.h"
#include <string>
#include <fstream>

class TokenSeq;

class Lexer
{
public:
    Lexer(std::ifstream* f, const std::string* fn, TokenSeq* ts) :
        file_(f), seq_(ts) { loc_.filename_ = fn; }

    Token* Scan(bool ws);
    Encoding ScanCharacter(int& val);
    Encoding ScanLiteral(std::string& val);

private:
    Token* SkipIdentifier();
    Token* SkipNumber();
    Token* SkipLiteral();
    Token* SkipCharacter();
    Token* MakeToken(int tag);
    Token* MakeNewLine();
    Encoding ScanEncoding(int c);
    int ScanEscaped();
    int ScanHexEscaped();
    int ScanOctEscaped(int c);
    int ScanUCN(int len);

    char GetChar() { char c; file_->get(c); return c; }
    char PeekChar() { return file_->peek(); }
    char PeekChar(int offset)
    {
        auto pos = file_->tellg();
        file_->seekg(pos + offset);
        char c = file_->peek();
        file_->seekg(pos);
        return c;
    }

    std::streampos GetPos() { return file_->tellg(); }
    void Move(int c)
    {
        if (c > 0)
            file_->ignore(c);
        else if (c < 0)
            for (int i = -c; i > 0; --i)
                file_->unget();
    }
    void MoveTo(std::streampos pos) { file_->seekg(pos); }

    std::string GetChk(int s)
    {
        char chunk[s];
        file_->read(chunk, s);
        return std::string(chunk);
    }

    void SkipWhiteSpace();
    void SkipComment();

    bool IsUCN(int c) { return c == '\\' && (Test('u') || Test('U')); }
    bool IsOctal(int c) { return '0' <= c && c <= '7'; }
    int XDigit(int c);

    bool Empty() const { return file_->peek()== 0; }
    int Peek();
    bool Test(int c) { return Peek() == c; };
    int Next();
    void PutBack();
    bool Try(int c)
    {
        if (Peek() == c)
        {
            Next();
            return true;
        }
        return false;
    };

    void Mark() { tok_.loc_ = loc_; };

    Token tok_{};
    TokenSeq* seq_{};
    std::ifstream* file_{};
    SrcLoc loc_{};
};

#endif // _LEXER_H_

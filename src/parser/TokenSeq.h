#ifndef _TOKEN_SEQUENCE_H_
#define _TOKEN_SEQUENCE_H_

#include "parser/Token.h"
#include "parser/Lexer.h"
#include "messages/Msg.h"
#include "utils/Pool.h"
#include <string>
#include <iostream>
#include <filesystem>


class TokenSeq : public Pool<Token>
{
public:
    TokenSeq(std::string fn) : filename_(fn)
    {
        if (!std::filesystem::exists(filename_))
            Message(MsgType::fatal, MsgId::filenonexist);

        file_ = std::make_unique<std::ifstream>(filename_, std::ios::binary);
        lexer_ = std::make_unique<Lexer>();
    }

    const Token* Expect(int expect);
    bool Try(int tag);
    bool Test(int tag) { return Peek()->tag_ == tag; }
    const Token* Next();
    void PutBack();
    const Token* Peek();
    const Token* Peek2();
    const Token* Back() const;
    void PopBack();

    TokenList::iterator Mark() { return begin_; }
    void ResetTo(TokenList::iterator mark) { begin_ = mark; }
    bool Empty() { return Peek()->tag_ == Token::END; }
    void InsertBack(TokenSeq& ts);
    void InsertBack(const Token* tok);

private:
    std::string filename_{};
    std::unique_ptr<std::ifstream> file_{};
    std::unique_ptr<Lexer> lexer_{};

    TokenList tokList_;
    mutable TokenList::iterator begin_;
    TokenList::iterator end_;
    Parser* parser_{ nullptr };
    int exceed_end{ 0 };
};

#endif // _TOKEN_SEQUENCE_H_

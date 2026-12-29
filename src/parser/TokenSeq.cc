#include "parser/TokenSeq.h"


bool TokenSeq::Try(int tag)
{
    if (Peek()->tag_ == tag)
    {
        Next();
        return true;
    }
    return false;
}

const Token* TokenSeq::Next()
{
    auto ret = Peek();
    if (!ret->IsEOF())
    {
        ++begin_;
        Peek(); // May skip newline token, but why ?
    }
    else
        ++exceed_end;
    return ret;
}

void TokenSeq::PutBack()
{
    assert(begin_ != tokList_->begin());
    if (exceed_end > 0)
        --exceed_end;
    else
    {
        --begin_;
        if ((*begin_)->tag_ == Token::NEW_LINE)
            PutBack();
    }
}

const Token* TokenSeq::Peek2()
{
    if (Empty())
        return Peek(); // Return the Token::END
    Next();
    auto ret = Peek();
    PutBack();
    return ret;
}

const Token* TokenSeq::Back() const
{
    auto back = end_;
    return *--back;
}

void TokenSeq::PopBack()
{
    assert(!Empty());
    assert(end_ == tokList_->end());
    auto size_eq1 = tokList_->back() == *begin_;
    tokList_->pop_back();
    end_ = tokList_->end();
    if (size_eq1)
        begin_ = end_;
}

void TokenSeq::InsertBack(TokenSeq& ts)
{
    auto pos = tokList_->insert(end_, ts.begin_, ts.end_);
    if (begin_ == end_)
        begin_ = pos;
}

void TokenSeq::InsertBack(const Token* tok)
{
    auto pos = tokList_->insert(end_, tok);
    if (begin_ == end_)
        begin_ = pos;
}

const Token* TokenSeq::Peek()
{
    static auto eof = Token::GetToken(this, Token::END);
    if (begin_ != end_ && (*begin_)->tag_ == Token::NEW_LINE)
    {
        ++begin_;
        return Peek();
    }
    else if (begin_ == end_)
    {
        if (end_ != tokList_->begin())
            *eof = *Back();
        eof->tag_ = Token::END;
        return eof;
    }
    else if (parser_ && (*begin_)->tag_ == Token::IDENTIFIER &&
        (*begin_)->str_ == "__func__")
    {
        auto filename = Token::GetToken(this, *(*begin_));
        filename->tag_ = Token::LITERAL;
        filename->str_ = "\"" + parser_->CurFunc()->Name() + "\"";
        *begin_ = filename;
    }
    return *begin_;
}

const Token* TokenSeq::Expect(int expect)
{
    auto tok = Peek();
    if (!Try(expect))
    {
        Message(tok, "'%s' expected, but got '%s'",
            Token::Lexeme(expect), tok->str_.c_str());
    }
    return tok;
}

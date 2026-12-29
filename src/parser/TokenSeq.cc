#include "parser/TokenSeq.h"
#include <cassert>
#include <utility>


TokenSeq::TokenSeq(std::string fn) : filename_(fn)
{
    file_ = std::make_unique<std::ifstream>(filename_, std::ios::binary);
    if (!file_->is_open())
        Message(MsgType::fatal, MsgId::filenonexist);

    lexer_ = std::make_unique<Lexer>(file_.get(), filename_, this);
}

TokenSeq::TokenSeq(TokenSeq&& other) noexcept :
    Pool<Token>(std::move(other)),
    filename_(std::move(other.filename_)),
    file_(std::move(other.file_)),
    lexer_(std::move(other.lexer_)),
    tokList_(std::move(other.tokList_)),
    begin_(other.begin_),
    exhausted_(other.exhausted_),
    checktype_(std::move(other.checktype_)),
    exceed_end_(other.exceed_end_)
{
    if (lexer_)
        lexer_->seq_ = this;
}

TokenSeq& TokenSeq::operator=(TokenSeq&& other) noexcept
{
    if (this != &other)
    {
        Pool<Token>::operator=(std::move(other));
        filename_ = std::move(other.filename_);
        file_ = std::move(other.file_);
        lexer_ = std::move(other.lexer_);
        tokList_ = std::move(other.tokList_);
        begin_ = other.begin_;
        exhausted_ = other.exhausted_;
        checktype_ = std::move(other.checktype_);
        exceed_end_ = other.exceed_end_;
        if (lexer_)
            lexer_->seq_ = this;
    }
    return *this;
}

void TokenSeq::Fetch()
{
    auto tok = lexer_->Scan();
    tokList_.push_back(tok);
    if (tok->IsEOF())
        exhausted_ = true;
}

void TokenSeq::Ensure(std::size_t n)
{
    while (begin_ + n > tokList_.size() && !exhausted_)
        Fetch();
}

const Token* TokenSeq::Peek()
{
    Ensure(1);
    assert(begin_ < tokList_.size());
    return tokList_[begin_];
}

const Token* TokenSeq::Next()
{
    auto ret = Peek();
    if (ret->IsEOF())
        ++exceed_end_;
    else
        ++begin_;
    return ret;
}

void TokenSeq::PutBack()
{
    if (exceed_end_ > 0)
    {
        --exceed_end_;
        return;
    }

    assert(begin_ > 0);
    --begin_;
}

const Token* TokenSeq::Peek2()
{
    auto tok = Peek();
    if (tok->IsEOF())
        return tok;

    Ensure(2);
    if (begin_ + 1 < tokList_.size())
        return tokList_[begin_ + 1];
    return tok;
}

bool TokenSeq::Try(int tag)
{
    if (Peek()->tag_ != tag)
        return false;
    Next();
    return true;
}

const Token* TokenSeq::Expect(int expect)
{
    auto tok = Peek();
    if (!Try(expect))
    {
        const char* lexeme = Token::Lexeme(expect);
        if (lexeme == nullptr)
            lexeme = "(unknown token)";

        Message(*tok, MsgType::error, MsgId::expectedtoken,
            lexeme, tok->str_.c_str());
    }
    return tok;
}

void TokenSeq::DiscardBefore(std::size_t pos)
{
    assert(pos <= begin_);
    assert(pos <= tokList_.size());

    tokList_.erase(tokList_.begin(), tokList_.begin() + pos);
    begin_ -= pos;
}

void TokenSeq::EnterScope()
{
    checktype_.EnterScope();
}

void TokenSeq::LeaveScope()
{
    checktype_.LeaveScope();
}

void TokenSeq::AddIdentifier(const std::string& name, int type)
{
    checktype_.AddIdentifier(name, type);
}

int TokenSeq::LookupIdentifier(const std::string& name) const
{
    return checktype_(name);
}

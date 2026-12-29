#include "parser/Token.h"
#include "parser/Lexer.h"
#include "parser/TokenSeq.h"
#include "messages/Msg.h"
#include <cctype>


static bool IsHexDigit(int c) { return isdigit(c) || ('a' <= c && c <= 'f') || ('A' <= c && c <= 'F'); }
static bool IsBinDigit(int c) { return c == '0' || c == '1'; }
static bool IsDigitOf(int c, int base)
{
    if (base == 2)
        return IsBinDigit(c);
    if (base == 10)
        return isdigit(c);
    return IsHexDigit(c);
}

static bool IsWhiteSpace(int c) { return c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\r'; }
static bool IsTrailingByte(int c) { return 0x80 <= c && c <= 0xbf; }


Lexer::Lexer(std::ifstream* f, const std::string* fn, TokenSeq* ts) :
    seq_(ts), file_(f)
{
    rawLoc_.filename_ = fn;
    rawLoc_.linebegin_ = f == nullptr ? std::streampos(0) : f->tellg();
    rawLoc_.line_ = 1;
    rawLoc_.column_ = 1;
    loc_ = rawLoc_;
    tok_.loc_ = loc_;
}

bool Lexer::Fill()
{
    if (file_ == nullptr)
    {
        eof_ = true;
        return false;
    }

    for (;;)
    {
        int c = file_->get();
        if (c == std::ifstream::traits_type::eof())
        {
            eof_ = true;
            return false;
        }

        // Delete a backslash-newline pair before doing any lexical
        // analysis. This implements translation phase 2.
        if (c == '\\' && file_->peek() == '\n')
        {
            file_->get();
            rawLoc_.line_++;
            rawLoc_.column_ = 1;
            rawLoc_.linebegin_ = file_->tellg();
            continue;
        }

        LogicalChar ch;
        ch.c_ = c;
        ch.loc_ = rawLoc_;
        ch.after_ = rawLoc_;
        if (c == '\n')
        {
            ch.after_.line_++;
            ch.after_.column_ = 1;
            ch.after_.linebegin_ = file_->tellg();
        }
        else
            ch.after_.column_++;

        rawLoc_ = ch.after_;
        pending_.push_back(ch);
        return true;
    }
}

void Lexer::Ensure(std::size_t n)
{
    while (pending_.size() < n && !eof_)
        Fill();
}

int Lexer::Peek()
{
    Ensure(1);
    if (pending_.empty())
    {
        loc_ = rawLoc_;
        return -1;
    }

    loc_ = pending_.front().loc_;
    return pending_.front().c_;
}

int Lexer::PeekAt(std::size_t n)
{
    Ensure(n + 1);
    if (pending_.size() <= n)
        return -1;
    return pending_[n].c_;
}

int Lexer::Next()
{
    int c = Peek();
    if (c == -1)
        return -1;

    LogicalChar ch = pending_.front();
    pending_.pop_front();
    loc_ = ch.after_;
    if (recording_)
        lexeme_.push_back(static_cast<char>(c));
    return c;
}

void Lexer::Next(int offset)
{
    while (offset-- > 0)
        Next();
}

bool Lexer::Try(int c)
{
    if (Peek() != c)
        return false;
    Next();
    return true;
}

void Lexer::Mark()
{
    Ensure(1);
    if (!pending_.empty())
        loc_ = pending_.front().loc_;
    else
        loc_ = rawLoc_;

    tok_.loc_ = loc_;
    lexeme_.clear();
    recording_ = true;
}

void Lexer::SkipComment()
{
    Next(); // first '/'
    if (Peek() == '/')
    {
        Next();
        while (Peek() != -1 && Peek() != '\n')
            Next();
        return;
    }

    Next(); // '*'
    for (;;)
    {
        int c = Next();
        if (c == -1)
        {
            Message(loc_, MsgType::error, MsgId::unterminatedblockcomment);
            return;
        }
        if (c == '*' && Peek() == '/')
        {
            Next();
            return;
        }
    }
}

Token* Lexer::Scan(bool ws)
{
    tok_.ws_ = ws;
    recording_ = false;

    for (;;)
    {
        int c = Peek();
        if (c == -1)
        {
            Mark();
            return MakeToken(Token::END);
        }

        if (c == '\n')
        {
            if (inpreprocess_)
            {
                Mark();
                auto ret = MakeNewLine();
                Next();
                inpreprocess_ = false;
                return ret;
            }

            Next();
            tok_.ws_ = true;
            continue;
        }

        if (IsWhiteSpace(c))
        {
            Next();
            tok_.ws_ = true;
            continue;
        }

        if (c == '/' && (PeekAt(1) == '/' || PeekAt(1) == '*'))
        {
            SkipComment();
            tok_.ws_ = true;
            continue;
        }

        break;
    }

    Mark();

    if (AtStringLiteral())
        return ScanStringLiteral();
    if (AtCharacterConstant())
        return ScanCharacterConstant();
    if (AtIdentifierStart())
        return ScanIdentifier();

    int c = Peek();
    if (isdigit(c) || (c == '.' && isdigit(PeekAt(1))))
        return ScanNumber();

    if (c == '.')
    {
        Next();
        if (PeekAt(0) == '.' && PeekAt(1) == '.')
        {
            Next(2);
            return MakeToken(Token::ELLIPSIS);
        }
        return MakeToken('.');
    }

    Next();
    switch (c)
    {
    case '#':
        inpreprocess_ = true;
        return MakeToken(Try('#') ? Token::DSHARP : static_cast<int>('#'));

    case ':':
        return MakeToken(Try('>') ? Token::RSQB : c);

    case '(':
    case ')':
    case '[':
    case ']':
    case '?':
    case ',':
    case '}':
    case '~':
    case ';':
        return MakeToken(c);

    case '{':
        return MakeToken(c);

    case '-':
        if (Try('>'))
            return MakeToken(Token::PTR);
        if (Try('-'))
            return MakeToken(Token::DEC);
        if (Try('='))
            return MakeToken(Token::SUB_ASSIGN);
        return MakeToken(c);

    case '+':
        if (Try('+'))
            return MakeToken(Token::INC);
        if (Try('='))
            return MakeToken(Token::ADD_ASSIGN);
        return MakeToken(c);

    case '<':
        if (Try('<'))
            return MakeToken(Try('=') ? Token::LEFT_ASSIGN : Token::LEFT);
        if (Try('='))
            return MakeToken(Token::LE);
        if (Try(':'))
            return MakeToken(Token::LSQB);
        if (Try('%'))
            return MakeToken(Token::LBRACE);
        return MakeToken(c);

    case '%':
        if (PeekAt(0) == ':' && PeekAt(1) == '%' && PeekAt(2) == ':')
        {
            Next(3);
            return MakeToken(Token::DSHARP);
        }
        if (Try('='))
            return MakeToken(Token::MOD_ASSIGN);
        if (Try('>'))
            return MakeToken(Token::RBRACE);
        if (Try(':'))
        {
            inpreprocess_ = true;
            return MakeToken(Token::SHARP);
        }
        return MakeToken(c);

    case '>':
        if (Try('>'))
            return MakeToken(Try('=') ? Token::RIGHT_ASSIGN : Token::RIGHT);
        if (Try('='))
            return MakeToken(Token::GE);
        return MakeToken(c);

    case '=':
        return MakeToken(Try('=') ? Token::EQ : c);

    case '!':
        return MakeToken(Try('=') ? Token::NE : c);

    case '&':
        if (Try('&'))
            return MakeToken(Token::LOGICAL_AND);
        if (Try('='))
            return MakeToken(Token::AND_ASSIGN);
        return MakeToken(c);

    case '|':
        if (Try('|'))
            return MakeToken(Token::LOGICAL_OR);
        if (Try('='))
            return MakeToken(Token::OR_ASSIGN);
        return MakeToken(c);

    case '*':
        return MakeToken(Try('=') ? Token::MUL_ASSIGN : c);
    case '/':
        return MakeToken(Try('=') ? Token::DIV_ASSIGN : c);
    case '^':
        return MakeToken(Try('=') ? Token::XOR_ASSIGN : c);

    default:
        return MakeToken(Token::INVALID);
    }
}

bool Lexer::AtStringLiteral()
{
    int c0 = PeekAt(0);
    if (c0 == '"')
        return true;
    if (c0 == 'u')
    {
        if (PeekAt(1) == '8' && PeekAt(2) == '"')
            return true;
        if (PeekAt(1) == '"')
            return true;
    }
    if (c0 == 'U' || c0 == 'L')
        return PeekAt(1) == '"';
    return false;
}

bool Lexer::AtCharacterConstant()
{
    int c0 = PeekAt(0);
    if (c0 == '\'')
        return true;
    if (c0 == 'u')
    {
        if (PeekAt(1) == '8' && PeekAt(2) == '\'')
            return true;
        if (PeekAt(1) == '\'')
            return true;
    }
    if (c0 == 'U' || c0 == 'L')
        return PeekAt(1) == '\'';
    return false;
}

int Lexer::Utf8LengthAt()
{
    int b0 = PeekAt(0);
    int b1 = PeekAt(1);

    if (0xc2 <= b0 && b0 <= 0xdf)
        return IsTrailingByte(b1) ? 2 : 0;

    int b2 = PeekAt(2);
    if (b0 == 0xe0)
        return (0xa0 <= b1 && b1 <= 0xbf && IsTrailingByte(b2)) ? 3 : 0;
    if (0xe1 <= b0 && b0 <= 0xec)
        return (IsTrailingByte(b1) && IsTrailingByte(b2)) ? 3 : 0;
    if (b0 == 0xed)
        return (0x80 <= b1 && b1 <= 0x9f && IsTrailingByte(b2)) ? 3 : 0;
    if (0xee <= b0 && b0 <= 0xef)
        return (IsTrailingByte(b1) && IsTrailingByte(b2)) ? 3 : 0;

    int b3 = PeekAt(3);
    if (b0 == 0xf0)
        return (0x90 <= b1 && b1 <= 0xbf && IsTrailingByte(b2) &&
            IsTrailingByte(b3)) ? 4 : 0;
    if (0xf1 <= b0 && b0 <= 0xf3)
        return (IsTrailingByte(b1) && IsTrailingByte(b2) &&
            IsTrailingByte(b3)) ? 4 : 0;
    if (b0 == 0xf4)
        return (0x80 <= b1 && b1 <= 0x8f && IsTrailingByte(b2) &&
            IsTrailingByte(b3)) ? 4 : 0;
    return 0;
}

bool Lexer::IsUcnAt(std::size_t offset)
{
    if (PeekAt(offset) != '\\')
        return false;

    int letter = PeekAt(offset + 1);
    std::size_t count = 0;
    if (letter == 'u')
        count = 4;
    else if (letter == 'U')
        count = 8;
    else
        return false;

    for (std::size_t i = 0; i < count; ++i)
        if (!IsHexDigit(PeekAt(offset + 2 + i)))
            return false;
    return true;
}

void Lexer::ConsumeUcn()
{
    Next(); // '\\'
    int letter = Next();
    int count = letter == 'u' ? 4 : 8;
    for (int i = 0; i < count; ++i)
        Next();
}

bool Lexer::AtIdentifierStart()
{
    int c = Peek();
    if (isalpha(c) || c == '_' || c == '$')
        return true;
    if (Utf8LengthAt() > 0)
        return true;
    return c == '\\' && IsUcnAt(0);
}

Token* Lexer::ScanIdentifier()
{
    for (;;)
    {
        if (Peek() == '\\' && IsUcnAt(0))
        {
            ConsumeUcn();
            continue;
        }

        int u8 = Utf8LengthAt();
        if (u8 > 0)
        {
            for (int i = 0; i < u8; ++i)
                Next();
            continue;
        }

        int c = Peek();
        if (isalnum(c) || c == '_' || c == '$')
        {
            Next();
            continue;
        }
        break;
    }

    int tag = Token::KeyWordTag(lexeme_);
    if (tag == Token::NOTOK)
    {
        if (lexeme_ == "__func__")
            tag = Token::FUNC_NAME;
        else if (lexeme_ == "__attribute__")
            tag = Token::ATTRIBUTE;
        else if (lexeme_ == "__Ginkgo_va_arg")
            tag = Token::GKVAARG;
        else if (seq_ != nullptr)
            tag = seq_->LookupIdentifier(lexeme_);
        else
            tag = Token::IDENTIFIER;
    }
    return MakeToken(tag);
}

void Lexer::ConsumeDigits(int base)
{
    for (;;)
    {
        int c = Peek();
        if (IsDigitOf(c, base))
        {
            Next();
            continue;
        }
        if (c == '\'' && IsDigitOf(PeekAt(1), base))
        {
            Next();
            continue;
        }
        break;
    }
}

bool Lexer::IsExponent(int base)
{
    int c = Peek();
    if (base == 16)
    {
        if (c != 'p' && c != 'P')
            return false;
    }
    else if (c != 'e' && c != 'E')
        return false;

    int next = PeekAt(1);
    if (next == '+' || next == '-')
        next = PeekAt(2);
    return IsDigitOf(next, base);
}

void Lexer::ConsumeExponent(int base)
{
    Next();
    int c = Peek();
    if (c == '+' || c == '-')
        Next();
    ConsumeDigits(base);
}

void Lexer::ScanIntegerSuffix()
{
    int c = Peek();
    if (c == 'u' || c == 'U')
    {
        Next();
        c = Peek();
        if (c == 'l' || c == 'L')
        {
            int first = c;
            Next();
            if (Peek() == first)
                Next();
        }
    }
    else if (c == 'l' || c == 'L')
    {
        int first = c;
        Next();
        if (Peek() == first)
            Next();
        c = Peek();
        if (c == 'u' || c == 'U')
            Next();
    }
}

Token* Lexer::ScanNumber()
{
    bool isfloat = false;

    if (Peek() == '.')
    {
        isfloat = true;
        Next();
        ConsumeDigits(10);
    }
    else if (Peek() == '0' && (PeekAt(1) == 'x' || PeekAt(1) == 'X'))
    {
        Next(2);
        ConsumeDigits(16);
        if (Peek() == '.')
        {
            Next();
            isfloat = true;
            ConsumeDigits(16);
        }
        if (IsExponent(16))
        {
            isfloat = true;
            ConsumeExponent(16);
        }
    }
    else if (Peek() == '0' && (PeekAt(1) == 'b' || PeekAt(1) == 'B'))
    {
        Next(2);
        ConsumeDigits(2);
    }
    else
    {
        ConsumeDigits(10);
        if (Peek() == '.')
        {
            Next();
            isfloat = true;
            ConsumeDigits(10);
        }
        if (IsExponent(10))
        {
            isfloat = true;
            ConsumeExponent(10);
        }
    }

    if (isfloat)
    {
        int c = Peek();
        if (c == 'f' || c == 'F' || c == 'l' || c == 'L')
            Next();
    }
    else
        ScanIntegerSuffix();

    return MakeToken(isfloat ? Token::F_CONSTANT : Token::I_CONSTANT);
}

bool Lexer::ScanStringBody()
{
    for (;;)
    {
        int c = Peek();
        if (c == -1 || c == '\n')
        {
            Message(loc_, MsgType::error, MsgId::unterminatedstringliteral);
            return false;
        }
        if (c == '"')
        {
            Next();
            return true;
        }
        Next();
        if (c == '\\')
        {
            if (Peek() == -1)
            {
                Message(loc_, MsgType::error,
                    MsgId::unterminatedstringliteral);
                return false;
            }
            Next();
        }
    }
}

Token* Lexer::ScanStringLiteral()
{
    if (Peek() == 'u' && PeekAt(1) == '8')
        Next(2);
    else
    {
        int c = Peek();
        if (c == 'u' || c == 'U' || c == 'L')
            Next();
    }
    Next(); // opening quote

    bool ok = ScanStringBody();
    while (ok && !inpreprocess_)
    {
        // Comments are replaced by white space in translation phase 3,
        // so they may also separate adjacent string literals.
        bool record = recording_;
        recording_ = false;
        for (;;)
        {
            int c = Peek();
            if (IsWhiteSpace(c) || c == '\n')
            {
                Next();
                continue;
            }
            if (c == '/' && (PeekAt(1) == '/' || PeekAt(1) == '*'))
            {
                SkipComment();
                continue;
            }
            break;
        }
        recording_ = record;

        if (!AtStringLiteral())
            break;

        if (Peek() == 'u' && PeekAt(1) == '8')
            Next(2);
        else
        {
            int c = Peek();
            if (c == 'u' || c == 'U' || c == 'L')
                Next();
        }
        Next(); // opening quote
        ok = ScanStringBody();
    }

    return MakeToken(Token::LITERAL);
}

Token* Lexer::ScanCharacterConstant()
{
    if (Peek() == 'u' && PeekAt(1) == '8')
        Next(2);
    else
    {
        int c = Peek();
        if (c == 'u' || c == 'U' || c == 'L')
            Next();
    }
    Next(); // opening quote

    bool haschar = false;
    for (;;)
    {
        int c = Peek();
        if (c == -1 || c == '\n')
        {
            Message(loc_, MsgType::error,
                MsgId::unterminatedcharacterconstant);
            break;
        }
        if (c == '\'')
        {
            Next();
            break;
        }

        Next();
        haschar = true;
        if (c == '\\')
        {
            if (Peek() == -1)
            {
                Message(loc_, MsgType::error,
                    MsgId::unterminatedcharacterconstant);
                break;
            }
            Next();
        }
    }

    if (!haschar)
        Message(loc_, MsgType::error, MsgId::invalidcharacter);

    return MakeToken(Token::I_CONSTANT);
}

Token* Lexer::MakeToken(int tag)
{
    tok_.tag_ = tag;
    tok_.str_ = lexeme_;
    return Token::GetToken(seq_, tok_);
}

Token* Lexer::MakeNewLine()
{
    tok_.tag_ = '\n';
    tok_.str_ = "\n";
    return Token::GetToken(seq_, tok_);
}

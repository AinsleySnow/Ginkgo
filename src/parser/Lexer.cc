#include "parser/Lexer.h"
#include "parser/TokenSeq.h"
#include <cctype>
#include <cassert>


Token* Lexer::Scan(bool ws)
{
    tok_.ws_ = ws;
    SkipWhiteSpace();

    Mark();

    if (Test('\n'))
    {
        auto ret = MakeNewLine();
        Next();
        return ret;
    }
    auto c = Next();
    switch (c)
    {
    case '#':
        return MakeToken(Try('#') ? Token::DSHARP : c);
    case ':':
        return MakeToken(Try('>') ? ']' : c);
    case '(':
    case ')':
    case '[':
    case ']':
    case '?':
    case ',':
    case '{':
    case '}':
    case '~':
    case ';':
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
            return MakeToken('[');
        if (Try('%'))
            return MakeToken('{');
        return MakeToken(c);
    case '%':
        if (Try('='))
            return MakeToken(Token::MOD_ASSIGN);
        if (Try('>'))
            return MakeToken('}');
        if (Try(':'))
        {
            if (Try('%'))
            {
                if (Try(':'))
                    return MakeToken(Token::DSHARP);
                PutBack();
            }
            return MakeToken('#');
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
        if (Test('/') || Test('*'))
        {
            SkipComment();
            return Scan(true);
        }
        return MakeToken(Try('=') ? Token::DIV_ASSIGN : c);
    case '^':
        return MakeToken(Try('=') ? Token::XOR_ASSIGN : c);
    case '.':
        if (isdigit(Peek()))
            return SkipNumber();
        if (Try('.'))
        {
            if (Try('.'))
                return MakeToken(Token::ELLIPSIS);
            PutBack();
            return MakeToken('.');
        }
        return MakeToken(c);
    case '0' ... '9':
        return SkipNumber();
    case 'u':
    case 'U':
    case 'L':
    {
        /*auto enc = */ ScanEncoding(c);
        if (Try('\''))
            return SkipCharacter();
        if (Try('\"'))
            return SkipLiteral();
        return SkipIdentifier();
    }
    case '\'':
        return SkipCharacter();
    case '\"':
        return SkipLiteral();
    case 'a' ... 't':
    case 'v' ... 'z':
    case 'A' ... 'K':
    case 'M' ... 'T':
    case 'V' ... 'Z':
    case '_':
    case '$':
    case 0x80 ... 0xfd:
        return SkipIdentifier();
    case '\\':
        // Universal character name is allowed in identifier
        if (Test('u') || Test('U'))
            return SkipIdentifier();
        return MakeToken(Token::INVALID);
    case '\0':
        return MakeToken(Token::END);
    default:
        return MakeToken(Token::INVALID);
    }
}

void Lexer::SkipWhiteSpace()
{
    while (isspace(Peek()) && Peek() != '\n')
    {
        tok_.ws_ = true;
        Next();
    }
}

void Lexer::SkipComment()
{
    if (Try('/'))
    {
        // Line comment terminated an newline or eof
        while (!Empty())
        {
            if (Peek() == '\n')
                return;
            Next();
        }
        return;
    }
    else if (Try('*'))
    {
        while (!Empty())
        {
            auto c = Next();
            if (c == '*' && Peek() == '/')
            {
                Next();
                return;
            }
        }
        Message(loc_, MsgType::error, MsgId::unterminatedblockcomment);
    }
    assert(false);
}

Token* Lexer::SkipIdentifier()
{
    PutBack();
    auto c = Next();
    while (isalnum(c) || (0x80 <= c && c <= 0xfd) || c == '_' || c == '$' || IsUCN(c))
    {
        if (IsUCN(c))
            c = ScanEscaped(); // Just read it
        c = Next();
    }
    PutBack();
    return MakeToken(Token::IDENTIFIER);
}

// Scan PP-Number
Token* Lexer::SkipNumber()
{
    PutBack();
    bool sawHexPrefix = false;
    int tag = Token::I_CONSTANT;
    auto c = Next();
    while (c == '.' || isdigit(c) || isalpha(c) || c == '_' || IsUCN(c))
    {
        if (c == 'e' || c == 'E' || c == 'p' || c == 'P')
        {
            if (!Try('-'))
                Try('+');
            if (!((c == 'e' || c == 'E') && sawHexPrefix))
                tag = Token::F_CONSTANT;
        }
        else if (IsUCN(c))
            ScanEscaped();
        else if (c == '.')
            tag = Token::F_CONSTANT;
        else if (c == 'x' || c == 'X')
            sawHexPrefix = true;
        c = Next();
    }
    PutBack();
    return MakeToken(tag);
}

Encoding Lexer::ScanLiteral(std::string& val)
{
    auto enc = Test('\"') ? Encoding::NONE : ScanEncoding(Next());
    Next();
    val.resize(0);
    while (!Test('\"'))
    {
        auto c = Next();
        bool isucn = IsUCN(c);
        if (c == '\\')
            c = ScanEscaped();
        if (isucn)
            AppendUCN(val, c);
        else
            val.push_back(c);
    }
    return enc;
}

Token* Lexer::SkipLiteral()
{
    auto c = Next();
    while (c != '\"' && c != '\n' && c != '\0')
    {
        if (c == '\\')
            Next();
        c = Next();
    }
    if (c != '\"')
        Message(loc_, MsgType::error, MsgId::unterminatedstringliteral);
    return MakeToken(Token::LITERAL);
}

Encoding Lexer::ScanCharacter(int& val)
{
    auto enc = Test('\'') ? Encoding::NONE : ScanEncoding(Next());
    Next();
    val = 0;

    bool hasChar = false;
    while (!Test('\''))
    {
        auto c = Next();
        if (c == '\\')
            c = ScanEscaped();
        if (enc == Encoding::NONE)
            val = (val << 8) + c;
        else
            val = c;

        hasChar = true;
    }

    if (!hasChar)
        Message(loc_, MsgType::error, MsgId::invalidcharacter);
    return enc;
}

Token* Lexer::SkipCharacter()
{
    auto c = Next();
    while (c != '\'' && c != '\n' && c != '\0')
    {
        if (c == '\\')
            Next();
        c = Next();
    }
    if (c != '\'')
        Message(loc_, MsgType::error, MsgId::unterminatedcharacterconstant);
    return MakeToken(Token::C_CONSTANT);
}

int Lexer::ScanEscaped()
{
    auto c = Next();
    switch (c)
    {
    case '\\':
    case '\'':
    case '\"':
    case '\?':
        return c;
    case 'a':
        return '\a';
    case 'b':
        return '\b';
    case 'f':
        return '\f';
    case 'n':
        return '\n';
    case 'r':
        return '\r';
    case 't':
        return '\t';
    case 'v':
        return '\v';
        // Non-standard GCC extention
    case 'e':
        return '\033';
    case 'x':
        return ScanHexEscaped();
    case '0' ... '7':
        return ScanOctEscaped(c);
    case 'u':
        return ScanUCN(4);
    case 'U':
        return ScanUCN(8);
    default:
        Message(loc_, MsgType::error, MsgId::unrecognizedescapecharacter, c);
    }
    return c; // Make compiler happy
}

int Lexer::ScanHexEscaped()
{
    int val = 0, c = Peek();
    if (!isxdigit(c))
        Message(loc_, MsgType::error, MsgId::expectxdigit, c);
    while (isxdigit(c))
    {
        val = (val << 4) + XDigit(c);
        Next();
        c = Peek();
    }
    return val;
}

int Lexer::ScanOctEscaped(int c)
{
    int val = XDigit(c);
    c = Peek();
    if (!IsOctal(c))
        return val;
    val = (val << 3) + XDigit(c);
    Next();

    c = Peek();
    if (!IsOctal(c))
        return val;
    val = (val << 3) + XDigit(c);
    Next();
    return val;
}

int Lexer::ScanUCN(int len)
{
    assert(len == 4 || len == 8);
    int val = 0;
    for (auto i = 0; i < len; ++i)
    {
        auto c = Next();
        if (!isxdigit(c))
            Message(loc_, MsgType::error, MsgId::expectxdigit, c);
        val = (val << 4) + XDigit(c);
    }
    return val;
}

int Lexer::XDigit(int c)
{
    switch (c)
    {
    case '0' ... '9':
        return c - '0';
    case 'a' ... 'z':
        return c - 'a' + 10;
    case 'A' ... 'Z':
        return c - 'A' + 10;
    default:
        assert(false);
        return c;
    }
}

Encoding Lexer::ScanEncoding(int c)
{
    switch (c)
    {
    case 'u':
        return Try('8') ? Encoding::UTF8 : Encoding::CHAR16;
    case 'U':
        return Encoding::CHAR32;
    case 'L':
        return Encoding::WCHAR;
    default:
        assert(false);
        return Encoding::NONE;
    }
}

int Lexer::Next()
{
    int c = GetChar();
    if (c == '\n')
    {
        ++loc_.line_;
        loc_.column_ = 1;
        loc_.linebegin_ = GetPos();
    }
    else
        ++loc_.column_;
    return c;
}

int Lexer::Peek()
{
    int c = (uint8_t)GetChar();
    if (c == '\\' && PeekChar() == '\n')
    {
        Move(2);
        ++loc_.line_;
        loc_.column_ = 1;
        loc_.linebegin_ = GetPos();
        return Peek();
    }
    return c;
}

// There couldn't be more than one PutBack() that
// cross two line, so just leave lineBegin, because
// we never care about the pos of newline token
void Lexer::PutBack()
{
    Move(-1);
    int c = GetChar();
    if (c == '\n' && PeekChar(-1) == '\\')
    {
        --loc_.line_;
        Move(-1);
        return PutBack();
    }
    else if (c == '\n')
        --loc_.line_;
    else
        --loc_.column_;
}

Token* Lexer::MakeToken(int tag)
{
    tok_.tag_ = tag;

    auto curchar = GetPos();
    auto firstchar = tok_.loc_.linebegin_ + tok_.loc_.column_ - 1;
    MoveTo(firstchar);
    tok_.str_ = GetChk(curchar - firstchar);
    MoveTo(curchar);

    int i = tok_.str_.find("\\\n");
    while (i != tok_.str_.npos)
    {
        tok_.str_.replace(i, 2, "");
        i = tok_.str_.find("\\\n");
    }

    return Token::GetToken(seq_, tok_);
}

/*
 * New line is special, it is generated before reading the character '\n'
 */
Token* Lexer::MakeNewLine()
{
    tok_.tag_ = '\n';
    tok_.str_ = "\n";
    return Token::GetToken(seq_, tok_);
}

#ifndef _TOKEN_H_
#define _TOKEN_H_

#include "utils/Pool.h"
#include <iostream>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class Generator;
class Parser;
class Scanner;
class Token;
class TokenSeq;

using HideSet = std::set<std::string>;
using TokenList = std::vector<const Token*>;

struct SrcLoc
{
    const std::string* filename_{ nullptr };
    std::streampos linebegin_{};
    unsigned line_ = 1;
    unsigned column_ = 1;
};

class Token
{
public:
    enum
    {
        // Punctuators
        LPAR = '(',
        RPAR = ')',
        LSQB = '[',
        RSQB = ']',
        COLON = ':',
        COMMA = ',',
        SEMI = ';',
        ADD = '+',
        SUB = '-',
        MUL = '*',
        DIV = '/',
        OR = '|',
        AND = '&',
        XOR = '^',
        LESS = '<',
        GREATER = '>',
        EQUAL = '=',
        DOT = '.',
        MOD = '%',
        LBRACE = '{',
        RBRACE = '}',
        TILDE = '~',
        NOT = '!',
        COND = '?',
        SHARP = '#',
        NEW_LINE = '\n',

        DSHARP = 128, // '##'
        PTR,
        INC,
        DEC,
        LEFT,
        RIGHT,
        LE,
        GE,
        EQ,
        NE,
        LOGICAL_AND,
        LOGICAL_OR,

        MUL_ASSIGN,
        DIV_ASSIGN,
        MOD_ASSIGN,
        ADD_ASSIGN,
        SUB_ASSIGN,
        LEFT_ASSIGN,
        RIGHT_ASSIGN,
        AND_ASSIGN,
        XOR_ASSIGN,
        OR_ASSIGN,

        ELLIPSIS,
        // Punctuators end

        // KEYWORD BEGIN
        // TYPE QUALIFIER BEGIN
        CONST,
        RESTRICT,
        VOLATILE,
        ATOMIC,
        // TYPE QUALIFIER END

        // TYPE SPECIFIER BEGIN
        VOID,
        CHAR,
        SHORT,
        INT,
        LONG,
        FLOAT,
        DOUBLE,
        SIGNED,
        UNSIGNED,
        BOOL,    // _Bool or bool
        COMPLEX, // _Complex
        DEC32, // _Decimal32
        DEC64, // _Decimal64
        DEC128, // _Decimal128
        STRUCT,
        UNION,
        ENUM,
        // TYPE SPECIFIER END

        ATTRIBUTE, // GNU extension __attribute__
        // FUNCTION SPECIFIER BEGIN
        INLINE,
        NORETURN, // _Noreturn
        // FUNCTION SPECIFIER END

        ALIGNAS, // _Alignas
        // For syntactic convenience
        STATIC_ASSERT, // _Static_assert
        // STORAGE CLASS SPECIFIER BEGIN
        TYPEDEF,
        TYPEOF, // new in C23
        TYPEOF_UNQUAL, // new in C23

        TRUE, // new in C23
        FALSE, // new in C23
        NULLPTR, // new in C23

        EXTERN,
        STATIC,
        THREAD, // _Thread_local or thread_local
        AUTO,
        REGISTER,
        CONSTEXPR,
        // STORAGE CLASS SPECIFIER END
        BREAK,
        CASE,
        CONTINUE,
        DEFAULT,
        DO,
        ELSE,
        FOR,
        GOTO,
        IF,
        RETURN,
        SIZEOF,
        SWITCH,
        WHILE,
        ALIGNOF,   // _Alignof
        GENERIC,   // _Generic
        IMAGINARY, // _Imaginary
        BITINT, // _BitInt, new in C23

        // KEYWORD END

        IDENTIFIER,
        CONSTANT,
        I_CONSTANT,
        C_CONSTANT,
        F_CONSTANT,
        LITERAL,
        FUNC_NAME,
        TYPEDEF_NAME,
        ENUMERATION_CONSTANT,
        GKVAARG,

        // For the parser, a identifier is a typedef name or user defined type
        POSTFIX_INC,
        POSTFIX_DEC,
        PREFIX_INC,
        PREFIX_DEC,
        ADDR,  // '&'
        DEREF, // '*'
        PLUS,
        MINUS,
        CAST,

        // For preprocessor
        PP_IF,
        PP_IFDEF,
        PP_IFNDEF,
        PP_ELIF,
        PP_ELSE,
        PP_ENDIF,
        PP_INCLUDE,
        PP_DEFINE,
        PP_UNDEF,
        PP_LINE,
        PP_ERROR,
        PP_PRAGMA,
        PP_NONE,
        PP_EMPTY,

        IGNORE,
        INVALID,
        END,

        // Names used by the yacc grammar. They are aliases of the
        // corresponding tokens above.
        PTR_OP = PTR,
        INC_OP = INC,
        DEC_OP = DEC,
        LEFT_OP = LEFT,
        RIGHT_OP = RIGHT,
        LE_OP = LE,
        GE_OP = GE,
        EQ_OP = EQ,
        NE_OP = NE,
        AND_OP = LOGICAL_AND,
        OR_OP = LOGICAL_OR,
        THREAD_LOCAL = THREAD,
        DECIMAL32 = DEC32,
        DECIMAL64 = DEC64,
        DECIMAL128 = DEC128,
        STRING_LITERAL = LITERAL,
        NOTOK = -1,
    };

    Token() = default;
    explicit Token(int tag) : tag_(tag) {}
    Token(int tag, const SrcLoc& loc, const std::string& str, bool ws = false) :
        tag_(tag), ws_(ws), loc_(loc), str_(str) {}
    Token(const Token& other) { *this = other; }

    static Token* GetToken(Pool<Token>*, int);
    static Token* GetToken(Pool<Token>*, const Token&);
    static Token* GetToken(Pool<Token>*, int,
        const SrcLoc&, const std::string&,
        bool = false);

    Token& operator=(const Token& other)
    {
        tag_ = other.tag_;
        ws_ = other.ws_;
        loc_ = other.loc_;
        str_ = other.str_;
        hs_ = other.hs_ ? new HideSet(*other.hs_) : nullptr;
        return *this;
    }

    // Token::NOTOK represents not a kw.
    static int KeyWordTag(const std::string& key)
    {
        auto kwIter = keywordtymap_.find(key);
        if (keywordtymap_.end() == kwIter)
            return Token::NOTOK; // Not a key word type
        return kwIter->second;
    }

    static bool IsKeyWord(int tag) { return CONST <= tag && tag < IDENTIFIER; }
    bool IsKeyWord() const { return IsKeyWord(tag_); }
    bool IsPunctuator() const { return 0 <= tag_ && tag_ <= ELLIPSIS; }
    bool IsLiteral() const { return tag_ == LITERAL; }
    bool IsConstant() const { return CONSTANT <= tag_ && tag_ <= F_CONSTANT; }
    bool IsIdentifier() const { return IDENTIFIER == tag_; }
    bool IsIdentifierName() const
    {
        return tag_ == IDENTIFIER || tag_ == TYPEDEF_NAME ||
            tag_ == ENUMERATION_CONSTANT;
    }
    bool IsEOF() const { return tag_ == Token::END; }
    bool IsTypeQualifier() const
    {
        switch (tag_)
        {
        case CONST:
        case RESTRICT:
        case VOLATILE:
        case ATOMIC:
            return true;
        default:
            return false;
        }
    }
    bool IsTypeSpecifier() const
    {
        switch (tag_)
        {
        case VOID:
        case CHAR:
        case SHORT:
        case INT:
        case LONG:
        case FLOAT:
        case DOUBLE:
        case SIGNED:
        case UNSIGNED:
        case BOOL:
        case COMPLEX:
        case IMAGINARY:
        case DEC32:
        case DEC64:
        case DEC128:
        case STRUCT:
        case UNION:
        case ENUM:
        case TYPEOF:
        case TYPEOF_UNQUAL:
        case BITINT:
            return true;
        default:
            return false;
        }
    }
    bool IsTypeSpecQual() const
    {
        return IsTypeQualifier() || IsTypeSpecifier() || tag_ == ALIGNAS;
    }
    bool IsStorageClassSpecifier() const
    {
        switch (tag_)
        {
        case TYPEDEF:
        case EXTERN:
        case STATIC:
        case THREAD:
        case AUTO:
        case REGISTER:
        case CONSTEXPR:
            return true;
        default:
            return false;
        }
    }
    bool IsFunctionSpecifier() const
    {
        return tag_ == INLINE || tag_ == NORETURN;
    }
    bool IsDecl() const
    {
        return IsTypeSpecQual() || IsStorageClassSpecifier() ||
            IsFunctionSpecifier() || tag_ == STATIC_ASSERT;
    }
    static const char* Lexeme(int tag)
    {
        auto iter = taglexmap_.find(tag);
        if (iter == taglexmap_.end())
            return nullptr;

        return iter->second;
    }

    int tag_{ INVALID };

    // 'ws_' standards for weither there is preceding white space
    // This is to simplify the '#' operator(stringize) in macro expansion
    bool ws_{ false };
    SrcLoc loc_;

    std::string str_;
    HideSet* hs_{ nullptr };

private:
    static const std::unordered_map<std::string, int> keywordtymap_;
    static const std::unordered_map<int, const char*> taglexmap_;
};

#endif // _TOKEN_H_

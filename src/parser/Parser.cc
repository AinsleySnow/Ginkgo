#include "Parser.h"
#include "messages/Msg.h"
#include <algorithm>
#include <cassert>
#include <cctype>

void Parser::CheckType::EnterScope()
{
    scopes_.emplace_back();
}

void Parser::CheckType::LeaveScope()
{
    assert(scopes_.size() > 1);
    scopes_.pop_back();
}

void Parser::CheckType::AddIdentifier(const std::string& name, Type type)
{
    scopes_.back().emplace(name, type);
}

Parser::CheckType::Type Parser::CheckType::operator()(
    const std::string& name) const
{
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it)
    {
        auto result = it->find(name);
        if (result != it->end())
            return result->second;
    }
    return Type::identifier;
}

bool Parser::IsTypedefName(const Token* tok) const
{
    return tok->IsIdentifier() &&
        checktype_(tok->str_) == CheckType::Type::typedefname;
}

bool Parser::IsEnumConstant(const Token* tok) const
{
    return tok->IsIdentifier() &&
        checktype_(tok->str_) == CheckType::Type::enumconst;
}

bool Parser::IsTypeName(const Token* tok) const
{
    return tok->IsTypeSpecQual() || IsTypedefName(tok);
}

bool Parser::IsDeclarationStart(const Token* tok)
{
    if (tok->IsDecl() || IsTypedefName(tok))
        return true;

    return tok->tag_ == '[' && ts_.Peek2()->tag_ == '[';
}

static Tag TagOf(int tag)
{
    switch (tag)
    {
    case Token::CONST: return Tag::_const;
    case Token::RESTRICT: return Tag::_restrict;
    case Token::VOLATILE: return Tag::_volatile;
    case Token::ATOMIC: return Tag::_atomic;
    case Token::VOID: return Tag::_void;
    case Token::CHAR: return Tag::_char;
    case Token::SHORT: return Tag::_short;
    case Token::INT: return Tag::_int;
    case Token::LONG: return Tag::_long;
    case Token::FLOAT: return Tag::_float;
    case Token::DOUBLE: return Tag::_double;
    case Token::SIGNED: return Tag::_signed;
    case Token::UNSIGNED: return Tag::_unsigned;
    case Token::BOOL: return Tag::_bool;
    case Token::COMPLEX: return Tag::_complex;
    case Token::IMAGINARY: return Tag::_imaginary;
    case Token::STRUCT: return Tag::_struct;
    case Token::UNION: return Tag::_union;
    case Token::ENUM: return Tag::_enum;
    case Token::TYPEDEF: return Tag::_typedef;
    case Token::EXTERN: return Tag::_extern;
    case Token::STATIC: return Tag::_static;
    case Token::THREAD: return Tag::_thread_local;
    case Token::AUTO: return Tag::_auto;
    case Token::REGISTER: return Tag::_register;
    case Token::CONSTEXPR: return Tag::_constexpr;
    case Token::INLINE: return Tag::_inline;
    case Token::NORETURN: return Tag::_noreturn;
    case Token::TYPEOF: return Tag::_typeof;
    case Token::TYPEOF_UNQUAL: return Tag::_typeof_unqual;
    default: return Tag{};
    }
}


TransUnitPtr Parser::Parse()
{
    return ParseTransUnit();
}


StmtPtr Parser::ParsePreprocessInstruction()
{
    auto hash = ts_.Expect('#');
    while (!ts_.Empty() && !ts_.Test('\n'))
        ts_.Next();
    ts_.Try('\n');
    return std::make_unique<PreprocessStmt>(hash->loc_);
}

TransUnitPtr Parser::ParseTransUnit()
{
    std::unique_ptr<TransUnit> transunit = std::make_unique<TransUnit>();

    while (!ts_.Peek()->IsEOF())
    {
        if (ts_.Test('#'))
            transunit->AddStmt(ParsePreprocessInstruction());
        else if (ts_.Try(';'))
            ;
        else if (ts_.Test(Token::ATTRIBUTE))
        {
            // GNU extension: function/type/variable attributes
            TryGNUAttrSpecList();
            ts_.Expect(';');
        }
        else
        {
            auto start = ts_.Mark();
            auto decl = ParseDecl();
            transunit->AddDecl(std::move(decl));
            if (ts_.Mark() == start)
                ts_.Next();
        }
    }

    return transunit;
}

ExprPtr Parser::ParseExpr()
{
    return ParseCommaExpr();
}

ExprPtr Parser::ParseCommaExpr()
{
    auto lhs = ParseAssignExpr();
    while (ts_.Try(','))
    {
        auto rhs = ParseAssignExpr();
        auto list = dynamic_cast<ExprList*>(lhs.get());
        if (!list)
        {
            auto newlist = std::make_unique<ExprList>();
            newlist->Append(std::move(lhs));
            newlist->Append(std::move(rhs));
            lhs = std::move(newlist);
        }
        else
            list->Append(std::move(rhs));
    }
    return lhs;
}

ExprPtr Parser::ParsePrimaryExpr()
{
    auto tok = ts_.Next();

    switch (tok->tag_)
    {
    case Token::IDENTIFIER:
        if (IsEnumConstant(tok))
            return std::make_unique<EnumConst>(tok->str_);
        return std::make_unique<IdentExpr>(tok->str_);

    case Token::I_CONSTANT:
    case Token::F_CONSTANT:
    case Token::TRUE:
    case Token::FALSE:
    case Token::NULLPTR:
        return ParseConstant(tok);

    case Token::LITERAL:
    case Token::FUNC_NAME:
        return ConcatLiterals(tok);

    case '(':
    {
        auto expr = ParseExpr();
        ts_.Expect(')');
        return expr;
    }

    case Token::GENERIC:
        return ParseGeneric();

    default:
        Message(*tok, MsgType::error, MsgId::unexptok, tok->str_.c_str());
        return nullptr;
    }
}

ExprPtr Parser::ConcatLiterals(const Token* tok)
{
    if (tok->tag_ == Token::FUNC_NAME)
        return std::make_unique<StrExpr>("__func__");

    std::string str = tok->str_;
    while (ts_.Test(Token::LITERAL))
        str += ts_.Next()->str_;
    return std::make_unique<StrExpr>(str);
}

ExprPtr Parser::ParseConstant(const Token* tok)
{
    const auto& str = tok->str_;
    if (tok->tag_ == Token::I_CONSTANT)
    {
        if (str[0] == '\'' || str[0] == 'U' || str[0] == 'L' ||
            str.substr(0, 1) == "u" || str.substr(0, 2) == "u8")
            return ParseCharacter(tok);
        return ParseInteger(tok);
    }

    else if (tok->tag_ == Token::F_CONSTANT)
        return ParseFloat(tok);
    else if (tok->tag_ == Token::TRUE)
        return std::make_unique<ConstExpr>(true);
    else if (tok->tag_ == Token::FALSE)
        return std::make_unique<ConstExpr>(false);
    else if (tok->tag_ == Token::NULLPTR)
        return std::make_unique<ConstExpr>(static_cast<uint64_t>(0));

    return nullptr;
}

ExprPtr Parser::ParseFloat(const Token* tok)
{
    const auto& str = tok->str_;
    if (std::isalpha(static_cast<unsigned char>(str.back())))
        return std::make_unique<ConstExpr>(std::stod(str), str.back());
    return std::make_unique<ConstExpr>(std::stod(str));
}

ExprPtr Parser::ParseCharacter(const Token* tok)
{
    return std::make_unique<ConstExpr>(tok->str_);
}

ExprPtr Parser::ParseInteger(const Token* tok)
{
    std::string str = tok->str_;
    str.erase(std::remove(str.begin(), str.end(), '\''), str.end());

    auto index = str.find_first_of("ulUL");
    std::string suffix = "";
    if (index != std::string::npos)
        suffix = str.substr(index, str.length() - index);

    int base = 10;
    if (str.length() > 1 && str[0] == '0' && (str[1] == 'x' || str[1] == 'X'))
        base = 16;
    else if (str.length() > 1 && str[0] == '0' &&
        (str[1] == 'b' || str[1] == 'B'))
        base = 2;
    else if (str.length() > 1 && str[0] == '0')
        base = 8;

    unsigned long num = 0;
    auto end = str.length() - suffix.length();
    if (base == 2)
    {
        for (std::size_t i = 2; i < end; ++i)
        {
            num <<= 1;
            if (str[i] == '1')
                num |= 1;
        }
    }
    else
        num = std::stoull(str.substr(0, end), nullptr, base);

    return std::make_unique<ConstExpr>(num, base, suffix);
}

ExprPtr Parser::ParseGeneric()
{
    ts_.Expect('(');
    ParseAssignExpr();
    ts_.Expect(',');

    for (;;)
    {
        if (ts_.Try(Token::DEFAULT))
            ts_.Expect(':');

        else
        {
            ParseTypeName();
            ts_.Expect(':');
        }

        ParseAssignExpr();
        if (!ts_.Try(','))
            break;
    }

    ts_.Expect(')');
    // TODO: no GenericExpr node; yacc leaves the result null.
    return nullptr;
}

ExprPtr Parser::ParseGKVaArgExpr()
{
    ts_.Expect(Token::GKVAARG);
    ts_.Expect('(');
    auto expr = ParseAssignExpr();
    ts_.Expect(',');
    auto type = ParseTypeName();
    ts_.Expect(')');

    auto list = std::make_unique<ExprList>();
    list->Append(std::move(expr));

    return std::make_unique<CallExpr>(
        std::make_unique<IdentExpr>("__Ginkgo_va_arg"),
        std::move(list), std::move(type));
}

int Parser::ParseStorageClassSpecifiers()
{
    return 0;
}

DeclPtr Parser::TryCompoundLiteral()
{
    auto mark = ts_.Mark();
    if (ts_.Try('(') && (IsTypeName(ts_.Peek()) ||
        ts_.Peek()->IsStorageClassSpecifier()))
    {
        if (ts_.Peek()->IsStorageClassSpecifier())
            ParseStorageClassSpecifiers();

        auto type = ParseTypeName();
        if (ts_.Try(')') && ts_.Test('{'))
            return type;
    }
    ts_.ResetTo(mark);
    return nullptr;
}

ExprPtr Parser::ParsePostfixExpr()
{
    if (ts_.Test(Token::GKVAARG))
        return ParsePostfixExprTail(ParseGKVaArgExpr());

    // TODO: compound literal (no Expr node yet).
    auto primexpr = ParsePrimaryExpr();
    return ParsePostfixExprTail(std::move(primexpr));
}

// Return the constructed postfix expression
ExprPtr Parser::ParsePostfixExprTail(ExprPtr lhs)
{
    while (true)
    {
        auto tok = ts_.Next();

        switch (tok->tag_)
        {
        case '[':
            lhs = ParseSubScripting(std::move(lhs));
            break;
        case '(':
            lhs = ParseFuncCall(std::move(lhs));
            break;
        case '.':
            lhs = ParseMemberRef(tok, Tag::dot, std::move(lhs));
            break;
        case Token::PTR:
            lhs = ParseMemberRef(tok, Tag::arrow, std::move(lhs));
            break;
        case Token::INC:
        case Token::DEC:
            lhs = ParsePostfixIncDec(tok, std::move(lhs));
            break;
        default:
            ts_.PutBack();
            return lhs;
        }
    }
}

ExprPtr Parser::ParseSubScripting(ExprPtr pointer)
{
    auto index = ParseExpr();
    ts_.Expect(']');

    return std::make_unique<ArrayExpr>(
        std::move(pointer), std::move(index));
}

ExprPtr Parser::ParseMemberRef(const Token* tok, Tag op, ExprPtr lhs)
{
    auto field = ts_.Next();
    if (!field->IsIdentifier())
    {
        Message(*field, MsgType::error, MsgId::exptoken,
            "(identifier)", field->str_.c_str());
    }

    return std::make_unique<AccessExpr>(
        std::move(lhs), op, field->str_);
}

ExprPtr Parser::ParsePostfixIncDec(const Token* tok, ExprPtr operand)
{
    auto op = tok->tag_ == Token::INC ? Tag::postfix_inc : Tag::postfix_dec;
    return std::make_unique<UnaryExpr>(op, std::move(operand));
}

ExprPtr Parser::ParseFuncCall(ExprPtr designator)
{
    if (ts_.Try(')'))
        return std::make_unique<CallExpr>(std::move(designator));

    auto args = std::make_unique<ExprList>();
    for (;;)
    {
        args->Append(ParseAssignExpr());
        if (!ts_.Try(','))
            break;
    }
    ts_.Expect(')');

    return std::make_unique<CallExpr>(
        std::move(designator), std::move(args));
}

ExprPtr Parser::ParseUnaryExpr()
{
    auto tok = ts_.Next();
    switch (tok->tag_)
    {
    case Token::ALIGNOF:
        return ParseAlignof();
    case Token::SIZEOF:
        return ParseSizeof();
    case Token::INC:
    case Token::DEC:
        return ParsePrefixIncDec(tok);
    case '&':
        return ParseUnaryOp(Tag::_and);
    case '*':
        return ParseUnaryOp(Tag::asterisk);
    case '+':
        return ParseUnaryOp(Tag::plus);
    case '-':
        return ParseUnaryOp(Tag::minus);
    case '~':
        return ParseUnaryOp(Tag::tilde);
    case '!':
        return ParseUnaryOp(Tag::exclamation);
    default:
        ts_.PutBack();
        return ParsePostfixExpr();
    }
}

ExprPtr Parser::ParseSizeof()
{
    auto mark = ts_.Mark();
    if (ts_.Try('(') && IsTypeName(ts_.Peek()))
    {
        auto type = ParseTypeName();
        ts_.Expect(')');
        return std::make_unique<SzAlgnExpr>(
            Tag::_sizeof, std::move(type));
    }
    ts_.ResetTo(mark);

    auto expr = ParseUnaryExpr();
    return std::make_unique<SzAlgnExpr>(
        Tag::_sizeof, std::move(expr));
}

ExprPtr Parser::ParseAlignof()
{
    auto mark = ts_.Mark();
    if (ts_.Try('(') && IsTypeName(ts_.Peek()))
    {
        auto type = ParseTypeName();
        ts_.Expect(')');
        return std::make_unique<SzAlgnExpr>(
            Tag::_alignof, std::move(type));
    }
    ts_.ResetTo(mark);

    auto expr = ParseUnaryExpr();
    return std::make_unique<SzAlgnExpr>(
        Tag::_alignof, std::move(expr));
}

ExprPtr Parser::ParsePrefixIncDec(const Token* tok)
{
    assert(tok->tag_ == Token::INC || tok->tag_ == Token::DEC);

    auto operand = ParseUnaryExpr();
    if (!operand->IsLVal())
        Message(*tok, MsgType::error, MsgId::needlval);

    auto op = tok->tag_ == Token::INC ? Tag::inc : Tag::dec;
    return std::make_unique<UnaryExpr>(op, std::move(operand));
}

ExprPtr Parser::ParseUnaryOp(Tag op)
{
    auto operand = ParseCastExpr();
    return std::make_unique<UnaryExpr>(op, std::move(operand));
}

DeclPtr Parser::ParseTypeName()
{
    auto declspec = ParseSpecQual();
    auto decl = ParseDeclarator(DeclContext::abstract);
    if (!decl)
        return declspec;

    std::shared_ptr<DeclSpec> spec(std::move(declspec));
    decl->InnerMost()->SetChild(spec);
    return decl;
}

ExprPtr Parser::ParseCastExpr()
{
    auto tok = ts_.Next();
    if (tok->tag_ == '(' && IsTypeName(ts_.Peek()))
    {
        auto type = ParseTypeName();
        ts_.Expect(')');
        auto operand = ParseCastExpr();
        return std::make_unique<CastExpr>(
            std::move(type), std::move(operand));
    }

    ts_.PutBack();
    return ParseUnaryExpr();
}

ExprPtr Parser::ParseMultiplicativeExpr()
{
    auto lhs = ParseCastExpr();
    for (;;)
    {
        auto tok = ts_.Next();
        Tag op;
        switch (tok->tag_)
        {
        case '*':
            op = Tag::asterisk;
            break;
        case '/':
            op = Tag::slash;
            break;
        case '%':
            op = Tag::percent;
            break;
        default:
            ts_.PutBack();
            return lhs;
        }

        auto rhs = ParseCastExpr();
        lhs = std::make_unique<BinaryExpr>(
            std::move(lhs), op, std::move(rhs));
    }
}

ExprPtr Parser::ParseAdditiveExpr()
{
    auto lhs = ParseMultiplicativeExpr();
    for (;;)
    {
        auto tok = ts_.Next();
        Tag op;
        switch (tok->tag_)
        {
        case '+':
            op = Tag::plus;
            break;
        case '-':
            op = Tag::minus;
            break;
        default:
            ts_.PutBack();
            return lhs;
        }

        auto rhs = ParseMultiplicativeExpr();
        lhs = std::make_unique<BinaryExpr>(
            std::move(lhs), op, std::move(rhs));
    }
}

ExprPtr Parser::ParseShiftExpr()
{
    auto lhs = ParseAdditiveExpr();
    for (;;)
    {
        auto tok = ts_.Next();
        Tag op;
        switch (tok->tag_)
        {
        case Token::LEFT:
            op = Tag::lshift;
            break;
        case Token::RIGHT:
            op = Tag::rshift;
            break;
        default:
            ts_.PutBack();
            return lhs;
        }

        auto rhs = ParseAdditiveExpr();
        lhs = std::make_unique<BinaryExpr>(
            std::move(lhs), op, std::move(rhs));
    }
}

ExprPtr Parser::ParseRelationalExpr()
{
    auto lhs = ParseShiftExpr();
    for (;;)
    {
        auto tok = ts_.Next();
        Tag op;
        switch (tok->tag_)
        {
        case '<':
            op = Tag::lessthan;
            break;
        case '>':
            op = Tag::greathan;
            break;
        case Token::LE:
            op = Tag::lessequal;
            break;
        case Token::GE:
            op = Tag::greatequal;
            break;
        default:
            ts_.PutBack();
            return lhs;
        }

        auto rhs = ParseShiftExpr();
        lhs = std::make_unique<BinaryExpr>(
            std::move(lhs), op, std::move(rhs));
    }
}

ExprPtr Parser::ParseEqualityExpr()
{
    auto lhs = ParseRelationalExpr();
    for (;;)
    {
        auto tok = ts_.Next();
        Tag op;
        switch (tok->tag_)
        {
        case Token::EQ:
            op = Tag::equal;
            break;
        case Token::NE:
            op = Tag::notequal;
            break;
        default:
            ts_.PutBack();
            return lhs;
        }

        auto rhs = ParseRelationalExpr();
        lhs = std::make_unique<BinaryExpr>(
            std::move(lhs), op, std::move(rhs));
    }
}

ExprPtr Parser::ParseBitiwiseAndExpr()
{
    auto lhs = ParseEqualityExpr();
    while (ts_.Try('&'))
    {
        auto rhs = ParseEqualityExpr();
        lhs = std::make_unique<BinaryExpr>(
            std::move(lhs), Tag::_and, std::move(rhs));
    }
    return lhs;
}

ExprPtr Parser::ParseBitwiseXorExpr()
{
    auto lhs = ParseBitiwiseAndExpr();
    while (ts_.Try('^'))
    {
        auto rhs = ParseBitiwiseAndExpr();
        lhs = std::make_unique<BinaryExpr>(
            std::move(lhs), Tag::_xor, std::move(rhs));
    }
    return lhs;
}

ExprPtr Parser::ParseBitwiseOrExpr()
{
    auto lhs = ParseBitwiseXorExpr();
    while (ts_.Try('|'))
    {
        auto rhs = ParseBitwiseXorExpr();
        lhs = std::make_unique<BinaryExpr>(
            std::move(lhs), Tag::_or, std::move(rhs));
    }
    return lhs;
}

ExprPtr Parser::ParseLogicalAndExpr()
{
    auto lhs = ParseBitwiseOrExpr();
    while (ts_.Try(Token::LOGICAL_AND))
    {
        auto rhs = ParseBitwiseOrExpr();
        lhs = std::make_unique<LogicalExpr>(
            std::move(lhs), Tag::logical_and, std::move(rhs));
    }
    return lhs;
}

ExprPtr Parser::ParseLogicalOrExpr()
{
    auto lhs = ParseLogicalAndExpr();
    while (ts_.Try(Token::LOGICAL_OR))
    {
        auto rhs = ParseLogicalAndExpr();
        lhs = std::make_unique<LogicalExpr>(
            std::move(lhs), Tag::logical_or, std::move(rhs));
    }
    return lhs;
}

ExprPtr Parser::ParseConditionalExpr()
{
    auto cond = ParseLogicalOrExpr();
    if (!ts_.Try('?'))
        return cond;

    auto exprtrue = ParseExpr();
    ts_.Expect(':');
    auto exprfalse = ParseConditionalExpr();
    return std::make_unique<CondExpr>(
        std::move(cond), std::move(exprtrue), std::move(exprfalse));
}

ExprPtr Parser::ParseAssignExpr()
{
    auto lhs = ParseConditionalExpr();
    auto tok = ts_.Next();
    Tag op;
    switch (tok->tag_)
    {
    case '=':
        op = Tag::assign;
        break;

    case Token::MUL_ASSIGN:
        op = Tag::mul_assign;
        break;

    case Token::DIV_ASSIGN:
        op = Tag::div_assign;
        break;

    case Token::MOD_ASSIGN:
        op = Tag::mod_assign;
        break;

    case Token::ADD_ASSIGN:
        op = Tag::add_assign;
        break;

    case Token::SUB_ASSIGN:
        op = Tag::sub_assign;
        break;

    case Token::LEFT_ASSIGN:
        op = Tag::left_assign;
        break;

    case Token::RIGHT_ASSIGN:
        op = Tag::right_assign;
        break;

    case Token::AND_ASSIGN:
        op = Tag::and_assign;
        break;

    case Token::XOR_ASSIGN:
        op = Tag::xor_assign;
        break;

    case Token::OR_ASSIGN:
        op = Tag::or_assign;
        break;

    default:
        ts_.PutBack();
        return lhs;
    }

    auto rhs = ParseAssignExpr();
    return std::make_unique<AssignExpr>(
        std::move(lhs), op, std::move(rhs));
}

void Parser::ParseStaticAssert()
{
    ts_.Expect('(');
    ParseConditionalExpr();
    if (ts_.Try(','))
        ConcatLiterals(ts_.Expect(Token::LITERAL));
    ts_.Expect(')');
    ts_.Expect(';');
}

DeclStmtPtr Parser::ParseDecl()
{
    // Rule for function_definition and declaration are
    // merged here. ParseTransUnit call this function directly
    // instead of calling ParseExternalDecl.

    // declaration -> attribute_declaration
    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[' &&
        ParseAttrDecl())
        return nullptr;

    // declaration -> static_assert_declaration
    if (ts_.Try(Token::STATIC_ASSERT))
    {
        ParseStaticAssert();
        return nullptr;
    }

    auto declspec = ParseDeclSpec();
    const bool istypedef = declspec->Storage().IsTypedef();
    if (ts_.Try(';'))
        return std::make_unique<DeclStmt>(std::move(declspec));

    // function_definition and declaration share the
    // declaration_specifiers declarator prefix. Parse the first
    // declarator before an init-declarator list so that a following
    // compound statement can be recognized as the function body.
    auto initdecl = ParseInitDeclarator(istypedef);

    // function_definition
    if (initdecl && !initdecl->initalizer_ && ts_.Test('{') &&
        initdecl->declarator_->Child() &&
        initdecl->declarator_->Child()->IsFuncDef())
    {
        auto declarator = std::move(initdecl->declarator_);
        return ParseFuncDef(std::move(declspec), std::move(declarator));
    }

    // declaration
    auto decllist = std::make_unique<DeclList>();
    if (initdecl)
        decllist->Append(std::move(initdecl));
    while (ts_.Try(','))
    {
        auto more = ParseInitDeclarator(istypedef);
        if (more)
            decllist->Append(std::move(more));
    }

    std::shared_ptr<DeclSpec> spec(std::move(declspec));
    for (auto& initdecl : *decllist)
        initdecl->declarator_->InnerMost()->SetChild(spec);
    ts_.Expect(';');

    return std::make_unique<DeclStmt>(std::move(decllist));
}

DeclStmtPtr Parser::ParseFuncDef(DeclSpecPtr declspec, DeclPtr declarator)
{
    auto objdef = declarator->ToObjDef();
    auto funcdef = objdef->Child()->ToFuncDef();
    ts_.Expect('{');
    auto compound = ParseCompoundStmt(
        funcdef ? funcdef->RawParamList() : nullptr);

    std::shared_ptr<DeclSpec> spec(std::move(declspec));
    declarator->InnerMost()->SetChild(spec);
    objdef->SetCompound(std::move(compound));

    return std::make_unique<DeclStmt>(std::move(declarator));
}

DeclSpecPtr Parser::ParseDeclSpec()
{
    return ParseDeclSpecifiers(false);
}

DeclSpecPtr Parser::ParseSpecQual()
{
    return ParseDeclSpecifiers(true);
}

/*
 * param: specQual: only type specifiers, qualifiers and alignment
 * specifiers are accepted.
 */
DeclSpecPtr Parser::ParseDeclSpecifiers(bool specqual)
{
    auto declspec = std::make_unique<DeclSpec>();
    bool hastyspec = false;

    for (;;)
    {
        auto tok = ts_.Peek();
        if (tok->IsIdentifier() && !hastyspec && IsTypedefName(tok))
        {
            ts_.Next();
            declspec->AddTypeSpec(
                std::make_unique<TypedefSpec>(std::string(tok->str_)));
            hastyspec = true;
        }
        else
        {
            switch (tok->tag_)
            {
            case Token::INLINE:
            case Token::NORETURN:
                ts_.Next();
                if (specqual)
                    Message(*tok, MsgType::error, MsgId::unexpfuncspec);
                else
                    declspec->SetFuncSpec(TagOf(tok->tag_));
                break;

            case Token::ALIGNAS:
                ts_.Next();
                declspec->AddAlignSpec(ParseAlignas());
                break;

            case Token::TYPEDEF:
            case Token::EXTERN:
            case Token::STATIC:
            case Token::THREAD:
            case Token::AUTO:
            case Token::REGISTER:
            case Token::CONSTEXPR:
                ts_.Next();
                if (specqual)
                    Message(*tok, MsgType::error, MsgId::unexpstoragespec);
                else
                    declspec->SetStorage(TagOf(tok->tag_));
                break;

            case Token::CONST:
            case Token::RESTRICT:
            case Token::VOLATILE:
                ts_.Next();
                declspec->SetQual(TagOf(tok->tag_));
                break;

            case Token::VOID:
            case Token::CHAR:
            case Token::SHORT:
            case Token::INT:
            case Token::LONG:
            case Token::FLOAT:
            case Token::DOUBLE:
            case Token::SIGNED:
            case Token::UNSIGNED:
            case Token::BOOL:
            case Token::COMPLEX:
            case Token::IMAGINARY:
                ts_.Next();
                declspec->AddTypeSpec(
                    std::make_unique<TypeSpec>(TagOf(tok->tag_)));
                hastyspec = true;
                break;

            case Token::DEC32:
            case Token::DEC64:
            case Token::DEC128:
                // TODO: decimal types are not supported.
                ts_.Next();
                hastyspec = true;
                break;

            case Token::BITINT:
                ts_.Next();
                ParseBitIntSpecifier();
                hastyspec = true;
                break;

            case Token::ATOMIC:
                ts_.Next();
                if (ts_.Test('('))
                {
                    declspec->AddTypeSpec(ParseAtomicTypeSpecifier());
                    hastyspec = true;
                }
                else
                    declspec->SetQual(Tag::_atomic);
                break;

            case Token::STRUCT:
            case Token::UNION:
                ts_.Next();
                declspec->AddTypeSpec(ParseStructUnionSpec(TagOf(tok->tag_)));
                hastyspec = true;
                break;

            case Token::ENUM:
                ts_.Next();
                declspec->AddTypeSpec(ParseEnumSpec());
                hastyspec = true;
                break;

            case Token::TYPEOF:
            case Token::TYPEOF_UNQUAL:
                ts_.Next();
                declspec->AddTypeSpec(
                    ParseTypeofSpecifier(TagOf(tok->tag_)));
                hastyspec = true;
                break;

            default:
                if (!hastyspec && !declspec->Storage().IsAuto())
                    Message(*tok, MsgType::error, MsgId::exptyspec);
                return declspec;
            }
        }

        if (!specqual && ts_.Test('[') && ts_.Peek2()->tag_ == '[')
            ParseAttrSpecSeq();
    }
}

AlignSpec Parser::ParseAlignas()
{
    ts_.Expect('(');
    if (IsTypeName(ts_.Peek()))
    {
        auto type = ParseTypeName();
        ts_.Expect(')');
        return AlignSpec(std::move(type));
    }

    auto expr = ParseConditionalExpr();
    ts_.Expect(')');
    return AlignSpec(std::move(expr));
}

std::unique_ptr<TypeofSpec> Parser::ParseTypeofSpecifier(Tag tag)
{
    ts_.Expect('(');
    if (IsTypeName(ts_.Peek()))
    {
        auto type = ParseTypeName();
        ts_.Expect(')');
        return std::make_unique<TypeofSpec>(tag, std::move(type));
    }

    auto expr = ParseExpr();
    ts_.Expect(')');
    return std::make_unique<TypeofSpec>(tag, std::move(expr));
}

std::unique_ptr<TypeSpec> Parser::ParseAtomicTypeSpecifier()
{
    ts_.Expect('(');
    ParseTypeName();
    ts_.Expect(')');
    return std::make_unique<TypeSpec>(Tag::_atomic);
}

void Parser::ParseBitIntSpecifier()
{
    ts_.Expect('(');
    ParseConditionalExpr();
    ts_.Expect(')');
}

std::unique_ptr<HeterSpec> Parser::ParseStructUnionSpec(Tag tag)
{
    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttrSpecSeq();

    std::string name;
    bool named = false;
    if (ts_.Peek()->IsIdentifier())
    {
        named = true;
        name = ts_.Next()->str_;
    }

    std::unique_ptr<HeterSpec> spec = named ?
        std::make_unique<HeterSpec>(tag, name) :
        std::make_unique<HeterSpec>(tag);

    if (ts_.Try('{'))
    {
        auto fields = ParseMemberDeclarationList();
        ts_.Expect('}');
        spec->LoadHeterFields(std::move(fields));
    }
    else if (!named)
        ts_.Expect('{');

    return spec;
}

HeterFields Parser::ParseMemberDeclarationList()
{
    HeterFields fields;
    while (!ts_.Test('}'))
    {
        if (ts_.Empty())
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::prematureendofinput);
            break;
        }

        auto decl = ParseMemberDeclaration();
        if (decl)
            fields.push_back(std::move(decl));
    }
    return fields;
}

DeclPtr Parser::ParseMemberDeclaration()
{
    if (ts_.Try(Token::STATIC_ASSERT))
    {
        ParseStaticAssert();
        return nullptr;
    }

    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttrSpecSeq();

    auto declspec = ParseSpecQual();
    if (ts_.Try(';'))
        return declspec;

    auto decllist = ParseMemberDeclaratorList();
    std::shared_ptr<DeclSpec> spec(std::move(declspec));
    for (auto& decl : *decllist)
        if (decl)
            decl->InnerMost()->SetChild(spec);

    ts_.Expect(';');

    return decllist;
}

std::unique_ptr<HeterList> Parser::ParseMemberDeclaratorList()
{
    auto decllist = std::make_unique<HeterList>();
    for (;;)
    {
        auto decl = ParseMemberDeclarator();
        if (decl)
            decllist->Append(std::move(decl));
        if (!ts_.Try(','))
            break;
    }
    return decllist;
}

DeclPtr Parser::ParseMemberDeclarator()
{
    if (ts_.Try(':'))
    {
        auto width = ParseConditionalExpr();
        return std::make_unique<BitFieldDef>(std::move(width));
    }

    auto decl = ParseDeclarator(DeclContext::named);
    if (!decl || !decl->ToObjDef())
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::expident);
        return nullptr;
    }

    if (ts_.Try(':'))
    {
        auto width = ParseConditionalExpr();
        return std::make_unique<BitFieldDef>(
            std::move(decl), std::move(width));
    }

    return decl;
}

std::unique_ptr<EnumSpec> Parser::ParseEnumSpec()
{
    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttrSpecSeq();

    std::string name;
    bool named = false;
    if (ts_.Peek()->IsIdentifier())
    {
        named = true;
        name = ts_.Next()->str_;
    }

    // In a member declaration, 'enum E : 3;' is a bit-field rather
    // than an enum with an underlying type.  Only consume the colon
    // as an enum type specifier when a type name follows it.
    std::unique_ptr<Declaration> underlying;
    if (ts_.Test(':') && IsTypeName(ts_.Peek2()))
        underlying = ParseEnumTypeSpecifier();

    if (ts_.Try('{'))
    {
        auto list = ParseEnumeratorList();
        ts_.Expect('}');
        if (named)
        {
            if (underlying)
                return std::make_unique<EnumSpec>(
                    name, std::move(list), std::move(underlying));
            return std::make_unique<EnumSpec>(name, std::move(list));
        }

        if (underlying)
            return std::make_unique<EnumSpec>(
                std::move(list), std::move(underlying));
        return std::make_unique<EnumSpec>(std::move(list));
    }

    if (!named)
    {
        ts_.Expect('{');
        return std::make_unique<EnumSpec>(
            std::make_unique<EnumList>(), std::move(underlying));
    }

    if (underlying)
        return std::make_unique<EnumSpec>(name, std::move(underlying));
    return std::make_unique<EnumSpec>(name);
}

DeclSpecPtr Parser::ParseEnumTypeSpecifier()
{
    ts_.Expect(':');
    return ParseSpecQual();
}

std::unique_ptr<EnumList> Parser::ParseEnumeratorList()
{
    auto list = std::make_unique<EnumList>();
    list->Append(ParseEnumerator());
    while (ts_.Try(','))
    {
        if (ts_.Test('}'))
            break;
        list->Append(ParseEnumerator());
    }
    return list;
}

std::unique_ptr<EnumConst> Parser::ParseEnumerator()
{
    const Token* tok = ts_.Peek();
    if (!tok->IsIdentifier())
    {
        Message(*tok, MsgType::error, MsgId::expident);
        return std::make_unique<EnumConst>(std::string{});
    }
    ts_.Next();
    checktype_.AddIdentifier(
        tok->str_, CheckType::Type::enumconst);

    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttrSpecSeq();

    std::unique_ptr<Expr> value;
    if (ts_.Try('='))
        value = ParseConditionalExpr();
    return std::make_unique<EnumConst>(tok->str_, std::move(value));
}

QualType Parser::ParseTypeQualifierList()
{
    QualType qual;
    for (;;)
    {
        auto tok = ts_.Peek();
        switch (tok->tag_)
        {
        case Token::CONST:
        case Token::RESTRICT:
        case Token::VOLATILE:
        case Token::ATOMIC:
            ts_.Next();
            qual.SetToken(TagOf(tok->tag_));
            break;
        default:
            return qual;
        }
    }
}

DeclPtr Parser::ParsePointer()
{
    if (!ts_.Try('*'))
        return nullptr;

    auto qual = ParseTypeQualifierList();
    auto child = ParsePointer();
    if (child)
    {
        return std::make_unique<PtrDef>(
            qual, std::shared_ptr<Declaration>(std::move(child)));
    }
    return std::make_unique<PtrDef>(qual);
}

DeclPtr Parser::ParseDeclarator(DeclContext context)
{
    auto pointer = ParsePointer();
    auto direct = ParseDirectDeclarator(context);
    if (direct)
    {
        if (pointer)
            direct->InnerMost()->SetChild(std::move(pointer));
        return direct;
    }
    return pointer;
}

DeclPtr Parser::ParseDirectDeclarator(DeclContext context)
{
    DeclPtr direct;
    auto tok = ts_.Peek();
    const bool allowname = context != DeclContext::abstract;

    // direct_declarator -> IDENTIFIER
    if (allowname && tok->IsIdentifier())
    {
        ts_.Next();
        direct = std::make_unique<ObjDef>(tok->str_);
    }
    else if (tok->tag_ == '(')
    {
        ts_.Next();
        bool funcsuffix = false;

        if (context != DeclContext::named)
        {
            auto next = ts_.Peek();
            // '(' ')' or '(' '...'
            if (next->tag_ == ')' || next->tag_ == Token::ELLIPSIS)
                funcsuffix = true;
            else if (next->IsIdentifier())
            {
                funcsuffix = context == DeclContext::abstract ||
                    IsTypedefName(next);
            }
            // attribute for function parameters
            else if (next->tag_ == '[')
                funcsuffix = ts_.Peek2()->tag_ == '[';
            else if (next->IsDecl())
                funcsuffix = true;
        }

        if (funcsuffix)
            direct = ParseFuncSuffixTail();
        else // direct_declarator -> '(' declarator ')'
        {
            direct = ParseDeclarator(context);
            ts_.Expect(')');
        }
    }
    else if (tok->tag_ == '[' && context != DeclContext::named)
        direct = ParseArraySuffix();
    else
        return nullptr;

    if (!direct)
        return nullptr;

    for (;;)
    {
        if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
            ParseAttrSpecSeq();
        else if (ts_.Test('['))
            direct->InnerMost()->SetChild(ParseArraySuffix());
        else if (ts_.Test('('))
            direct->InnerMost()->SetChild(ParseFunctionSuffix());
        else
            break;
    }

    return direct;
}

std::unique_ptr<ArrayDef> Parser::ParseArraySuffix()
{
    ts_.Expect('[');
    bool isstatic = ts_.Try(Token::STATIC);
    auto qual = ParseTypeQualifierList();
    if (!isstatic)
        isstatic = ts_.Try(Token::STATIC);

    auto array = std::make_unique<ArrayDef>();

    if (ts_.Try('*'))
        array->Variable() = true;
    else if (!ts_.Test(']'))
        array->Size() = ParseAssignExpr();

    array->Static() = isstatic;
    array->Qual() = qual;
    ts_.Expect(']');

    return array;
}

std::unique_ptr<FuncDef> Parser::ParseFunctionSuffix()
{
    ts_.Expect('(');
    return ParseFuncSuffixTail();
}

std::unique_ptr<FuncDef> Parser::ParseFuncSuffixTail()
{
    checktype_.EnterScope();
    if (ts_.Try(')'))
    {
        checktype_.LeaveScope();
        return std::make_unique<FuncDef>();
    }

    auto params = ParseParamList();
    ts_.Expect(')');
    checktype_.LeaveScope();
    return std::make_unique<FuncDef>(std::move(params));
}

std::unique_ptr<ParamList> Parser::ParseParamList()
{
    auto params = std::make_unique<ParamList>();
    if (ts_.Try(Token::ELLIPSIS))
    {
        params->Variadic() = true;
        return params;
    }

    for (;;)
    {
        params->Append(ParseParamDecl());
        if (!ts_.Try(','))
            break;
        if (ts_.Try(Token::ELLIPSIS))
        {
            params->Variadic() = true;
            break;
        }
    }

    return params;
}

DeclPtr Parser::ParseParamDecl()
{
    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttrSpecSeq();

    auto declspec = ParseDeclSpec();
    auto decl = ParseDeclarator(DeclContext::optional);
    if (!decl)
        return declspec;

    if (auto obj = decl->ToObjDef())
        checktype_.AddIdentifier(
            obj->Name(), CheckType::Type::identifier);

    std::shared_ptr<DeclSpec> spec(std::move(declspec));
    decl->InnerMost()->SetChild(spec);
    return decl;
}

ExprPtr Parser::ParseInitializer()
{
    if (ts_.Test('{'))
    {
        ParseBracedInitializer();
        return nullptr;
    }
    return ParseAssignExpr();
}

void Parser::ParseBracedInitializer()
{
    ts_.Expect('{');
    if (ts_.Try('}'))
        return;

    for (;;)
    {
        if (ts_.Test('.') || ts_.Test('['))
        {
            for (;;)
            {
                if (ts_.Try('.'))
                    ts_.Expect(Token::IDENTIFIER);
                else if (ts_.Try('['))
                {
                    ParseConditionalExpr();
                    ts_.Expect(']');
                }
                else
                    break;
            }
            ts_.Expect('=');
        }

        ParseInitializer();
        if (!ts_.Try(','))
        {
            ts_.Expect('}');
            return;
        }
        if (ts_.Try('}'))
            return;
    }
}

std::unique_ptr<InitDecl> Parser::ParseInitDeclarator(bool isTypedef)
{
    auto decl = ParseDeclarator(DeclContext::named);
    if (!decl || !decl->ToObjDef())
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::expident);
        return nullptr;
    }

    auto initdecl = std::make_unique<InitDecl>();
    initdecl->declarator_ = std::move(decl);
    if (ts_.Try('='))
        initdecl->initalizer_ = ParseInitializer();

    checktype_.AddIdentifier(
        initdecl->declarator_->ToObjDef()->Name(),
        isTypedef ? CheckType::Type::typedefname :
            CheckType::Type::identifier);

    return initdecl;
}

/*
 * Statements
 */

StmtPtr Parser::ParseStmt()
{
    if (ts_.Empty())
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::prematureendofinput);
        return std::make_unique<ExprStmt>(nullptr);
    }

    auto tok = ts_.Next();

    if (tok->IsIdentifier() && ts_.Test(':'))
    {
        auto label = ParseLabelStmt(tok);
        auto stmt = ParseStmt();
        static_cast<LabelStmt*>(label.get())->AddStatement(std::move(stmt));
        return label;
    }

    switch (tok->tag_)
    {
    case ';':
        return std::make_unique<ExprStmt>(nullptr);
    case '{':
        return ParseCompoundStmt();
    case Token::IF:
        return ParseIfStmt();
    case Token::SWITCH:
        return ParseSwitchStmt();
    case Token::WHILE:
        return ParseWhileStmt();
    case Token::DO:
        return ParseDoStmt();
    case Token::FOR:
        return ParseForStmt();
    case Token::GOTO:
        return ParseGotoStmt();
    case Token::CONTINUE:
        return ParseContinueStmt();
    case Token::BREAK:
        return ParseBreakStmt();
    case Token::RETURN:
        return ParseReturnStmt();
    case Token::CASE:
    {
        auto label = ParseCaseStmt();
        auto stmt = ParseStmt();
        static_cast<CaseStmt*>(label.get())->AddStatement(std::move(stmt));
        return label;
    }
    case Token::DEFAULT:
    {
        auto label = ParseDefaultStmt();
        auto stmt = ParseStmt();
        static_cast<CaseStmt*>(label.get())->AddStatement(std::move(stmt));
        return label;
    }
    }

    ts_.PutBack();
    auto expr = ParseExpr();
    ts_.Expect(';');

    return std::make_unique<ExprStmt>(std::move(expr));
}

std::unique_ptr<CompoundStmt> Parser::ParseCompoundStmt(
    const ParamList* params)
{
    checktype_.EnterScope();
    if (params)
    {
        for (const auto& param : params->GetParamList())
            if (auto obj = param->ToObjDef())
                checktype_.AddIdentifier(
                    obj->Name(), CheckType::Type::identifier);
    }

    auto compound = std::make_unique<CompoundStmt>();

    while (!ts_.Try('}'))
    {
        if (ts_.Empty())
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::prematureendofinput);
            break;
        }

        auto tok = ts_.Peek();

        if (tok->tag_ == '#')
        {
            compound->Append(ParsePreprocessInstruction());
            continue;
        }

        if (tok->tag_ == Token::CASE)
        {
            ts_.Next();
            compound->Append(ParseCaseStmt());
            continue;
        }

        if (tok->tag_ == Token::DEFAULT)
        {
            ts_.Next();
            compound->Append(ParseDefaultStmt());
            continue;
        }

        if (tok->IsIdentifier() && ts_.Peek2()->tag_ == ':')
        {
            auto label = ts_.Next();
            compound->Append(ParseLabelStmt(label));
            continue;
        }

        if (IsDeclarationStart(tok))
        {
            if (auto decl = ParseDecl())
                compound->Append(std::move(decl));
            continue;
        }

        compound->Append(ParseStmt());
    }

    checktype_.LeaveScope();
    return compound;
}

StmtPtr Parser::ParseIfStmt()
{
    ts_.Expect('(');
    auto cond = ParseExpr();
    ts_.Expect(')');

    auto then = ParseStmt();
    if (ts_.Try(Token::ELSE))
    {
        auto els = ParseStmt();
        return std::make_unique<IfStmt>(
            std::move(cond), std::move(then), std::move(els));
    }

    return std::make_unique<IfStmt>(
        std::move(cond), std::move(then));
}

StmtPtr Parser::ParseForStmt()
{
    checktype_.EnterScope();
    ts_.Expect('(');

    StmtPtr decl;
    ExprPtr init;

    if (IsDeclarationStart(ts_.Peek()))
    {
        decl = ParseDecl();
    }
    else if (!ts_.Try(';'))
    {
        init = ParseExpr();
        ts_.Expect(';');
    }

    ExprPtr cond;
    if (!ts_.Try(';'))
    {
        cond = ParseExpr();
        ts_.Expect(';');
    }

    ExprPtr inc;
    if (!ts_.Try(')'))
    {
        inc = ParseExpr();
        ts_.Expect(')');
    }

    auto body = ParseStmt();
    checktype_.LeaveScope();

    if (decl)
    {
        return std::make_unique<ForStmt>(
            std::move(decl), std::move(cond), std::move(inc), std::move(body));
    }
    return std::make_unique<ForStmt>(
        std::move(init), std::move(cond), std::move(inc), std::move(body));
}

StmtPtr Parser::ParseWhileStmt()
{
    ts_.Expect('(');
    auto cond = ParseExpr();
    ts_.Expect(')');
    auto body = ParseStmt();
    return std::make_unique<WhileStmt>(
        std::move(cond), std::move(body));
}

StmtPtr Parser::ParseDoStmt()
{
    auto body = ParseStmt();
    ts_.Expect(Token::WHILE);
    ts_.Expect('(');
    auto cond = ParseExpr();
    ts_.Expect(')');
    ts_.Expect(';');
    return std::make_unique<DoWhileStmt>(
        std::move(cond), std::move(body));
}

StmtPtr Parser::ParseSwitchStmt()
{
    ts_.Expect('(');
    auto expr = ParseExpr();
    ts_.Expect(')');

    auto body = ParseStmt();
    return std::make_unique<SwitchStmt>(
        std::move(expr), std::move(body));
}

StmtPtr Parser::ParseCaseStmt()
{
    auto expr = ParseConditionalExpr();
    ts_.Expect(':');
    return std::make_unique<CaseStmt>(std::move(expr));
}

StmtPtr Parser::ParseDefaultStmt()
{
    ts_.Expect(':');
    return std::make_unique<CaseStmt>(nullptr);
}

StmtPtr Parser::ParseContinueStmt()
{
    ts_.Expect(';');
    return std::make_unique<ContinueStmt>();
}

StmtPtr Parser::ParseBreakStmt()
{
    ts_.Expect(';');
    return std::make_unique<BreakStmt>();
}

StmtPtr Parser::ParseReturnStmt()
{
    if (ts_.Try(';'))
        return std::make_unique<RetStmt>();

    auto expr = ParseExpr();
    ts_.Expect(';');
    return std::make_unique<RetStmt>(std::move(expr));
}

StmtPtr Parser::ParseGotoStmt()
{
    auto label = ts_.Next();
    ts_.Expect(';');
    return std::make_unique<GotoStmt>(label->str_);
}

StmtPtr Parser::ParseLabelStmt(const Token* label)
{
    ts_.Expect(':');
    return std::make_unique<LabelStmt>(label->str_);
}

void Parser::ParseAttrSpecSeq()
{
    while (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttrSpec();
}

void Parser::ParseAttrSpec()
{
    ts_.Expect('[');
    ts_.Expect('[');

    while (!ts_.Test(']'))
    {
        if (ts_.Empty())
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::prematureendofinput);
            return;
        }

        // attribute-token, optionally prefixed by an identifier
        // followed by '::'.
        ts_.Next();
        if (ts_.Try(':'))
        {
            ts_.Expect(':');
            ts_.Next();
        }

        if (ts_.Try('('))
        {
            int depth = 1;
            while (depth > 0 && !ts_.Empty())
            {
                if (ts_.Try('('))
                    ++depth;
                else if (ts_.Try(')'))
                    --depth;
                else
                    ts_.Next();
            }
        }

        if (!ts_.Try(','))
            break;
    }

    ts_.Expect(']');
    ts_.Expect(']');
}

bool Parser::ParseAttrDecl()
{
    ParseAttrSpecSeq();
    return ts_.Try(';');
}

/*
 * GNU extensions
 */

 // Attribute
void Parser::TryGNUAttrSpecList()
{
    while (ts_.Try(Token::ATTRIBUTE))
        ParseGNUAttrSpec();
}

void Parser::ParseGNUAttrSpec()
{
    ts_.Expect('(');
    ts_.Expect('(');

    while (!ts_.Try(')'))
    {
        ParseGNUAttr();
        if (!ts_.Try(','))
        {
            ts_.Expect(')');
            break;
        }
    }
    ts_.Expect(')');
}

void Parser::ParseGNUAttr()
{
    if (!ts_.Test(Token::IDENTIFIER))
        return;
    if (ts_.Try('('))
    {
        if (ts_.Try(')'))
            return;

        ts_.Expect(Token::IDENTIFIER);
        if (ts_.Test(','))
            while (ts_.Try(','));
        ts_.Try(')');
    }
}

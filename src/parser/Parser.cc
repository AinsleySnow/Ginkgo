#include "Parser.h"
#include "messages/Msg.h"
#include <cctype>

FuncType* Parser::vaStartType_{ nullptr };
FuncType* Parser::vaArgType_{ nullptr };

FuncDef* Parser::EnterFunc(Identifier* ident)
{
    curFunc_ = FuncDef::New(ident, LabelStmt::New());
    return curFunc_;
}

void Parser::ExitFunc()
{
    // Resolve 那些待定的jump；
    // 如果有jump无法resolve，也就是有未定义的label，报错；
    for (auto iter = unresolvedJumps_.begin();
        iter != unresolvedJumps_.end(); ++iter)
    {
        auto label = iter->first;
        auto labelStmt = FindLabel(label->str_);
        if (labelStmt == nullptr)
        {
            Message(*label, MsgType::error, MsgId::labelusednotdef,
                label->str_.c_str());
        }

        iter->second->SetLabel(labelStmt);
    }

    unresolvedJumps_.clear(); // 清空未定的 jump 动作
    curLabels_.clear();       // 清空 label map

    curFunc_ = nullptr;
}

void Parser::EnterBlock(FuncType* funcType)
{
    curScope_ = new Scope(curScope_, S_BLOCK);
    if (funcType)
    {
        // Merge elements in param scope into current block scope
        for (auto param : funcType->Params())
            curScope_->Insert(param);
    }
}

void Parser::Parse()
{
    DefineBuiltins();
    ParseTranslationUnit();
}

void Parser::ParseTranslationUnit()
{
    while (!ts_.Peek()->IsEOF())
    {
        if (ts_.Test('#'))
        {
            ParsePreprocessInstruction();
            continue;
        }

        if (ts_.Test('[') && ts_.Peek2()->tag_ == '[' &&
            ParseAttributeDeclaration())
        {
            continue;
        }
        else if (ts_.Try(Token::STATIC_ASSERT))
        {
            ParseStaticAssert();
            continue;
        }
        else if (ts_.Try(';'))
        {
            continue;
        }

        int storageSpec, funcSpec, align;
        auto declType = ParseDeclSpec(&storageSpec, &funcSpec, &align);
        auto tokTypePair = ParseDeclarator(declType);
        auto tok = tokTypePair.first;
        auto type = tokTypePair.second;

        if (tok == nullptr)
        {
            ts_.Expect(';');
            continue;
        }

        auto ident = ProcessDeclarator(tok, type, storageSpec, funcSpec, align);
        type = ident->Type();

        if (tok && type->ToFunc() && ts_.Try('{'))
        { // Function definition
            unit_->Add(ParseFuncDef(ident));
        }
        else
        { // Declaration
            auto decl = ParseInitDeclarator(ident);
            if (decl)
                unit_->Add(decl);

            while (ts_.Try(','))
            {
                auto ident = ParseDirectDeclarator(declType, storageSpec,
                    funcSpec, align);
                decl = ParseInitDeclarator(ident);
                if (decl)
                    unit_->Add(decl);
            }
            // GNU extension: function/type/variable attributes
            TryAttributeSpecList();
            ts_.Expect(';');
        }
    }
}

void Parser::ParsePreprocessInstruction()
{
}

FuncDef* Parser::ParseFuncDef(Identifier* ident)
{
    auto funcDef = EnterFunc(ident);

    if (funcDef->FuncType()->Complete())
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::redef, funcDef->Name().c_str());
    }

    // TODO(wgtdkp): param checking
    auto funcType = ident->Type()->ToFunc();
    funcType->SetComplete(true);
    for (auto param : funcType->Params())
    {
        if (param->Anonymous())
            Message(*ts_.Peek(), MsgType::error, MsgId::paramnameomitted);
    }
    funcDef->SetBody(ParseCompoundStmt(funcType));
    ExitFunc();

    return funcDef;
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
            auto newList = std::make_unique<ExprList>();
            newList->Append(std::move(lhs));
            newList->Append(std::move(rhs));
            lhs = std::move(newList);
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
        return std::make_unique<IdentExpr>(tok->str_);

    case Token::I_CONSTANT:
    case Token::F_CONSTANT:
    case Token::ENUMERATION_CONSTANT:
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
    else if (tok->tag_ == Token::ENUMERATION_CONSTANT)
        return std::make_unique<EnumConst>(str);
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

QualType Parser::TryCompoundLiteral()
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
    auto primExpr = ParsePrimaryExpr();
    return ParsePostfixExprTail(std::move(primExpr));
}

Object* Parser::ParseCompoundLiteral(QualType type)
{
    auto linkage = curScope_->Type() == S_FILE ? L_INTERNAL : L_NONE;
    auto anony = Object::NewAnony(ts_.Peek(), type, 0, linkage);
    auto decl = ParseInitDeclaratorSub(anony);

    // Just for generator to find the compound literal
    if (curScope_->Type() == S_FILE)
    {
        unit_->Add(decl);
    }
    else
    {
        curScope_->Insert(anony->Repr(), anony);
    }
    return anony;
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
    if (!field->IsIdentifierName())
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

QualType Parser::ParseTypeName()
{
    auto type = ParseSpecQual();
    if (ts_.Test('*') || ts_.Test('(') || ts_.Test('[')) // abstract-declarator FIRST set
        return ParseAbstractDeclarator(type);
    return type;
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

    auto exprTrue = ParseExpr();
    ts_.Expect(':');
    auto exprFalse = ParseConditionalExpr();
    return std::make_unique<CondExpr>(
        std::move(cond), std::move(exprTrue), std::move(exprFalse));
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
    auto condExpr = ParseAssignExpr();
    ts_.Expect(',');
    auto msg = ConcatLiterals(ts_.Expect(Token::LITERAL));
    ts_.Expect(')');
    ts_.Expect(';');
    if (!Evaluator<long>().Eval(condExpr))
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::staticassertfailed,
            msg->SVal()->c_str());
    }
}

// Return: list of declarations
CompoundStmt* Parser::ParseDecl()
{
    StmtList stmts;
    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[' &&
        ParseAttributeDeclaration())
    {
        return CompoundStmt::New(stmts);
    }
    else if (ts_.Try(Token::STATIC_ASSERT))
    {
        ParseStaticAssert();
    }
    else
    {
        int storageSpec, funcSpec, align;
        auto type = ParseDeclSpec(&storageSpec, &funcSpec, &align);
        if (!ts_.Test(';'))
        {
            do
            {
                auto ident = ParseDirectDeclarator(type, storageSpec, funcSpec, align);
                auto init = ParseInitDeclarator(ident);
                if (init)
                    stmts.push_back(init);
            } while (ts_.Try(','));
        }
        ts_.Expect(';');
    }

    return CompoundStmt::New(stmts);
}

// For state machine
enum
{
    // Compatibility for these key words
    COMP_SIGNED = T_SHORT | T_INT | T_LONG | T_LLONG,
    COMP_UNSIGNED = T_SHORT | T_INT | T_LONG | T_LLONG,
    COMP_CHAR = T_SIGNED | T_UNSIGNED,
    COMP_SHORT = T_SIGNED | T_UNSIGNED | T_INT,
    COMP_INT = T_SIGNED | T_UNSIGNED | T_LONG | T_SHORT | T_LLONG,
    COMP_LONG = T_SIGNED | T_UNSIGNED | T_LONG | T_INT,
    COMP_DOUBLE = T_LONG | T_COMPLEX,
    COMP_COMPLEX = T_FLOAT | T_DOUBLE | T_LONG,

    COMP_THREAD = S_EXTERN | S_STATIC,
};

static inline void TypeLL(int& typeSpec)
{
    if (typeSpec & T_LONG)
    {
        typeSpec &= ~T_LONG;
        typeSpec |= T_LLONG;
    }
    else
    {
        typeSpec |= T_LONG;
    }
}

QualType Parser::ParseSpecQual()
{
    return ParseDeclSpec(nullptr, nullptr, nullptr);
}

QualType Parser::ParseTypeofSpecifier()
{
    return {};
}

QualType Parser::ParseAtomicTypeSpecifier()
{
    return {};
}

QualType Parser::ParseBitIntSpecifier()
{
    return {};
}

static void EnsureAndSetStorageSpec(const Token* tok, int* storage, int spec)
{
    if (!storage)
        Message(*tok, MsgType::error, MsgId::unexpstoragespec);
    if (*storage != 0)
        Message(*tok, MsgType::error, MsgId::dupstoragespec);
    *storage |= spec;
}

/*
 * param: storage: null, only type specifier and qualifier accepted;
 */
QualType Parser::ParseDeclSpec(int* storageSpec, int* funcSpec, int* alignSpec)
{

    QualType type(nullptr);
    int qualSpec = 0;
    int typeSpec = 0;
    bool hasType = false;

    if (storageSpec)
        *storageSpec = 0;
    if (funcSpec)
        *funcSpec = 0;
    if (alignSpec)
        *alignSpec = 0;

    const Token* tok;
    for (;;)
    {
        tok = ts_.Next();
        switch (tok->tag_)
        {
            // Function specifier
        case Token::INLINE:
            if (!funcSpec)
                Message(*tok, MsgType::error, MsgId::unexpfunctionspec);
            *funcSpec |= F_INLINE;
            break;

        case Token::NORETURN:
            if (!funcSpec)
                Message(*tok, MsgType::error, MsgId::unexpfunctionspec);
            *funcSpec |= F_NORETURN;
            break;

            // Alignment specifier
        case Token::ALIGNAS:
        {
            if (!alignSpec)
                Message(*tok, MsgType::error, MsgId::unexpalignspec);
            auto align = ParseAlignas();
            if (align)
                *alignSpec = align;
            break;
        }
        // Storage specifier
        // TODO(wgtdkp): typedef needs more constraints
        case Token::TYPEDEF:
            EnsureAndSetStorageSpec(tok, storageSpec, S_TYPEDEF);
            break;

        case Token::EXTERN:
            EnsureAndSetStorageSpec(tok, storageSpec, S_EXTERN);
            break;

        case Token::STATIC:
            if (!storageSpec)
                Message(*tok, MsgType::error, MsgId::unexpfunctionspec);
            if (*storageSpec & ~S_THREAD)
                Message(*tok, MsgType::error, MsgId::dupstoragespec);
            *storageSpec |= S_STATIC;
            break;

        case Token::THREAD:
            if (!storageSpec)
                Message(*tok, MsgType::error, MsgId::unexpfunctionspec);
            if (*storageSpec & ~COMP_THREAD)
                Message(*tok, MsgType::error, MsgId::dupstoragespec);
            *storageSpec |= S_THREAD;
            break;

        case Token::AUTO:
            EnsureAndSetStorageSpec(tok, storageSpec, S_AUTO);
            break;

        case Token::REGISTER:
            EnsureAndSetStorageSpec(tok, storageSpec, S_REGISTER);
            break;

            // Type qualifier
        case Token::CONST:
            qualSpec |= Qualifier::CONST;
            break;
        case Token::RESTRICT:
            qualSpec |= Qualifier::RESTRICT;
            break;
        case Token::VOLATILE:
            qualSpec |= Qualifier::VOLATILE;
            break;

            // Type specifier
        case Token::SIGNED:
            if (typeSpec & ~COMP_SIGNED)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_SIGNED;
            break;

        case Token::UNSIGNED:
            if (typeSpec & ~COMP_UNSIGNED)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_UNSIGNED;
            break;

        case Token::VOID:
            if (typeSpec & ~0)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_VOID;
            break;

        case Token::CHAR:
            if (typeSpec & ~COMP_CHAR)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_CHAR;
            break;

        case Token::SHORT:
            if (typeSpec & ~COMP_SHORT)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_SHORT;
            break;

        case Token::INT:
            if (typeSpec & ~COMP_INT)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_INT;
            break;

        case Token::LONG:
            if (typeSpec & ~COMP_LONG)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            TypeLL(typeSpec);
            break;

        case Token::FLOAT:
            if (typeSpec & ~T_COMPLEX)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_FLOAT;
            break;

        case Token::DOUBLE:
            if (typeSpec & ~COMP_DOUBLE)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_DOUBLE;
            break;

        case Token::BOOL:
            if (typeSpec != 0)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_BOOL;
            break;

        case Token::COMPLEX:
            if (typeSpec & ~COMP_COMPLEX)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            typeSpec |= T_COMPLEX;
            break;

        case Token::TYPEOF:
        case Token::TYPEOF_UNQUAL:
            type = ParseTypeofSpecifier();
            hasType = true;
            break;

        case Token::BITINT:
            type = ParseBitIntSpecifier();
            hasType = true;
            break;

        case Token::STRUCT:
        case Token::UNION:
            if (typeSpec & ~0)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            type = ParseStructUnionSpec(Token::STRUCT == tok->tag_);
            typeSpec |= T_STRUCT_UNION;
            break;

        case Token::ENUM:
            if (typeSpec != 0)
                Message(*tok, MsgType::error, MsgId::twoormoredatatys);
            type = ParseEnumSpec();
            typeSpec |= T_ENUM;
            break;

        case Token::ATOMIC:
            if (ts_.Test('('))
            {
                type = ParseAtomicTypeSpecifier();
                hasType = true;
            }
            else
            {
                Message(*tok, MsgType::error, MsgId::atomicnotsupported);
            }
            break;

        default:
            if (typeSpec == 0 && IsTypeName(tok))
            {
                auto ident = curScope_->Find(tok);
                type = ident->Type();
                // We may change the length of a array type by initializer,
                // thus, make a copy of this type.
                auto arrType = type->ToArray();
                if (arrType && !type->Complete())
                    type = ArrayType::New(arrType->Len(), arrType->Derived());
                typeSpec |= T_TYPEDEF_NAME;
            }
            else
            {
                goto end_of_loop;
            }
        }

        if (storageSpec && ts_.Test('[') && ts_.Peek2()->tag_ == '[')
            ParseAttributeSpecifierSequence();
    }

end_of_loop:
    ts_.PutBack();
    if (!hasType)
    {
        switch (typeSpec)
        {
        case 0:
            Message(*tok, MsgType::error, MsgId::exptyspec);
            break;

        case T_VOID:
            type = VoidType::New();
            break;

        case T_STRUCT_UNION:
        case T_ENUM:
        case T_TYPEDEF_NAME:
            break;

        default:
            type = ArithmType::New(typeSpec);
            break;
        }
    }
    // GNU extension: type attributes
    // if (storageSpec && (*storageSpec & S_TYPEDEF))
    //  TryAttributeSpecList();

    return QualType(type.GetPtr(), qualSpec | type.Qual());

}

int Parser::ParseAlignas()
{
    int align;
    ts_.Expect('(');
    auto tok = ts_.Peek();
    if (IsTypeName(ts_.Peek()))
    {
        auto type = ParseTypeName();
        ts_.Expect(')');
        align = type->Align();
    }
    else
    {
        auto expr = ParseExpr();
        align = Evaluator<long>().Eval(expr);
        ts_.Expect(')');
    }
    if (align < 0 || ((align - 1) & align))
        Message(*tok, MsgType::error, MsgId::alignnotpowerof2);
    return align;
}

QualType Parser::ParseEnumTypeSpecifier()
{
    return {};
}

Type* Parser::ParseEnumSpec()
{
    // GNU extension: type attributes
    TryAttributeSpecList();

    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttributeSpecifierSequence();

    std::string tagName;
    auto tok = ts_.Peek();
    if (ts_.Try(Token::IDENTIFIER))
    {
        tagName = tok->str_;
        if (ts_.Test(':'))
            ParseEnumTypeSpecifier();

        if (ts_.Try('{'))
        {
            // 定义enum类型
            auto tagIdent = curScope_->FindTagInCurScope(tok);
            if (!tagIdent)
            {
                auto type = ArithmType::New(T_INT);
                auto ident = Identifier::New(tok, type, L_NONE);
                curScope_->InsertTag(ident);
                return ParseEnumerator(type); // 处理反大括号: '}'
            }

            if (!tagIdent->Type()->IsInteger()) // struct/union tag
                Message(*tok, MsgType::error, MsgId::redefinitionenumtag, tagName.c_str());
            return ParseEnumerator(tagIdent->Type()->ToArithm());
        }
        else
        {
            auto tagIdent = curScope_->FindTag(tok);
            if (tagIdent)
            {
                return tagIdent->Type();
            }
            auto type = ArithmType::New(T_INT);
            auto ident = Identifier::New(tok, type, L_NONE);
            curScope_->InsertTag(ident);
            return type;
        }
    }

    if (ts_.Test(':'))
        ParseEnumTypeSpecifier();

    ts_.Expect('{');
    auto type = ArithmType::New(T_INT);
    return ParseEnumerator(type); // 处理反大括号: '}'
}

Type* Parser::ParseEnumerator(ArithmType* type)
{
    assert(type && type->IsInteger());
    int val = 0;
    do
    {
        auto tok = ts_.Expect(Token::IDENTIFIER);
        // GNU extension: enumerator attributes
        TryAttributeSpecList();
        if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
            ParseAttributeSpecifierSequence();

        const auto& enumName = tok->str_;
        auto ident = curScope_->FindInCurScope(tok);
        if (ident)
        {
            Message(*tok, MsgType::error, MsgId::redefinitionenumerator, enumName.c_str());
        }
        if (ts_.Try('='))
        {
            auto expr = ParseAssignExpr();
            val = Evaluator<long>().Eval(expr);
        }
        auto enumer = Enumerator::New(tok, val);
        ++val;
        curScope_->Insert(enumer);
        ts_.Try(',');
    } while (!ts_.Try('}'));

    type->SetComplete(true);
    return type;
}

/*
 * 四种 name space：
 * 1.label, 如 goto end; 它有函数作用域
 * 2.struct/union/enum 的 tag
 * 3.struct/union 的成员
 * 4.其它的普通的变量
 */
Type* Parser::ParseStructUnionSpec(bool isStruct)
{
    // GNU extension: type attributes
    TryAttributeSpecList();

    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttributeSpecifierSequence();

    std::string tagName;
    auto tok = ts_.Peek();
    if (ts_.Try(Token::IDENTIFIER))
    {
        tagName = tok->str_;
        if (ts_.Try('{'))
        {
            // 看见大括号，表明现在将定义该struct/union类型
            // 我们不用关心上层scope是否定义了此tag，如果定义了，那么就直接覆盖定义
            auto tagIdent = curScope_->FindTagInCurScope(tok);
            if (!tagIdent)
            {
                // 现在是在当前scope第一次看到name，所以现在是第一次定义，连前向声明都没有；
                auto type = StructType::New(isStruct, tagName.size(), curScope_);
                auto ident = Identifier::New(tok, type, L_NONE);
                curScope_->InsertTag(ident);
                return ParseStructUnionDecl(type); // 处理反大括号: '}'
            }

            // 在当前scope找到了类型，但可能只是声明；注意声明与定义只能出现在同一个scope；
            // 1.如果声明在定义的外层scope,那么即使在内层scope定义了完整的类型，此声明仍然是无效的；
            //   因为如论如何，编译器都不会在内部scope里面去找定义，所以声明的类型仍然是不完整的；
            // 2.如果声明在定义的内层scope,(也就是先定义，再在内部scope声明)，这时，不完整的声明会覆盖掉完整的定义；
            //   因为编译器总是向上查找符号，不管找到的是完整的还是不完整的，都要；
            if (!tagIdent->Type()->Complete())
            {
                // 找到了此tag的前向声明，并更新其符号表，最后设置为complete type
                return ParseStructUnionDecl(tagIdent->Type()->ToStruct());
            }
            else
            {
                // 在当前作用域找到了完整的定义，并且现在正在定义同名的类型，所以报错；
                Message(*tok, MsgType::error, MsgId::redefinitionstructtag, tagName.c_str());
            }
        }
        else
        {
            // 没有大括号，表明不是定义一个struct/union;那么现在只可能是在：
            // 1.声明；
            // 2.声明的同时，定义指针(指针允许指向不完整类型) (struct Foo* p; 是合法的) 或者其他合法的类型；
            //   如果现在索引符号表，那么：
            //   1.可能找到name的完整定义，也可能只找得到不完整的声明；不管name指示的是不是完整类型，我们都只能选择name指示的类型；
            //   2.如果我们在符号表里面压根找不到name,那么现在是name的第一次声明，创建不完整的类型并插入符号表；
            auto tagIdent = curScope_->FindTag(tok);

            // 如果tag已经定义或声明，那么直接返回此定义或者声明
            if (tagIdent)
            {
                return tagIdent->Type();
            }
            // 如果tag尚没有定义或者声明，那么创建此tag的声明(因为没有见到‘{’，所以不会是定义)
            auto type = StructType::New(isStruct, true, curScope_);

            // 因为有tag，所以不是匿名的struct/union， 向当前的scope插入此tag
            auto ident = Identifier::New(tok, type, L_NONE);
            curScope_->InsertTag(ident);
            return type;
        }
    }
    // 没见到identifier，那就必须有struct/union的定义，这叫做匿名struct/union;
    ts_.Expect('{');

    // 现在，如果是有tag，那它没有前向声明；如果是没有tag，那更加没有前向声明；
    // 所以现在是第一次开始定义一个完整的struct/union类型
    auto type = StructType::New(isStruct, tagName.size(), curScope_);
    return ParseStructUnionDecl(type); // 处理反大括号: '}'
}

StructType* Parser::ParseStructUnionDecl(StructType* type)
{
#define ADD_MEMBER()                                \
    {                                               \
        auto member = Object::New(tok, memberType); \
        if (align > 0)                              \
            member->SetAlign(align);                \
        type->AddMember(member);                    \
    }

    // 既然是定义，那输入肯定是不完整类型，不然就是重定义了
    assert(type && !type->Complete());

    auto scopeBackup = curScope_;
    curScope_ = type->MemberMap(); // Internal symbol lookup rely on curScope_
    while (!ts_.Try('}'))
    {
        if (ts_.Empty())
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::prematureendofinput);
        }

        if (ts_.Try(Token::STATIC_ASSERT))
        {
            ParseStaticAssert();
            continue;
        }

        if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
            ParseAttributeSpecifierSequence();

        // 解析type specifier/qualifier, 不接受storage等
        int align;
        auto baseType = ParseDeclSpec(nullptr, nullptr, &align);
        do
        {
            auto tokTypePair = ParseDeclarator(baseType);
            auto tok = tokTypePair.first;
            auto memberType = tokTypePair.second;

            if (ts_.Try(':'))
            {
                ParseBitField(type, tok, memberType);
                continue;
            }

            if (tok == nullptr)
            {
                auto suType = memberType->ToStruct();
                if (suType && !suType->HasTag())
                {
                    auto anony = Object::NewAnony(ts_.Peek(), suType);
                    type->MergeAnony(anony);
                    continue;
                }
                else
                {
                    Message(*ts_.Peek(), MsgType::error, MsgId::declarationdoesnotdeclareanything);
                }
            }

            const auto& name = tok->str_;
            if (type->GetMember(name))
            {
                Message(*tok, MsgType::error, MsgId::duplicatemember, name.c_str());
            }
            else if (!memberType->Complete())
            {
                // C11 6.7.2.1 [3]:
                if (type->IsStruct() &&
                    // Struct has more than one named member
                    type->MemberMap()->size() > 0 &&
                    memberType->ToArray())
                {
                    ts_.Expect(';');
                    ts_.Expect('}');
                    ADD_MEMBER();
                    goto finalize;
                }
                else
                {
                    Message(*tok, MsgType::error, MsgId::fieldincompletetype, name.c_str());
                }
            }
            else if (memberType->ToFunc())
            {
                Message(*tok, MsgType::error, MsgId::fielddeclaredfunction, name.c_str());
            }

            ADD_MEMBER();
        } while (ts_.Try(','));
        ts_.Expect(';');
    }
finalize:
    // GNU extension: type attributes
    TryAttributeSpecList();

    // struct/union定义结束，设置其为完整类型
    type->Finalize();
    type->SetComplete(true);
    // TODO(wgtdkp): we need to export tags defined inside struct
    const auto& tags = curScope_->AllTagsInCurScope();
    for (auto tag : tags)
    {
        if (scopeBackup->FindTag(tag->Tok()))
            Message(*tag->Tok(), MsgType::error, MsgId::redefinitiontag,
                tag->Name().c_str());
        scopeBackup->InsertTag(tag);
    }
    curScope_ = scopeBackup;

    return type;
}

void Parser::ParseBitField(StructType* structType,
    const Token* tok,
    QualType type)
{
    if (!type->IsInteger())
    {
        Message(tok ? *tok : *ts_.Peek(), MsgType::error, MsgId::expectbitfieldtype);
    }

    auto expr = ParseAssignExpr();
    auto width = Evaluator<long>().Eval(expr);
    if (width < 0)
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::expectnonnegative);
    }
    else if (width == 0 && tok)
    {
        Message(*tok, MsgType::error, MsgId::nodeclaratorforbitfield);
    }
    else if (width > type->Width() * 8)
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::widthexceedstype);
    }

    auto offset = structType->Offset() - type->Width();
    // C11 6.7.5 [2]: alignment attribute shall not be specified in declaration of a bit field
    // so here is ok to use type->Align()
    offset = Type::MakeAlign(std::max(offset, 0), type->Align());

    int bitFieldOffset;
    unsigned char begin;

    if (!structType->IsStruct())
    {
        begin = 0;
        bitFieldOffset = 0;
    }
    else if (structType->Members().size() == 0)
    {
        begin = 0;
        bitFieldOffset = 0;
    }
    else
    {
        auto last = structType->Members().back();
        auto totalBits = last->Offset() * 8;
        if (last->BitFieldWidth())
        {
            totalBits += last->BitFieldEnd();
        }
        else
        { // Is not bit field
            totalBits += last->Type()->Width() * 8;
        }

        if (width == 0)
            width = type->Width() * 8 - totalBits; // So posterior bitfield would be packed
        if (width == 0)                            // A bitfield with zero width is never added to member list
            return;                                // Because we use bitfield width to tell if a member is bitfield or not.
        if (width + totalBits <= type->Width() * 8)
        {
            begin = totalBits % 8;
            bitFieldOffset = totalBits / 8;
        }
        else
        {
            begin = 0;
            bitFieldOffset = Type::MakeAlign(structType->Offset(), type->Width());
        }
    }

    Object* bitField;
    if (tok)
    {
        bitField = Object::New(tok, type, 0, L_NONE, begin, width);
    }
    else
    {
        bitField = Object::NewAnony(ts_.Peek(), type, 0, L_NONE, begin, width);
    }
    structType->AddBitField(bitField, bitFieldOffset);
}

int Parser::ParseQual()
{
    int qualSpec = 0;
    for (;;)
    {
        auto tok = ts_.Next();
        switch (tok->tag_)
        {
        case Token::CONST:
            qualSpec |= Qualifier::CONST;
            break;
        case Token::RESTRICT:
            qualSpec |= Qualifier::RESTRICT;
            break;
        case Token::VOLATILE:
            qualSpec |= Qualifier::VOLATILE;
            break;
        case Token::ATOMIC:
            Message(*tok, MsgType::error, MsgId::unsupportedatomic);
            break;
        default:
            ts_.PutBack();
            return qualSpec;
        }
    }
}

QualType Parser::ParsePointer(QualType typePointedTo)
{
    while (ts_.Try('*'))
    {
        auto t = PointerType::New(typePointedTo);
        typePointedTo = QualType(t, ParseQual());
    }
    return typePointedTo;
}

static QualType ModifyBase(QualType type, QualType base, QualType newBase)
{
    if (type == base)
        return newBase;

    auto ty = type->ToDerived();
    ty->SetDerived(ModifyBase(ty->Derived(), base, newBase));

    return ty;
}

/*
 * Return: pair of token(must be identifier) and it's type
 *     if token is nullptr, then we are parsing abstract declarator
 *     else, parsing direct declarator.
 */
TokenTypePair Parser::ParseDeclarator(QualType base)
{
    // May be pointer
    auto pointerType = ParsePointer(base);

    if (ts_.Try('('))
    {
        // 现在的 pointerType 并不是正确的 base type
        auto tokenTypePair = ParseDeclarator(pointerType);
        auto tok = tokenTypePair.first;
        auto type = tokenTypePair.second;

        ts_.Expect(')');

        auto newBase = ParseArrayFuncDeclarator(tok, pointerType);

        // 修正 base type
        auto retType = ModifyBase(type, pointerType, newBase);
        return TokenTypePair(tokenTypePair.first, retType);
    }
    else if (ts_.Peek()->IsIdentifier())
    {
        auto tok = ts_.Next();
        // GNU extension: variable attributes
        TryAttributeSpecList();
        auto retType = ParseArrayFuncDeclarator(tok, pointerType);
        return TokenTypePair(tok, retType);
    }
    else
    {
        errTok_ = ts_.Peek();
        auto retType = ParseArrayFuncDeclarator(nullptr, pointerType);
        return TokenTypePair(nullptr, retType);
    }
}

Identifier* Parser::ProcessDeclarator(const Token* tok,
    QualType type,
    int storageSpec,
    int funcSpec,
    int align)
{
    assert(tok);

    // 检查在同一 scope 是否已经定义此变量
    // 如果 storage 是 typedef，那么应该往符号表里面插入 type
    // 定义 void 类型变量是非法的，只能是指向void类型的指针
    // 如果 funcSpec != 0, 那么现在必须是在定义函数，否则出错
    const auto& name = tok->str_;
    Identifier* ident;

    if (storageSpec & S_TYPEDEF)
    {
        // C11 6.7.5 [2]: alignment specifier
        if (align > 0)
            Message(*tok, MsgType::error, MsgId::alignmentfortypedef);

        ident = curScope_->FindInCurScope(tok);
        if (ident)
        { // There is prio declaration in the same scope
            // The same declaration, simply return the prio declaration
            if (!type->Compatible(*ident->Type()))
                Message(*tok, MsgType::error, MsgId::conflictingtypes, name.c_str());

            // TODO(wgtdkp): add previous declaration information
            return ident;
        }
        ident = Identifier::New(tok, type, L_NONE);
        curScope_->Insert(ident);
        return ident;
    }

    if (type->ToVoid())
    {
        Message(*tok, MsgType::error, MsgId::voidvariablefield,
            name.c_str());
    }

    if (type->ToFunc() && curScope_->Type() != S_FILE && (storageSpec & S_STATIC))
    {
        Message(*tok, MsgType::error, MsgId::invalidstorageclass, name.c_str());
    }

    Linkage linkage;
    // Identifiers in function prototype have no linkage
    if (curScope_->Type() == S_PROTO)
    {
        linkage = L_NONE;
    }
    else if (curScope_->Type() == S_FILE)
    {
        linkage = L_EXTERNAL; // Default linkage for file scope identifiers
        if (storageSpec & S_STATIC)
            linkage = L_INTERNAL;
    }
    else if (!(storageSpec & S_EXTERN))
    {
        linkage = L_NONE; // Default linkage for block scope identifiers
        if (type->ToFunc())
            linkage = L_EXTERNAL;
    }
    else
    {
        linkage = L_EXTERNAL;
    }

    ident = curScope_->FindInCurScope(tok);
    if (ident)
    { // There is prio declaration in the same scope
        if (!type->Compatible(*ident->Type()))
        {
            Message(*tok, MsgType::error, MsgId::conflictingtypes, name.c_str());
        }

        // The same scope prio declaration has no linkage,
        // there is a redeclaration error
        if (linkage == L_NONE)
        {
            Message(*tok, MsgType::error, MsgId::redeclarationnolinkage,
                name.c_str());
        }
        else if (linkage == L_EXTERNAL)
        {
            if (ident->Linkage() == L_NONE)
            {
                Message(*tok, MsgType::error, MsgId::conflictinglinkage, name.c_str());
            }
        }
        else
        {
            if (ident->Linkage() != L_INTERNAL)
            {
                Message(*tok, MsgType::error, MsgId::conflictinglinkage, name.c_str());
            }
        }
        // The same declaration, simply return the prio declaration
        if (!ident->Type()->Complete())
            ident->Type()->SetComplete(type->Complete());
        // Prio declaration of a function may omit the param name
        if (type->ToFunc())
            ident->Type()->ToFunc()->SetParams(type->ToFunc()->Params());
        else if (ident->ToObject() && !(storageSpec & S_EXTERN))
            ident->ToObject()->SetStorage(ident->ToObject()->Storage() & ~S_EXTERN);
        return ident;
    }
    else if (linkage == L_EXTERNAL)
    {
        ident = curScope_->Find(tok);
        if (ident)
        {
            if (!type->Compatible(*ident->Type()))
            {
                Message(*tok, MsgType::error, MsgId::conflictingtypes, name.c_str());
            }
            if (ident->Linkage() != L_NONE)
            {
                linkage = ident->Linkage();
            }
            // Don't return, override it
        }
        else
        {
            ident = externalSymbols_->FindInCurScope(tok);
            if (ident)
            {
                if (!type->Compatible(*ident->Type()))
                {
                    Message(*tok, MsgType::error, MsgId::conflictingtypes, name.c_str());
                }
                // TODO(wgtdkp): ???????
                // Don't return
                // To stop later declaration with the same name in the same scope overriding this declaration

                // Useless here, just keep it
                if (!ident->Type()->Complete())
                    ident->Type()->SetComplete(type->Complete());
                // return ident;
            }
        }
    }

    Identifier* ret;
    // TODO(wgtdkp): Treat function as object ?
    if (type->ToFunc())
    {
        // C11 6.7.5 [2]: alignment specifier
        if (align > 0)
            Message(*tok, MsgType::error, MsgId::alignmentforfunction);
        ret = Identifier::New(tok, type, linkage);
    }
    else
    {
        auto obj = Object::New(tok, type, storageSpec, linkage);
        if (align > 0)
            obj->SetAlign(align);
        ret = obj;
    }
    curScope_->Insert(ret);
    if (linkage == L_EXTERNAL && ident == nullptr)
    {
        externalSymbols_->Insert(ret);
    }

    return ret;
}

QualType Parser::ParseArrayFuncDeclarator(const Token* ident, QualType base)
{
    if (ts_.Try('['))
    {

        if (nullptr != base->ToFunc())
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::arrayelementfunction);
        }

        auto len = ParseArrayLength();
        ts_.Expect(']');
        if (ident == nullptr &&
            ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        {
            ParseAttributeSpecifierSequence();
        }

        base = ParseArrayFuncDeclarator(ident, base);
        if (!base->Complete())
        {
            // FIXME(wgtdkp): ident could be nullptr
            Message(*ident, MsgType::error, MsgId::incompleteelementtype,
                ident->str_.c_str());
        }
        return ArrayType::New(len, base);
    }
    else if (ts_.Try('('))
    { // Function declaration
        if (base->ToFunc())
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::returnvaluefunction);
        }
        else if (nullptr != base->ToArray())
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::returnvaluearray);
        }

        FuncType::ParamList params;
        EnterProto();
        auto variadic = ParseParamList(params);
        ExitProto();

        ts_.Expect(')');
        if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
            ParseAttributeSpecifierSequence();

        base = ParseArrayFuncDeclarator(ident, base);

        return FuncType::New(base, 0, variadic, params);
    }

    return base;
}

/*
 * Return: -1, length not specified
 */
int Parser::ParseArrayLength()
{
    auto hasStatic = ts_.Try(Token::STATIC);
    auto qual = ParseQual();
    if (0 != qual)
        hasStatic = ts_.Try(Token::STATIC);

    // 不支持变长数组
    if (!hasStatic && ts_.Test(']'))
        return -1;

    auto expr = ParseAssignExpr();
    EnsureInteger(expr);
    auto ret = Evaluator<long>().Eval(expr);
    if (ret < 0)
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::negativearraysize);
    }
    return ret;
}

/*
 * Return: true, variadic;
 */
bool Parser::ParseParamList(FuncType::ParamList& params)
{
    if (ts_.Test(')'))
        return false;
    auto param = ParseParamDecl();
    if (param->Type()->ToVoid())
        return false;
    params.push_back(param);

    while (ts_.Try(','))
    {
        if (ts_.Try(Token::ELLIPSIS))
            return true;
        param = ParseParamDecl();
        if (param->Type()->ToVoid())
            Message(*ts_.Peek(), MsgType::error, MsgId::voidonlyparameter);
        params.push_back(param);
    }
    return false;
}

Object* Parser::ParseParamDecl()
{
    if (ts_.Test('[') && ts_.Peek2()->tag_ == '[')
        ParseAttributeSpecifierSequence();

    int storageSpec, funcSpec;
    // C11 6.7.5 [2]: alignment specifier cannot be specified in params
    auto type = ParseDeclSpec(&storageSpec, &funcSpec, nullptr);
    auto tokTypePair = ParseDeclarator(type);
    auto tok = tokTypePair.first;
    type = Type::MayCast(tokTypePair.second, true);
    if (!tok)
    { // Abstract declarator
        return Object::NewAnony(ts_.Peek(), type, 0, Linkage::L_NONE);
    }

    // Align set to non positive, stands for not specified
    auto ident = ProcessDeclarator(tok, type, storageSpec, funcSpec, -1);
    if (!ident->ToObject())
        Message(*ts_.Peek(), MsgType::error, MsgId::expectobjectinparams);

    return ident->ToObject();
}

QualType Parser::ParseAbstractDeclarator(QualType type)
{
    auto tokenTypePair = ParseDeclarator(type);
    auto tok = tokenTypePair.first;
    type = tokenTypePair.second;
    if (tok)
    { // Not a abstract declarator!
        Message(*tok, MsgType::error, MsgId::unexpidentifier, tok->str_.c_str());
    }
    return type;
}

Identifier* Parser::ParseDirectDeclarator(QualType type,
    int storageSpec,
    int funcSpec,
    int align)
{
    auto tokenTypePair = ParseDeclarator(type);
    auto tok = tokenTypePair.first;
    type = tokenTypePair.second;
    if (tok == nullptr)
    {
        Message(*errTok_, MsgType::error, MsgId::expident);
    }

    return ProcessDeclarator(tok, type, storageSpec, funcSpec, align);
}

Declaration* Parser::ParseInitDeclarator(Identifier* ident)
{
    auto obj = ident->ToObject();
    if (!obj)
    { // Do not record function Declaration
        return nullptr;
    }

    const auto& name = obj->Name();
    if (ts_.Try('='))
    {
        return ParseInitDeclaratorSub(obj);
    }

    if (!obj->Type()->Complete())
    {
        if (obj->Linkage() == L_NONE)
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::storagesizeunknown, name.c_str());
        }
        // FIXME(wgtdkp):
        // Discards the incomplete object declarations
        // It causes linking failure of forward-declared objects with imcomplete type
        return nullptr;
    }

    if (!obj->Decl())
    {
        auto decl = Declaration::New(obj);
        obj->SetDecl(decl);
        return decl;
    }

    return nullptr;
}

Declaration* Parser::ParseInitDeclaratorSub(Object* obj)
{
    const auto& name = obj->Name();
    if ((curScope_->Type() != S_FILE) && obj->Linkage() != L_NONE)
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::externwithinitializer, name.c_str());
    }

    if (!obj->Type()->Complete() && !obj->Type()->ToArray())
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::initializerincompletetype,
            name.c_str());
    }

    if (obj->HasInit())
    {
        Message(*ts_.Peek(), MsgType::error, MsgId::redefinitionvariable, name.c_str());
    }

    // There could be more than one declaration for
    // an object in the same scope.
    // But it must has external or internal linkage.
    // So, for external/internal objects,
    // the initialization will always go to
    // the first declaration. As the initialization
    // is evaluated at compile time,
    // the order doesn't matter.
    // For objects with no linkage, there is
    // always only one declaration.
    // Once again, we need not to worry about
    // the order of the initialization.
    if (obj->Decl())
    {
        ParseInitializer(obj->Decl(), obj->Type(), 0, false, true);
        return nullptr;
    }
    else
    {
        auto decl = Declaration::New(obj);
        ParseInitializer(decl, obj->Type(), 0, false, true);
        obj->SetDecl(decl);
        return decl;
    }
}

void Parser::ParseInitializer(Declaration* decl,
    QualType type,
    int offset,
    bool designated,
    bool forceBrace,
    unsigned char bitFieldBegin,
    unsigned char bitFieldWidth)
{
    if (designated && !ts_.Test('.') && !ts_.Test('['))
    {
        ts_.Expect('=');
    }

    Expr* expr;
    auto arrType = type->ToArray();
    auto structType = type->ToStruct();
    // A compound literal in initializer is reduced to a initializer directly
    // It means that the compound literal will never be created
    // auto literalType = TryCompoundLiteral();
    // if (literalType && !literalType->Compatible(*type))
    //    Message("incompatible type of initializer");
    if (arrType)
    {
        if (forceBrace && !ts_.Test('{') && !ts_.Test(Token::LITERAL))
        {
            ts_.Expect('{');
        }
        else if (!ParseLiteralInitializer(decl, arrType, offset))
        {
            ParseArrayInitializer(decl, arrType, offset, designated);
            arrType->SetComplete(true);
        }
        return;
    }
    else if (structType)
    {
        if (!ts_.Test('.') && !ts_.Test('{'))
        {
            auto mark = ts_.Mark();
            expr = ParseAssignExpr();
            if (structType->Compatible(*expr->Type()))
            {
                decl->AddInit({ structType, offset, expr });
                return;
            }
            ts_.ResetTo(mark);
            if (forceBrace)
                ts_.Expect('{');
        }
        return ParseStructInitializer(decl, structType, offset, designated);
    }

    // Scalar type
    auto hasBrace = ts_.Try('{');
    expr = ParseAssignExpr();
    if (hasBrace)
    {
        ts_.Try(',');
        ts_.Expect('}');
    }
    decl->AddInit({ type.GetPtr(), offset, expr, bitFieldBegin, bitFieldWidth });
}

bool Parser::ParseLiteralInitializer(Declaration* decl,
    ArrayType* type,
    int offset)
{
    if (!type->Derived()->IsInteger())
        return false;

    auto hasBrace = ts_.Try('{');
    if (!ts_.Test(Token::LITERAL))
    {
        if (hasBrace)
            ts_.PutBack();
        return false;
    }
    auto literal = ConcatLiterals(ts_.Next());
    auto tok = literal->Tok();

    if (hasBrace)
    {
        ts_.Try(',');
        ts_.Expect('}');
    }

    if (!type->Complete())
    {
        type->SetLen(literal->Type()->ToArray()->Len());
        type->SetComplete(true);
    }

    auto width = std::min(type->Width(), literal->Type()->Width());
    auto str = literal->SVal()->c_str();

    for (; width >= 8; width -= 8)
    {
        auto p = reinterpret_cast<const long*>(str);
        auto type = ArithmType::New(T_LONG);
        auto val = Constant::New(tok, T_LONG, static_cast<long>(*p));
        decl->AddInit({ type, offset, val });
        offset += 8;
        str += 8;
    }

    for (; width >= 4; width -= 4)
    {
        auto p = reinterpret_cast<const int*>(str);
        auto type = ArithmType::New(T_INT);
        auto val = Constant::New(tok, T_INT, static_cast<long>(*p));
        decl->AddInit({ type, offset, val });
        offset += 4;
        str += 4;
    }

    for (; width >= 2; width -= 2)
    {
        auto p = reinterpret_cast<const short*>(str);
        auto type = ArithmType::New(T_SHORT);
        auto val = Constant::New(tok, T_SHORT, static_cast<long>(*p));
        decl->AddInit({ type, offset, val });
        offset += 2;
        str += 2;
    }

    for (; width >= 1; --width)
    {
        auto p = str;
        auto type = ArithmType::New(T_CHAR);
        auto val = Constant::New(tok, T_CHAR, static_cast<long>(*p));
        decl->AddInit({ type, offset, val });
        offset++;
        str++;
    }

    return true;
}

void Parser::ParseArrayInitializer(Declaration* decl,
    ArrayType* type,
    int offset,
    bool designated)
{
    assert(type);

    if (!type->Complete())
        type->SetLen(0);

    int idx = 0;
    auto width = type->Derived()->Width();
    auto hasBrace = ts_.Try('{');
    while (true)
    {
        if (ts_.Test('}'))
        {
            if (hasBrace)
                ts_.Next();
            return;
        }

        if (!designated && !hasBrace && (ts_.Test('.') || ts_.Test('[')))
        {
            ts_.PutBack(); // Put the read comma(',') back
            return;
        }
        else if ((designated = ts_.Try('[')))
        {
            auto expr = ParseAssignExpr();
            EnsureInteger(expr);
            idx = Evaluator<long>().Eval(expr);
            ts_.Expect(']');

            if (idx < 0 || (type->Complete() && idx >= type->Len()))
            {
                Message(*ts_.Peek(), MsgType::error, MsgId::excessarrayelements);
            }
        }

        ParseInitializer(decl, type->Derived(), offset + idx * width, designated);
        designated = false;
        ++idx;

        if (type->Complete() && idx >= type->Len())
        {
            break;
        }
        else if (!type->Complete())
        {
            type->SetLen(std::max(idx, type->Len()));
        }

        // Needless comma at the end is legal
        if (!ts_.Try(','))
        {
            if (hasBrace)
                ts_.Expect('}');
            return;
        }
    }

    if (hasBrace)
    {
        ts_.Try(',');
        if (!ts_.Try('}'))
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::excessarrayelements);
        }
    }
}

StructType::Iterator Parser::ParseStructDesignator(StructType* type,
    const std::string& name)
{
    auto iter = type->Members().begin();
    for (; iter != type->Members().end(); ++iter)
    {
        if ((*iter)->Anonymous())
        {
            auto anonyType = (*iter)->Type()->ToStruct();
            assert(anonyType);
            if (anonyType->GetMember(name))
            {
                return iter; // ParseStructDesignator(anonyType);
            }
        }
        else if ((*iter)->Name() == name)
        {
            return iter;
        }
    }
    assert(false);
    return iter;
}

void Parser::ParseStructInitializer(Declaration* decl,
    StructType* type,
    int offset,
    bool designated)
{
    assert(type);

    auto hasBrace = ts_.Try('{');
    auto member = type->Members().begin();
    while (true)
    {
        if (ts_.Test('}'))
        {
            if (hasBrace)
                ts_.Next();
            return;
        }

        if (!designated && !hasBrace && (ts_.Test('.') || ts_.Test('[')))
        {
            ts_.PutBack(); // Put the read comma(',') back
            return;
        }

        if ((designated = ts_.Try('.')))
        {
            auto tok = ts_.Expect(Token::IDENTIFIER);
            const auto& name = tok->str_;
            if (!type->GetMember(name))
            {
                Message(*tok, MsgType::error, MsgId::membernotfound, name.c_str());
            }
            member = ParseStructDesignator(type, name);
        }
        if (member == type->Members().end())
            break;

        if ((*member)->Anonymous())
        {
            if (designated)
            { // Put back '.' and member name.
                ts_.PutBack();
                ts_.PutBack();
            }
            // Because offsets of member of anonymous struct/union are based
            // directly on external struct/union
            ParseInitializer(decl, (*member)->Type(), offset, designated, false,
                (*member)->BitFieldBegin(), (*member)->BitFieldWidth());
        }
        else
        {
            ParseInitializer(decl, (*member)->Type(),
                offset + (*member)->Offset(), designated, false,
                (*member)->BitFieldBegin(), (*member)->BitFieldWidth());
        }
        designated = false;
        ++member;

        // Union, just init the first member
        if (!type->IsStruct())
            break;

        if (!hasBrace && member == type->Members().end())
            break;

        // Needless comma at the end is allowed
        if (!ts_.Try(','))
        {
            if (hasBrace)
                ts_.Expect('}');
            return;
        }
    }

    if (hasBrace)
    {
        ts_.Try(',');
        if (!ts_.Try('}'))
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::excessstructmembers);
        }
    }
}

/*
 * Statements
 */

Stmt* Parser::ParseStmt()
{
    auto tok = ts_.Next();
    if (tok->IsEOF())
        Message(*tok, MsgType::error, MsgId::prematureendofinput);

    switch (tok->tag_)
    {
        // GNU extension: statement attributes
    case Token::ATTRIBUTE:
        TryAttributeSpecList();
    case ';':
        return EmptyStmt::New();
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
        return ParseCaseStmt();
    case Token::DEFAULT:
        return ParseDefaultStmt();
    }

    if (tok->IsIdentifier() && ts_.Try(':'))
    {
        // GNU extension: label attributes
        TryAttributeSpecList();
        return ParseLabelStmt(tok);
    }

    ts_.PutBack();
    auto expr = ParseExpr();
    ts_.Expect(';');

    return expr;
}

CompoundStmt* Parser::ParseCompoundStmt(FuncType* funcType)
{
    EnterBlock(funcType);

    std::list<Stmt*> stmts;

    while (!ts_.Try('}'))
    {
        if (ts_.Peek()->IsEOF())
        {
            Message(*ts_.Peek(), MsgType::error, MsgId::prematureendofinput);
        }

        if (ts_.Test('#'))
        {
            ParsePreprocessInstruction();
            continue;
        }

        if (IsType(ts_.Peek()) ||
            (ts_.Test('[') && ts_.Peek2()->tag_ == '['))
        {
            stmts.push_back(ParseDecl());
        }
        else
        {
            stmts.push_back(ParseStmt());
        }
    }

    auto scope = curScope_;
    ExitBlock();

    return CompoundStmt::New(stmts, scope);
}

IfStmt* Parser::ParseIfStmt()
{
    ts_.Expect('(');
    auto tok = ts_.Peek();
    auto cond = ParseExpr();
    if (!cond->Type()->IsScalar())
    {
        Message(*tok, MsgType::error, MsgId::expectscalar);
    }
    ts_.Expect(')');

    auto then = ParseStmt();
    Stmt* els = nullptr;
    if (ts_.Try(Token::ELSE))
        els = ParseStmt();

    return IfStmt::New(cond, then, els);
}

/*
 * for 循环结构：
 *      for (declaration; expression1; expression2) statement
 * 展开后的结构：
 *		declaration
 * cond: if (expression1) then empty
 *		else goto end
 *		statement
 * step: expression2
 *		goto cond
 * next:
 */

#define ENTER_LOOP_BODY(breakDest, continueDest)       \
    {                                                  \
        LabelStmt *breakDestBackup = breakDest_;       \
        LabelStmt *continueDestBackup = continueDest_; \
        breakDest_ = breakDest;                        \
        continueDest_ = continueDest;

#define EXIT_LOOP_BODY()                \
    breakDest_ = breakDestBackup;       \
    continueDest_ = continueDestBackup; \
    }

CompoundStmt* Parser::ParseForStmt()
{
    EnterBlock();
    ts_.Expect('(');

    std::list<Stmt*> stmts;

    if (IsType(ts_.Peek()) ||
        (ts_.Test('[') && ts_.Peek2()->tag_ == '['))
    {
        stmts.push_back(ParseDecl());
    }
    else if (!ts_.Try(';'))
    {
        stmts.push_back(ParseExpr());
        ts_.Expect(';');
    }

    Expr* condExpr = nullptr;
    if (!ts_.Try(';'))
    {
        condExpr = ParseExpr();
        ts_.Expect(';');
    }

    Expr* stepExpr = nullptr;
    if (!ts_.Try(')'))
    {
        stepExpr = ParseExpr();
        ts_.Expect(')');
    }

    auto condLabel = LabelStmt::New();
    auto stepLabel = LabelStmt::New();
    auto endLabel = LabelStmt::New();
    stmts.push_back(condLabel);
    if (condExpr)
    {
        auto gotoEndStmt = JumpStmt::New(endLabel);
        auto ifStmt = IfStmt::New(condExpr, EmptyStmt::New(), gotoEndStmt);
        stmts.push_back(ifStmt);
    }

    // 我们需要给break和continue语句提供相应的标号，不然不知往哪里跳
    Stmt* bodyStmt;
    ENTER_LOOP_BODY(endLabel, stepLabel);
    bodyStmt = ParseStmt();
    // 因为for的嵌套结构，在这里需要回复break和continue的目标标号
    EXIT_LOOP_BODY()

        stmts.push_back(bodyStmt);
    stmts.push_back(stepLabel);
    if (stepExpr)
        stmts.push_back(stepExpr);
    else
        stmts.push_back(EmptyStmt::New());
    stmts.push_back(JumpStmt::New(condLabel));
    stmts.push_back(endLabel);

    auto scope = curScope_;
    ExitBlock();

    return CompoundStmt::New(stmts, scope);
}

/*
 * while 循环结构：
 * while (expression) statement
 * 展开后的结构：
 * cond: if (expression) then empty
 *		else goto end
 *		statement
 *		goto cond
 * end:
 */
CompoundStmt* Parser::ParseWhileStmt()
{
    std::list<Stmt*> stmts;
    ts_.Expect('(');
    auto tok = ts_.Peek();
    auto condExpr = ParseExpr();
    ts_.Expect(')');

    if (!condExpr->Type()->IsScalar())
    {
        Message(*tok, MsgType::error, MsgId::scalarexpressionexpected);
    }

    auto condLabel = LabelStmt::New();
    auto endLabel = LabelStmt::New();
    auto gotoEndStmt = JumpStmt::New(endLabel);
    auto ifStmt = IfStmt::New(condExpr, EmptyStmt::New(), gotoEndStmt);
    stmts.push_back(condLabel);
    stmts.push_back(ifStmt);

    Stmt* bodyStmt;
    ENTER_LOOP_BODY(endLabel, condLabel)
        bodyStmt = ParseStmt();
    EXIT_LOOP_BODY()

        stmts.push_back(bodyStmt);
    stmts.push_back(JumpStmt::New(condLabel));
    stmts.push_back(endLabel);

    return CompoundStmt::New(stmts);
}

/*
 * do-while 循环结构：
 *      do statement while (expression)
 * 展开后的结构：
 * begin: statement
 * cond: if (expression) then goto begin
 *		 else goto end
 * end:
 */
CompoundStmt* Parser::ParseDoStmt()
{
    auto beginLabel = LabelStmt::New();
    auto condLabel = LabelStmt::New();
    auto endLabel = LabelStmt::New();

    Stmt* bodyStmt;
    ENTER_LOOP_BODY(endLabel, beginLabel)
        bodyStmt = ParseStmt();
    EXIT_LOOP_BODY()

        ts_.Expect(Token::WHILE);
    ts_.Expect('(');
    auto condExpr = ParseExpr();
    ts_.Expect(')');
    ts_.Expect(';');

    auto gotoBeginStmt = JumpStmt::New(beginLabel);
    auto gotoEndStmt = JumpStmt::New(endLabel);
    auto ifStmt = IfStmt::New(condExpr, gotoBeginStmt, gotoEndStmt);

    std::list<Stmt*> stmts;
    stmts.push_back(beginLabel);
    stmts.push_back(bodyStmt);
    stmts.push_back(condLabel);
    stmts.push_back(ifStmt);
    stmts.push_back(endLabel);

    return CompoundStmt::New(stmts);
}

#undef ENTER_LOOP_BODY
#undef EXIT_LOOP_BODY

#define ENTER_SWITCH_BODY(breakDest, caseLabels)       \
    {                                                  \
        CaseLabelList *caseLabelsBackup = caseLabels_; \
        LabelStmt *defaultLabelBackup = defaultLabel_; \
        LabelStmt *breakDestBackup = breakDest_;       \
        breakDest_ = breakDest;                        \
        caseLabels_ = &caseLabels;                     \
        defaultLabel_ = nullptr;

#define EXIT_SWITCH_BODY()              \
    caseLabels_ = caseLabelsBackup;     \
    breakDest_ = breakDestBackup;       \
    defaultLabel_ = defaultLabelBackup; \
    }

/*
 * switch
 *  jump stmt (skip case labels)
 *  case labels
 *  jump stmts
 *  default jump stmt
 */
CompoundStmt* Parser::ParseSwitchStmt()
{
    std::list<Stmt*> stmts;
    ts_.Expect('(');
    auto tok = ts_.Peek();
    auto expr = ParseExpr();
    ts_.Expect(')');

    if (!expr->Type()->IsInteger())
    {
        Message(*tok, MsgType::error, MsgId::switchnotinteger);
    }

    auto testLabel = LabelStmt::New();
    auto endLabel = LabelStmt::New();
    auto t = TempVar::New(expr->Type());
    auto assign = BinaryOp::New(tok, '=', t, expr);
    stmts.push_back(assign);
    stmts.push_back(JumpStmt::New(testLabel));

    CaseLabelList caseLabels;
    ENTER_SWITCH_BODY(endLabel, caseLabels);

    auto bodyStmt = ParseStmt(); // Fill caseLabels and defaultLabel
    stmts.push_back(bodyStmt);
    stmts.push_back(JumpStmt::New(endLabel));
    stmts.push_back(testLabel);

    for (auto iter = caseLabels.begin();
        iter != caseLabels.end(); ++iter)
    {
        auto cond = BinaryOp::New(tok, Token::EQ, t, iter->first);
        auto then = JumpStmt::New(iter->second);
        auto ifStmt = IfStmt::New(cond, then, nullptr);
        stmts.push_back(ifStmt);
    }
    if (defaultLabel_)
        stmts.push_back(JumpStmt::New(defaultLabel_));
    EXIT_SWITCH_BODY();

    stmts.push_back(endLabel);

    return CompoundStmt::New(stmts);
}

#undef ENTER_SWITCH_BODY
#undef EXIT_SWITCH_BODY

CompoundStmt* Parser::ParseCaseStmt()
{
    auto tok = ts_.Peek();

    // Case ranges: Non-standard GNU extension
    long begin, end;
    begin = Evaluator<long>().Eval(ParseAssignExpr());
    if (ts_.Try(Token::ELLIPSIS))
        end = Evaluator<long>().Eval(ParseAssignExpr());
    else
        end = begin;
    ts_.Expect(':');

    auto labelStmt = LabelStmt::New();
    for (auto val = begin; val <= end; ++val)
    {
        if (val > INT_MAX)
            Message(*tok, MsgType::error, MsgId::caserangeexceedint);
        auto cons = Constant::New(tok, T_INT, val);
        caseLabels_->push_back(std::make_pair(cons, labelStmt));
    }

    std::list<Stmt*> stmts;
    stmts.push_back(labelStmt);
    stmts.push_back(ParseStmt());

    return CompoundStmt::New(stmts);
}

CompoundStmt* Parser::ParseDefaultStmt()
{
    auto tok = ts_.Peek();
    ts_.Expect(':');
    if (defaultLabel_)
    { // There is a 'default' stmt
        Message(*tok, MsgType::error, MsgId::multipledefaults);
    }
    auto labelStmt = LabelStmt::New();
    defaultLabel_ = labelStmt;

    std::list<Stmt*> stmts;
    stmts.push_back(labelStmt);
    stmts.push_back(ParseStmt());

    return CompoundStmt::New(stmts);
}

JumpStmt* Parser::ParseContinueStmt()
{
    auto tok = ts_.Peek();
    ts_.Expect(';');
    if (continueDest_ == nullptr)
    {
        Message(*tok, MsgType::error, MsgId::continueonlyloop);
    }

    return JumpStmt::New(continueDest_);
}

JumpStmt* Parser::ParseBreakStmt()
{
    auto tok = ts_.Peek();
    ts_.Expect(';');
    if (breakDest_ == nullptr)
    {
        Message(*tok, MsgType::error, MsgId::breakonlyswitchorloop);
    }

    return JumpStmt::New(breakDest_);
}

ReturnStmt* Parser::ParseReturnStmt()
{
    Expr* expr;

    if (ts_.Try(';'))
    {
        expr = nullptr;
    }
    else
    {
        expr = ParseExpr();
        ts_.Expect(';');

        auto retType = curFunc_->FuncType()->Derived();
        expr = Expr::MayCast(expr, retType);
    }

    return ReturnStmt::New(expr);
}

JumpStmt* Parser::ParseGotoStmt()
{
    auto label = ts_.Peek();
    ts_.Expect(Token::IDENTIFIER);
    ts_.Expect(';');

    auto labelStmt = FindLabel(label->str_);
    if (labelStmt)
    {
        return JumpStmt::New(labelStmt);
    }

    auto unresolvedJump = JumpStmt::New(nullptr);
    unresolvedJumps_.push_back(std::make_pair(label, unresolvedJump));

    return unresolvedJump;
}

CompoundStmt* Parser::ParseLabelStmt(const Token* label)
{
    const auto& labelStr = label->str_;
    auto stmt = ParseStmt();
    if (nullptr != FindLabel(labelStr))
    {
        Message(*label, MsgType::error, MsgId::redefinitionlabel, labelStr.c_str());
    }

    auto labelStmt = LabelStmt::New();
    AddLabel(labelStr, labelStmt);
    std::list<Stmt*> stmts;
    stmts.push_back(labelStmt);
    stmts.push_back(stmt);

    return CompoundStmt::New(stmts);
}

bool Parser::IsBuiltin(const std::string& name)
{
    return name == "__builtin_va_arg" ||
        name == "__builtin_va_start";
}

bool Parser::IsBuiltin(FuncType* type)
{
    assert(vaStartType_ && vaArgType_);
    return type == vaStartType_ || type == vaArgType_;
}

// Builtin functions will be inlined
void Parser::DefineBuiltins()
{
    // FIXME: potential bug: using same object for params!!!
    auto voidPtr = PointerType::New(VoidType::New());
    auto param = Object::New(nullptr, voidPtr);
    FuncType::ParamList pl;
    pl.push_back(param);
    pl.push_back(param);
    vaStartType_ = FuncType::New(VoidType::New(), F_INLINE, false, pl);
    vaArgType_ = FuncType::New(voidPtr, F_INLINE, false, pl);
}

Identifier* Parser::GetBuiltin(const Token* tok)
{
    assert(vaStartType_ && vaArgType_);
    static Identifier* vaStart = nullptr;
    static Identifier* vaArg = nullptr;
    const auto& name = tok->str_;
    if (name == "__builtin_va_start")
    {
        if (!vaStart)
            vaStart = Identifier::New(tok, vaStartType_, Linkage::L_EXTERNAL);
        return vaStart;
    }
    else if (name == "__builtin_va_arg")
    {
        if (!vaArg)
            vaArg = Identifier::New(tok, vaArgType_, Linkage::L_EXTERNAL);
        return vaArg;
    }
    assert(false);
    return nullptr;
}

void Parser::ParseAttributeSpecifierSequence()
{
}

bool Parser::ParseAttributeDeclaration()
{
    return false;
}

/*
 * GNU extensions
 */

 // Attribute
void Parser::TryAttributeSpecList()
{
    while (ts_.Try(Token::ATTRIBUTE))
        ParseAttributeSpec();
}

void Parser::ParseAttributeSpec()
{
    ts_.Expect('(');
    ts_.Expect('(');

    while (!ts_.Try(')'))
    {
        ParseAttribute();
        if (!ts_.Try(','))
        {
            ts_.Expect(')');
            break;
        }
    }
    ts_.Expect(')');
}

void Parser::ParseAttribute()
{
    if (!ts_.Test(Token::IDENTIFIER))
        return;
    if (ts_.Try('('))
    {
        if (ts_.Try(')'))
            return;

        ts_.Expect(Token::IDENTIFIER);
        if (ts_.Test(','))
        {
            while (ts_.Try(','))
            {
            }
        }
        ts_.Try(')');
    }
}

#ifndef _PARSER_H_
#define _PARSER_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ast/CType.h"
#include "ast/Declaration.h"
#include "ast/Expression.h"
#include "ast/Statement.h"
#include "parser/TokenSeq.h"

using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Statement>;
using DeclStmtPtr = std::unique_ptr<DeclStmt>;
using DeclPtr = std::unique_ptr<Declaration>;
using DeclSpecPtr = std::unique_ptr<DeclSpec>;
using TransUnitPtr = std::unique_ptr<TransUnit>;

class Parser
{
private:
    class CheckType
    {
    public:
        enum class Type
        {
            identifier,
            typedefname,
            enumconst
        };

        CheckType() { EnterScope(); }

        void EnterScope();
        void LeaveScope();
        void AddIdentifier(const std::string& name, Type type);
        Type operator()(const std::string& name) const;

    private:
        std::vector<std::map<std::string, Type>> scopes_;
    };

    enum class DeclContext
    {
        named, // must declare a name
        optional, // as literal
        abstract // name is not allowed
    };

    bool IsTypeName(const Token* tok) const;
    bool IsTypedefName(const Token* tok) const;
    bool IsEnumConstant(const Token* tok) const;
    bool IsDeclarationStart(const Token* tok);

public:
    Parser(TokenSeq& ts) : ts_(ts) {}
    TransUnitPtr Parse();

private:
    StmtPtr ParsePreprocessInstruction();

    TransUnitPtr ParseTransUnit();

    ExprPtr ParseConstant(const Token* tok);
    ExprPtr ParseFloat(const Token* tok);
    ExprPtr ParseInteger(const Token* tok);
    ExprPtr ParseCharacter(const Token* tok);
    ExprPtr ConcatLiterals(const Token* tok);
    ExprPtr ParseGeneric();
    ExprPtr ParseGKVaArgExpr();

    // Expressions
    ExprPtr ParseExpr();
    ExprPtr ParsePrimaryExpr();
    DeclPtr TryCompoundLiteral();
    ExprPtr ParsePostfixExpr();
    ExprPtr ParsePostfixExprTail(ExprPtr primExpr);
    ExprPtr ParseSubScripting(ExprPtr pointer);
    ExprPtr ParseMemberRef(const Token* tok, Tag op, ExprPtr lhs);
    ExprPtr ParsePostfixIncDec(const Token* tok, ExprPtr operand);
    ExprPtr ParseFuncCall(ExprPtr caller);

    ExprPtr ParseUnaryExpr();
    ExprPtr ParseSizeof();
    ExprPtr ParseAlignof();
    ExprPtr ParsePrefixIncDec(const Token* tok);
    ExprPtr ParseUnaryOp(Tag op);

    DeclPtr ParseTypeName();
    ExprPtr ParseCastExpr();
    ExprPtr ParseMultiplicativeExpr();
    ExprPtr ParseAdditiveExpr();
    ExprPtr ParseShiftExpr();
    ExprPtr ParseRelationalExpr();
    ExprPtr ParseEqualityExpr();
    ExprPtr ParseBitiwiseAndExpr();
    ExprPtr ParseBitwiseXorExpr();
    ExprPtr ParseBitwiseOrExpr();
    ExprPtr ParseLogicalAndExpr();
    ExprPtr ParseLogicalOrExpr();
    ExprPtr ParseConditionalExpr();
    ExprPtr ParseCommaExpr();
    ExprPtr ParseAssignExpr();

    // Declarations
    DeclStmtPtr ParseDecl();
    DeclStmtPtr ParseFuncDef(DeclSpecPtr declspec, DeclPtr declarator);

    void ParseStaticAssert();
    DeclSpecPtr ParseDeclSpec();
    DeclSpecPtr ParseSpecQual();
    DeclSpecPtr ParseDeclSpecifiers(bool specQual);
    AlignSpec ParseAlignas();
    std::unique_ptr<TypeofSpec> ParseTypeofSpecifier(Tag tag);
    std::unique_ptr<TypeSpec> ParseAtomicTypeSpecifier();
    void ParseBitIntSpecifier();
    int ParseStorageClassSpecifiers();
    std::unique_ptr<HeterSpec> ParseStructUnionSpec(Tag tag);
    HeterFields ParseMemberDeclarationList();
    DeclPtr ParseMemberDeclaration();
    std::unique_ptr<HeterList> ParseMemberDeclaratorList();
    DeclPtr ParseMemberDeclarator();
    std::unique_ptr<EnumSpec> ParseEnumSpec();
    DeclSpecPtr ParseEnumTypeSpecifier();
    std::unique_ptr<EnumConst> ParseEnumerator();
    std::unique_ptr<EnumList> ParseEnumeratorList();
    QualType ParseTypeQualifierList();
    DeclPtr ParsePointer();
    DeclPtr ParseDeclarator(DeclContext context);
    std::unique_ptr<ArrayDef> ParseArraySuffix();
    std::unique_ptr<FuncDef> ParseFunctionSuffix();
    std::unique_ptr<FuncDef> ParseFuncSuffixTail();
    std::unique_ptr<ParamList> ParseParamList();
    DeclPtr ParseParamDecl();
    DeclPtr ParseDirectDeclarator(DeclContext context);

    // Initializer
    ExprPtr ParseInitializer();
    void ParseBracedInitializer();
    std::unique_ptr<InitDecl> ParseInitDeclarator(bool isTypedef);

    // Statements
    StmtPtr ParseStmt();
    std::unique_ptr<CompoundStmt> ParseCompoundStmt(const ParamList* params = nullptr);
    StmtPtr ParseIfStmt();
    StmtPtr ParseSwitchStmt();
    StmtPtr ParseWhileStmt();
    StmtPtr ParseDoStmt();
    StmtPtr ParseForStmt();
    StmtPtr ParseGotoStmt();
    StmtPtr ParseContinueStmt();
    StmtPtr ParseBreakStmt();
    StmtPtr ParseReturnStmt();
    StmtPtr ParseLabelStmt(const Token* label);
    StmtPtr ParseCaseStmt();
    StmtPtr ParseDefaultStmt();

    // C23 attributes
    void ParseAttrSpecSeq();
    void ParseAttrSpec();

    // Parses leading C23 attributes; returns true when they form a
    // standalone attribute declaration, i.e. the trailing ';' is consumed.
    // Otherwise the following declaration is left to the caller.
    bool ParseAttrDecl();

    // GNU extensions
    void TryGNUAttrSpecList();
    void ParseGNUAttrSpec();
    void ParseGNUAttr();

private:
    TokenSeq& ts_;
    CheckType checktype_;
};

#endif

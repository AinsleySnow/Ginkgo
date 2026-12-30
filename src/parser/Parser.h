#ifndef _PARSER_H_
#define _PARSER_H_

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <set>
#include <vector>

#include "ast/CType.h"
#include "ast/Declaration.h"
#include "ast/Expression.h"
#include "ast/Statement.h"
#include "parser/TokenSeq.h"

using TokenTypePair = std::pair<const Token*, QualType>;
using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Statement>;

class Parser
{
public:
    Parser(TokenSeq& ts) : ts_(ts) {}
    void Parse();

private:
    void ParseTranslationUnit();
    void ParsePreprocessInstruction();
    FuncDef* ParseFuncDef(Identifier* ident);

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
    QualType TryCompoundLiteral();
    Object* ParseCompoundLiteral(QualType type);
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

    QualType ParseTypeName();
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
    StmtPtr ParseDecl();
    void ParseStaticAssert();
    QualType ParseDeclSpec(int* storageSpec, int* funcSpec, int* alignSpec);
    QualType ParseSpecQual();
    int ParseAlignas();
    QualType ParseTypeofSpecifier();
    QualType ParseAtomicTypeSpecifier();
    QualType ParseBitIntSpecifier();
    int ParseStorageClassSpecifiers();
    Type* ParseStructUnionSpec(bool isStruct);
    StructType* ParseStructUnionDecl(StructType* type);
    void ParseBitField(StructType* structType, const Token* tok, QualType type);
    Type* ParseEnumSpec();
    QualType ParseEnumTypeSpecifier();
    Type* ParseEnumerator(ArithmType* type);
    int ParseQual();
    QualType ParsePointer(QualType typePointedTo);
    TokenTypePair ParseDeclarator(QualType type);
    QualType ParseArrayFuncDeclarator(const Token* ident, QualType base);
    int ParseArrayLength();
    bool ParseParamList(FuncType::ParamList& params);
    Object* ParseParamDecl();

    QualType ParseAbstractDeclarator(QualType type);
    Identifier* ParseDirectDeclarator(QualType type,
        int storageSpec,
        int funcSpec,
        int align);
    // Initializer
    void ParseInitializer(Declaration* decl,
        QualType type,
        int offset,
        bool designated = false,
        bool forceBrace = false,
        unsigned char bitFieldBegin = 0,
        unsigned char bitFieldWidth = 0);
    void ParseArrayInitializer(Declaration* decl,
        ArrayType* type,
        int offset,
        bool designated);
    StructType::Iterator ParseStructDesignator(StructType* type,
        const std::string& name);
    void ParseStructInitializer(Declaration* decl,
        StructType* type,
        int offset,
        bool designated);
    bool ParseLiteralInitializer(Declaration* init,
        ArrayType* type,
        int offset);
    Declaration* ParseInitDeclarator(Identifier* ident);
    Declaration* ParseInitDeclaratorSub(Object* obj);

    // Statements
    StmtPtr ParseStmt();
    StmtPtr ParseCompoundStmt(FuncType* funcType = nullptr);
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

    Identifier* ProcessDeclarator(const Token* tok,
        QualType type,
        int storageSpec,
        int funcSpec,
        int align);

    // GNU extensions
    void TryAttributeSpecList();
    void ParseAttributeSpec();
    void ParseAttribute();
    void ParseAttributeSpecifierSequence();

    // Parses leading C23 attributes; returns true when they form a
    // standalone attribute declaration, i.e. the trailing ';' is consumed.
    // Otherwise the following declaration is left to the caller.
    bool ParseAttributeDeclaration();

private:
    TokenSeq& ts_;
};

#endif

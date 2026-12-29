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

class Parser
{
public:
    explicit Parser(const TokenSeq& ts)
        : unit_(TranslationUnit::New()),
        ts_(ts),
        externalSymbols_(new Scope(nullptr, S_BLOCK)),
        errTok_(nullptr),
        curScope_(new Scope(nullptr, S_FILE)),
        curFunc_(nullptr),
        breakDest_(nullptr),
        continueDest_(nullptr),
        caseLabels_(nullptr),
        defaultLabel_(nullptr)
    {
        ts_.SetParser(this);
    }

    ExprPtr ParseConstant(const Token* tok);
    ExprPtr ParseFloat(const Token* tok);
    ExprPtr ParseInteger(const Token* tok);
    ExprPtr ParseCharacter(const Token* tok);
    ExprPtr ConcatLiterals(const Token* tok);
    ExprPtr ParseGeneric();
    ExprPtr ParseGKVaArgExpr();

    void Parse();
    void ParseTranslationUnit();
    void ParsePreprocessInstruction();
    FuncDef* ParseFuncDef(Identifier* ident);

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
    CompoundStmt* ParseDecl();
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
    Stmt* ParseStmt();
    CompoundStmt* ParseCompoundStmt(FuncType* funcType = nullptr);
    IfStmt* ParseIfStmt();
    CompoundStmt* ParseSwitchStmt();
    CompoundStmt* ParseWhileStmt();
    CompoundStmt* ParseDoStmt();
    CompoundStmt* ParseForStmt();
    JumpStmt* ParseGotoStmt();
    JumpStmt* ParseContinueStmt();
    JumpStmt* ParseBreakStmt();
    ReturnStmt* ParseReturnStmt();
    CompoundStmt* ParseLabelStmt(const Token* label);
    CompoundStmt* ParseCaseStmt();
    CompoundStmt* ParseDefaultStmt();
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
    bool IsTypeName(const Token* tok) const
    {
        if (tok->IsTypeSpecQual())
            return true;

        if (tok->IsIdentifier())
        {
            auto ident = curScope_->Find(tok);
            if (ident && ident->ToTypeName())
                return true;
        }
        return false;
    }
    bool IsType(const Token* tok) const
    {
        if (tok->IsDecl())
            return true;

        if (tok->IsIdentifier())
        {
            auto ident = curScope_->Find(tok);
            return (ident && ident->ToTypeName());
        }

        return false;
    }
    void EnsureInteger(ExprPtr expr)
    {
        if (!expr->Type()->IsInteger())
        {
            Message(expr, "expect integer expression");
        }
    }

    void EnterBlock(FuncType* funcType = nullptr);
    void ExitBlock() { curScope_ = curScope_->Parent(); }
    void EnterProto() { curScope_ = new Scope(curScope_, S_PROTO); }
    void ExitProto() { curScope_ = curScope_->Parent(); }
    FuncDef* EnterFunc(Identifier* ident);
    void ExitFunc();

    LabelStmt* FindLabel(const std::string& label)
    {
        auto ret = curLabels_.find(label);
        if (curLabels_.end() == ret)
            return nullptr;
        return ret->second;
    }
    void AddLabel(const std::string& label, LabelStmt* labelStmt)
    {
        assert(nullptr == FindLabel(label));
        curLabels_[label] = labelStmt;
    }
    TranslationUnit* Unit() { return unit_; }
    FuncDef* CurFunc() { return curFunc_; }
    const TokenSeq& ts() const { return ts_; }

private:
    static bool IsBuiltin(FuncType* type);
    static bool IsBuiltin(const std::string& name);
    static Identifier* GetBuiltin(const Token* tok);
    static void DefineBuiltins();

    static FuncType* vaStartType_;
    static FuncType* vaArgType_;

    // The root of the AST
    TranslationUnit* unit_;

    TokenSeq ts_;

    // It is not the real scope,
    // It contains all external symbols(resolved and not resolved)
    Scope* externalSymbols_;

    const Token* errTok_;
    Scope* curScope_;
    FuncDef* curFunc_;
    LabelMap curLabels_;
    LabelJumpList unresolvedJumps_;

    LabelStmt* breakDest_;
    LabelStmt* continueDest_;
    CaseLabelList* caseLabels_;
    LabelStmt* defaultLabel_;
};

#endif

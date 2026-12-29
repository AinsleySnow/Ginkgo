#ifndef _ERROR_H_
#define _ERROR_H_

class SrcLoc;
class Token;

enum class MsgType
{
    fatal,
    error,
    warning,
    message
};

enum class MsgId
{
    // Fatal
    filenonexist,

    // Error
    invaildtypespec,
    needlval,
    uncompletetype,
    operatormisuse,
    multistorage,
    cannotconcatenate,
    unterminatedblockcomment,
    unterminatedstringliteral,
    invalidcharacter,
    unterminatedcharacterconstant,
    unrecognizedescapecharacter,
    expectxdigit,
    labelusednotdefined,
    redefinition,
    paramnameomitted,
    prematureendofinput,
    undefinedsymbol,
    unexpectedtoken,
    floatoutofrange,
    invalidsuffix,
    integeroutofrange,
    morethanonegeneric,
    nocompatiblegeneric,
    structunionexpected,
    notamember,
    sizeofincompletetype,
    staticassertfailed,
    unexpectedstoragespecifier,
    duplicatedstoragespecifier,
    unexpectedfunctionspecifier,
    unexpectedalignmentspecifier,
    twoormoredatatypes,
    atomicnotsupported,
    expecttypespecifier,
    alignmentnotpowerof2,
    redefinitionenumtag,
    redefinitionenumerator,
    redefinitionstructtag,
    declarationdoesnotdeclareanything,
    duplicatemember,
    fieldincompletetype,
    fielddeclaredfunction,
    redefinitiontag,
    expectbitfieldtype,
    expectnonnegative,
    nodeclaratorforbitfield,
    widthexceedstype,
    unsupportedatomic,
    alignmentfortypedef,
    conflictingtypes,
    voidvariablefield,
    invalidstorageclass,
    redeclarationnolinkage,
    conflictinglinkage,
    alignmentforfunction,
    arrayelementfunction,
    incompleteelementtype,
    returnvaluefunction,
    returnvaluearray,
    negativearraysize,
    voidonlyparameter,
    expectobjectinparams,
    unexpectedidentifier,
    expectidentifier,
    storagesizeunknown,
    externwithinitializer,
    initializerincompletetype,
    redefinitionvariable,
    excessarrayelements,
    membernotfound,
    excessstructmembers,
    expectscalar,
    scalarexpressionexpected,
    switchnotinteger,
    caserangeexceedint,
    multipledefaults,
    continueonlyloop,
    breakonlyswitchorloop,
    redefinitionlabel,
};

void Message(SrcLoc loc, MsgType ty, MsgId id, ...);
void Message(const Token& tok, MsgType ty, MsgId id, ...);
void Message(MsgType ty, MsgId id, ...);

#endif // _ERROR_H_

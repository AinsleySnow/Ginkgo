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
    invaildtyspec,
    needlval,
    uncompletety,
    opmisuse,
    multistorage,
    cannotconcatenate,
    unterminatedblkcomment,
    unterminatedstrliteral,
    invalidchar,
    unterminatedcharconst,
    unrecognizedescchar,
    expxdigit,
    labelusednotdef,
    redef,
    paramnameomitted,
    prematureendofinput,
    undefsymbol,
    unexptok,
    floatoutofrange,
    invalidsuffix,
    integeroutofrange,
    morethanonegeneric,
    nocompatiblegeneric,
    structunionexp,
    notamember,
    szofincompletety,
    staticassertfailed,
    unexpstoragespec,
    dupstoragespec,
    unexpfunctionspec,
    unexpalignspec,
    twoormoredatatys,
    atomicnotsupported,
    exptyspec,
    alignnotpowerof2,
    redefenumtag,
    redefenumerator,
    redefstructtag,
    decldoesnotdeclareanything,
    duplicatemember,
    fieldincompletety,
    fielddeclaredfunction,
    redeftag,
    expbitfieldty,
    expnonneg,
    nodeclaratorforbitfield,
    widthexceedsty,
    unsupportedatomic,
    alignmentfortydef,
    conflictingtys,
    voidvariablefield,
    invalidstorageclass,
    redeclnolinkage,
    conflictinglinkage,
    alignmentforfunction,
    arrayelementfunction,
    incompleteelementty,
    returnvaluefunction,
    returnvaluearray,
    negarraysz,
    voidonlyparameter,
    expobjinparams,
    unexpident,
    expident,
    storageszunknown,
    externwithinitializer,
    initializerincompletety,
    redefvariable,
    excessarrayele,
    membernotfound,
    excessstructmembers,
    expscalar,
    scalarexpressionexp,
    switchnotinteger,
    caserangeexceedint,
    multipledefaults,
    continueonlyloop,
    breakonlyswitchorloop,
    redeflabel,
    exptoken,
};

void Message(SrcLoc loc, MsgType ty, MsgId id, ...);
void Message(const Token& tok, MsgType ty, MsgId id, ...);
void Message(MsgType ty, MsgId id, ...);

#endif // _ERROR_H_

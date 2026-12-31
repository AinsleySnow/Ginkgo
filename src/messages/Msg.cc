#include "messages/Msg.h"
#include "parser/Token.h"
#include <cstdarg>
#include <cstdio>

extern "C" const char* messages[];
extern "C" const char* serveritynames[];

static const char* SeverityName(MsgType ty)
{
    switch (ty)
    {
    case MsgType::fatal:
        return serveritynames[0];
    case MsgType::error:
        return serveritynames[1];
    case MsgType::warning:
        return serveritynames[2];
    case MsgType::message:
        return serveritynames[3];
    }
    return "";
}

static void VMessage(const SrcLoc* loc, MsgType ty, MsgId id, va_list args)
{
    if (loc && loc->filename_ != nullptr)
        std::fprintf(stderr, "%s:%u:%u: ",
            loc->filename_->c_str(), loc->line_, loc->column_);

    std::fputs(SeverityName(ty), stderr);
    std::vfprintf(stderr, messages[static_cast<int>(id)], args);
    std::fputc('\n', stderr);
}


void Message(SrcLoc loc, MsgType ty, MsgId id, ...)
{
    va_list args;
    va_start(args, id);
    VMessage(&loc, ty, id, args);
    va_end(args);
}

void Message(const Token& tok, MsgType ty, MsgId id, ...)
{
    va_list args;
    va_start(args, id);
    VMessage(&tok.loc_, ty, id, args);
    va_end(args);
}

void Message(MsgType ty, MsgId id, ...)
{
    va_list args;
    va_start(args, id);
    VMessage(nullptr, ty, id, args);
    va_end(args);
}

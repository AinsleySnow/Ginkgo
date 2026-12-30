#ifndef _TOKEN_SEQUENCE_H_
#define _TOKEN_SEQUENCE_H_

#include "parser/Token.h"
#include "parser/Lexer.h"
#include "utils/Pool.h"
#include <cassert>
#include <cstddef>
#include <fstream>
#include <memory>
#include <string>
#include <vector>


// A lazy token stream over a Lexer.
// Only the tokens read so far are cached.  The parser may explicitly
// discard a consumed prefix with DiscardBefore()/DiscardConsumed().
class TokenSeq : public Pool<Token>
{
public:
    TokenSeq(std::string filename);

    TokenSeq(const TokenSeq&) = delete;
    TokenSeq& operator=(const TokenSeq&) = delete;
    TokenSeq(TokenSeq&&) noexcept;
    TokenSeq& operator=(TokenSeq&&) noexcept;

    const Token* Expect(int expect);
    bool Try(int tag);
    bool Test(int tag) { return Peek()->tag_ == tag; }
    const Token* Next();
    void PutBack();
    const Token* Peek();
    const Token* Peek2();
    bool Empty() { return Peek()->IsEOF(); }

    std::size_t Mark() const { return begin_; }
    void ResetTo(std::size_t mark) { begin_ = mark; }

    // The caller must not hold any mark returned by Mark() across this
    // call: marks are raw cache indices and are invalidated when the
    // cached prefix is removed.  Discarding is always parser-controlled.
    void DiscardBefore(std::size_t pos);
    void DiscardConsumed() { DiscardBefore(begin_); }

private:
    void Fetch();
    void Ensure(std::size_t n);

    std::string filename_{};
    std::unique_ptr<std::ifstream> file_{};
    std::unique_ptr<Lexer> lexer_{};

    std::vector<const Token*> tokList_{};

    std::size_t begin_{};
    int exceed_end_{};
    bool exhausted_{};
};

#endif // _TOKEN_SEQUENCE_H_

#include <gtest/gtest.h>

#include "io/lexer.h"

namespace {

// ============================================================================
// Пункт 2.1: Исправление Lexer::is_end() при кэшированном peeked_token_ (B-25)
// ============================================================================

TEST(IoItem2_1, LexerIsEndReturnsFalseWhilePeekedLastTokenRemainsUnconsumed) {
    using namespace dg::io;

    // Строка заканчивается токеном "3" вплотную к концу буфера
    Lexer lexer("F{1}3", 7);
    EXPECT_FALSE(lexer.is_end());

    EXPECT_EQ(lexer.get_next_token().value, "F");
    EXPECT_EQ(lexer.get_next_token().type, TokenType::LBrace);
    EXPECT_EQ(lexer.get_next_token().value, "1");
    EXPECT_EQ(lexer.get_next_token().type, TokenType::RBrace);

    // Подсматриваем последний токен "3": курсор буфера дошел до конца строки,
    // но сам токен еще лежит в peeked_token_ и НЕ должен теряться!
    const Token peeked = lexer.peek_token();
    EXPECT_EQ(peeked.type, TokenType::Number);
    EXPECT_EQ(peeked.value, "3");
    EXPECT_EQ(peeked.line, 7U);
    EXPECT_EQ(peeked.column, 5U);
    EXPECT_FALSE(lexer.is_end());

    // Только после реального извлечения последнего токена поток завершен
    const Token consumed = lexer.get_next_token();
    EXPECT_EQ(consumed.type, TokenType::Number);
    EXPECT_EQ(consumed.value, "3");
    EXPECT_TRUE(lexer.is_end());

    const Token eof = lexer.peek_token();
    EXPECT_EQ(eof.type, TokenType::EndOfExpression);
    EXPECT_TRUE(lexer.is_end());
}

TEST(IoItem2_1, LexerHandlesTrailingWhitespaceAndUnknownSymbolsCleanly) {
    using namespace dg::io;

    Lexer ws_lexer("  V   \t\r ", 3);
    EXPECT_FALSE(ws_lexer.is_end());
    const Token id = ws_lexer.get_next_token();
    EXPECT_EQ(id.type, TokenType::Identifier);
    EXPECT_EQ(id.value, "V");
    EXPECT_EQ(id.column, 3U);
    EXPECT_TRUE(ws_lexer.is_end());
    EXPECT_EQ(ws_lexer.get_next_token().type, TokenType::EndOfExpression);

    Lexer unk_lexer("@", 1);
    const Token unk = unk_lexer.get_next_token();
    EXPECT_EQ(unk.type, TokenType::Unknown);
    EXPECT_EQ(unk.value, "@");
    EXPECT_TRUE(unk_lexer.is_end());
}

} // namespace

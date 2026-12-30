#pragma once

#include <string_view>
#include <string>
#include <optional>
#include <cstddef>

namespace dg::io {

enum class TokenType {
    Identifier,     // F, V, D, K, f, y, i, e
    Number,         // 1, 16, 128

    Asterisk,       // *
    Caret,          // ^
    Underscore,     // _
    LBrace,         // {
    RBrace,         // }
    LParen,         // (
    RParen,         // )
    LAngle,         // <
    RAngle,         // >
    Slash,          // /
    Pipe,           // |
    Hash,           // #
    Minus,          // -
    Plus,           // +
    Comma,          // ,

    EndOfExpression, // Конец переданной строки
    Unknown         
};

struct Token {
    TokenType type;
    std::string_view value; 
    
    size_t line;
    size_t column;

    [[nodiscard]] bool is(TokenType expected_type) const noexcept {
        return type == expected_type;
    }
};

[[nodiscard]] std::string to_string(TokenType type);

class Lexer {
public:
    // global_line_number передаем извне, чтобы при ошибках точно знать, где упали
    explicit Lexer(std::string_view source, size_t global_line_number = 1);

    Token get_next_token();
    Token peek_token();

    [[nodiscard]] bool is_end() const noexcept;

private:
    std::string_view source_;
    size_t position_{0};
    size_t line_;
    size_t column_{1};

    std::optional<Token> peeked_token_{std::nullopt};

    [[nodiscard]] bool is_buffer_end() const noexcept;
    [[nodiscard]] char current_char() const noexcept;
    [[nodiscard]] char peek_char(size_t offset = 1) const noexcept;
    
    void advance() noexcept;
    void skip_whitespace() noexcept; 
    
    Token read_identifier();
    Token read_number();
    Token make_token(TokenType type, size_t length);
};

} // namespace dg::io
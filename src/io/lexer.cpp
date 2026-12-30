#include "lexer.h"
#include <cctype>

namespace dg::io {

std::string to_string(TokenType type) {
    switch (type) {
        case TokenType::Identifier: return "Identifier";
        case TokenType::Number: return "Number";
        case TokenType::Asterisk: return "*";
        case TokenType::Caret: return "^";
        case TokenType::Underscore: return "_";
        case TokenType::LBrace: return "{";
        case TokenType::RBrace: return "}";
        case TokenType::LParen: return "(";
        case TokenType::RParen: return ")";
        case TokenType::LAngle: return "<";
        case TokenType::RAngle: return ">";
        case TokenType::Slash: return "/";
        case TokenType::Pipe: return "|";
        case TokenType::Hash: return "#";
        case TokenType::Minus: return "-";
        case TokenType::Plus: return "+";
        case TokenType::Comma: return ",";
        case TokenType::EndOfExpression: return "EOF";
        case TokenType::Unknown: return "Unknown";
        default: return "Invalid";
    }
}

Lexer::Lexer(std::string_view source, size_t global_line_number)
    : source_(source), line_(global_line_number) {}

bool Lexer::is_buffer_end() const noexcept {
    return position_ >= source_.length();
}

bool Lexer::is_end() const noexcept {
    if (peeked_token_.has_value()) {
        return peeked_token_->is(TokenType::EndOfExpression);
    }
    size_t pos = position_;
    while (pos < source_.length() &&
           std::isspace(static_cast<unsigned char>(source_[pos]))) {
        ++pos;
    }
    return pos >= source_.length();
}

char Lexer::current_char() const noexcept {
    if (is_buffer_end()) return '\0';
    return source_[position_];
}

char Lexer::peek_char(size_t offset) const noexcept {
    if (position_ + offset >= source_.length()) return '\0';
    return source_[position_ + offset];
}

void Lexer::advance() noexcept {
    if (!is_buffer_end()) {
        position_++;
        column_++;
    }
}

void Lexer::skip_whitespace() noexcept {
    // Поскольку у нас одна строка, любые пробельные символы (включая \r \n, если они затесались) просто пропускаем
    while (std::isspace(static_cast<unsigned char>(current_char()))) {
        advance();
    }
}

Token Lexer::make_token(TokenType type, size_t length) {
    Token token{type, source_.substr(position_, length), line_, column_};
    for (size_t i = 0; i < length; ++i) {
        advance();
    }
    return token;
}

Token Lexer::peek_token() {
    if (peeked_token_.has_value()) {
        return peeked_token_.value();
    }
    peeked_token_ = get_next_token();
    return peeked_token_.value();
}

Token Lexer::read_identifier() {
    size_t start_pos = position_;
    size_t start_col = column_;
    
    // Читаем пока идут буквы a-z, A-Z
    while (std::isalpha(static_cast<unsigned char>(current_char()))) {
        advance();
    }
    
    size_t length = position_ - start_pos;
    return Token{TokenType::Identifier, source_.substr(start_pos, length), line_, start_col};
}

Token Lexer::read_number() {
    size_t start_pos = position_;
    size_t start_col = column_;
    
    // Читаем пока идут цифры
    while (std::isdigit(static_cast<unsigned char>(current_char()))) {
        advance();
    }
    
    size_t length = position_ - start_pos;
    return Token{TokenType::Number, source_.substr(start_pos, length), line_, start_col};
}

Token Lexer::get_next_token() {
    // Если уже подсмотрели токен через peek_token, отдаем его и сбрасываем кэш
    if (peeked_token_.has_value()) {
        Token token = peeked_token_.value();
        peeked_token_.reset();
        return token;
    }

    skip_whitespace();

    if (is_buffer_end()) {
        return Token{TokenType::EndOfExpression, "", line_, column_};
    }

    char c = current_char();

    // Если это буква - парсим идентификатор (F, V, Type и т.д.)
    if (std::isalpha(static_cast<unsigned char>(c))) {
        return read_identifier();
    }

    // Если это цифра - парсим число
    if (std::isdigit(static_cast<unsigned char>(c))) {
        return read_number();
    }

    // Обработка одиночных спецсимволов
    switch (c) {
        case '*': return make_token(TokenType::Asterisk, 1);
        case '^': return make_token(TokenType::Caret, 1);
        case '_': return make_token(TokenType::Underscore, 1);
        case '{': return make_token(TokenType::LBrace, 1);
        case '}': return make_token(TokenType::RBrace, 1);
        case '(': return make_token(TokenType::LParen, 1);
        case ')': return make_token(TokenType::RParen, 1);
        case '<': return make_token(TokenType::LAngle, 1);
        case '>': return make_token(TokenType::RAngle, 1);
        case '/': return make_token(TokenType::Slash, 1);
        case '|': return make_token(TokenType::Pipe, 1);
        case '#': return make_token(TokenType::Hash, 1);
        case '-': return make_token(TokenType::Minus, 1);
        case '+': return make_token(TokenType::Plus, 1);
        case ',': return make_token(TokenType::Comma, 1);
        default:  return make_token(TokenType::Unknown, 1);
    }
}

} // namespace dg::io
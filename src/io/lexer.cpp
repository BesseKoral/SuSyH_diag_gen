#include "io/lexer.h"
#include <cctype> // Нужен для функции std::isspace

namespace dg::io {


Lexer::Lexer(std::string_view source_str) 
    : source(source_str), current_pos(0) {
}

bool Lexer::is_at_end() const {
    return current_pos >= source.length();
}

void Lexer::skip_whitespace() {
    while (!is_at_end() && std::isspace(static_cast<unsigned char>(source[current_pos]))) {
        current_pos++;
    }
}


Token Lexer::read_number() {
    size_t start_pos = current_pos;

    // Пока строка не закончилась и под курсором находится цифра...
    while (!is_at_end() && std::isdigit(static_cast<unsigned char>(source[current_pos]))) {
        current_pos++; // ...сдвигаем курсор вправо
    }

    std::string_view value = source.substr(start_pos, current_pos - start_pos);
    
    return {TokenType::NUMBER, value};
}

Token Lexer::read_identifier() {

    size_t start_pos = current_pos;

    // Идентификатор может состоять из букв и цифр (например, "F", "Yukawa", "K2")
    while (!is_at_end() && std::isalnum(static_cast<unsigned char>(source[current_pos]))) {
        current_pos++;
    }

    std::string_view value = source.substr(start_pos, current_pos - start_pos);
    
    return {TokenType::IDENTIFIER, value};
}

Token Lexer::next_token() {
    skip_whitespace();

    if (is_at_end()) {
        return {TokenType::END_OF_STRING, ""};
    }

    char c = source[current_pos];

    //Проверяем, не начинается ли слово (буква)
    if (std::isalpha(static_cast<unsigned char>(c))) {
        return read_identifier();
    }

    // Проверяем, не начинается ли число (цифра)
    if (std::isdigit(static_cast<unsigned char>(c))) {
        return read_number();
    }

    // Если это не буква и не цифра, значит это одиночный спецсимвол.
    std::string_view char_view = source.substr(current_pos, 1);
    current_pos++;

    // Распознаем, что это за спецсимвол
    switch (c) {
        case '*': return {TokenType::STAR, char_view};
        case '/': return {TokenType::SLASH, char_view};
        case '+': return {TokenType::PLUS, char_view};
        case '-': return {TokenType::MINUS, char_view};
        
        case '_': return {TokenType::UNDERSCORE, char_view};
        case '^': return {TokenType::CARET, char_view};
        
        case '{': return {TokenType::LBRACE, char_view};
        case '}': return {TokenType::RBRACE, char_view};
        case '(': return {TokenType::LPAREN, char_view};
        case ')': return {TokenType::RPAREN, char_view};
        
        case ':': return {TokenType::COLON, char_view};

        //если кол-во сопряжений поменяется, то новые символы вставлять СЮДА
        case '#':
        case '|':
            return {TokenType::CONJUGATION_MARK, char_view};

        default:
            throw ParseException(std::string("Лексическая ошибка: неизвестный символ '") + c + "'");
    }
}

Token Lexer::peek_token() {
    size_t saved_pos = current_pos;

    Token token = next_token();

    current_pos = saved_pos;

    return token;
}


void Lexer::expect(TokenType expected_type, const std::string& error_message) {

    Token token = next_token();

    if (token.type != expected_type) {
        throw ParseException(error_message + " (Получен токен другого типа)");
    }

}

Token Lexer::consume(TokenType expected_type, const std::string& error_message) {

    Token token = next_token();

    if (token.type != expected_type) {
        throw ParseException(error_message + " (Получен токен другого типа)");
    }

    return token;
}

} // namespace dg::io
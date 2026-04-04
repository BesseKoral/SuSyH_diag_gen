#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <stdexcept>

namespace dg::io {

// Перечисление всех возможных токенов в нашем синтаксисе
enum class TokenType {
    // 1. Базовые сущности
    IDENTIFIER,       // Имена: "F", "V", "y", "K2", "Yukawa"
    NUMBER,           // Целые положительные числа: 1, 4, 16, 2310

    // 2. Математика и связи
    STAR,             // '*' (Умножение / связь)
    SLASH,            // '/' (Деление / дроби)
    PLUS,             // '+' (Знак плюса - на будущее, хорошая практика)
    MINUS,            // '-' (Знак минуса)

    // 3. Индексы и модификаторы
    UNDERSCORE,       // '_' (Нижний индекс)
    CARET,            // '^' (Верхний индекс)
    CONJUGATION_MARK, // Символы сопряжения ('#' или '|')

    // 4. Скобки
    LBRACE,           // '{' (Для импульсов)
    RBRACE,           // '}'
    LPAREN,           // '(' (Для аргументов операторов, например D_1(...) )
    RPAREN,           // ')'

    // 5. Вспомогательные
    COLON,            // ':' (Если лексер читает заголовки вроде "Propagators:")
    END_OF_STRING     // Конец текущей строки
};

// Структура самого токена
struct Token {
    TokenType type;
    std::string_view value; // Ссылка на кусок исходной строки (для скорости)
};

// Исключение для ошибок синтаксиса
class ParseException : public std::runtime_error {
public:
    explicit ParseException(const std::string& message) : std::runtime_error(message) {}
};

// Сам Лексер
class Lexer {
private:
    std::string_view source; // Строка, которую мы сейчас парсим
    size_t current_pos;

    // Внутренние утилиты для чтения
    void skip_whitespace();
    Token read_number();
    Token read_identifier();

public:
    explicit Lexer(std::string_view source_str);

    // Возвращает следующий токен и сдвигает позицию
    Token next_token();

    // Возвращает следующий токен, НЕ сдвигая позицию (чтобы "подглядеть")
    Token peek_token();

    // Проверяет, достигли ли мы конца строки
    bool is_at_end() const;

    // Главный метод-охранник, о котором мы говорили
    void expect(TokenType expected_type, const std::string& error_message);
    
    // Вспомогательный метод: прочитать токен и убедиться, что это токен нужного типа
    Token consume(TokenType expected_type, const std::string& error_message);
};




} // namespace dg::io
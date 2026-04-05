#include <iostream>
#include <string>
#include "io/lexer.h"
#include "core/entities.h" // или где у тебя лежат классы

using namespace dg;

// Твой личный микро-тестер
void check_eq(const std::string& test_name, const std::string& expected, const std::string& actual) {
    if (expected == actual) {
        std::cout << "[ OK ] " << test_name << "\n";
    } else {
        std::cout << "[FAIL] " << test_name << "\n";
        std::cout << "       Ожидалось : " << expected << "\n";
        std::cout << "       Получилось: " << actual << "\n";
    }
}

// Тестируем Лексер (просто собираем типы токенов в строку)
void test_lexer() {
    std::string input = "-1/16 * F#_1";
    io::Lexer lexer(input);
    
    std::string result = "";
    while (!lexer.is_at_end()) {
        io::Token t = lexer.next_token();
        result += std::string(t.value) + "|"; 
    }
    
    check_eq("Lexer: Дробь и поле", "-|1|/|16|*|F|#|_|1|", result);
}

// Хардкорный тест Лексера на длинной физической строке
void test_lexer_hardcore() {
    std::string input = "1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}";
    io::Lexer lexer(input);
    
    std::string result = "";
    while (!lexer.is_at_end()) {
        io::Token t = lexer.next_token();
        result += std::string(t.value) + "|"; 
    }
    
    // Внимательно собранная ожидаемая строка:
    std::string expected = "1|/|12|*|i|*|e|^|2|*|f|^|1|^|2|^|3|*|f|^|3|^|4|^|5|*|C|||_|1|^|1|{|30|}|*|V|_|1|^|2|{|-|3|}|*|V|_|1|^|4|{|-|5|}|*|C|#|_|1|^|5|{|-|2|}|";
    
    check_eq("Lexer: Hardcore Theory String", expected, result);
}

// Утилита для перевода типа токена в читаемый текст
std::string token_type_to_string(io::TokenType type) {
    switch (type) {
        case io::TokenType::IDENTIFIER:       return "IDENTIFIER      ";
        case io::TokenType::NUMBER:           return "NUMBER          ";
        case io::TokenType::STAR:             return "STAR            ";
        case io::TokenType::SLASH:            return "SLASH           ";
        case io::TokenType::PLUS:             return "PLUS            ";
        case io::TokenType::MINUS:            return "MINUS           ";
        case io::TokenType::UNDERSCORE:       return "UNDERSCORE      ";
        case io::TokenType::CARET:            return "CARET           ";
        case io::TokenType::CONJUGATION_MARK: return "CONJUGATION_MARK";
        case io::TokenType::LBRACE:           return "LBRACE          ";
        case io::TokenType::RBRACE:           return "RBRACE          ";
        case io::TokenType::LPAREN:           return "LPAREN          ";
        case io::TokenType::RPAREN:           return "RPAREN          ";
        case io::TokenType::COLON:            return "COLON           ";
        case io::TokenType::END_OF_STRING:    return "END_OF_STRING   ";
        default:                              return "UNKNOWN         ";
    }
}

// Функция-рентген для визуального осмотра токенов
void dump_tokens(const std::string& input) {
    std::cout << "\n=== РЕНТГЕН ЛЕКСЕРА ===\n";
    std::cout << "Строка: " << input << "\n\n";
    
    io::Lexer lexer(input);
    while (!lexer.is_at_end()) {
        io::Token t = lexer.next_token();
        std::cout << "[" << token_type_to_string(t.type) << "] -> '" << t.value << "'\n";
    }
    std::cout << "=======================\n\n";
}

int main() {
    std::cout << "--- Запуск тестов ---\n";
    
    // Выведем токены на экран
    dump_tokens("1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}");

    
    std::cout << "--- Завершено ---\n";
    return 0;
}
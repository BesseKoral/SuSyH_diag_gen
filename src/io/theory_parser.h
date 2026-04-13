#pragma once

#include <string_view>
#include <memory>
#include <vector>
#include <string>

#include "lexer.h"
#include "../core/entities.h"
#include "../core/dictionaries.h"

namespace dg::io {

// ============================================================================
// EXPRESSION PARSER (Уровень 2: Парсинг одного математического выражения)
// ============================================================================
class ExpressionParser {
public:
    // Инициализируем парсер конкретной строкой. Лексер создается внутри.
    explicit ExpressionParser(std::string_view expression, size_t line_number = 1);

    // Главный метод: парсит всю строку до конца (EndOfExpression) и 
    // возвращает готовое AST-дерево (Expression)
    [[nodiscard]] dg::core::Expression parse_expression();

private:
    Lexer lexer_;

    // --- Вспомогательные методы управления лексером ---
    
    // Проверяет текущий токен. Если тип совпадает с ожидаемым - сдвигает лексер и возвращает токен.
    // Если нет - бросает std::runtime_error с понятным описанием (используя to_string).
    Token expect(TokenType type);
    
    // Мягкая проверка. Если следующий токен совпадает - проглатывает его и возвращает true.
    // Если нет - ничего не делает и возвращает false. Идеально для опциональных символов (например, ^).
    bool match(TokenType type);

    // Вспомогательный метод парсинга импульса внутри скобок, так как он встречается часто: {6}, {1^-2}
    [[nodiscard]] int parse_momentum_block();

    // --- Методы-Диспетчеры и Парсеры компонентов ---

    // Читает следующий токен и решает, в какой из методов parse_... передать управление,
    // опираясь на dg::core::dict
    [[nodiscard]] std::unique_ptr<dg::core::Component> parse_component();

    // Парсеры конкретных сущностей
    [[nodiscard]] std::unique_ptr<dg::core::NumericConstant> parse_numeric_constant();
    [[nodiscard]] std::unique_ptr<dg::core::ComplexConstant> parse_complex_constant();
    
    // Эти методы принимают Identifier, так как parse_component() его уже "проглотил" для проверки
    [[nodiscard]] std::unique_ptr<dg::core::Constant> parse_constant(const Token& id_token);
    [[nodiscard]] std::unique_ptr<dg::core::Generator> parse_generator(const Token& id_token);
    [[nodiscard]] std::unique_ptr<dg::core::ReservedConstant> parse_reserved_constant(const Token& id_token);
    [[nodiscard]] std::unique_ptr<dg::core::Momentum> parse_momentum(const Token& id_token);
    [[nodiscard]] std::unique_ptr<dg::core::DeltaFunction> parse_delta_function(const Token& id_token);
    [[nodiscard]] std::unique_ptr<dg::core::Field> parse_field(const Token& id_token);
    [[nodiscard]] std::unique_ptr<dg::core::Operator> parse_operator(const Token& id_token);

    // Парсинг математики внутри сложных констант < ... >
    [[nodiscard]] std::vector<dg::core::MathToken> parse_math_tokens_until(TokenType end_token);
};

// ============================================================================
// THEORY PARSER (Уровень 1: Парсинг структуры файла)
// ============================================================================
class TheoryParser {
public:
    explicit TheoryParser(std::string_view file_content);

    // Главный метод: разбивает файл на секции, вызывает ExpressionParser 
    // для каждой математической строки и собирает объект Theory
    [[nodiscard]] dg::core::Theory parse();

private:
    std::string_view content_;
    
    // Вспомогательная структура для удобного хранения разбитого на строки файла
    struct Line {
        std::string_view text;
        size_t number;
    };
    std::vector<Line> lines_;

    // Метод для первичной нарезки сырого текста на строки с удалением пробелов по краям
    void split_into_lines();

    // Методы парсинга конкретных блоков файла
    void parse_type_section(dg::core::Theory& theory, size_t& current_idx);
    void parse_filter_section(dg::core::Theory& theory, size_t& current_idx, bool is_filter_h);
    void parse_options_section(dg::core::Theory& theory, size_t& current_idx);
    void parse_loops_section(dg::core::Theory& theory, size_t& current_idx);
    void parse_order_section(dg::core::Theory& theory, size_t& current_idx);
    void parse_propagators_section(dg::core::Theory& theory, size_t& current_idx);
    void parse_vertexes_section(dg::core::Theory& theory, size_t& current_idx);
};

} // namespace dg::io
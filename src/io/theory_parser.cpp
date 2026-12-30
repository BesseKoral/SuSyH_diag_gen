#include "theory_parser.h"
#include <limits>
#include <stdexcept>
#include <iostream>

namespace dg::io {

// ============================================================================
// УРОВЕНЬ 2: EXPRESSION PARSER (Сборка AST-дерева)
// ============================================================================

ExpressionParser::ExpressionParser(std::string_view expression, size_t line_number)
    : lexer_(expression, line_number) {}

Token ExpressionParser::expect(TokenType type) {
    Token t = lexer_.get_next_token();
    if (!t.is(type)) {
        throw std::runtime_error("Синтаксическая ошибка (строка " + std::to_string(t.line) + 
                                 ", колонка " + std::to_string(t.column) + "): ожидался " + 
                                 to_string(type) + ", а получен " + to_string(t.type) + 
                                 " ('" + std::string(t.value) + "')");
    }
    return t;
}

bool ExpressionParser::match(TokenType type) {
    if (lexer_.peek_token().is(type)) {
        lexer_.get_next_token();
        return true;
    }
    return false;
}

int ExpressionParser::parse_momentum_block() {
    expect(TokenType::LBrace);
    int sign = 1;
    if (match(TokenType::Minus)) sign = -1;
    else if (match(TokenType::Plus)) sign = 1;
    
    int val = std::stoi(std::string(expect(TokenType::Number).value));
    expect(TokenType::RBrace);
    return sign * val;
}

dg::core::Expression ExpressionParser::parse_expression() {
    dg::core::Expression expr;

    if (lexer_.peek_token().is(TokenType::EndOfExpression)) {
        const Token t = lexer_.peek_token();
        throw std::runtime_error("Синтаксическая ошибка (строка " + std::to_string(t.line) +
                                 "): пустое математическое выражение");
    }

    expr.add_component(parse_component());

    while (!lexer_.peek_token().is(TokenType::EndOfExpression)) {
        expect(TokenType::Asterisk);
        if (lexer_.peek_token().is(TokenType::EndOfExpression)) {
            const Token t = lexer_.peek_token();
            throw std::runtime_error("Синтаксическая ошибка (строка " + std::to_string(t.line) +
                                     ", колонка " + std::to_string(t.column) +
                                     "): висящий оператор '*' в конце выражения");
        }
        expr.add_component(parse_component());
    }
    
    return expr;
}

std::unique_ptr<dg::core::Component> ExpressionParser::parse_component() {
    Token next = lexer_.peek_token();
    
    // 1. Численные константы и дроби (начинаются с цифры или знака)
    if (next.is(TokenType::Number) || next.is(TokenType::Minus) || next.is(TokenType::Plus)) {
        return parse_numeric_constant();
    }
    
    // 2. Сложные константы < ... >
    if (next.is(TokenType::LAngle)) {
        return parse_complex_constant();
    }
    
    // 3. Идентификаторы (Поля, операторы, константы и т.д.)
    if (next.is(TokenType::Identifier)) {
        Token id_token = lexer_.get_next_token();
        std::string_view val = id_token.value;
        
        if (dg::core::dict::OperatorTraits::is_known(val)) return parse_operator(id_token);
        if (dg::core::dict::ParticleTraits::is_known(val)) return parse_field(id_token);
        if (dg::core::dict::GeneratorTraits::is_known(val)) return parse_generator(id_token);
        if (dg::core::dict::KinematicTraits::is_momentum(val)) return parse_momentum(id_token);
        if (dg::core::dict::KinematicTraits::is_delta_function(val)) return parse_delta_function(id_token);
        if (dg::core::dict::ConstantTraits::is_reserved(val)) return parse_reserved_constant(id_token);
        if (dg::core::dict::ConstantTraits::is_classic(val)) return parse_constant(id_token);
        
        throw std::runtime_error("Неизвестный идентификатор: " + std::string(val));
    }
    
    throw std::runtime_error("Неожиданный токен при парсинге компонента: " + to_string(next.type));
}

std::unique_ptr<dg::core::NumericConstant> ExpressionParser::parse_numeric_constant() {
    std::int64_t sign = 1;
    if (match(TokenType::Minus)) sign = -1;
    else if (match(TokenType::Plus)) sign = 1;

    std::int64_t numerator = sign * std::stoll(std::string(expect(TokenType::Number).value));
    std::int64_t denominator = 1;

    if (match(TokenType::Slash)) {
        denominator = std::stoll(std::string(expect(TokenType::Number).value));
    }

    return std::make_unique<dg::core::NumericConstant>(numerator, denominator);
}

std::unique_ptr<dg::core::ComplexConstant> ExpressionParser::parse_complex_constant() {
    expect(TokenType::LAngle);
    auto num = parse_math_tokens_until(TokenType::RAngle);
    expect(TokenType::RAngle);
    
    std::optional<std::vector<dg::core::MathToken>> den = std::nullopt;
    if (match(TokenType::Slash)) {
        expect(TokenType::LAngle);
        den = parse_math_tokens_until(TokenType::RAngle);
        expect(TokenType::RAngle);
    }
    
    return std::make_unique<dg::core::ComplexConstant>(std::move(num), std::move(den));
}

std::vector<dg::core::MathToken> ExpressionParser::parse_math_tokens_until(TokenType end_token) {
    std::vector<dg::core::MathToken> tokens;
    while (!lexer_.peek_token().is(end_token) && !lexer_.is_end()) {
        Token t = lexer_.peek_token();
        if (t.is(TokenType::Plus) || t.is(TokenType::Minus) || 
            t.is(TokenType::Asterisk) || t.is(TokenType::Slash) ||
            t.is(TokenType::LParen) || t.is(TokenType::RParen)) {
            tokens.emplace_back(t.value[0]);
            lexer_.get_next_token();
        } else {
            tokens.emplace_back(parse_component());
        }
    }
    return tokens;
}

std::unique_ptr<dg::core::Field> ExpressionParser::parse_field(const Token& id_token) {
    std::string letter = std::string(id_token.value);

    // 1. Номер поля (например, F1, F2, jc1) — только при строгом примыкании без пробела
    int number = 0;
    const Token next = lexer_.peek_token();
    if (next.is(TokenType::Number) && next.column == id_token.column + id_token.value.size()) {
        const Token num_token = lexer_.get_next_token();
        const std::string num_str(num_token.value);
        size_t consumed = 0;
        long long parsed_num = 0;
        try {
            parsed_num = std::stoll(num_str, &consumed, 10);
        } catch (const std::exception&) {
            throw std::runtime_error("Синтаксическая ошибка (строка " + std::to_string(num_token.line) +
                                     ", колонка " + std::to_string(num_token.column) +
                                     "): некорректный номер поля '" + letter + num_str + "'");
        }
        if (consumed != num_str.size() ||
            parsed_num > static_cast<long long>(std::numeric_limits<int>::max())) {
            throw std::runtime_error("Синтаксическая ошибка (строка " + std::to_string(num_token.line) +
                                     ", колонка " + std::to_string(num_token.column) +
                                     "): номер поля '" + letter + num_str + "' выходит за пределы int");
        }
        if (parsed_num <= 0) {
            throw std::runtime_error("Синтаксическая ошибка (строка " + std::to_string(num_token.line) +
                                     ", колонка " + std::to_string(num_token.column) +
                                     "): нулевой номер поля '" + letter + num_str +
                                     "' не поддерживается (допустимы номера 1..INT_MAX)");
        }
        number = static_cast<int>(parsed_num);
    }

    // 2. Сопряжения
    std::vector<char> conjs;
    while (lexer_.peek_token().is(TokenType::Hash) || lexer_.peek_token().is(TokenType::Pipe)) {
        conjs.push_back(lexer_.get_next_token().value[0]);
    }
    
    // 3. Точка (всегда идет первым подчеркиванием)
    int point = 0;
    if (match(TokenType::Underscore)) {
        point = std::stoi(std::string(expect(TokenType::Number).value));
    }
    
    // 4. Калибровочный индекс (может быть верхним ^ или нижним вторым _)
    int gauge_idx = 0;
    bool is_gauge_up = true;
    if (match(TokenType::Caret)) {
        gauge_idx = std::stoi(std::string(expect(TokenType::Number).value));
        is_gauge_up = true;
    } else if (match(TokenType::Underscore)) {
        gauge_idx = std::stoi(std::string(expect(TokenType::Number).value));
        is_gauge_up = false;
    }
    
    // 5. Импульс
    int momentum = 0;
    if (lexer_.peek_token().is(TokenType::LBrace)) {
        momentum = parse_momentum_block();
    }
    
    return std::make_unique<dg::core::Field>(
        letter, number, conjs, point, gauge_idx, momentum, std::nullopt, is_gauge_up
    );
}

std::unique_ptr<dg::core::Operator> ExpressionParser::parse_operator(const Token& id_token) {
    std::string letter = std::string(id_token.value);
    
    std::vector<char> conjs;
    while (lexer_.peek_token().is(TokenType::Hash) || lexer_.peek_token().is(TokenType::Pipe)) {
        conjs.push_back(lexer_.get_next_token().value[0]);
    }
    
    int point = 0;
    if (match(TokenType::Underscore)) {
        point = std::stoi(std::string(expect(TokenType::Number).value));
    }
    
    std::optional<int> sp_down, sp_up;
    if (match(TokenType::LBrace)) {
        bool parsed_any = false;
        while (lexer_.peek_token().is(TokenType::Underscore) ||
               lexer_.peek_token().is(TokenType::Caret)) {
            if (match(TokenType::Underscore)) {
                if (sp_down.has_value()) {
                    throw std::runtime_error("Синтаксическая ошибка (строка " +
                                             std::to_string(id_token.line) +
                                             "): дублирующийся нижний спинорный индекс в операторе D");
                }
                sp_down = std::stoi(std::string(expect(TokenType::Number).value));
                parsed_any = true;
            } else if (match(TokenType::Caret)) {
                if (sp_up.has_value()) {
                    throw std::runtime_error("Синтаксическая ошибка (строка " +
                                             std::to_string(id_token.line) +
                                             "): дублирующийся верхний спинорный индекс в операторе D");
                }
                sp_up = std::stoi(std::string(expect(TokenType::Number).value));
                parsed_any = true;
            }
        }
        if (!parsed_any) {
            throw std::runtime_error("Синтаксическая ошибка (строка " +
                                     std::to_string(id_token.line) +
                                     "): пустые фигурные скобки спинорных индексов у оператора D");
        }
        expect(TokenType::RBrace);
    }
    
    expect(TokenType::LParen);
    auto arg = parse_component();
    expect(TokenType::RParen);
    
    return std::make_unique<dg::core::Operator>(letter, conjs, point, sp_down, sp_up, std::move(arg));
}

std::unique_ptr<dg::core::Generator> ExpressionParser::parse_generator(const Token& id_token) {
    char letter = id_token.value[0];
    
    std::vector<char> conjs;
    while (lexer_.peek_token().is(TokenType::Hash) || lexer_.peek_token().is(TokenType::Pipe)) {
        conjs.push_back(lexer_.get_next_token().value[0]);
    }
    
    // Единый массив индексов
    std::vector<dg::core::GeneratorIndex> indices;
    
    while (lexer_.peek_token().is(TokenType::Caret) || lexer_.peek_token().is(TokenType::Underscore)) {
        if (match(TokenType::Caret)) {
            int val = std::stoi(std::string(expect(TokenType::Number).value));
            indices.push_back({val, true}); // true = верхний
        } else if (match(TokenType::Underscore)) {
            int val = std::stoi(std::string(expect(TokenType::Number).value));
            indices.push_back({val, false}); // false = нижний
        }
    }
    
    return std::make_unique<dg::core::Generator>(letter, conjs, indices);
}

std::unique_ptr<dg::core::Constant> ExpressionParser::parse_constant(const Token& id_token) {
    char letter = id_token.value[0];
    int power = 1;
    
    if (match(TokenType::Caret)) {
        int sign = 1;
        if (match(TokenType::Minus)) sign = -1;
        else if (match(TokenType::Plus)) sign = 1;
        power = sign * std::stoi(std::string(expect(TokenType::Number).value));
    }
    
    return std::make_unique<dg::core::Constant>(letter, power);
}

std::unique_ptr<dg::core::ReservedConstant> ExpressionParser::parse_reserved_constant(const Token& id_token) {
    char letter = id_token.value[0];
    int number = 0;
    
    if (lexer_.peek_token().is(TokenType::Number)) {
        number = std::stoi(std::string(lexer_.get_next_token().value));
    }
    
    int power = 1;
    if (match(TokenType::Caret)) {
        int psign = 1;
        if (match(TokenType::Minus)) psign = -1;
        else if (match(TokenType::Plus)) psign = 1;
        power = psign * std::stoi(std::string(expect(TokenType::Number).value));
    }
    
    int momentum = 0;
    if (lexer_.peek_token().is(TokenType::LBrace)) {
        expect(TokenType::LBrace);
        if (!match(TokenType::RBrace)) {
            int msign = 1;
            if (match(TokenType::Minus)) msign = -1;
            else if (match(TokenType::Plus)) msign = 1;
            momentum = msign * std::stoi(std::string(expect(TokenType::Number).value));
            expect(TokenType::RBrace);
        }
    }
    
    return std::make_unique<dg::core::ReservedConstant>(letter, number, momentum, power);
}

std::unique_ptr<dg::core::Momentum> ExpressionParser::parse_momentum(const Token& id_token) {
    char letter = id_token.value[0];
    
    expect(TokenType::LBrace);
    int sign = 1;
    if (match(TokenType::Minus)) sign = -1;
    else if (match(TokenType::Plus)) sign = 1;
    
    int mom = std::stoi(std::string(expect(TokenType::Number).value)) * sign;
    
    int power = 1;
    if (match(TokenType::Caret)) {
        int psign = 1;
        if (match(TokenType::Minus)) psign = -1;
        else if (match(TokenType::Plus)) psign = 1;
        power = std::stoi(std::string(expect(TokenType::Number).value)) * psign;
    }
    expect(TokenType::RBrace);
    
    return std::make_unique<dg::core::Momentum>(letter, mom, power);
}

std::unique_ptr<dg::core::DeltaFunction> ExpressionParser::parse_delta_function(const Token& id_token) {
    char letter = id_token.value[0];
    
    expect(TokenType::Underscore);
    int mom = parse_momentum_block();
    
    expect(TokenType::LBrace);
    const Token first_num = expect(TokenType::Number);
    int p1 = 0;
    int p2 = 0;
    if (match(TokenType::Comma)) {
        p1 = std::stoi(std::string(first_num.value));
        p2 = std::stoi(std::string(expect(TokenType::Number).value));
    } else {
        if (first_num.value.length() != 2) {
            throw std::runtime_error(
                "Синтаксическая ошибка (строка " + std::to_string(first_num.line) +
                "): аргумент дельта-функции без запятой должен состоять строго из 2 цифр (например {12}), либо используйте {p1,p2}"
            );
        }
        p1 = first_num.value[0] - '0';
        p2 = first_num.value[1] - '0';
    }
    expect(TokenType::RBrace);
    
    return std::make_unique<dg::core::DeltaFunction>(letter, mom, p1, p2);
}

// ============================================================================
// УРОВЕНЬ 1: THEORY PARSER (Структурный разбор файла)
// ============================================================================

TheoryParser::TheoryParser(std::string_view file_content) : content_(file_content) {
    split_into_lines();
}

void TheoryParser::split_into_lines() {
    size_t start = 0;
    size_t line_num = 1;
    
    while (start < content_.length()) {
        size_t end = content_.find('\n', start);
        if (end == std::string_view::npos) end = content_.length();
        
        std::string_view line = content_.substr(start, end - start);
        
        // Удаляем пробелы по краям
        auto first = line.find_first_not_of(" \r\t");
        if (first != std::string_view::npos) {
            auto last = line.find_last_not_of(" \r\t");
            lines_.push_back({line.substr(first, last - first + 1), line_num});
        }
        
        start = end + 1;
        line_num++;
    }
}

// Вспомогательная функция для проверки, является ли строка заголовком новой секции
static bool is_section_header(std::string_view text) {
    return text == "Type:" || text == "FilterS:" || text == "FilterH:" || 
           text == "Option:" || text == "Loops:" || text == "Order:" || 
           text == "Propagators:" || text == "Vertexes:";
}

static int parse_strict_non_negative_int(std::string_view text, size_t line_num, std::string_view section_name) {
    const std::string str(text);
    size_t consumed = 0;
    long long val = -1;
    try {
        val = std::stoll(str, &consumed, 10);
    } catch (const std::exception&) {
        throw std::runtime_error("Ошибка секции " + std::string(section_name) +
                                 " (строка " + std::to_string(line_num) +
                                 "): ожидалось неотрицательное целое число, получено '" + str + "'");
    }
    if (consumed != str.size() || val < 0 || val > static_cast<long long>(std::numeric_limits<int>::max())) {
        throw std::runtime_error("Ошибка секции " + std::string(section_name) +
                                 " (строка " + std::to_string(line_num) +
                                 "): некорректное неотрицательное целое значение '" + str + "'");
    }
    return static_cast<int>(val);
}

dg::core::Theory TheoryParser::parse() {
    if (lines_.empty()) {
        throw std::runtime_error("TheoryParser: входное описание теории пусто");
    }

    dg::core::Theory theory;
    bool seen_type = false;
    bool seen_filter_s = false;
    bool seen_filter_h = false;
    bool seen_option = false;
    bool seen_loops = false;
    bool seen_order = false;
    bool seen_propagators = false;
    bool seen_vertexes = false;

    size_t i = 0;
    while (i < lines_.size()) {
        const std::string_view text = lines_[i].text;
        const size_t line_num = lines_[i].number;

        if (text == "Type:") {
            if (seen_type) throw std::runtime_error("Дублирующаяся секция Type: (строка " + std::to_string(line_num) + ")");
            seen_type = true;
            ++i;
            parse_type_section(theory, i);
        } else if (text == "FilterS:") {
            if (seen_filter_s) throw std::runtime_error("Дублирующаяся секция FilterS: (строка " + std::to_string(line_num) + ")");
            if (seen_filter_h) throw std::runtime_error("Секции FilterS: и FilterH: взаимоисключающие (строка " + std::to_string(line_num) + ")");
            seen_filter_s = true;
            ++i;
            parse_filter_section(theory, i, false);
        } else if (text == "FilterH:") {
            if (seen_filter_h) throw std::runtime_error("Дублирующаяся секция FilterH: (строка " + std::to_string(line_num) + ")");
            if (seen_filter_s) throw std::runtime_error("Секции FilterS: и FilterH: взаимоисключающие (строка " + std::to_string(line_num) + ")");
            seen_filter_h = true;
            ++i;
            parse_filter_section(theory, i, true);
        } else if (text == "Option:") {
            if (seen_option) throw std::runtime_error("Дублирующаяся секция Option: (строка " + std::to_string(line_num) + ")");
            seen_option = true;
            ++i;
            parse_options_section(theory, i);
        } else if (text == "Loops:") {
            if (seen_loops) throw std::runtime_error("Дублирующаяся секция Loops: (строка " + std::to_string(line_num) + ")");
            seen_loops = true;
            ++i;
            parse_loops_section(theory, i);
        } else if (text == "Order:") {
            if (seen_order) throw std::runtime_error("Дублирующаяся секция Order: (строка " + std::to_string(line_num) + ")");
            seen_order = true;
            ++i;
            parse_order_section(theory, i);
        } else if (text == "Propagators:") {
            if (seen_propagators) throw std::runtime_error("Дублирующаяся секция Propagators: (строка " + std::to_string(line_num) + ")");
            seen_propagators = true;
            ++i;
            parse_propagators_section(theory, i);
        } else if (text == "Vertexes:") {
            if (seen_vertexes) throw std::runtime_error("Дублирующаяся секция Vertexes: (строка " + std::to_string(line_num) + ")");
            seen_vertexes = true;
            ++i;
            parse_vertexes_section(theory, i);
        } else {
            throw std::runtime_error("TheoryParser (строка " + std::to_string(line_num) +
                                     "): неизвестный заголовок секции или лишняя строка '" +
                                     std::string(text) + "'");
        }
    }

    if (!seen_type || theory.type.get_components().empty()) {
        throw std::runtime_error("TheoryParser: отсутствует или пуста обязательная секция Type:");
    }
    if (!seen_loops) {
        throw std::runtime_error("TheoryParser: отсутствует обязательная секция Loops:");
    }
    if (!seen_propagators || theory.propagators.empty()) {
        throw std::runtime_error("TheoryParser: отсутствует или пуста обязательная секция Propagators:");
    }
    if (!seen_vertexes || theory.vertexes.empty()) {
        throw std::runtime_error("TheoryParser: отсутствует или пуста обязательная секция Vertexes:");
    }

    return theory;
}

void TheoryParser::parse_type_section(dg::core::Theory& theory, size_t& current_idx) {
    if (current_idx >= lines_.size() || is_section_header(lines_[current_idx].text)) {
        throw std::runtime_error("TheoryParser: секция Type: должна содержать строку внешних полей");
    }
    ExpressionParser parser(lines_[current_idx].text, lines_[current_idx].number);
    theory.type = parser.parse_expression();
    current_idx++;
}

void TheoryParser::parse_filter_section(dg::core::Theory& theory, size_t& current_idx, bool is_filter_h) {
    std::vector<std::string> raw_lines;
    std::optional<size_t> first_line_num;
    while (current_idx < lines_.size() && !is_section_header(lines_[current_idx].text)) {
        if (!first_line_num.has_value()) {
            first_line_num = lines_[current_idx].number;
        }
        raw_lines.emplace_back(lines_[current_idx].text);
        current_idx++;
    }

    if (is_filter_h) {
        theory.raw_filter_h = raw_lines;
    } else {
        theory.raw_filter_s = raw_lines;
    }

    // Если фильтр состоит из одной чистой строки FOCGMD — заполняем также AST-представление;
    // если хост-программа использует расширенный синтаксис фильтра (например '...*V_6^1{-5}3'),
    // сохраняем сырые строки без ошибки разбора.
    if (raw_lines.size() == 1 && first_line_num.has_value()) {
        try {
            ExpressionParser parser(raw_lines.front(), *first_line_num);
            dg::core::Expression parsed = parser.parse_expression();
            if (is_filter_h) {
                theory.filter_h = std::move(parsed);
            } else {
                theory.filter_s = std::move(parsed);
            }
        } catch (const std::exception&) {
            // Транзитный фильтр хост-программы не обязан подчиняться строгой грамматике вершин
        }
    }
}

void TheoryParser::parse_options_section(dg::core::Theory& theory, size_t& current_idx) {
    while (current_idx < lines_.size() && !is_section_header(lines_[current_idx].text)) {
        theory.options.emplace_back(lines_[current_idx].text);
        current_idx++;
    }
}

void TheoryParser::parse_loops_section(dg::core::Theory& theory, size_t& current_idx) {
    if (current_idx >= lines_.size() || is_section_header(lines_[current_idx].text)) {
        throw std::runtime_error("TheoryParser: секция Loops: должна содержать число петель");
    }
    theory.loops = parse_strict_non_negative_int(lines_[current_idx].text, lines_[current_idx].number, "Loops:");
    current_idx++;
}

void TheoryParser::parse_order_section(dg::core::Theory& theory, size_t& current_idx) {
    if (current_idx >= lines_.size() || is_section_header(lines_[current_idx].text)) {
        throw std::runtime_error("TheoryParser: секция Order: должна содержать целое число порядка");
    }
    theory.order = parse_strict_non_negative_int(lines_[current_idx].text, lines_[current_idx].number, "Order:");
    theory.has_order = true;
    current_idx++;
}

void TheoryParser::parse_propagators_section(dg::core::Theory& theory, size_t& current_idx) {
    while (current_idx < lines_.size() && !is_section_header(lines_[current_idx].text)) {
        // Пропагатор всегда занимает строго 2 строки (поля + аналитическая часть)
        if (current_idx + 1 >= lines_.size() || is_section_header(lines_[current_idx + 1].text)) {
            throw std::runtime_error("TheoryParser (строка " + std::to_string(lines_[current_idx].number) +
                                     "): нечетное число строк в секции Propagators: (отсутствует аналитическая часть пропагатора)");
        }
        
        dg::core::Propagator prop;
        
        ExpressionParser field_parser(lines_[current_idx].text, lines_[current_idx].number);
        prop.fields = field_parser.parse_expression();
        
        ExpressionParser analytic_parser(lines_[current_idx + 1].text, lines_[current_idx + 1].number);
        prop.analytical_part = analytic_parser.parse_expression();
        
        theory.propagators.push_back(std::move(prop));
        current_idx += 2;
    }
}

void TheoryParser::parse_vertexes_section(dg::core::Theory& theory, size_t& current_idx) {
    while (current_idx < lines_.size() && !is_section_header(lines_[current_idx].text)) {
        ExpressionParser parser(lines_[current_idx].text, lines_[current_idx].number);
        
        dg::core::Vertex vertex;
        vertex.content = parser.parse_expression();
        theory.vertexes.push_back(std::move(vertex));
        
        current_idx++;
    }
}

} // namespace dg::io
#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <unordered_map>
#include "core/entities.h"
#include "io/lexer.h"

namespace dg::io {

/*
 * Класс TheoryParser отвечает за чтение файла theory.txt и построение AST-дерева.
 */
class TheoryParser {
public:
    // Главная точка входа. 
    [[nodiscard]] static dg::core::Theory parse_file(const std::string& filepath);

private:
    static const std::unordered_map<std::string, dg::core::TermCategory> letter_dispatcher;
    
    // Каждый метод получает ссылку на итератор, который он ПЕРЕДВИГАЕТ по мере чтения.
    
    // Парсит "Type:" и следующую за ним строку в объект ProcessType
    static void parse_type_block(std::vector<std::string>::const_iterator& it, 
                                 const std::vector<std::string>::const_iterator& end, 
                                 dg::core::Theory& theory);

    // Парсит "Option:" и все последующие строки до следующего заголовка
    static void parse_options_block(std::vector<std::string>::const_iterator& it, 
                                    const std::vector<std::string>::const_iterator& end, 
                                    dg::core::Theory& theory);

    // Парсит "Loops:" и "Order:" (можно сделать два метода или один общий для числовых параметров)
    static void parse_numeric_block(std::vector<std::string>::const_iterator& it, 
                                    dg::core::Theory& theory, 
                                    const std::string& block_name);

    // Парсит "FilterS:" и "FilterH:" (просто сохраняет как строки)
    static void parse_filters_block(std::vector<std::string>::const_iterator& it, 
                                    dg::core::Theory& theory, 
                                    const std::string& block_name);

    // Сложный блок: по две строки на каждый пропагатор
    static void parse_propagators_block(std::vector<std::string>::const_iterator& it, 
                                        const std::vector<std::string>::const_iterator& end, 
                                        dg::core::Theory& theory);

    // Сложный блок: по одной строке на каждую вершину
    static void parse_vertexes_block(std::vector<std::string>::const_iterator& it, 
                                     const std::vector<std::string>::const_iterator& end, 
                                     dg::core::Theory& theory);

    // ========================================================================
    // МЕТОДЫ ПАРСИНГА ПРЕДЛОЖЕНИЙ (SENTENCE)
    // ========================================================================

    // Разбивает поток токенов на отдельные члены и собирает Sentence.
    [[nodiscard]] static dg::core::Sentence parse_sentence(Lexer& lexer);

    // ========================================================================
    // МЕТОДЫ ПАРСИНГА ОТДЕЛЬНЫХ ЧЛЕНОВ (TERM)
    // ========================================================================

    // Универсальный парсер члена. Извлекает первую букву, обsращается 
    // к letter_dispatcher и вызывает один из узкоспециализированных методов ниже.
    [[nodiscard]] static std::shared_ptr<dg::core::FocgmTerm> parse_term(Lexer& lexer);

    // Фабричные методы сборки конкретных объектов.
    // Получают ссылку на Lexer и имя (букву), которую parse_term уже прочитал.
    [[nodiscard]] static std::shared_ptr<dg::core::FieldTerm> parse_field(
        Lexer& lexer, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::GeneratorTerm> parse_generator(
        Lexer& lexer, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::ConstantTerm> parse_constant(
        Lexer& lexer, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::OperatorTerm> parse_operator(
        Lexer& lexer, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::MomentumTerm> parse_momentum(
        Lexer& lexer, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::DeltaFunctionTerm> parse_delta(
        Lexer& lexer, const std::string& letter);

};

} // namespace dg::io
#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <unordered_map>
#include "core/entities.h"

namespace dg::io {

/*
 * Класс TheoryParser отвечает за чтение файла theory.txt и построение AST-дерева.
 * * В целях безопасности и инкапсуляции класс спроектирован так, чтобы его 
 * методы парсинга строк были скрыты, а наружу торчал только один статический 
 * метод, возвращающий готовую теорию.
 */
class TheoryParser {
public:
    // Главная точка входа. 
    // [[nodiscard]] гарантирует, что мы не потеряем созданный объект Theory.
    [[nodiscard]] static dg::core::Theory parse_file(const std::string& filepath);

private:
    static const std::unordered_map<std::string, dg::core::TermCategory> letter_dispatcher;

    // ========================================================================
    // МЕТОДЫ ЧТЕНИЯ БЛОКОВ ФАЙЛА
    // ========================================================================
    
    // Вспомогательные методы для парсинга конкретных секций из набора строк.
    // Передаем итераторы, чтобы двигаться по файлу "сверху вниз".
    static void parse_propagators_block(std::vector<std::string>::const_iterator& current_line, 
                                        const std::vector<std::string>::const_iterator& end_of_file, 
                                        dg::core::Theory& theory);

    static void parse_vertexes_block(std::vector<std::string>::const_iterator& current_line, 
                                     const std::vector<std::string>::const_iterator& end_of_file, 
                                     dg::core::Theory& theory);

    // ========================================================================
    // МЕТОДЫ ПАРСИНГА ПРЕДЛОЖЕНИЙ (SENTENCE)
    // ========================================================================

    // Разбивает строку вида "A*B*C" на отдельные члены и собирает Sentence.
    // Используем std::string_view для работы без лишних копирований строк.
    [[nodiscard]] static dg::core::Sentence parse_sentence(std::string_view sentence_str);

    // ========================================================================
    // МЕТОДЫ ПАРСИНГА ОТДЕЛЬНЫХ ЧЛЕНОВ (TERM)
    // ========================================================================

    // Универсальный парсер члена. Извлекает первую букву, обращается 
    // к letter_dispatcher и вызывает один из узкоспециализированных методов ниже.
    [[nodiscard]] static std::shared_ptr<dg::core::FocgmTerm> parse_term(std::string_view term_str);

    // Извлекает базовую "букву" (учитывая, что она может состоять из нескольких символов)
    [[nodiscard]] static std::string extract_letter(std::string_view term_str);

    // Фабричные методы сборки конкретных объектов.
    // Получают саму строку и уже выделенную букву (чтобы не парсить ее дважды).
    [[nodiscard]] static std::shared_ptr<dg::core::FieldTerm> parse_field(
        std::string_view term_str, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::GeneratorTerm> parse_generator(
        std::string_view term_str, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::ConstantTerm> parse_constant(
        std::string_view term_str, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::OperatorTerm> parse_operator(
        std::string_view term_str, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::MomentumTerm> parse_momentum(
        std::string_view term_str, const std::string& letter);

    [[nodiscard]] static std::shared_ptr<dg::core::DeltaFunctionTerm> parse_delta(
        std::string_view term_str, const std::string& letter);

    // ========================================================================
    // ВСПОМОГАТЕЛЬНЫЕ УТИЛИТЫ СИНТАКСИЧЕСКОГО АНАЛИЗА
    // ========================================================================
    
    // Вспомогательные функции для извлечения подстрок по правилам из пункта 1.3
    // Например, извлечь всё, что находится между фигурными скобками {}
    [[nodiscard]] static std::string_view extract_between(std::string_view str, char open_char, char close_char);

    // Парсинг числового значения с обработкой возможных знаков (например, -1/4)
    [[nodiscard]] static int parse_integer(std::string_view num_str);
};

} // namespace dg::io
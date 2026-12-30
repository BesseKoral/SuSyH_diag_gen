#pragma once

#include <string>
#include <vector>
#include <string_view>
#include "../core/entities.h"

namespace dg::io {

/**
 * @brief QgrafVoidDiagram — контейнер для хранения топологического "скелета" диаграммы.
 * * На данном этапе диаграмма представлена только набором вершин без аналитики.
 * Каждая вершина (Expression) содержит только объекты Field, в которых установлены:
 * - Letter (базовое имя поля, например, "F")
 * - Conjugations (сопряжения, восстановленные из имен Qgraf, например, '#')
 * - qgraf_id (индекс линии из скобок Qgraf, например, 2 или -1)
 * Остальные параметры полей (импульсы, точки) на этом этапе остаются неопределенными.
 */
struct QgrafVoidDiagram {
    std::string name;                                  // Идентификатор диаграммы (например, "d1")
    core::NumericConstant symmetry_factor{1, 1};       // Коэффициент симметрии (1, 1/2, -1 и т.д.)
    std::vector<core::Expression> vertices;           // Список вершин диаграммы
};

/**
 * @brief QgrafParser — класс для обработки выходного файла Qgraf (output.txt).
 * * Реализует поиск блоков диаграмм, чтение симметрийных множителей и разбор 
 * строк вершин (*vx), включая обратную трансляцию имен полей.
 */
class QgrafParser {
public:
    /**
     * @param qgraf_output Содержимое файла output.txt, возвращаемое QgrafRunner
     * @param require_end_marker Требовать ли наличие маркера завершения эпилога (# QGRAF_END / # end)
     */
    explicit QgrafParser(std::string_view qgraf_output, bool require_end_marker = true);

    /**
     * @brief Выполняет полный разбор текста.
     * @return Вектор "пустых" диаграмм для последующего сопоставления с теорией.
     */
    [[nodiscard]] std::vector<QgrafVoidDiagram> parse();

private:
    std::string_view input_;
    bool require_end_marker_{true};

    /**
     * @brief Разбор строки вида *vx(F_conj(2), V(1), F(-1))
     * Создает Expression, наполненный полями с корректно установленными qgraf_id.
     */
    [[nodiscard]] core::Expression parse_vx_line(std::string_view line) const;

    /**
     * @brief Восстановление физических свойств поля из строки Qgraf.
     * Поддерживает как компактные суффиксы (_b, _c), так и полные (_bar, _conj),
     * а также опциональный номер поля (например, "F1_c").
     */
    void decode_qgraf_name(std::string_view qgraf_name, 
                           std::string& out_letter,
                           int& out_number,
                           std::vector<char>& out_conjs) const;

    /**
     * @brief Преобразование строки симметрийного множителя в NumericConstant.
     * Поддерживает форматы "1", "1/2", "-1/4".
     */
    [[nodiscard]] core::NumericConstant parse_symmetry_factor(std::string_view factor_str) const;

    // Вспомогательные методы для работы с текстом
    [[nodiscard]] bool is_comment(std::string_view line) const noexcept;
    [[nodiscard]] std::string_view trim(std::string_view s) const noexcept;
};

} // namespace dg::io
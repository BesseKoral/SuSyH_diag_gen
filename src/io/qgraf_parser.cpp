#include "qgraf_parser.h"

#include <sstream>
#include <stdexcept>
#include <cctype>
#include <algorithm>

namespace dg::io {

QgrafParser::QgrafParser(std::string_view qgraf_output) 
    : input_(qgraf_output) {}

std::string_view QgrafParser::trim(std::string_view s) const noexcept {
    auto start = std::find_if_not(s.begin(), s.end(), 
        [](unsigned char c) { return std::isspace(c); });
    
    auto end = std::find_if_not(s.rbegin(), s.rend(), 
        [](unsigned char c) { return std::isspace(c); }).base();
        
    return (start < end ? std::string_view(&*start, static_cast<size_t>(std::distance(start, end))) : std::string_view());
}

bool QgrafParser::is_comment(std::string_view line) const noexcept {
    if (line.empty()) return true;
    if (line[0] == '#') return true;
    
    // Внутри блоков диаграмм Qgraf ставит одиночные звездочки как пустые разделители.
    // Заменяем starts_with на find(...) == 0
    if (line[0] == '*' && line.find("*vx") != 0 && line.find("*--") != 0) {
        return true; 
    }
    
    return false;
}

core::NumericConstant QgrafParser::parse_symmetry_factor(std::string_view factor_str) const {
    size_t slash_pos = factor_str.find('/');
    
    try {
        if (slash_pos == std::string_view::npos) {
            // Целое число, например "1" или "-1"
            return core::NumericConstant(std::stoll(std::string(factor_str)), 1);
        } else {
            // Дробь, например "1/2"
            std::int64_t num = std::stoll(std::string(factor_str.substr(0, slash_pos)));
            std::int64_t den = std::stoll(std::string(factor_str.substr(slash_pos + 1)));
            return core::NumericConstant(num, den);
        }
    } catch (const std::exception& e) {
        throw std::runtime_error("QgrafParser: Не удалось распарсить симметрийный коэффициент '" + 
                                 std::string(factor_str) + "'");
    }
}

void QgrafParser::decode_qgraf_name(std::string_view qgraf_name, 
                                    std::string& out_letter, 
                                    std::vector<char>& out_conjs) const {
    out_conjs.clear();
    
    size_t first_us = qgraf_name.find('_');
    if (first_us == std::string_view::npos) {
        // Поле без сопряжений (например, "V" или "F")
        out_letter = std::string(qgraf_name);
        return;
    }

    // Имя до первого подчеркивания — это базовая буква (например, "F")
    out_letter = std::string(qgraf_name.substr(0, first_us));
    
    // Разбираем суффиксы (например, "_conj_bar")
    size_t pos = first_us + 1;
    while (pos < qgraf_name.length()) {
        size_t next_us = qgraf_name.find('_', pos);
        std::string_view token = qgraf_name.substr(pos, next_us - pos);
        
        if (token == "conj") {
            out_conjs.push_back('#');
        } else if (token == "bar") {
            out_conjs.push_back('|');
        }
        
        if (next_us == std::string_view::npos) break;
        pos = next_us + 1;
    }
}

core::Expression QgrafParser::parse_vx_line(std::string_view line) const {
    core::Expression expr;

    // Ищем границы аргументов вершины *vx(...)
    size_t start = line.find('(');
    size_t end = line.rfind(')');

    if (start == std::string_view::npos || end == std::string_view::npos || start >= end) {
        throw std::runtime_error("QgrafParser: Некорректный синтаксис строки вершины: " + std::string(line));
    }

    std::string_view inner = line.substr(start + 1, end - start - 1); // "F_conj(2),V(1),F(-1)"

    size_t pos = 0;
    while (pos < inner.length()) {
        size_t comma = inner.find(',', pos);
        std::string_view field_str = trim(inner.substr(pos, comma - pos));

        if (!field_str.empty()) {
            size_t p_start = field_str.find('(');
            size_t p_end = field_str.rfind(')');

            if (p_start == std::string_view::npos || p_end == std::string_view::npos) {
                throw std::runtime_error("QgrafParser: Ошибка разбора поля внутри *vx: " + std::string(field_str));
            }

            std::string_view q_name = trim(field_str.substr(0, p_start));
            std::string_view id_str = trim(field_str.substr(p_start + 1, p_end - p_start - 1));

            // Декодируем имя обратно в букву и сопряжения
            std::string letter;
            std::vector<char> conjs;
            decode_qgraf_name(q_name, letter, conjs);
            
            int qgraf_id = std::stoi(std::string(id_str));

            // Создаем "пустое" поле. Все неважные параметры (номера, индексы) инициализируем 0,
            // они будут заполнены позднее на этапе сопоставления.
            auto field = std::make_unique<core::Field>(
                letter, 0, conjs, 0, 0, 0, qgraf_id
            );
            
            expr.add_component(std::move(field));
        }

        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }

    return expr;
}

std::vector<QgrafVoidDiagram> QgrafParser::parse() {
    std::vector<QgrafVoidDiagram> diagrams;
    std::istringstream stream{std::string(input_)};
    std::string line_str;

    bool in_diagram = false;
    bool expected_symmetry = false;
    QgrafVoidDiagram current_diagram;

    while (std::getline(stream, line_str)) {
        std::string_view line = trim(line_str);

        if (line.empty()) continue;

        // Начало новой диаграммы (заменили starts_with)
        if (line.find("*--#[") == 0) {
            in_diagram = true;
            expected_symmetry = true;
            current_diagram = QgrafVoidDiagram();

            // Извлекаем название диаграммы (например, "d1")
            size_t colon = line.find(':');
            if (colon != std::string_view::npos && colon > 5) {
                current_diagram.name = std::string(trim(line.substr(5, colon - 5)));
            }
            continue;
        }

        // Конец текущей диаграммы (заменили starts_with)
        if (line.find("*--#]") == 0) {
            in_diagram = false;
            diagrams.push_back(std::move(current_diagram));
            continue;
        }

        // Обработка тела диаграммы
        if (in_diagram) {
            if (expected_symmetry) {
                // Пропускаем строки с комментариями до тех пор, пока не встретим коэффициент
                if (is_comment(line)) continue;

                current_diagram.symmetry_factor = parse_symmetry_factor(line);
                expected_symmetry = false;
            } else {
                // Ищем строку с вершиной (заменили starts_with)
                if (line.find("*vx") == 0) {
                    current_diagram.vertices.push_back(parse_vx_line(line));
                }
            }
        }
    }

    return diagrams;
}

} // namespace dg::io
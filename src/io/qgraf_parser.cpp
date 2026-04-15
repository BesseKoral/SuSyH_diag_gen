#include "qgraf_parser.h"
#include <stdexcept>
#include <cctype>

namespace dg::io {

// Вспомогательная функция для удаления пробелов по краям строки
static std::string_view trim(std::string_view s) {
    auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) return "";
    auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

QgrafOutputParser::QgrafOutputParser(std::string_view qgraf_output) 
    : output_(qgraf_output) {}

bool QgrafOutputParser::is_end() const noexcept {
    return pos_ >= output_.length();
}

std::string_view QgrafOutputParser::read_line() {
    if (is_end()) return "";
    size_t end = output_.find('\n', pos_);
    if (end == std::string_view::npos) {
        end = output_.length();
    }
    std::string_view line = output_.substr(pos_, end - pos_);
    pos_ = end + 1; // перепрыгиваем через \n
    return trim(line);
}

std::vector<QgrafDiagram> QgrafOutputParser::parse() {
    std::vector<QgrafDiagram> diagrams;
    QgrafDiagram current_diagram;
    bool in_diagram = false;
    bool expecting_symmetry_factor = false;

    while (!is_end()) {
        std::string_view line = read_line();
        if (line.empty()) continue;

        // Игнорируем комментарии и одиночные звездочки (кроме тех, что начинаются на *--# или *vx)
        if (line[0] == '#' || (line.length() == 1 && line[0] == '*')) {
            continue;
        }

        // Начало диаграммы (например: *--#[ d1:)
        if (line.find("*--#[") == 0) {
            in_diagram = true;
            expecting_symmetry_factor = true;
            
            // Вытаскиваем имя диаграммы (например, "d1")
            size_t start_name = line.find_first_not_of(" \t", 5);
            size_t end_name = line.find(':', start_name);
            if (start_name != std::string_view::npos && end_name != std::string_view::npos) {
                current_diagram.name = std::string(line.substr(start_name, end_name - start_name));
            }
            continue;
        }

        // Конец диаграммы (например: *--#] d1:)
        if (line.find("*--#]") == 0) {
            in_diagram = false;
            diagrams.push_back(std::move(current_diagram));
            current_diagram = QgrafDiagram{}; // Очищаем для следующей
            continue;
        }

        if (in_diagram) {
            if (expecting_symmetry_factor) {
                // Если строка не начинается со звездочки, значит это симметрийный коэффициент (например, "1" или "1/2")
                if (line[0] != '*') {
                    current_diagram.symmetry_factor = std::string(line);
                    expecting_symmetry_factor = false;
                }
            } else if (line.find("*vx(") == 0) {
                // Парсим вершину
                current_diagram.vertices.push_back(parse_vertex_line(line));
            }
        }
    }

    return diagrams;
}

QgrafVertex QgrafOutputParser::parse_vertex_line(std::string_view line) const {
    QgrafVertex vertex;
    
    // Отрезаем "*vx(" спереди и ")" с конца
    size_t start = line.find('(');
    size_t end = line.rfind(')');
    if (start == std::string_view::npos || end == std::string_view::npos || start >= end) {
        throw std::runtime_error("Неверный формат вершины Qgraf: " + std::string(line));
    }

    std::string_view args_str = line.substr(start + 1, end - start - 1);

    // Парсим аргументы через запятую
    size_t current = 0;
    while (current < args_str.length()) {
        size_t comma = args_str.find(',', current);
        if (comma == std::string_view::npos) {
            comma = args_str.length();
        }

        std::string_view arg = trim(args_str.substr(current, comma - current));
        if (!arg.empty()) {
            // arg имеет вид "F_conj(2)"
            size_t paren_open = arg.find('(');
            size_t paren_close = arg.find(')');
            
            if (paren_open != std::string_view::npos && paren_close != std::string_view::npos) {
                std::string name = std::string(trim(arg.substr(0, paren_open)));
                std::string id_str = std::string(trim(arg.substr(paren_open + 1, paren_close - paren_open - 1)));
                
                vertex.lines.push_back({name, std::stoi(id_str)});
            }
        }
        current = comma + 1;
    }

    return vertex;
}

} // namespace dg::io


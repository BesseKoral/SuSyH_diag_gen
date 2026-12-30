#include "qgraf_parser.h"

#include <sstream>
#include <stdexcept>
#include <cctype>
#include <algorithm>

namespace dg::io {

namespace {

int paren_balance(std::string_view s) noexcept {
    int bal = 0;
    for (char ch : s) {
        if (ch == '(') ++bal;
        else if (ch == ')') --bal;
    }
    return bal;
}

std::int64_t parse_strict_int64(std::string_view s, const char* context) {
    const std::string str(s);
    size_t consumed = 0;
    long long val = 0;
    try {
        val = std::stoll(str, &consumed, 10);
    } catch (const std::exception&) {
        throw std::runtime_error(std::string("QgrafParser: некорректное число в ") + context + ": '" + str + "'");
    }
    if (consumed != str.size()) {
        throw std::runtime_error(std::string("QgrafParser: лишние символы в ") + context + ": '" + str + "'");
    }
    return static_cast<std::int64_t>(val);
}

} // namespace

QgrafParser::QgrafParser(std::string_view qgraf_output, bool require_end_marker) 
    : input_(qgraf_output), require_end_marker_(require_end_marker) {}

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
    if (line[0] == '*' && line.find("*vx") != 0 && line.find("*--") != 0) {
        return true; 
    }
    
    return false;
}

core::NumericConstant QgrafParser::parse_symmetry_factor(std::string_view factor_str) const {
    const size_t slash_pos = factor_str.find('/');

    try {
        if (slash_pos == std::string_view::npos) {
            return core::NumericConstant(parse_strict_int64(factor_str, "symmetry_factor"), 1);
        }
        const std::int64_t num = parse_strict_int64(trim(factor_str.substr(0, slash_pos)), "symmetry_factor numerator");
        const std::int64_t den = parse_strict_int64(trim(factor_str.substr(slash_pos + 1)), "symmetry_factor denominator");
        return core::NumericConstant(num, den);
    } catch (const std::exception& e) {
        throw std::runtime_error("QgrafParser: Не удалось распарсить симметрийный коэффициент '" + 
                                 std::string(factor_str) + "': " + e.what());
    }
}

void QgrafParser::decode_qgraf_name(std::string_view qgraf_name, 
                                    std::string& out_letter,
                                    int& out_number,
                                    std::vector<char>& out_conjs) const {
    out_conjs.clear();
    out_number = 0;

    if (qgraf_name.empty()) {
        throw std::runtime_error("QgrafParser: пустое имя поля внутри *vx(...)");
    }

    const size_t first_us = qgraf_name.find('_');
    const std::string_view base = (first_us == std::string_view::npos)
                                  ? qgraf_name
                                  : qgraf_name.substr(0, first_us);

    size_t alpha_len = 0;
    while (alpha_len < base.size() && std::isalpha(static_cast<unsigned char>(base[alpha_len]))) {
        ++alpha_len;
    }
    if (alpha_len == 0) {
        throw std::runtime_error("QgrafParser: некорректное базовое имя поля '" + std::string(qgraf_name) + "'");
    }
    out_letter = std::string(base.substr(0, alpha_len));

    if (alpha_len < base.size()) {
        const std::string_view digits = base.substr(alpha_len);
        for (char ch : digits) {
            if (!std::isdigit(static_cast<unsigned char>(ch))) {
                throw std::runtime_error("QgrafParser: некорректный номер в имени поля '" + std::string(qgraf_name) + "'");
            }
        }
        out_number = std::stoi(std::string(digits));
    }

    if (first_us == std::string_view::npos) {
        return;
    }

    // Разбираем суффиксы сопряжений (поддерживаются _c / _conj -> '#' и _b / _bar -> '|')
    size_t pos = first_us + 1;
    if (pos >= qgraf_name.length()) {
        throw std::runtime_error("QgrafParser: пустой суффикс после '_' в имени поля '" + std::string(qgraf_name) + "'");
    }

    while (true) {
        const size_t next_us = qgraf_name.find('_', pos);
        const std::string_view token = (next_us == std::string_view::npos)
                                       ? qgraf_name.substr(pos)
                                       : qgraf_name.substr(pos, next_us - pos);

        if (token == "conj" || token == "c") {
            out_conjs.push_back('#');
        } else if (token == "bar" || token == "b") {
            out_conjs.push_back('|');
        } else {
            throw std::runtime_error("QgrafParser: неизвестный суффикс сопряжения '" +
                                     std::string(token) + "' в имени поля '" + std::string(qgraf_name) + "'");
        }

        if (next_us == std::string_view::npos) break;
        pos = next_us + 1;
    }
}

core::Expression QgrafParser::parse_vx_line(std::string_view line) const {
    core::Expression expr;

    const size_t start = line.find('(');
    const size_t end = line.rfind(')');

    if (start == std::string_view::npos || end == std::string_view::npos || start >= end) {
        throw std::runtime_error("QgrafParser: Некорректный синтаксис строки вершины: " + std::string(line));
    }

    const std::string_view inner = line.substr(start + 1, end - start - 1);

    size_t pos = 0;
    while (pos < inner.length()) {
        const size_t comma = inner.find(',', pos);
        const std::string_view field_str = trim(
            (comma == std::string_view::npos) ? inner.substr(pos) : inner.substr(pos, comma - pos)
        );

        if (!field_str.empty()) {
            const size_t p_start = field_str.find('(');
            const size_t p_end = field_str.rfind(')');

            if (p_start == std::string_view::npos || p_end == std::string_view::npos || p_start >= p_end) {
                throw std::runtime_error("QgrafParser: Ошибка разбора поля внутри *vx: " + std::string(field_str));
            }

            const std::string_view q_name = trim(field_str.substr(0, p_start));
            const std::string_view id_str = trim(field_str.substr(p_start + 1, p_end - p_start - 1));

            std::string letter;
            int number = 0;
            std::vector<char> conjs;
            decode_qgraf_name(q_name, letter, number, conjs);

            const int qgraf_id = static_cast<int>(parse_strict_int64(id_str, "propagator_index"));
            if (qgraf_id == 0) {
                throw std::runtime_error("QgrafParser: индекс линии QGRAF не может быть равен 0: " + std::string(field_str));
            }

            auto field = std::make_unique<core::Field>(
                letter, number, conjs, 0, 0, 0, qgraf_id
            );
            expr.add_component(std::move(field));
        }

        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }

    if (expr.get_components().empty()) {
        throw std::runtime_error("QgrafParser: пустая вершина *vx() без лучей");
    }

    return expr;
}

std::vector<QgrafVoidDiagram> QgrafParser::parse() {
    std::vector<QgrafVoidDiagram> diagrams;
    std::istringstream stream{std::string(input_)};
    std::string line_str;

    bool in_diagram = false;
    bool expected_symmetry = false;
    bool seen_end_marker = false;
    QgrafVoidDiagram current_diagram;

    while (std::getline(stream, line_str)) {
        const std::string_view line = trim(line_str);
        if (line.empty()) continue;

        if (!in_diagram && (line == "# QGRAF_END" || line == "# end")) {
            seen_end_marker = true;
            continue;
        }

        // Начало новой диаграммы
        if (line.find("*--#[") == 0) {
            if (in_diagram) {
                throw std::runtime_error("QgrafParser: вложенный блок *--#[ внутри незакрытой диаграммы " +
                                         current_diagram.name);
            }
            seen_end_marker = false;
            in_diagram = true;
            expected_symmetry = true;
            current_diagram = QgrafVoidDiagram();

            const size_t colon = line.find(':');
            if (colon != std::string_view::npos && colon > 5) {
                current_diagram.name = std::string(trim(line.substr(5, colon - 5)));
            }
            continue;
        }

        // Конец текущей диаграммы
        if (line.find("*--#]") == 0) {
            if (!in_diagram) {
                throw std::runtime_error("QgrafParser: закрывающий маркер *--#] без открытого блока диаграммы");
            }
            if (expected_symmetry) {
                throw std::runtime_error("QgrafParser: блок диаграммы " + current_diagram.name +
                                         " не содержит симметрийного коэффициента");
            }
            in_diagram = false;
            diagrams.push_back(std::move(current_diagram));
            continue;
        }

        // Обработка тела диаграммы
        if (in_diagram) {
            if (expected_symmetry) {
                if (is_comment(line)) continue;
                current_diagram.symmetry_factor = parse_symmetry_factor(line);
                expected_symmetry = false;
            } else if (line.find("*vx") == 0) {
                std::string accumulated(line);
                int balance = paren_balance(line);

                while (accumulated.find('(') == std::string::npos || balance > 0) {
                    std::string next_raw;
                    if (!std::getline(stream, next_raw)) {
                        throw std::runtime_error("QgrafParser: неожиданный конец файла внутри многострочной вершины *vx(...) в диаграмме " +
                                                 current_diagram.name);
                    }
                    const std::string_view cont = trim(next_raw);
                    if (cont.empty()) continue;
                    if (cont.find("*--#") == 0) {
                        throw std::runtime_error("QgrafParser: незакрытая скобка в записи вершины *vx(...) в диаграмме " +
                                                 current_diagram.name);
                    }
                    accumulated += cont;
                    balance += paren_balance(cont);
                }

                if (balance != 0) {
                    throw std::runtime_error("QgrafParser: дисбаланс скобок в записи вершины: " + accumulated);
                }
                current_diagram.vertices.push_back(parse_vx_line(accumulated));
            }
        }
    }

    if (in_diagram) {
        throw std::runtime_error("QgrafParser: неожиданный конец вывода QGRAF внутри незакрытого блока диаграммы " +
                                 current_diagram.name);
    }

    if (require_end_marker_ && !seen_end_marker) {
        throw std::runtime_error("QgrafParser: отсутствует финальный маркер эпилога (# QGRAF_END) — вывод QGRAF оборван или пуст");
    }

    return diagrams;
}

} // namespace dg::io
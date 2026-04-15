#include "manipulator.h"
#include <algorithm>

namespace dg::processor {

Manipulator::Manipulator(const dg::core::Theory& theory) : theory_(theory) {}

std::vector<DiagramVariation> Manipulator::process_diagram(const dg::io::QgrafDiagram& q_diagram) {
    std::vector<DiagramVariation> results;

    // 1. Для каждого слота (вершины) в Qgraf-диаграмме ищем подходящие вершины из теории
    std::vector<std::vector<dg::core::Expression>> candidates_per_slot;
    candidates_per_slot.reserve(q_diagram.vertices.size());

    for (const auto& q_vertex : q_diagram.vertices) {
        std::vector<dg::core::Expression> matches_for_this_slot;

        for (const auto& t_vertex : theory_.vertexes) {
            // Пытаемся сопоставить
            auto variations = match_vertex(t_vertex, q_vertex);
            // Добавляем все найденные способы расстановки ID
            matches_for_this_slot.insert(
                matches_for_this_slot.end(),
                std::make_move_iterator(variations.begin()),
                std::make_move_iterator(variations.end())
            );
        }

        if (matches_for_this_slot.empty()) {
            // Если хотя бы одна вершина из Qgraf не нашла аналога в теории - диаграмма невозможна
            return {}; 
        }
        candidates_per_slot.push_back(std::move(matches_for_this_slot));
    }

    // 2. Генерируем декартово произведение (Пункт 9: все комбинации подстановок вершин)
    std::vector<dg::core::Expression> current_combo;
    generate_combinations(candidates_per_slot, 0, current_combo, results, q_diagram);

    return results;
}

std::vector<dg::core::Expression> Manipulator::match_vertex(
    const dg::core::Vertex& theory_vertex, 
    const dg::io::QgrafVertex& q_vertex) 
{
    // Извлекаем только поля из AST (без операторов)
    dg::core::Expression bare_fields = theory_vertex.content.extract_bare_fields();
    const auto& t_components = bare_fields.get_components();

    if (t_components.size() != q_vertex.lines.size()) {
        return {}; // Не совпадает количество линий
    }

    // Собираем статистику имен полей в теории для этой вершины
    std::map<std::string, std::vector<size_t>> t_map;
    for (size_t i = 0; i < t_components.size(); ++i) {
        const auto* f = static_cast<const dg::core::Field*>(t_components[i].get());
        // Здесь важно: имя в теории должно совпадать с именем в Qgraf (учитывая сопряжения)
        // В qgraf_runner мы договорились, что F# -> F_conj
        std::string t_name = f->get_letter();
        for (char c : f->get_conjugations()) {
            if (c == '#') t_name += "_conj";
            else if (c == '|') t_name += "_bar";
        }
        t_map[t_name].push_back(i);
    }

    // Собираем статистику имен полей в Qgraf-вершине
    std::map<std::string, std::vector<int>> q_map;
    for (const auto& line : q_vertex.lines) {
        q_map[line.name].push_back(line.id);
    }

    // Сравниваем топологический состав (наборы имен)
    if (t_map.size() != q_map.size()) return {};
    for (auto const& [name, ids] : q_map) {
        if (t_map[name].size() != ids.size()) return {};
    }

    // Если состав совпал, нужно сгенерировать все способы сопоставить ID
    // Например, если в вершине два V и в куграфе два ID для V, то есть 2 способа.
    // Пока реализуем простейшую подстановку (Пункт 11 с перестановками будет позже),
    // здесь мы просто гарантируем, что поля получили ID.
    
    dg::core::Expression result_expr = theory_vertex.content; // Клонируем оригинал со всеми операторами
    auto& res_components = result_expr.get_components_mut();

    // Проставляем ID. 
    // Логика: идем по полям Qgraf и ищем ПЕРВОЕ подходящее свободное поле в AST.
#include <stdexcept> // Не забудьте добавить, если выберете 

    // Проставляем ID. 
    for (const auto& q_line : q_vertex.lines) {
        bool found = false;
        for (auto& comp : res_components) {
            dg::core::Component* current = comp.get();
            while (current->get_type() == dg::core::ComponentType::Operator) {
                current = static_cast<dg::core::Operator*>(current)->get_argument_mut();
            }

            if (current->get_type() == dg::core::ComponentType::Field) {
                auto* f = static_cast<dg::core::Field*>(current);
                std::string f_name = f->get_letter();
                for (char c : f->get_conjugations()) {
                    if (c == '#') f_name += "_conj";
                    else if (c == '|') f_name += "_bar";
                }

                if (f_name == q_line.name && !f->get_qgraf_id().has_value()) {
                    f->set_qgraf_id(q_line.id);
                    found = true;
                    break;
                }
            }
        }
        
        // РЕШЕНИЕ: Используем переменную для отлова внутренних багов
        if (!found) {
            throw std::logic_error("Manipulator::match_vertex: Критическая ошибка логики. "
                                   "Топология совпала, но поле " + q_line.name + " не найдено в AST.");
        }
    }

    return { std::move(result_expr) };
}

void Manipulator::generate_combinations(
    const std::vector<std::vector<dg::core::Expression>>& candidates_per_slot,
    size_t slot_idx,
    std::vector<dg::core::Expression>& current_combination,
    std::vector<DiagramVariation>& results,
    const dg::io::QgrafDiagram& q_diagram) 
{
    // База рекурсии: мы заполнили все слоты вершин
    if (slot_idx == candidates_per_slot.size()) {
        DiagramVariation dv;
        dv.parent_qgraf_name = q_diagram.name;
        dv.symmetry_factor = q_diagram.symmetry_factor;
        dv.vertices = current_combination; // Глубокое копирование вектора выражений
        results.push_back(std::move(dv));
        return;
    }

    // Рекурсивный шаг: перебираем всех кандидатов для текущего слота
    for (const auto& candidate_expr : candidates_per_slot[slot_idx]) {
        current_combination.push_back(candidate_expr); // Здесь работает конструктор копирования Expression
        generate_combinations(candidates_per_slot, slot_idx + 1, current_combination, results, q_diagram);
        current_combination.pop_back();
    }
}

} // namespace dg::processor
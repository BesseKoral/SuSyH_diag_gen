#include "manipulator.h"
#include <stdexcept>
#include <map>
#include <algorithm>
#include <set>

namespace dg::processor {

// ========================================================================
// ПУБЛИЧНЫЙ API: Главный конвейер обработки
// ========================================================================
std::vector<MatchedDiagram> Manipulator::process(
    const core::Theory& theory, 
    const std::vector<io::QgrafVoidDiagram>& qgraf_diagrams
) const {
    std::vector<MatchedDiagram> final_diagrams;
    final_diagrams.reserve(qgraf_diagrams.size());

    for (const auto& qgraf_diag : qgraf_diagrams) {
        // ЭТАП 1: Топологическое сопоставление и Декартово произведение
        MatchedDiagram matched = match_and_branch(qgraf_diag, theory);

        if (matched.branches.empty()) continue;

        // Обрабатываем каждую базовую ветку
        for (auto& branch : matched.branches) {
            
            // ЭТАП 2: Сдвиг индексов и точек
            apply_index_shifts(branch);

            // ЭТАП 3: Привязка импульсов внешних линий
            apply_external_kinematics(branch, theory);

            // ЭТАП 4: Генерация всех перестановок одинаковых полей
            auto permuted_branches = generate_permutations(branch);
            
            // Сразу финализируем сгенерированные перестановки в готовые строки!
            for (auto& p_branch : permuted_branches) {
                core::Expression final_term = finalize_expression(p_branch);
                matched.terms.push_back(std::move(final_term));
            }
        }

        // Очищаем сырые ветки, они нам больше не нужны, чтобы не тратить память
        matched.branches.clear(); 

        // Кладем готовую диаграмму в итоговый массив РОВНО ОДИН РАЗ
        final_diagrams.push_back(std::move(matched));
    }

    return final_diagrams;
}

// ========================================================================
// 1. Поиск совпадений и внедрение qgraf_id
// ========================================================================
std::vector<core::Expression> Manipulator::find_and_inject_matches(
    const core::Expression& qgraf_vertex, 
    const core::Theory& theory
) const {
    std::vector<core::Expression> matched_vertices;

    core::Expression qgraf_clone = qgraf_vertex;
    auto qgraf_fields = qgraf_clone.get_all_fields_mut();

    for (const auto& theory_vertex : theory.vertexes) {
        if (!qgraf_vertex.is_topologically_equal(theory_vertex.content)) {
            continue;
        }

        core::Expression clone = theory_vertex.content;
        auto theory_fields = clone.get_all_fields_mut();

        std::vector<bool> used(theory_fields.size(), false);

        for (auto* qf : qgraf_fields) {
            for (size_t i = 0; i < theory_fields.size(); ++i) {
                if (!used[i] && qf->is_topologically_equal(*theory_fields[i])) {
                    if (qf->get_qgraf_id().has_value()) {
                        theory_fields[i]->set_qgraf_id(qf->get_qgraf_id().value());
                    }
                    used[i] = true;
                    break;
                }
            }
        }

        matched_vertices.push_back(std::move(clone));
    }

    return matched_vertices;
}

// ========================================================================
// 2. Декартово произведение (Cartesian Product) без рекурсии
// ========================================================================
MatchedDiagram Manipulator::match_and_branch(
    const io::QgrafVoidDiagram& qgraf_diag, 
    const core::Theory& theory
) const {
    MatchedDiagram matched;
    matched.name = qgraf_diag.name;
    matched.symmetry_factor = qgraf_diag.symmetry_factor;

    std::vector<std::vector<core::Expression>> candidates;
    candidates.reserve(qgraf_diag.vertices.size());

    for (const auto& qgraf_v : qgraf_diag.vertices) {
        auto matches = find_and_inject_matches(qgraf_v, theory);
        if (matches.empty()) {
            return matched; 
        }
        candidates.push_back(std::move(matches));
    }

    size_t num_vertices = candidates.size();
    if (num_vertices == 0) return matched;

    std::vector<size_t> indices(num_vertices, 0); 
    bool done = false;

    while (!done) {
        DiagramBranch branch;
        branch.vertices.reserve(num_vertices);

        for (size_t i = 0; i < num_vertices; ++i) {
            branch.vertices.push_back(candidates[i][indices[i]]);
        }
        matched.branches.push_back(std::move(branch));

       // Крутим одометр (справа налево)
        for (size_t k = num_vertices; k > 0; --k) {
            size_t i = k - 1;
            indices[i]++;
            if (indices[i] < candidates[i].size()) {
                break; 
            }
            
            indices[i] = 0;
            if (i == 0) {
                done = true; 
            }
        }
    }

    return matched;
}

// ========================================================================
// ЭТАП 2: Сдвиг индексов 
// ========================================================================
void Manipulator::apply_index_shifts(DiagramBranch& branch) const {
    int current_gauge_shift = 0;
    int current_point_shift = 0;

    for (auto& vertex : branch.vertices) {
        vertex.shift_indices(current_point_shift, current_gauge_shift);
        current_gauge_shift = vertex.get_max_gauge_index();
        current_point_shift++;
    }
}

// ========================================================================
// ЭТАП 3: Привязка физических импульсов к внешним линиям
// ========================================================================
void Manipulator::apply_external_kinematics(DiagramBranch& branch, const core::Theory& theory) const {
    auto bare_type = theory.type.extract_bare_fields();
    const auto& type_fields = bare_type.get_components();
    
    std::vector<const core::Field*> external_fields;
    for (const auto& comp : type_fields) {
        const auto* f = static_cast<const core::Field*>(comp.get());
        if (f->get_momentum_value() < 0) external_fields.push_back(f);
    }
    for (const auto& comp : type_fields) {
        const auto* f = static_cast<const core::Field*>(comp.get());
        if (f->get_momentum_value() > 0) external_fields.push_back(f);
    }

    for (auto& vertex : branch.vertices) {
        auto fields = vertex.get_all_fields_mut();
        for (auto* f : fields) {
            if (f->get_qgraf_id().has_value() && f->get_qgraf_id().value() < 0) {
                int id = f->get_qgraf_id().value();
                size_t index = static_cast<size_t>(std::abs(id)) - 1;
                
                if (index < external_fields.size()) {
                    f->set_momentum_value(external_fields[index]->get_momentum_value());
                }
            }
        }
    }
}

// Вспомогательная структура для перестановок
struct FieldGroup {
    std::vector<core::Field*> fields;
    std::vector<std::vector<int>> all_id_permutations;
};
// ========================================================================
// ЭТАП 4: Перестановки qgraf_id (С фильтрацией по Сигнатуре Спариваний)
// ========================================================================
std::vector<DiagramBranch> Manipulator::generate_permutations(
    const DiagramBranch& base_branch
) const {
    DiagramBranch current_branch = base_branch; 
    std::vector<FieldGroup> groups;

    for (auto& vertex : current_branch.vertices) {
        std::map<std::string, std::vector<core::Field*>> local_groups;

        auto fields = vertex.get_all_fields_mut();
        for (auto* f : fields) {
            std::string key = f->get_letter();
            auto conjs = f->get_conjugations();
            std::sort(conjs.begin(), conjs.end());
            for (char c : conjs) key += c;

            local_groups[key].push_back(f);
        }

        for (auto& [key, f_vec] : local_groups) {
            if (f_vec.size() > 1) {
                FieldGroup group;
                group.fields = std::move(f_vec);

                std::vector<int> ids;
                for (auto* f : group.fields) {
                    ids.push_back(f->get_qgraf_id().value());
                }

                std::sort(ids.begin(), ids.end());

                // Генерируем все "слепые" математические перестановки
                do {
                    group.all_id_permutations.push_back(ids);
                } while (std::next_permutation(ids.begin(), ids.end()));

                groups.push_back(std::move(group));
            }
        }
    }

    if (groups.empty()) {
        return {base_branch};
    }

    // Собираем плоский массив указателей на все поля, чтобы быстро строить сигнатуры
    std::vector<core::Field*> all_fields_linear;
    for (auto& vertex : current_branch.vertices) {
        auto vf = vertex.get_all_fields_mut();
        all_fields_linear.insert(all_fields_linear.end(), vf.begin(), vf.end());
    }

    std::vector<DiagramBranch> result_branches;
    
    // Сет для хранения уникальных физических Сигнатур
    std::set<std::vector<std::pair<int, int>>> seen_signatures;

    size_t num_groups = groups.size();
    std::vector<size_t> indices(num_groups, 0);
    bool done = false;

    while (!done) {
        // 1. Применяем текущую комбинацию ID к полям
        for (size_t i = 0; i < num_groups; ++i) {
            const auto& current_ids = groups[i].all_id_permutations[indices[i]];
            for (size_t f_idx = 0; f_idx < groups[i].fields.size(); ++f_idx) {
                groups[i].fields[f_idx]->set_qgraf_id(current_ids[f_idx]);
            }
        }

        // 2. Строим Сигнатуру Спариваний (Pairing Signature)
        std::map<int, std::vector<int>> id_map;
        for (size_t i = 0; i < all_fields_linear.size(); ++i) {
            if (all_fields_linear[i]->get_qgraf_id().has_value()) {
                id_map[all_fields_linear[i]->get_qgraf_id().value()].push_back(static_cast<int>(i));
            }
        }

        std::vector<std::pair<int, int>> sig;
        for (auto const& [id, field_indices] : id_map) {
            // Для внутренних линий: записываем пару (Индекс поля А, Индекс поля Б)
            if (id > 0 && field_indices.size() == 2) {
                int u = field_indices[0];
                int v = field_indices[1];
                sig.push_back({std::min(u, v), std::max(u, v)});
            } 
            // Для внешних линий: записываем пару (ID_Qgraf, Индекс поля)
            else if (id < 0 && field_indices.size() == 1) {
                sig.push_back({id, field_indices[0]});
            }
        }
        // Сортируем сигнатуру, чтобы порядок пар не имел значения
        std::sort(sig.begin(), sig.end());

        // 3. Если такая Сигнатура встречается впервые — это уникальная физическая диаграмма!
        if (seen_signatures.insert(sig).second) {
            result_branches.push_back(current_branch);
        }

        // Крутим одометр перестановок (справа налево)
        for (size_t k = num_groups; k > 0; --k) {
            size_t i = k - 1;
            indices[i]++;
            if (indices[i] < groups[i].all_id_permutations.size()) {
                break;
            }
            indices[i] = 0;
            if (i == 0) {
                done = true;
            }
        }
    }

    return result_branches;
}
// ========================================================================
// ФИНАЛИЗАЦИЯ: Слияние, сортировка, грассмановы знаки и источники
// ========================================================================
core::Expression Manipulator::finalize_expression(DiagramBranch& branch) const {
    core::Expression final_expr;
    
    core::NumericConstant total_num(1, 1);
    std::map<char, int> const_powers;
    std::vector<std::unique_ptr<core::Component>> other_front;
    std::vector<std::unique_ptr<core::Component>> back_fields;

    // Шаг 1 & 2 & 4: Слияние вершин, перемножение дробей и разброс по корзинам
    for (auto& vertex : branch.vertices) {
        for (auto& comp : vertex.get_components_mut()) {
            auto type = comp->get_type();
            
            if (type == core::ComponentType::NumericConstant) {
                auto* nc = static_cast<core::NumericConstant*>(comp.get());
                total_num.multiply_by(*nc);
            } 
            else if (type == core::ComponentType::Constant) {
                auto* cc = static_cast<core::Constant*>(comp.get());
                const_powers[cc->get_letter()] += cc->get_power();
            } 
            else if (type == core::ComponentType::Field || type == core::ComponentType::Operator) {
                back_fields.push_back(std::move(comp));
            } 
            else {
                // Генераторы, Резервные константы, Импульсы
                other_front.push_back(std::move(comp));
            }
        }
    }

    // Вспомогательная лямбда для извлечения сырого поля сквозь операторы
    auto get_field = [](core::Component* c) -> core::Field* {
        core::Component* curr = c;
        while (curr && curr->get_type() == core::ComponentType::Operator) {
            curr = static_cast<core::Operator*>(curr)->get_argument_mut();
        }
        if (curr && curr->get_type() == core::ComponentType::Field) {
            return static_cast<core::Field*>(curr);
        }
        return nullptr;
    };

    int grassmann_sign = 1;

    // Вспомогательная лямбда для перемещения компонента с учетом Грассмановых прыжков
    auto move_to = [&](size_t from, size_t to) {
        if (from == to) return;
        bool is_moving_odd = back_fields[from]->is_grassmann_odd();
        
        // Если переносим нечетный элемент, считаем нечетные элементы, через которые он прыгает
        if (is_moving_odd) {
            if (from > to) { // Движемся влево
                for (size_t k = to; k < from; ++k) {
                    if (back_fields[k]->is_grassmann_odd()) grassmann_sign *= -1;
                }
            } else { // Движемся вправо
                for (size_t k = from + 1; k <= to; ++k) {
                    if (back_fields[k]->is_grassmann_odd()) grassmann_sign *= -1;
                }
            }
        }
        
        auto moving_comp = std::move(back_fields[from]);
        back_fields.erase(back_fields.begin() + static_cast<std::ptrdiff_t>(from));
        back_fields.insert(back_fields.begin() + static_cast<std::ptrdiff_t>(to), std::move(moving_comp));
    };

    // Шаг 5а: Вытягиваем внешние линии (qgraf_id < 0) вперед
    std::vector<int> external_ids;
    for (const auto& comp : back_fields) {
        if (auto* f = get_field(comp.get())) {
            if (f->get_qgraf_id().has_value() && f->get_qgraf_id().value() < 0) {
                external_ids.push_back(f->get_qgraf_id().value());
            }
        }
    }
    // Сортируем (чтобы -2 шло перед -1, как в твоем примере)
    std::sort(external_ids.begin(), external_ids.end());
    
    size_t current_target = 0;
    for (int id : external_ids) {
        for (size_t i = current_target; i < back_fields.size(); ++i) {
            auto* f = get_field(back_fields[i].get());
            if (f && f->get_qgraf_id() == id) {
                move_to(i, current_target);
                current_target++;
                break;
            }
        }
    }

    // Шаг 5б: Спаривание внутренних пропагаторов (qgraf_id > 0)
    std::vector<int> internal_ids;
    for (const auto& comp : back_fields) {
        if (auto* f = get_field(comp.get())) {
            if (f->get_qgraf_id().has_value() && f->get_qgraf_id().value() > 0) {
                internal_ids.push_back(f->get_qgraf_id().value());
            }
        }
    }
    std::sort(internal_ids.begin(), internal_ids.end());
    internal_ids.erase(std::unique(internal_ids.begin(), internal_ids.end()), internal_ids.end());

   const size_t NO_IDX = static_cast<size_t>(-1); // Константа для отсутствующего индекса

    for (int id : internal_ids) {
        size_t first_idx = NO_IDX, second_idx = NO_IDX;
        for (size_t i = current_target; i < back_fields.size(); ++i) {
            auto* f = get_field(back_fields[i].get());
            if (f && f->get_qgraf_id() == id) {
                if (first_idx == NO_IDX) first_idx = i;
                else { second_idx = i; break; }
            }
        }
        
        if (first_idx != NO_IDX && second_idx != NO_IDX) {
            // Тянем первую часть пары
            move_to(first_idx, current_target);
            // Тянем вторую часть пары рядом с первой
            move_to(second_idx, current_target + 1);

            // Шаг 6: Если оба поля "голые", ставим сопряженное (#) левее
            bool is_first_bare = back_fields[current_target]->get_type() == core::ComponentType::Field;
            bool is_second_bare = back_fields[current_target + 1]->get_type() == core::ComponentType::Field;
            if (is_first_bare && is_second_bare) {
                auto* f1 = static_cast<core::Field*>(back_fields[current_target].get());
                auto* f2 = static_cast<core::Field*>(back_fields[current_target + 1].get());
                if (!f1->has_conjugation('#') && f2->has_conjugation('#')) {
                    // Меняем их местами (с учетом Грассмана)
                    move_to(current_target + 1, current_target);
                }
            }
            current_target += 2;
        }
    }

// Шаг 7: Конвертация в источники (qgraf_id оставляем для истории/отладки)
    for (auto& comp : back_fields) {
        if (auto* f = get_field(comp.get())) {
            if (f->get_qgraf_id().value_or(-1) > 0) {
                f->convert_to_source(); // F -> j
            }

        }
    }

    // Шаг 3: Упрощение i^3 -> -i (Трик с делением по модулю)
    if (const_powers.count('i')) {
        int i_pow = const_powers['i'];
        int i_mod = i_pow % 4;
        if (i_mod == 2 || i_mod == 3) total_num.multiply_by(-1);
        const_powers['i'] = (i_mod == 1 || i_mod == 3) ? 1 : 0;
    }

    // Шаг 8: Итоговая сборка Expression
    total_num.multiply_by(grassmann_sign);
    final_expr.add_component(std::make_unique<core::NumericConstant>(total_num));
    
    for (auto [letter, power] : const_powers) {
        if (power != 0) {
            final_expr.add_component(std::make_unique<core::Constant>(letter, power));
        }
    }
    for (auto& comp : other_front) final_expr.add_component(std::move(comp));
    for (auto& comp : back_fields) final_expr.add_component(std::move(comp));

    return final_expr;
}

} // namespace dg::processor
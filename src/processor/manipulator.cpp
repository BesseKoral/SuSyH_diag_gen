#include "manipulator.h"
#include <stdexcept>
#include <map>
#include <algorithm>
#include <numeric>
#include <cmath>
#include <functional>
#include <set>

namespace dg::processor {

// Глубокое сравнение с игнорированием немых индексов интегрирования (точек, калибровок).
// Позволяет находить изоморфные физические дубликаты и СКЛАДЫВАТЬ их коэффициенты.
static bool are_components_isomorphic(const core::Component* c1, const core::Component* c2) {
    if (c1->get_type() != c2->get_type()) return false;
    
    if (c1->get_type() == core::ComponentType::Field) {
        auto* f1 = static_cast<const core::Field*>(c1);
        auto* f2 = static_cast<const core::Field*>(c2);
        return f1->get_letter() == f2->get_letter() &&
               f1->get_conjugations() == f2->get_conjugations() &&
               f1->get_qgraf_id() == f2->get_qgraf_id() &&
               f1->get_momentum_value() == f2->get_momentum_value();
    }
    else if (c1->get_type() == core::ComponentType::Operator) {
        auto* o1 = static_cast<const core::Operator*>(c1);
        auto* o2 = static_cast<const core::Operator*>(c2);
        if (o1->get_letter() != o2->get_letter() || 
            o1->get_conjugations() != o2->get_conjugations() ||
            o1->get_spinor_down() != o2->get_spinor_down() ||
            o1->get_spinor_up() != o2->get_spinor_up()) return false;
        return are_components_isomorphic(o1->get_argument(), o2->get_argument());
    }
    else if (c1->get_type() == core::ComponentType::Generator) {
        auto* g1 = static_cast<const core::Generator*>(c1);
        auto* g2 = static_cast<const core::Generator*>(c2);
        return g1->get_letter() == g2->get_letter() && 
               g1->get_conjugations() == g2->get_conjugations();
    }
    else if (c1->get_type() == core::ComponentType::ReservedConstant) {
        auto* r1 = static_cast<const core::ReservedConstant*>(c1);
        auto* r2 = static_cast<const core::ReservedConstant*>(c2);
        return r1->get_letter() == r2->get_letter() && r1->get_number() == r2->get_number();
    }
    else if (c1->get_type() == core::ComponentType::Constant) {
        auto* cc1 = static_cast<const core::Constant*>(c1);
        auto* cc2 = static_cast<const core::Constant*>(c2);
        return cc1->get_letter() == cc2->get_letter() && cc1->get_power() == cc2->get_power();
    }
    else if (c1->get_type() == core::ComponentType::Momentum) {
        auto* m1 = static_cast<const core::Momentum*>(c1);
        auto* m2 = static_cast<const core::Momentum*>(c2);
        return m1->get_letter() == m2->get_letter() && m1->get_power() == m2->get_power();
    }
    else if (c1->get_type() == core::ComponentType::DeltaFunction) {
        auto* d1 = static_cast<const core::DeltaFunction*>(c1);
        auto* d2 = static_cast<const core::DeltaFunction*>(c2);
        return d1->get_letter() == d2->get_letter();
    }
    
    return c1->is_structurally_equal(*c2);
}

static bool are_expressions_isomorphic(const core::Expression& a, const core::Expression& b) {
    const auto& comps_a = a.get_components();
    const auto& comps_b = b.get_components();
    if (comps_a.size() != comps_b.size()) return false;
    
    bool a_has_nc = !comps_a.empty() && comps_a[0]->get_type() == core::ComponentType::NumericConstant;
    bool b_has_nc = !comps_b.empty() && comps_b[0]->get_type() == core::ComponentType::NumericConstant;
    if (a_has_nc != b_has_nc) return false;
    
    std::vector<bool> matched(comps_b.size(), false);
    if (a_has_nc) matched[0] = true; 
    
    for (size_t i = (a_has_nc ? 1 : 0); i < comps_a.size(); ++i) {
        bool found = false;
        for (size_t j = (b_has_nc ? 1 : 0); j < comps_b.size(); ++j) {
            if (!matched[j] && are_components_isomorphic(comps_a[i].get(), comps_b[j].get())) {
                matched[j] = true;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}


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
        MatchedDiagram matched = match_and_branch(qgraf_diag, theory);
        if (matched.branches.empty()) continue;

        std::vector<core::Expression> unique_terms;

        for (auto& branch : matched.branches) {
            apply_index_shifts(branch);
            apply_external_kinematics(branch, theory);
            
            auto permuted_branches = generate_permutations(branch);
            
            for (auto& p_branch : permuted_branches) {
                core::Expression final_term = finalize_expression(p_branch);
                
                // ЗОЛОТОЕ ПРАВИЛО: Мы больше НЕ умножаем на S_qgraf!
                // Базовый коэффициент уже идеален благодаря правильному Декартову произведению
                // и учету экспоненциального фактора (1/n!) внутри finalize_expression.
                // Единственное что делаем — складываем изоморфные физические дубликаты.

                bool merged = false;
                for (auto& existing_term : unique_terms) {
                    if (are_expressions_isomorphic(existing_term, final_term)) {
                        auto* nc_exist = static_cast<core::NumericConstant*>(existing_term.get_components_mut()[0].get());
                        const auto* nc_new = static_cast<const core::NumericConstant*>(final_term.get_components()[0].get());
                        nc_exist->add(*nc_new);
                        merged = true;
                        break;
                    }
                }
                if (!merged) {
                    unique_terms.push_back(std::move(final_term));
                }
            }
        }
        
        // Отбрасываем слагаемые, которые взаимно уничтожились (0)
        for (auto& term : unique_terms) {
            auto* nc = static_cast<core::NumericConstant*>(term.get_components()[0].get());
            if (nc->get_numerator() != 0) {
                matched.terms.push_back(std::move(term));
            }
        }

        matched.branches.clear(); 
        final_diagrams.push_back(std::move(matched));
    }

    return final_diagrams;
}

std::vector<std::pair<core::Expression, size_t>> Manipulator::find_and_inject_matches(
    const core::Expression& qgraf_vertex, 
    const core::Theory& theory
) const {
    std::vector<std::pair<core::Expression, size_t>> matched_vertices;
    core::Expression qgraf_clone = qgraf_vertex;
    auto qgraf_fields = qgraf_clone.get_all_fields_mut();

    for (size_t t_idx = 0; t_idx < theory.vertexes.size(); ++t_idx) {
        if (!qgraf_vertex.is_topologically_equal(theory.vertexes[t_idx].content)) {
            continue;
        }

        core::Expression clone = theory.vertexes[t_idx].content;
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
        matched_vertices.push_back({std::move(clone), t_idx});
    }
    return matched_vertices;
}

namespace {

int get_coupling_order_e(const core::Expression& expr) noexcept {
    int total_power = 0;
    for (const auto& comp : expr.get_components()) {
        if (comp->get_type() == core::ComponentType::Constant) {
            const auto* cc = static_cast<const core::Constant*>(comp.get());
            if (cc->get_letter() == 'e') {
                total_power += cc->get_power();
            }
        }
    }
    return total_power;
}

} // namespace

MatchedDiagram Manipulator::match_and_branch(
    const io::QgrafVoidDiagram& qgraf_diag, 
    const core::Theory& theory
) const {
    MatchedDiagram matched;
    matched.name = qgraf_diag.name;
    matched.symmetry_factor = qgraf_diag.symmetry_factor;

    std::vector<std::vector<std::pair<core::Expression, size_t>>> candidates;
    candidates.reserve(qgraf_diag.vertices.size());

    for (const auto& qgraf_v : qgraf_diag.vertices) {
        auto matches = find_and_inject_matches(qgraf_v, theory);
        if (matches.empty()) return matched; 
        candidates.push_back(std::move(matches));
    }

    size_t num_vertices = candidates.size();
    if (num_vertices == 0) return matched;

    std::vector<size_t> indices(num_vertices, 0); 
    bool done = false;

    while (!done) {
        DiagramBranch branch;
        branch.vertices.reserve(num_vertices);
        branch.theory_indices.reserve(num_vertices);
        
        int branch_order = 0;
        for (size_t i = 0; i < num_vertices; ++i) {
            const auto& v_expr = candidates[i][indices[i]].first;
            branch_order += get_coupling_order_e(v_expr);
            branch.vertices.push_back(v_expr);
            branch.theory_indices.push_back(candidates[i][indices[i]].second);
        }

        if (theory.order <= 0 || branch_order == theory.order) {
            matched.branches.push_back(std::move(branch));
        }

        for (size_t k = num_vertices; k > 0; --k) {
            size_t i = k - 1;
            indices[i]++;
            if (indices[i] < candidates[i].size()) break; 
            indices[i] = 0;
            if (i == 0) done = true; 
        }
    }
    return matched;
}

void Manipulator::apply_index_shifts(DiagramBranch& branch) const {
    int point_offset = 0;
    int gauge_offset = 0;
    int spinor_offset = 0;
    for (auto& vertex : branch.vertices) {
        vertex.shift_indices(point_offset, gauge_offset, spinor_offset);
        point_offset = std::max(point_offset, vertex.get_max_point());
        gauge_offset = std::max(gauge_offset, vertex.get_max_gauge_index());
        spinor_offset = std::max(spinor_offset, vertex.get_max_spinor_index());
    }
}

void Manipulator::apply_external_kinematics(DiagramBranch& branch, const core::Theory& theory) const {
    const auto bare_type = theory.type.extract_bare_fields();
    const auto& type_comps = bare_type.get_components();

    bool has_even_negative_id = false;
    for (const auto& vertex : branch.vertices) {
        core::Expression vertex_copy = vertex;
        for (const auto* f : vertex_copy.get_all_fields_mut()) {
            if (f->get_qgraf_id().has_value() && *f->get_qgraf_id() < 0) {
                if ((std::abs(*f->get_qgraf_id()) % 2) == 0) {
                    has_even_negative_id = true;
                    break;
                }
            }
        }
        if (has_even_negative_id) break;
    }

    std::vector<const core::Field*> all_ext_fields;
    std::vector<const core::Field*> incoming_fields;
    std::vector<const core::Field*> outgoing_fields;
    all_ext_fields.reserve(type_comps.size());

    for (const auto& comp : type_comps) {
        const auto* f = static_cast<const core::Field*>(comp.get());
        all_ext_fields.push_back(f);
        if (f->get_momentum_value() < 0) {
            incoming_fields.push_back(f);
        } else if (f->get_momentum_value() > 0) {
            outgoing_fields.push_back(f);
        }
    }

    for (auto& vertex : branch.vertices) {
        auto fields = vertex.get_all_fields_mut();
        for (auto* f : fields) {
            if (!f->get_qgraf_id().has_value() || *f->get_qgraf_id() >= 0) {
                continue;
            }
            const int id = *f->get_qgraf_id();
            const int abs_id = std::abs(id);

            const core::Field* target_ext = nullptr;
            if (!has_even_negative_id) {
                // Основной режим (Решение А: in = ... ; out = ;): нечетные -1, -3, -5, ... в порядке Type:
                const size_t k = static_cast<size_t>((abs_id - 1) / 2);
                if (k >= all_ext_fields.size()) {
                    throw std::runtime_error(
                        "Manipulator::apply_external_kinematics: External QGRAF index " +
                        std::to_string(id) + " exceeds Type: field count"
                    );
                }
                target_ext = all_ext_fields[k];
            } else {
                // Совместимость с непустым out: нечетные -1,-3 -> incoming, четные -2,-4 -> outgoing
                if ((abs_id % 2) == 1) {
                    const size_t k = static_cast<size_t>((abs_id - 1) / 2);
                    if (k >= incoming_fields.size()) {
                        throw std::runtime_error(
                            "Manipulator::apply_external_kinematics: Incoming QGRAF index " +
                            std::to_string(id) + " out of range"
                        );
                    }
                    target_ext = incoming_fields[k];
                } else {
                    const size_t k = static_cast<size_t>((abs_id - 2) / 2);
                    if (k >= outgoing_fields.size()) {
                        throw std::runtime_error(
                            "Manipulator::apply_external_kinematics: Outgoing QGRAF index " +
                            std::to_string(id) + " out of range"
                        );
                    }
                    target_ext = outgoing_fields[k];
                }
            }

            if (!f->is_topologically_equal(*target_ext)) {
                throw std::runtime_error(
                    "Manipulator::apply_external_kinematics: External ray '" + f->get_letter() +
                    "' with qgraf_id=" + std::to_string(id) +
                    " does not match expected external field '" + target_ext->get_letter() + "' in Type:"
                );
            }

            f->set_momentum_value(target_ext->get_momentum_value());
        }
    }
}

struct IntraVertexGroup {
    std::vector<size_t> slot_indices;
    std::vector<std::vector<int>> all_id_permutations;
};

using PairingSignature = std::vector<std::pair<int, int>>;

std::vector<DiagramBranch> Manipulator::generate_permutations(
    const DiagramBranch& base_branch
) const {
    DiagramBranch current_branch = base_branch;
    current_branch.multiplicity = 1;

    std::vector<core::Field*> flat_fields;
    std::vector<IntraVertexGroup> groups;

    for (auto& vertex : current_branch.vertices) {
        std::map<std::string, std::vector<size_t>> local_groups;
        auto fields = vertex.get_all_fields_mut();
        for (auto* f : fields) {
            if (!f->get_qgraf_id().has_value()) {
                throw std::logic_error("Manipulator::generate_permutations: Field is missing qgraf_id");
            }
            const size_t slot_u = flat_fields.size();
            flat_fields.push_back(f);

            std::string key = f->get_letter();
            if (f->get_number() != 0) {
                key += '#';
                key += std::to_string(f->get_number());
            }
            key += ':';
            for (char c : f->get_conjugations()) {
                key += c;
            }
            local_groups[key].push_back(slot_u);
        }

        for (auto& [key, slot_vec] : local_groups) {
            if (slot_vec.size() > 1U) {
                IntraVertexGroup group;
                group.slot_indices = std::move(slot_vec);

                std::vector<int> ids;
                ids.reserve(group.slot_indices.size());
                for (size_t u : group.slot_indices) {
                    ids.push_back(*flat_fields[u]->get_qgraf_id());
                }
                std::sort(ids.begin(), ids.end());

                // Перебираем ВСЕ m! индексных перестановок слотов (даже при совпадающих id самозамыканий!)
                std::vector<size_t> p_indices(ids.size());
                std::iota(p_indices.begin(), p_indices.end(), 0U);
                do {
                    std::vector<int> current_perm;
                    current_perm.reserve(ids.size());
                    for (size_t idx : p_indices) {
                        current_perm.push_back(ids[idx]);
                    }
                    group.all_id_permutations.push_back(std::move(current_perm));
                } while (std::next_permutation(p_indices.begin(), p_indices.end()));

                groups.push_back(std::move(group));
            }
        }
    }

    std::vector<DiagramBranch> result_branches;
    const size_t num_groups = groups.size();
    if (num_groups == 0U) {
        result_branches.push_back(std::move(current_branch));
        return result_branches;
    }

    std::map<PairingSignature, size_t> sig_to_branch_idx;
    std::vector<size_t> indices(num_groups, 0U);
    bool done = false;

    while (!done) {
        for (size_t g_idx = 0; g_idx < num_groups; ++g_idx) {
            const auto& current_ids = groups[g_idx].all_id_permutations[indices[g_idx]];
            for (size_t k = 0; k < groups[g_idx].slot_indices.size(); ++k) {
                flat_fields[groups[g_idx].slot_indices[k]]->set_qgraf_id(current_ids[k]);
            }
        }

        // Строим каноническую сигнатуру спаривания слотов PairingSignature
        std::map<int, std::vector<int>> internal_endpoints;
        PairingSignature sig;
        sig.reserve(flat_fields.size());

        for (size_t u = 0; u < flat_fields.size(); ++u) {
            const int cid = *flat_fields[u]->get_qgraf_id();
            if (cid < 0) {
                sig.emplace_back(cid, static_cast<int>(u));
            } else {
                internal_endpoints[cid].push_back(static_cast<int>(u));
            }
        }

        for (const auto& [cid, endpoints] : internal_endpoints) {
            if (endpoints.size() != 2U) {
                throw std::runtime_error(
                    "Manipulator::generate_permutations: Internal propagator id=" +
                    std::to_string(cid) + " does not have exactly 2 endpoints"
                );
            }
            sig.emplace_back(
                std::min(endpoints[0], endpoints[1]),
                std::max(endpoints[0], endpoints[1])
            );
        }
        std::sort(sig.begin(), sig.end());

        auto [it, inserted] = sig_to_branch_idx.emplace(std::move(sig), result_branches.size());
        if (inserted) {
            DiagramBranch representative = current_branch;
            representative.multiplicity = 1;
            result_branches.push_back(std::move(representative));
        } else {
            result_branches[it->second].multiplicity += 1;
        }

        for (size_t k = num_groups; k > 0U; --k) {
            const size_t g_idx = k - 1U;
            indices[g_idx]++;
            if (indices[g_idx] < groups[g_idx].all_id_permutations.size()) break;
            indices[g_idx] = 0U;
            if (g_idx == 0U) done = true;
        }
    }

    return result_branches;
}

core::Expression Manipulator::finalize_expression(DiagramBranch& branch) const {
    core::Expression final_expr;
    core::NumericConstant total_num(1, 1);
    std::map<char, int> const_powers;
    std::vector<std::unique_ptr<core::Component>> other_front;
    std::vector<std::unique_ptr<core::Component>> back_fields;

    // Считаем экспоненциальный коэффициент 1/n! (Фундамент теоремы Вика)
    std::map<size_t, int> counts;
    for (size_t t_idx : branch.theory_indices) {
        counts[t_idx]++;
    }
    std::int64_t denom = 1;
    for (auto const& [idx, count] : counts) {
        std::int64_t fact = 1;
        for (int k = 2; k <= count; ++k) fact *= k;
        denom *= fact;
    }
    total_num.multiply_by(core::NumericConstant(1, denom));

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
                other_front.push_back(std::move(comp));
            }
        }
    }

    auto get_field = [](core::Component* c) -> core::Field* {
        core::Component* curr = c;
        while (curr && curr->get_type() == core::ComponentType::Operator) {
            curr = static_cast<core::Operator*>(curr)->get_argument_mut();
        }
        if (curr && curr->get_type() == core::ComponentType::Field) return static_cast<core::Field*>(curr);
        return nullptr;
    };

    int grassmann_sign = 1;

    auto move_to = [&](size_t from, size_t to) {
        if (from == to) return;
        bool is_moving_odd = back_fields[from]->is_grassmann_odd();
        if (is_moving_odd) {
            if (from > to) { 
                for (size_t k = to; k < from; ++k) if (back_fields[k]->is_grassmann_odd()) grassmann_sign *= -1;
            } else { 
                for (size_t k = from + 1; k <= to; ++k) if (back_fields[k]->is_grassmann_odd()) grassmann_sign *= -1;
            }
        }
        auto moving_comp = std::move(back_fields[from]);
        back_fields.erase(back_fields.begin() + static_cast<std::ptrdiff_t>(from));
        back_fields.insert(back_fields.begin() + static_cast<std::ptrdiff_t>(to), std::move(moving_comp));
    };

    std::vector<int> external_ids;
    for (const auto& comp : back_fields) {
        if (auto* f = get_field(comp.get())) {
            if (f->get_qgraf_id().has_value() && f->get_qgraf_id().value() < 0) {
                external_ids.push_back(f->get_qgraf_id().value());
            }
        }
    }
    std::sort(external_ids.begin(), external_ids.end(), [](int a, int b) noexcept {
        return std::abs(a) < std::abs(b);
    });
    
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
    const size_t NO_IDX = static_cast<size_t>(-1); 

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
            move_to(first_idx, current_target);
            move_to(second_idx, current_target + 1);

            bool is_first_bare = back_fields[current_target]->get_type() == core::ComponentType::Field;
            bool is_second_bare = back_fields[current_target + 1]->get_type() == core::ComponentType::Field;
            if (is_first_bare && is_second_bare) {
                auto* f1 = static_cast<core::Field*>(back_fields[current_target].get());
                auto* f2 = static_cast<core::Field*>(back_fields[current_target + 1].get());
                if (!f1->has_conjugation('#') && f2->has_conjugation('#')) {
                    move_to(current_target + 1, current_target);
                }
            }
            current_target += 2;
        }
    }

    // --- Топологическая Канонизация внутренних qgraf_id ---
    // Это залог того, что дубликаты из-за симметрии узлов (как в d9) получат одинаковые ID!
    std::map<int, std::vector<core::Component*>> id_to_comps;
    for (auto& comp : back_fields) {
        if (auto* f = get_field(comp.get())) {
            if (f->get_qgraf_id().value_or(-1) > 0) {
                id_to_comps[f->get_qgraf_id().value()].push_back(comp.get());
                f->convert_to_source(); 
            }
        }
    }
    
    // ВНИМАНИЕ: Сигнатура игнорирует немые индексы _point и ^gauge. 
    // Это позволяет симметричным линиям из разных узлов получать ИДЕНТИЧНЫЕ сигнатуры!
    std::function<std::string(const core::Component*)> get_comp_sig = [&](const core::Component* c) -> std::string {
        if (!c) return "";
        if (c->get_type() == core::ComponentType::Operator) {
            auto* op = static_cast<const core::Operator*>(c);
            std::string s = op->get_letter();
            auto conjs = op->get_conjugations();
            std::sort(conjs.begin(), conjs.end());
            for (char conj : conjs) s += conj;
            if (op->get_spinor_down().has_value()) s += "{_" + std::to_string(op->get_spinor_down().value()) + "}";
            if (op->get_spinor_up().has_value()) s += "{^" + std::to_string(op->get_spinor_up().value()) + "}";
            return s + "(" + get_comp_sig(op->get_argument()) + ")";
        } else if (c->get_type() == core::ComponentType::Field) {
            auto* f = static_cast<const core::Field*>(c);
            std::string s = f->get_letter();
            auto conjs = f->get_conjugations();
            std::sort(conjs.begin(), conjs.end());
            for (char conj : conjs) s += conj;
            s += "{" + std::to_string(f->get_momentum_value()) + "}"; // momentum важен, а point и gauge игнорируем!
            return s;
        }
        return "";
    };

    struct PairInfo {
        int old_id;
        std::string sig;
        std::vector<core::Component*> comps;
    };
    std::vector<PairInfo> pairs;
    
    for (auto& [id, comps] : id_to_comps) {
        if (comps.size() == 2) {
            std::string s1 = get_comp_sig(comps[0]);
            std::string s2 = get_comp_sig(comps[1]);
            if (s1 > s2) std::swap(s1, s2);
            pairs.push_back({id, s1 + "::" + s2, comps});
        }
    }
    
    std::sort(pairs.begin(), pairs.end(), [](const PairInfo& a, const PairInfo& b) {
        if (a.sig != b.sig) return a.sig < b.sig;
        return a.old_id < b.old_id; 
    });
    
    int new_id = 1;
    for (auto& p : pairs) {
        for (auto* c : p.comps) {
            auto* f = get_field(c);
            if (f) f->set_qgraf_id(new_id);
        }
        new_id++;
    }

    if (const_powers.count('i')) {
        int i_pow = const_powers['i'];
        int i_mod = (i_pow % 4 + 4) % 4;
        if (i_mod == 2 || i_mod == 3) total_num.multiply_by(-1);
        const_powers['i'] = (i_mod == 1 || i_mod == 3) ? 1 : 0;
    }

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
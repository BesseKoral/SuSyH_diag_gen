#pragma once

#include <vector>
#include <string>
#include <utility>
#include "../core/entities.h"
#include "../io/qgraf_parser.h"

namespace dg::processor {

struct DiagramBranch {
    std::vector<core::Expression> vertices;
    std::vector<size_t> theory_indices;
    std::int64_t multiplicity{1}; // Кратность эквивалентных спариваний Вика внутри ветки
};

struct MatchedDiagram {
    std::string name;
    core::NumericConstant symmetry_factor{1, 1};

    std::vector<DiagramBranch> branches;
    std::vector<core::Expression> terms;
};

class Manipulator {
public:
    Manipulator() = default;

    [[nodiscard]] std::vector<MatchedDiagram> process(
        const core::Theory& theory, 
        const std::vector<io::QgrafVoidDiagram>& qgraf_diagrams
    ) const;

    // Группирует все \prod (m_{v,g}!) внутривершинных перестановок тождественных полей
    // по канонической сигнатуре ребер PairingSignature с точным подсчетом кратности multiplicity.
    [[nodiscard]] std::vector<DiagramBranch> generate_permutations(
        const DiagramBranch& base_branch
    ) const;

private:

    [[nodiscard]] MatchedDiagram match_and_branch(
        const io::QgrafVoidDiagram& qgraf_diag, 
        const core::Theory& theory
    ) const;

    [[nodiscard]] std::vector<std::pair<core::Expression, size_t>> find_and_inject_matches(
        const core::Expression& qgraf_vertex, 
        const core::Theory& theory
    ) const;

    void apply_index_shifts(DiagramBranch& branch) const;

    void apply_external_kinematics(DiagramBranch& branch, const core::Theory& theory) const;

    [[nodiscard]] core::Expression finalize_expression(
        DiagramBranch& branch,
        const core::NumericConstant& qgraf_symmetry_factor
    ) const;
};

} // namespace dg::processor
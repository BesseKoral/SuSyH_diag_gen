#pragma once

#include <vector>
#include <string>
#include "../core/entities.h"
#include "../io/qgraf_parser.h"

namespace dg::processor {


struct DiagramBranch {
    std::vector<core::Expression> vertices;
};

struct MatchedDiagram {
    std::string name;                            
    core::NumericConstant symmetry_factor{1, 1};       

    // Промежуточный этап: сырые ветки после декартова произведения
    std::vector<DiagramBranch> branches; 
    
    // Итоговый этап: готовые аналитические выражения (слагаемые)
    std::vector<core::Expression> terms; 
};

// ... 


class Manipulator {
public:
    Manipulator() = default;

    [[nodiscard]] std::vector<MatchedDiagram> process(
        const core::Theory& theory, 
        const std::vector<io::QgrafVoidDiagram>& qgraf_diagrams
    ) const;

private:

    [[nodiscard]] MatchedDiagram match_and_branch(
        const io::QgrafVoidDiagram& qgraf_diag, 
        const core::Theory& theory
    ) const;

    [[nodiscard]] std::vector<core::Expression> find_and_inject_matches(
        const core::Expression& qgraf_vertex, 
        const core::Theory& theory
    ) const;

    void apply_index_shifts(DiagramBranch& branch) const;

    void calculate_exponential_factor(DiagramBranch& branch) const;
    

    [[nodiscard]] std::vector<DiagramBranch> generate_permutations(
        const DiagramBranch& base_branch
    ) const;

    void apply_external_kinematics(DiagramBranch& branch, const core::Theory& theory) const;

    // 2. В класс Manipulator добавляем приватный метод финализации

    [[nodiscard]] core::Expression finalize_expression(DiagramBranch& branch) const;
};

} // namespace dg::processor
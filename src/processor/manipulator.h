#pragma once

#include <vector>
#include <string>
#include <map>
#include "../core/entities.h"
#include "../io/qgraf_parser.h"

namespace dg::processor {

// Одно конкретное слагаемое одной диаграммы (набор AST-вершин с ID)
struct DiagramVariation {
    std::vector<dg::core::Expression> vertices; // Вершины с проставленными ID
    std::string parent_qgraf_name;             // "d4"
    std::string symmetry_factor;               // "1/2"
};

class Manipulator {
public:
    explicit Manipulator(const dg::core::Theory& theory);

    // Главный метод: берет скелет из Qgraf и превращает его в список аналитических вариаций
    std::vector<DiagramVariation> process_diagram(const dg::io::QgrafDiagram& q_diagram);

private:
    const dg::core::Theory& theory_;

    // Вспомогательные структуры для поиска
    struct FieldSkeleton {
        std::string name;
        int qgraf_id;
    };

    // Проверяет, подходит ли AST-выражение под набор линий из Qgraf
    // Если подходит, возвращает список всех возможных способов расставить ID
    std::vector<dg::core::Expression> match_vertex(
        const dg::core::Vertex& theory_vertex, 
        const dg::io::QgrafVertex& q_vertex
    );

    // Рекурсивный генератор декартова произведения комбинаций вершин
    void generate_combinations(
        const std::vector<std::vector<dg::core::Expression>>& candidates_per_slot,
        size_t slot_idx,
        std::vector<dg::core::Expression>& current_combination,
        std::vector<DiagramVariation>& results,
        const dg::io::QgrafDiagram& q_diagram
    );
};

} // namespace dg::processor
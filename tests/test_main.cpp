#include <iostream>
#include <string>
#include <fstream>
#include <vector>
#include <filesystem>
#include <stdexcept>

#include "../src/io/theory_parser.h"
#include "../src/io/qgraf_parser.h"
#include "../src/adapter/qgraf_runner.h"
#include "../src/processor/manipulator.h"
#include "../src/core/entities.h"

namespace fs = std::filesystem;

// Честный рекурсивный принтер AST-дерева, чтобы выводить реальные данные из памяти, а не хардкод
std::string component_to_string(const dg::core::Component* comp) {
    if (!comp) return "";
    using namespace dg::core;

    switch (comp->get_type()) {
        case ComponentType::NumericConstant: {
            auto* nc = static_cast<const NumericConstant*>(comp);
            if (nc->get_denominator() == 1) return std::to_string(nc->get_numerator());
            return std::to_string(nc->get_numerator()) + "/" + std::to_string(nc->get_denominator());
        }
        case ComponentType::Constant: {
            auto* c = static_cast<const Constant*>(comp);
            std::string res(1, c->get_letter());
            if (c->get_power() != 1) res += "^" + std::to_string(c->get_power());
            return res;
        }
        case ComponentType::Generator: {
            auto* g = static_cast<const Generator*>(comp);
            std::string res(1, g->get_letter());
            for (char c : g->get_conjugations()) res += c;
            for (const auto& idx : g->get_indices()) {
                res += (idx.is_up ? "^" : "_") + std::to_string(idx.value);
            }
            return res;
        }
        case ComponentType::ReservedConstant: {
            auto* rc = static_cast<const ReservedConstant*>(comp);
            return std::string(1, rc->get_letter()) + std::to_string(rc->get_number()) + "{" + std::to_string(rc->get_momentum_value()) + "}";
        }
        case ComponentType::Field: {
            auto* f = static_cast<const Field*>(comp);
            std::string res;
            if (f->get_qgraf_id().has_value()) res += "[" + std::to_string(f->get_qgraf_id().value()) + "]";
            res += f->get_letter();
            for (char c : f->get_conjugations()) res += c;
            if (f->get_number() != 0) res += "_" + std::to_string(f->get_number());
            if (f->get_gauge_index() != 0) res += "^" + std::to_string(f->get_gauge_index());
            if (f->get_momentum_value() != 0) res += "{" + std::to_string(f->get_momentum_value()) + "}";
            return res;
        }
        case ComponentType::Operator: {
            auto* op = static_cast<const Operator*>(comp);
            std::string res;
            
            // Вытягиваем ID из внутреннего поля наверх (как в твоей доке: [2]D#_1(...))
            const Component* inner = op->get_argument();
            while (inner && inner->get_type() == ComponentType::Operator) {
                inner = static_cast<const Operator*>(inner)->get_argument();
            }
            if (inner && inner->get_type() == ComponentType::Field) {
                auto* f = static_cast<const Field*>(inner);
                if (f->get_qgraf_id().has_value()) res += "[" + std::to_string(f->get_qgraf_id().value()) + "]";
            }
            
            res += op->get_letter();
            for (char c : op->get_conjugations()) res += c;
            if (op->get_point() != 0) res += "_" + std::to_string(op->get_point());
            
            if (op->get_spinor_down().has_value() || op->get_spinor_up().has_value()) {
                res += "{";
                if (op->get_spinor_down().has_value()) res += "_" + std::to_string(op->get_spinor_down().value());
                if (op->get_spinor_up().has_value()) res += "^" + std::to_string(op->get_spinor_up().value());
                res += "}";
            }
            res += "(" + component_to_string(op->get_argument()) + ")";
            return res;
        }
        case ComponentType::DeltaFunction: {
            auto* d = static_cast<const DeltaFunction*>(comp);
            return std::string(1, d->get_letter()) + "_{" + std::to_string(d->get_momentum_value()) + "}{" + std::to_string(d->get_point1()) + std::to_string(d->get_point2()) + "}";
        }
        case ComponentType::Momentum: {
            auto* m = static_cast<const Momentum*>(comp);
            return std::string(1, m->get_letter()) + "{" + std::to_string(m->get_momentum_value()) + "^" + std::to_string(m->get_power()) + "}";
        }
        default:
            return "<UNKNOWN>";
    }
}

std::string expression_to_string(const dg::core::Expression& expr) {
    std::string result;
    const auto& components = expr.get_components();
    for (size_t i = 0; i < components.size(); ++i) {
        // Костыль для оператора: очищаем ID внутри его строкового представления, 
        // так как мы вытянули его перед буквой D
        std::string comp_str = component_to_string(components[i].get());
        if (components[i]->get_type() == dg::core::ComponentType::Operator) {
            size_t bracket_pos = comp_str.find('[');
            size_t bracket_end = comp_str.find(']');
            if (bracket_pos != std::string::npos && bracket_end != std::string::npos && bracket_pos > 0) {
                comp_str.erase(bracket_pos, bracket_end - bracket_pos + 1);
            }
        }
        
        result += comp_str;
        if (i + 1 < components.size()) result += "*";
    }
    return result;
}

void run_full_pipeline() {
    // Твои жесткие пути
    std::string qgraf_bin_dir = "/home/korkal/programming/Science/qgraf-3.6.10/";
    std::string output_target_dir = "/home/korkal/programming/Science/diag_gen_ref/tests/debug_qgraf_files/";
    
    // Создаем папку вывода, если ее нет
    if (!fs::exists(output_target_dir)) {
        fs::create_directories(output_target_dir);
    }

    // 1. Исходные данные (ВХОДНОЙ ФАЙЛ)
    std::string raw_theory = R"(Type:
F#_1^1{-1}*F_1^1{1}
Option:
Loops:
2
Order:
4
Propagators:
V_1^1{1}*V_2^1{1}
2*i*e^0*I{1^-2}*K4{1}*d_{1}{12}
F#_1^1{1}*F_2^1{1}
-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))
Vertexes:
1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}
-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})
-1/16*e*f^1^2^3*K2{6}*D#_1(V_1^1{6})*V_1^2{-3}*D_1{_1}(V_1^3{-2})
-1/16*e*f^1^2^3*K2{6}*V_1^1{6}*V_1^2{-3}*D_1{_1}(V_1^3{-2})
)";

    std::cout << ">> [1/6] Парсинг теории (TheoryParser)...\n";
    dg::io::TheoryParser t_parser(raw_theory);
    dg::core::Theory theory = t_parser.parse();

    std::cout << ">> [2/6] Настройка QgrafRunner...\n";
    dg::adapter::QgrafConfig config = dg::adapter::QgrafConfig::from_qgraf_dir(qgraf_bin_dir);
    // Выкидываем временные файлы куграфа прямо в твою дебаг папку
    config.workspace_dir = output_target_dir + "qgraf_workspace";
    config.cleanup_after_run = false; // Оставляем qgraf.dat и model.mod живыми
    
    dg::adapter::QgrafRunner runner(config);
    
    std::cout << ">> [3/6] Запуск бинарника Qgraf...\n";
    // БЕЗ ЗАГЛУШЕК. Упадет, если бинарника нет или он выдал ошибку.
    std::string qgraf_raw_output = runner.generate_diagrams(theory);

    std::cout << ">> [4/6] Парсинг вывода Qgraf (QgrafOutputParser)...\n";
    dg::io::QgrafOutputParser q_parser(qgraf_raw_output);
    std::vector<dg::io::QgrafDiagram> generated_diagrams = q_parser.parse();

    std::cout << ">> [5/6] Сопоставление вершин (Manipulator)...\n";
    dg::processor::Manipulator manipulator(theory);

    std::cout << ">> [6/6] Запись результата в файл...\n\n";
    
    std::string final_file_path = output_target_dir + "final_diagrams.txt";
    std::ofstream out_file(final_file_path);
    if (!out_file) {
        throw std::runtime_error("Не удалось открыть файл для записи: " + final_file_path);
    }

    for (const auto& q_diag : generated_diagrams) {
        auto variations = manipulator.process_diagram(q_diag);
        
        // Печатаем только d4 для чистоты вывода (как ты просил в примере)
        // Убери этот if, если хочешь видеть ВСЕ диаграммы
        if (q_diag.name != "d4") continue;

        std::string header = "========================================\nDIAGRAM: " + q_diag.name + "\n";
        header += "Symmetry Factor: " + q_diag.symmetry_factor + "\n========================================\n";
        std::cout << header; out_file << header;

        int var_idx = 1;
        for (const auto& var : variations) {
            
            // Формируем твой заголовок: d4_1(перестановка 1-1 1-2 2-3 2-4)
            std::string sub_header = "\n" + var.parent_qgraf_name + "_" + std::to_string(var_idx) + "(перестановка ";
            for (size_t i = 0; i < var.theory_indices.size(); ++i) {
                sub_header += std::to_string(var.theory_indices[i]) + "-" + std::to_string(i + 1);
                if (i + 1 < var.theory_indices.size()) sub_header += " ";
            }
            sub_header += ")\n";
            
            std::cout << sub_header; out_file << sub_header;

            // Выводим честно собранные строки прямо из памяти
            for (const auto& v_expr : var.vertices) {
                std::string v_str = expression_to_string(v_expr) + "\n";
                std::cout << v_str; out_file << v_str;
            }

            var_idx++;
        }
    }
    
    out_file.close();
    std::cout << "\n[УСПЕХ] Полный E2E прогон завершен. Результат лежит в:\n" << final_file_path << "\n";
}

int main() {
    try {
        run_full_pipeline();
    } catch (const std::exception& e) {
        std::cerr << "\n[КРИТИЧЕСКАЯ ОШИБКА]: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
#include <iostream>
#include <fstream>
#include <filesystem>
#include <string>
#include <chrono> // <--- ДОБАВЛЕНО ДЛЯ ЗАМЕРА ВРЕМЕНИ

#include "theory_parser.h"
#include "qgraf_runner.h"
#include "qgraf_parser.h"
#include "manipulator.h"
#include "entities.h"

// ========================================================================
// ВРЕМЕННЫЙ ПРИНТЕР (Для вывода AST обратно в строку)
// ========================================================================
std::string component_to_string(const dg::core::Component* comp) {
    using namespace dg::core;
    if (!comp) return "";

    auto type = comp->get_type();
    std::string res;

    if (type == ComponentType::NumericConstant) {
        auto* nc = static_cast<const NumericConstant*>(comp);
        if (nc->get_denominator() == 1) return std::to_string(nc->get_numerator());
        return std::to_string(nc->get_numerator()) + "/" + std::to_string(nc->get_denominator());
    } 
    else if (type == ComponentType::Constant) {
        auto* cc = static_cast<const Constant*>(comp);
        res += cc->get_letter();
        if (cc->get_power() != 1) res += "^" + std::to_string(cc->get_power());
        return res;
    }
    else if (type == ComponentType::Field) {
        auto* f = static_cast<const Field*>(comp);
        if (f->get_qgraf_id().has_value()) res += "[" + std::to_string(f->get_qgraf_id().value()) + "]";
        res += f->get_letter();
        for (char c : f->get_conjugations()) res += c;
        if (f->get_point() != 0) res += "_" + std::to_string(f->get_point());
        if (f->get_gauge_index() != 0) res += "^" + std::to_string(f->get_gauge_index());
        if (f->get_momentum_value() != 0) res += "{" + std::to_string(f->get_momentum_value()) + "}";
        return res;
    }
    else if (type == ComponentType::Operator) {
        auto* op = static_cast<const Operator*>(comp);
        res += op->get_letter();
        for (char c : op->get_conjugations()) res += c;
        if (op->get_point() != 0) res += "_" + std::to_string(op->get_point());
        if (op->get_spinor_down().has_value()) res += "{_" + std::to_string(op->get_spinor_down().value()) + "}";
        if (op->get_spinor_up().has_value()) res += "{^" + std::to_string(op->get_spinor_up().value()) + "}";
        res += "(" + component_to_string(op->get_argument()) + ")";
        return res;
    }
    else if (type == ComponentType::Generator) {
        auto* g = static_cast<const Generator*>(comp);
        res += g->get_letter();
        for (char c : g->get_conjugations()) res += c;
        for (const auto& idx : g->get_indices()) {
            res += (idx.is_up ? "^" : "_") + std::to_string(idx.value);
        }
        return res;
    }
    else if (type == ComponentType::ReservedConstant) {
        auto* rc = static_cast<const ReservedConstant*>(comp);
        res += rc->get_letter();
        if (rc->get_number() != 0) res += std::to_string(rc->get_number());
        if (rc->get_momentum_value() != 0) res += "{" + std::to_string(rc->get_momentum_value()) + "}";
        return res;
    }
    // Momentum, Delta, ComplexConstant можно добавить по аналогии, 
    // но для нашего тестового вывода этого хватит.
    return "[UNPRINTABLE_COMPONENT]";
}

std::string expression_to_string(const dg::core::Expression& expr) {
    std::string res;
    const auto& comps = expr.get_components();
    for (size_t i = 0; i < comps.size(); ++i) {
        res += component_to_string(comps[i].get());
        if (i + 1 < comps.size()) res += "*";
    }
    return res;
}

// ========================================================================
// MAIN: Главный прогон
// ========================================================================
int main() {
    try {
        // 1. Устанавливаем пути
        // ПАПКА С БИНАРНИКОМ И form.sty
        std::filesystem::path qgraf_bin_dir = "/home/korkal/programming/Science/qgraf-3.6.10/";
        
        // ПАПКА ДЛЯ ВРЕМЕННЫХ ФАЙЛОВ (Песочница)
        std::filesystem::path qgraf_files_dir = "/home/korkal/programming/Science/diag_gen_ref/tests/debug_qgraf_files/";
        
        // ПАПКА ДЛЯ ИТОГОВОГО ВЫВОДА
        std::filesystem::path progon_dir = "/home/korkal/programming/Science/diag_gen_ref/tests/Test_progon/";
        
        std::filesystem::create_directories(qgraf_files_dir);
        std::filesystem::create_directories(progon_dir);

        std::filesystem::path progon_file = progon_dir / "progon.txt";

        // 2. Исходная теория
        std::string raw_theory = 
            "Type:\n"
            "F#_1^1{-1}*F_1^1{1}\n"
            "Option:\n"
            "Loops:\n"
            "1\n"
            "Order:\n"
            "4\n"
            "Propagators:\n"
            "V_1^1{1}*V_2^1{1}\n"
            "2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
            "F#_1^1{1}*F_2^1{1}\n"
            "-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
            "C|#_1^1{1}*C_2^1{1}\n"
            "-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
            "C#_1^1{1}*C|_2^1{1}\n"
            "-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
            "Vertexes:\n"
            "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
            "1/2*i*e^2*T^1_2^3*T^4_3^5*F#_1^2{30}*V_1^1{-3}*V_1^4{-5}*F_1_5{-2}\n"
            "1/3*i*e^3*T^1_2^3*T^4_3^5*T^6_5^7*F#_1^2{210}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*F_1_7{-2}\n"
            "1/6*i*e^4*T^1_2^3*T^4_3^5*T^6_5^7*T^8_7^9*F#_1^2{1890}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*V_1^8{-9}*F_1_9{-2}\n"
            "-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})\n"
            "1/128*e*f^1^2^3*K1*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1(D#_1(D_1{_1}(V_1^3{-2})))\n"
            "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
            "1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
            "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C_1^3{-2}\n"
            "1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C_1^3{-2}\n"
            "1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}\n"
            "1/12*i*e^2*f^1^2^3*f^3^4^5*C|#_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}\n"
            "-1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C_1^5{-2}\n"
            "-1/12*i*e^2*f^1^2^3*f^3^4^5*C|#_1^1{30}*V_1^2{-3}*V_1^4{-5}*C_1^5{-2}\n";

        std::cout << ">>> 1. Парсинг теории..." << std::endl;
        dg::io::TheoryParser theory_parser(raw_theory);
        dg::core::Theory theory = theory_parser.parse();

        // --- СТАРТ ТАЙМЕРА ЧИСТОЙ ГЕНЕРАЦИИ ---
        auto gen_start_time = std::chrono::high_resolution_clock::now();

        std::cout << ">>> 2. Запуск Qgraf..." << std::endl;
        
        // Используем раздельные директории
        dg::adapter::QgrafConfig config = dg::adapter::QgrafConfig::from_qgraf_dir(
            qgraf_bin_dir,    // Откуда брать a.out и form.sty
            qgraf_files_dir,  // Куда писать qgraf.dat, model.mod, output.txt
            "a.out"           // Имя бинарника
        );
        // Отключаем очистку, чтобы ты мог посмотреть промежуточные файлы
        config.cleanup_after_run = false; 
        config.verbose_debug = true;      

        dg::adapter::QgrafRunner runner(config);
        std::string qgraf_output = runner.generate_diagrams(theory);

        std::cout << ">>> 3. Парсинг вывода Qgraf..." << std::endl;
        dg::io::QgrafParser q_parser(qgraf_output);
        auto void_diagrams = q_parser.parse();

        std::cout << ">>> 4. Аналитическая обработка (Manipulator)..." << std::endl;
        dg::processor::Manipulator manipulator;
        auto final_diagrams = manipulator.process(theory, void_diagrams);

        // --- ФИНИШ ТАЙМЕРА ЧИСТОЙ ГЕНЕРАЦИИ ---
        auto gen_end_time = std::chrono::high_resolution_clock::now();
        auto gen_duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(gen_end_time - gen_start_time).count();

        std::cout << ">>> 5. Запись результатов в " << progon_file.string() << "..." << std::endl;
        std::ofstream out(progon_file);
        if (!out) throw std::runtime_error("Не удалось открыть файл для записи progon.txt");

        int total_topologies = 0;
        int total_terms = 0;

        for (const auto& diag : final_diagrams) {
            total_topologies++;
            out << diag.name << ":\n";
            int count = 1;
            for (const auto& term : diag.terms) {
                out << "  " << diag.name << "_term_" << count++ << ":\n";
                out << "  " << expression_to_string(term) << "\n\n";
                total_terms++;
            }
            out << "--------------------------------------------------\n";
        }

        std::cout << "==================================================\n";
        std::cout << ">>> УСПЕШНО ЗАВЕРШЕНО!\n";
        std::cout << ">>> СТАТИСТИКА ПРОГОНА:\n";
        std::cout << "    Успешно сопоставлено топологий Qgraf: " << total_topologies << "\n";
        std::cout << "    Сгенерировано итоговых слагаемых:     " << total_terms << "\n";
        std::cout << "    Чистое время генерации (без вывода):  " << gen_duration_ms << " мс\n";
        std::cout << "==================================================\n";
        std::cout << "Результаты сохранены в: " << progon_file.string() << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "\n[КРИТИЧЕСКАЯ ОШИБКА]: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
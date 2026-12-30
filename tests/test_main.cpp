#include <cstdlib>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <string>
#include <chrono>

#include "io/theory_parser.h"
#include "adapter/qgraf_runner.h"
#include "io/qgraf_parser.h"
#include "io/serializer.h"
#include "processor/manipulator.h"
#include "core/entities.h"

int main() {
    try {
        const char* env_qgraf_dir = std::getenv("DG_QGRAF_DIR");
        std::filesystem::path qgraf_bin_dir = (env_qgraf_dir != nullptr)
            ? std::filesystem::path(env_qgraf_dir)
            : std::filesystem::path("/home/korkal/programming/Science/qgraf-3.6.10/");

        // Изолируем рабочую папку песочницы вне дерева исходников Git
        const std::filesystem::path sandbox_root = std::filesystem::temp_directory_path() / "dg_sandbox";
        const std::filesystem::path qgraf_files_dir = sandbox_root / "qgraf_workspace";
        const std::filesystem::path progon_file = sandbox_root / "progon.txt";
        std::filesystem::create_directories(qgraf_files_dir);

        std::string raw_theory = 
            "Type:\nF#_1^1{-1}*F_1^1{1}\nOption:\nLoops:\n2\nOrder:\n4\nPropagators:\n"
            "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\nF#_1^1{1}*F_2^1{1}\n"
            "-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\nC|#_1^1{1}*C_2^1{1}\n"
            "-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\nC#_1^1{1}*C|_2^1{1}\n"
            "-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\nVertexes:\n"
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

        auto gen_start_time = std::chrono::high_resolution_clock::now();

        std::cout << ">>> 2. Запуск Qgraf..." << std::endl;
        dg::adapter::QgrafConfig config = dg::adapter::QgrafConfig::from_qgraf_dir(
            qgraf_bin_dir, qgraf_files_dir, "a.out"
        );
        config.cleanup_after_run = false; 

        dg::adapter::QgrafRunner runner(config);
        std::string qgraf_output = runner.generate_diagrams(theory);

        std::cout << ">>> 3. Парсинг вывода Qgraf..." << std::endl;
        dg::io::QgrafParser q_parser(qgraf_output);
        auto void_diagrams = q_parser.parse();

        std::cout << ">>> 4. Аналитическая обработка (Manipulator)..." << std::endl;
        dg::processor::Manipulator manipulator;
        auto final_diagrams = manipulator.process(theory, void_diagrams);

        auto gen_end_time = std::chrono::high_resolution_clock::now();
        auto gen_duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(gen_end_time - gen_start_time).count();

        std::cout << ">>> 5. Запись результатов в " << progon_file.string() << "..." << std::endl;
        std::ofstream out(progon_file);
        
        int total_terms = 0;
        for (const auto& diag : final_diagrams) {
            out << diag.name << ":\n";
            int count = 1;
            for (const auto& term : diag.terms) {
                out << "  " << diag.name << "_term_" << count++ << ":\n";
                out << "  " << dg::io::Serializer::to_string(term) << "\n\n";
                total_terms++;
            }
            out << "--------------------------------------------------\n";
        }

        std::cout << "Успешно сгенерировано слагаемых без дубликатов: " << total_terms << "\n";
        std::cout << "Чистое время генерации: " << gen_duration_ms << " мс\n";

    } catch (const std::exception& e) {
        std::cerr << "\n[КРИТИЧЕСКАЯ ОШИБКА]: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
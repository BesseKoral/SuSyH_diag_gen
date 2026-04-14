#include <iostream>
#include <string>
#include <filesystem>
#include <fstream>

#include "io/theory_parser.h"
#include "adapter/qgraf_runner.h"

// Тестовая теория
const std::string test_theory = R"(Type:
F#_1^1{-1}*F_1^1{1}
FilterS:
F#_1^1{6}*F_2_1{-2}*F#_2^1{6}*F_3_1{-2}*F#_3^1{6}*F_4_1{-2}*F#_4^1{6}*F_5_1{-2}*F#_5^1{6}*F_6_1{-2}*F#_6^1{6}*F_1_1{-2}*V_1^1{-3}*V_2^1{-5}*V_3^1{-3}*V_5^1{-5}*V_4^1{-3}*V_6^1{-5}3
FilterH:
F#_1^1{6}*F_2_1{-2}*F#_2^1{6}*F_3_1{-2}*F#_3^1{6}*F_4_1{-2}*F#_4^1{6}*F_5_1{-2}*F#_5^1{6}*F_6_1{-2}*F#_6^1{6}*F_1_1{-2}*V_1^1{-3}*V_2^1{-5}*V_3^1{-3}*V_5^1{-5}*V_4^1{-3}*V_6^1{-5}3
Option:
Yukawa
Loops:
3
Order:
6
Propagators:
V_1^1{1}*V_2^1{1}
2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}
F#_1^1{1}*F_2^1{1}
-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))
C|#_1^1{1}*C_2^1{1}
-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))
C#_1^1{1}*C|_2^1{1}
-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))
Vertexes:
1/6*i*e*y^1^2^3*F_1_2{6}*F_1_1{-3}*F_1_3{-2}
1/6*i*e*y#_1_2_3*F#_1^2{6}*F#_1^1{-3}*F#_1^3{-2}
1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}
1/2*i*e^2*T^1_2^3*T^4_3^5*F#_1^2{30}*V_1^1{-3}*V_1^4{-5}*F_1_5{-2}
1/3*i*e^3*T^1_2^3*T^4_3^5*T^6_5^7*F#_1^2{210}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*F_1_7{-2}
1/6*i*e^4*T^1_2^3*T^4_3^5*T^6_5^7*T^8_7^9*F#_1^2{2310}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*V_1^8{-11}*F_1_9{-2}
-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})
1/128*e*f^1^2^3*K1*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1(D#_1(D_1{_1}(V_1^3{-2})))
1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}
1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C#_1^3{-2}
1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C_1^3{-2}
1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C_1^3{-2}
1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}
1/12*i*e^2*f^1^2^3*f^3^4^5*C|#_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}
-1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C_1^5{-2}
-1/12*i*e^2*f^1^2^3*f^3^4^5*C|#_1^1{30}*V_1^2{-3}*V_1^4{-5}*C_1^5{-2})";

void test_qgraf_generation() {
    std::cout << "--- Начинаем тест парсинга и генерации файлов Qgraf ---\n";

    dg::io::TheoryParser parser(test_theory);
    dg::core::Theory theory = parser.parse();
    std::cout << "[OK] Теория успешно распарсена.\n";
    
    
// Пользователю нужно знать только 2 вещи: где Qgraf и где он хочет мусорить
    std::string qgraf_dir = "/home/korkal/programming/Science/qgraf-3.6.10";
    std::string debug_dir = "/home/korkal/programming/Science/diag_gen_ref/tests/debug_qgraf_files";

    // Создаем конфиг через удобный метод
    auto config = dg::adapter::QgrafConfig::from_qgraf_dir(qgraf_dir, debug_dir);
    
    // Настраиваем дебаг
    config.verbose_debug = true; 
    config.cleanup_after_run = false; 

    // Запускаем
    dg::adapter::QgrafRunner runner(config);
        std::cout << "\n[INFO] Запускаем QgrafRunner...\n";
    
    std::string output = runner.generate_diagrams(theory);

    std::cout << "[OK] Qgraf отработал успешно! Вывод:\n" << output << "\n";
    std::cout << "-> Файлы лежат в папке: " << std::filesystem::absolute(config.workspace_dir).string() << "\n";
}

int main() {
    try {
        test_qgraf_generation();
    } catch (const std::exception& e) {
        std::cerr << "\n[КРИТИЧЕСКАЯ ОШИБКА В ТЕСТЕ]:\n" << e.what() << '\n';
        std::cerr << "Убедись, что правильно прописал пути к a.out и form.sty в test_main.cpp!\n";
        return 1;
    }
    return 0;
}
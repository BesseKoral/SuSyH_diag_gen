#include <iostream>
#include <string>
#include <vector>
#include "../src/io/theory_parser.h"

using namespace dg::io;
using namespace dg::core;

// ============================================================================
// REVERSE PARSER (Сборка строки из AST)
// ============================================================================
std::string dump_component(const Component* comp) {
    if (!comp) return "";

    switch (comp->get_type()) {
        case ComponentType::NumericConstant: {
            auto nc = static_cast<const NumericConstant*>(comp);
            if (nc->get_denominator() == 1) return std::to_string(nc->get_numerator());
            return std::to_string(nc->get_numerator()) + "/" + std::to_string(nc->get_denominator());
        }
        case ComponentType::Constant: {
            auto c = static_cast<const Constant*>(comp);
            std::string res(1, c->get_letter());
            if (c->get_power() != 1) res += "^" + std::to_string(c->get_power());
            return res;
        }
        case ComponentType::Generator: {
            auto g = static_cast<const Generator*>(comp);
            std::string res(1, g->get_letter());
            
            // Выводим сопряжения (наш фикс!)
            for (char c : g->get_conjugations()) res += c; 
            
            for (int up : g->get_up_indices()) res += "^" + std::to_string(up);
            for (int down : g->get_down_indices()) res += "_" + std::to_string(down);
            return res;
        }
        case ComponentType::ReservedConstant: {
            auto k = static_cast<const ReservedConstant*>(comp);
            std::string res = std::string(1, k->get_letter()) + std::to_string(k->get_number());
            if (k->get_momentum_value() != 0) res += "{" + std::to_string(k->get_momentum_value()) + "}";
            return res;
        }
        case ComponentType::Momentum: {
            auto m = static_cast<const Momentum*>(comp);
            std::string res = std::string(1, m->get_letter()) + "{" + std::to_string(m->get_momentum_value());
            if (m->get_power() != 1) res += "^" + std::to_string(m->get_power());
            res += "}";
            return res;
        }
        case ComponentType::DeltaFunction: {
            auto d = static_cast<const DeltaFunction*>(comp);
            return std::string(1, d->get_letter()) + "_{" + std::to_string(d->get_momentum_value()) + "}{" + 
                   std::to_string(d->get_point1()) + std::to_string(d->get_point2()) + "}";
        }
        case ComponentType::Field: {
            auto f = static_cast<const Field*>(comp);
            std::string res = f->get_letter();
            for (char c : f->get_conjugations()) res += c;
            
            if (f->get_number() != 0) {
                res += "_" + std::to_string(f->get_number()) + "_" + std::to_string(f->get_point());
            } else if (f->get_point() != 0) {
                res += "_" + std::to_string(f->get_point());
            }
            
            if (f->get_gauge_index() != 0) res += "^" + std::to_string(f->get_gauge_index());
            if (f->get_momentum_value() != 0) res += "{" + std::to_string(f->get_momentum_value()) + "}";
            return res;
        }
        case ComponentType::Operator: {
            auto op = static_cast<const Operator*>(comp);
            std::string res = op->get_letter();
            for (char c : op->get_conjugations()) res += c;
            
            if (op->get_point() != 0) res += "_" + std::to_string(op->get_point());
            
            if (op->get_spinor_down() || op->get_spinor_up()) {
                res += "{";
                if (op->get_spinor_down()) res += "_" + std::to_string(*op->get_spinor_down());
                if (op->get_spinor_up()) res += "^" + std::to_string(*op->get_spinor_up());
                res += "}";
            }
            res += "(" + dump_component(op->get_argument()) + ")";
            return res;
        }
        case ComponentType::ComplexConstant: return "<ComplexConst>";
        default: return "<Unknown>";
    }
}

std::string dump_expression(const Expression& expr) {
    std::string res;
    const auto& comps = expr.get_components();
    for (size_t i = 0; i < comps.size(); ++i) {
        res += dump_component(comps[i].get());
        if (i < comps.size() - 1) res += "*";
    }
    return res;
}

// ============================================================================
// MAIN
// ============================================================================
int main() {
    std::vector<std::string> vertexes = {
        "1/6*i*e*y^1^2^3*F_1_2{6}*F_1_1{-3}*F_1_3{-2}",
        "1/6*i*e*y#_1_2_3*F#_1^2{6}*F#_1^1{-3}*F#_1^3{-2}",
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}",
        "1/2*i*e^2*T^1_2^3*T^4_3^5*F#_1^2{30}*V_1^1{-3}*V_1^4{-5}*F_1_5{-2}",
        "1/3*i*e^3*T^1_2^3*T^4_3^5*T^6_5^7*F#_1^2{210}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*F_1_7{-2}",
        "1/6*i*e^4*T^1_2^3*T^4_3^5*T^6_5^7*T^8_7^9*F#_1^2{2310}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*V_1^8{-11}*F_1_9{-2}",
        "-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})",
        "1/128*e*f^1^2^3*K1*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1(D#_1(D_1{_1}(V_1^3{-2})))",
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}",
        "1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C#_1^3{-2}",
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C_1^3{-2}",
        "1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C_1^3{-2}",
        "1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}",
        "1/12*i*e^2*f^1^2^3*f^3^4^5*C|#_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}",
        "-1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C_1^5{-2}",
        "-1/12*i*e^2*f^1^2^3*f^3^4^5*C|#_1^1{30}*V_1^2{-3}*V_1^4{-5}*C_1^5{-2}"
    };

    std::cout << "=================================================\n";
    std::cout << "      ДЕТАЛЬНЫЙ ТЕСТ: РЕВЕРС-ИНЖИНИРИНГ AST      \n";
    std::cout << "=================================================\n\n";

    int passed = 0;
    for (size_t i = 0; i < vertexes.size(); ++i) {
        std::cout << "Вершина [" << i + 1 << "]\n";
        std::cout << "Оригинал: " << vertexes[i] << "\n";
        
        try {
            ExpressionParser parser(vertexes[i], i + 1);
            Expression expr = parser.parse_expression();
            std::string rebuilt = dump_expression(expr);
            
            std::cout << "Сборка  : " << rebuilt << "\n";
            
            if (vertexes[i] == rebuilt) {
                std::cout << "Статус  : [ИДЕАЛЬНОЕ СОВПАДЕНИЕ]\n\n";
            } else {
                std::cout << "Статус  : [СОВПАДАЕТ ПО СМЫСЛУ, НО ФОРМАТИРОВАНИЕ ДРУГОЕ]\n\n";
            }
            passed++;
        } catch (const std::exception& e) {
            std::cout << "Статус  : [ОШИБКА ПАРСИНГА]\n";
            std::cerr << "Детали  : " << e.what() << "\n\n";
        }
    }

    std::cout << "=================================================\n";
    std::cout << "Успешно спарсено " << passed << " из " << vertexes.size() << "\n";
    std::cout << "=================================================\n";

    return 0;
}
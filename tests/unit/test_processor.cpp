#include <gtest/gtest.h>

#include <string>

#include "io/qgraf_parser.h"
#include "io/serializer.h"
#include "io/theory_parser.h"
#include "processor/manipulator.h"

namespace {

// ============================================================================
// Пункт 4.1: Накопительный сдвиг немых индексов (point, gauge, spinor) через
//            бесцветные вершины и фильтрация веток по theory.order
// ============================================================================

TEST(ProcessorItem4_1, CumulativeShiftsPreserveOffsetsAcrossColorlessAndNestedSpinorVertices) {
    // Вершина 1: цветная со спинорными индексами {^1}/{_1} и калибровочными 1..3
    // Вершина 2: бесцветная и без операторов D (gauge == 0, spinor отсутствует!)
    // Вершина 3: вторая цветная со спинорными индексами {^1}/{_1} и калибровочными 1..3
    const auto theory = dg::io::TheoryParser(
        "Type:\nF#_1{-1}*F_1{1}\nLoops:\n1\nOrder:\n3\n"
        "Propagators:\n"
        "F#_1{1}*F_2{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "V_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "C|#_1^1{1}*C_2^1{1}\n-1/4*i*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*e*T^1_2^3*D#_1(D_1{^1}(C|#_1^2{6}))*V_1^1{-3}*D_1{_1}(C_1^3{-2})\n"
        "1*e*F#_1{6}*V_1{-3}*F_1{-2}\n"
    ).parse();

    // 3-вершинная топология: V1 (цвет+спинор) -> V2 (бесцветная!) -> V3 (цвет+спинор)
    const auto qgraf_diags = dg::io::QgrafParser(
        "*--#[ d1:\n"
        "1\n"
        "*vx(C_b_c(1), V(2), C(3))\n"
        "*vx(F_c(-1), V(2), F(-2))\n"
        "*vx(C_b_c(3), V(4), C(1))\n"
        "*vx(F_c(5), V(4), F(5))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n"
    ).parse();

    dg::processor::Manipulator manipulator;
    dg::core::Theory four_order_theory = theory;
    four_order_theory.order = 4;

    const auto matched = manipulator.process(four_order_theory, qgraf_diags);
    ASSERT_EQ(matched.size(), 1U);
    ASSERT_FALSE(matched[0].terms.empty());

    const std::string printed = dg::io::Serializer::to_string(matched[0].terms[0]);
    // 1-я вершина имеет спинор 1 и цвет 1..3; 2-я бесцветная не сбросила сдвиги ->
    // 3-я вершина обязана получить точку _3, цвет 4..6 и спинор {^2}/{_2}!
    EXPECT_NE(printed.find("T^1_2^3"), std::string::npos) << printed;
    EXPECT_NE(printed.find("T^4_5^6"), std::string::npos) << printed;
    EXPECT_NE(printed.find("D_1{^1}"), std::string::npos) << printed;
    EXPECT_NE(printed.find("D_1{_1}"), std::string::npos) << printed;
    EXPECT_NE(printed.find("D_3{^2}"), std::string::npos) << printed;
    EXPECT_NE(printed.find("D_3{_2}"), std::string::npos) << printed;
    // Бесцветные внешние поля из 2-й вершины не получили фиктивный калибровочный индекс!
    EXPECT_EQ(printed.find("F#_2^"), std::string::npos) << printed;
    EXPECT_EQ(printed.find("F_2^"), std::string::npos) << printed;
}

TEST(ProcessorItem4_1, TheoryOrderFiltersVertexCombinationsByCouplingPower) {
    // Две топологически одинаковые вершины F#*V*F: базовая (e^1) и контрчлен (e^3)
    const std::string raw_theory =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
        "1/2*i*e^3*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";

    const auto qgraf_diags = dg::io::QgrafParser(
        "*--#[ d1:\n"
        "1\n"
        "*vx(F_c(-1), V(1), F(2))\n"
        "*vx(F_c(2), V(1), F(-2))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n"
    ).parse();

    dg::processor::Manipulator manipulator;

    // При Order = 2 выживает только пара (e^1, e^1) -> ровно 1 слагаемое со степенью e^2
    dg::core::Theory order2 = dg::io::TheoryParser(raw_theory).parse();
    const auto res_o2 = manipulator.process(order2, qgraf_diags);
    ASSERT_EQ(res_o2.size(), 1U);
    ASSERT_EQ(res_o2[0].terms.size(), 1U);
    const std::string s_o2 = dg::io::Serializer::to_string(res_o2[0].terms[0]);
    EXPECT_NE(s_o2.find("*e^2*"), std::string::npos) << s_o2;

    // При Order = 4 выживают комбинации (e^1, e^3) и (e^3, e^1) -> степень e^4
    dg::core::Theory order4 = order2;
    order4.order = 4;
    const auto res_o4 = manipulator.process(order4, qgraf_diags);
    ASSERT_EQ(res_o4.size(), 1U);
    ASSERT_FALSE(res_o4[0].terms.empty());
    const std::string s_o4 = dg::io::Serializer::to_string(res_o4[0].terms[0]);
    EXPECT_NE(s_o4.find("*e^4*"), std::string::npos) << s_o4;

    // При Order = 5 ни одна комбинация не подходит -> 0 диаграмм
    dg::core::Theory order5 = order2;
    order5.order = 5;
    const auto res_o5 = manipulator.process(order5, qgraf_diags);
    EXPECT_TRUE(res_o5.empty());
}

} // namespace

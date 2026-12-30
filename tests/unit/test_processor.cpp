#include <gtest/gtest.h>

#include <string>

#include "io/qgraf_parser.h"
#include "io/serializer.h"
#include "io/theory_parser.h"
#include "processor/manipulator.h"
#include "support/sqcd_reference_loader.h"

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

TEST(ProcessorItem4_1, ExplicitOrderZeroFiltersOutHigherCouplingBranchesWhileOmittedOrderKeepsAll) {
    const std::string base_body =
        "Type:\nF#_1^1{-1}*F_1_1{1}\nLoops:\n1\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/6*i*e^0*y^1^2^3*F_1_1{6}*F_1_2{-3}*F_1_3{-2}\n"
        "1/6*i*e^0*y#_1_2_3*F#_1^1{6}*F#_1^2{-3}*F#_1^3{-2}\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";

    // Две диаграммы QGRAF: d1 (юкавский пузырь e^0) и d2 (калибровочная радуга e^2)
    const auto qgraf_diags = dg::io::QgrafParser(
        "*--#[ d1:\n1/2\n"
        "*vx(F_c(-1), F_c(1), F_c(2))\n"
        "*vx(F(-3), F(1), F(2))\n"
        "*--#] d1:\n"
        "*--#[ d2:\n1\n"
        "*vx(F_c(-1), V(1), F(2))\n"
        "*vx(F_c(2), V(1), F(-3))\n"
        "*--#] d2:\n"
        "# QGRAF_END\n"
    ).parse();

    dg::processor::Manipulator manipulator;

    // 1. Явный Order: 0 -> выживает только d1 (порядок e^0), калибровочная d2 (e^2) отброшена!
    const dg::core::Theory explicit_zero = dg::io::TheoryParser(
        "Order:\n0\n" + base_body
    ).parse();
    ASSERT_TRUE(explicit_zero.has_order);
    const auto res_o0 = manipulator.process(explicit_zero, qgraf_diags);
    ASSERT_EQ(res_o0.size(), 1U);
    EXPECT_EQ(res_o0[0].name, "d1");
    for (const auto& term : res_o0[0].terms) {
        const std::string printed = dg::io::Serializer::to_string(term);
        EXPECT_EQ(printed.find("*e"), std::string::npos) << printed;
    }

    // 2. Отсутствие секции Order: (has_order == false, order == 0) -> фильтр отключен, выживают обе (d1 и d2)
    //    в том числе после полного Round-Trip Serializer::to_string -> TheoryParser!
    const dg::core::Theory omitted_order = dg::io::TheoryParser(base_body).parse();
    ASSERT_FALSE(omitted_order.has_order);
    const auto res_all = manipulator.process(omitted_order, qgraf_diags);
    EXPECT_EQ(res_all.size(), 2U);

    const std::string round_tripped_omitted_str = dg::io::Serializer::to_string(omitted_order);
    EXPECT_EQ(round_tripped_omitted_str.find("Order:"), std::string::npos);
    const dg::core::Theory round_tripped_omitted = dg::io::TheoryParser(round_tripped_omitted_str).parse();
    ASSERT_FALSE(round_tripped_omitted.has_order);
    EXPECT_EQ(round_tripped_omitted.order, 0);
    const auto res_round_tripped = manipulator.process(round_tripped_omitted, qgraf_diags);
    EXPECT_EQ(res_round_tripped.size(), 2U);

    // 3. Явный Order: 2 -> выживает только калибровочная d2
    const dg::core::Theory explicit_two = dg::io::TheoryParser(
        "Order:\n2\n" + base_body
    ).parse();
    const auto res_o2 = manipulator.process(explicit_two, qgraf_diags);
    ASSERT_EQ(res_o2.size(), 1U);
    EXPECT_EQ(res_o2[0].name, "d2");
}

// ============================================================================
// Пункт 4.2: Привязка внешних линий apply_external_kinematics, порядок |qgraf_id|
//            и защита от дуальной инверсии импульсов
// ============================================================================

TEST(ProcessorItem4_2, ExternalKinematicsPreservesOrderAndMomentaFor3PointAndGhosts) {
    dg::processor::Manipulator manipulator;

    // 1. Трехточечная вершинная функция F#{-1} * V{-2} * F{3} в режиме Решения А (-1, -3, -5)
    const auto theory_3pt = dg::io::TheoryParser(
        "Type:\nF#_1^1{-1}*V_1^1{-2}*F_1_1{3}\nLoops:\n0\nOrder:\n1\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
    ).parse();

    const auto qgraf_3pt = dg::io::QgrafParser(
        "*--#[ d1:\n"
        "1\n"
        "*vx(F(-5), V(-3), F_c(-1))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n"
    ).parse();

    const auto res_3pt = manipulator.process(theory_3pt, qgraf_3pt);
    ASSERT_EQ(res_3pt.size(), 1U);
    ASSERT_EQ(res_3pt[0].terms.size(), 1U);
    const std::string s_3pt = dg::io::Serializer::to_string(res_3pt[0].terms[0]);
    // Порядок внешних полей строго по возрастанию |id|: -1 (F#{-1}), -3 (V{-2}), -5 (F{3}), и 'i' перед 'e'!
    EXPECT_EQ(s_3pt, "1/2*i*e*T^1_2^3*F#_1^2{-1}*V_1^1{-2}*F_1_3{3}");

    // 2. Внешние антикоммутирующие духи Type: C#{-1} * C|{1}:
    // в вершине C|_1^1{6}*V_1^2{-3}*C#_1^3{-2} поле C| стоит ПЕРЕД C#.
    // Вытягивание сначала C# (-1), затем C| (-3) переставляет два фермиона и обязано дать знак '-'!
    const auto theory_ghost_ext = dg::io::TheoryParser(
        "Type:\nC#_1^1{-1}*C|_1^1{1}\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
    ).parse();

    const auto qgraf_ghost_ext = dg::io::QgrafParser(
        "*--#[ d1:\n"
        "1\n"
        "*vx(C_c(-1), V(1), C_b(2))\n"
        "*vx(C_c(2), V(1), C_b(-3))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n"
    ).parse();

    const auto res_ghost = manipulator.process(theory_ghost_ext, qgraf_ghost_ext);
    ASSERT_EQ(res_ghost.size(), 1U);
    ASSERT_EQ(res_ghost[0].terms.size(), 1U);
    const std::string s_ghost = dg::io::Serializer::to_string(res_ghost[0].terms[0]);
    EXPECT_NE(s_ghost.find("*C#_1^3{-1}*C|_2^4{1}*"), std::string::npos) << s_ghost;

    // 3. Подача неверного типа внешнего луча (например, старый баг F(-1) вместо F_c(-1)) обязана бросать исключение!
    const auto mismatched_qgraf = dg::io::QgrafParser(
        "*--#[ d1:\n"
        "1\n"
        "*vx(F(-1), V(-3), F_c(-5))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n"
    ).parse();
    EXPECT_THROW(static_cast<void>(manipulator.process(theory_3pt, mismatched_qgraf)), std::runtime_error);
}

TEST(ProcessorItem4_2, ExternalKinematicsAppliedAfterSlotPermutationsPreventsMomentumSwap) {
    // Регрессионный офлайн-тест на баг B-31 (пойман на игрушечной теории T-01):
    // если вершина содержит несколько тождественных полей того же типа, что и внешняя линия
    // (например, V*V*V с внешним V(-1) и внутренними V(1), V(2)), перестановка qgraf_id внутри вершины
    // не имеет права оставлять внешний импульс {-1} на внутреннем источнике J!
    const auto theory_v3 = dg::io::TheoryParser(
        "Type:\nV_1{-1}*V_1{1}\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nV_1{1}*V_2{1}\n1*i*e^0*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/6*i*e*V_1{6}*V_1{-3}*V_1{-2}\n"
    ).parse();

    const auto qgraf_bubble = dg::io::QgrafParser(
        "*--#[ d1:\n"
        "1/2\n"
        "*vx(V(-1), V(1), V(2))\n"
        "*vx(V(-3), V(1), V(2))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n"
    ).parse();

    dg::processor::Manipulator manipulator;
    const auto res = manipulator.process(theory_v3, qgraf_bubble);
    ASSERT_EQ(res.size(), 1U);
    ASSERT_EQ(res[0].terms.size(), 18U);

    for (const auto& term : res[0].terms) {
        const std::string printed = dg::io::Serializer::to_string(term);
        // Во ВСЕХ 18 спариваниях два внешних поля строго несут {-1} и {1}, а не шаблонные {6}/{-3}/{-2}!
        EXPECT_EQ(printed.find("-1/36*e^2*V_1{-1}*V_2{1}*J_"), 0U) << printed;
    }
}

// ============================================================================
// Пункт 4.3: Группировка перестановок по PairingSignature и точный подсчет multiplicity
// ============================================================================

TEST(ProcessorItem4_3, PairingSignatureGroupsDoubleTadpole24PermutationsInto3PairingsOfMultiplicity8) {
    // Топология d1 2-петлевой SQCD: 1 вершина F#*V*V*V*V*F с двумя самозамыканиями V(1)-V(1) и V(2)-V(2)
    dg::core::Expression v = dg::io::ExpressionParser(
        "1/6*i*e^4*T^1_2^3*T^4_3^5*T^6_5^7*T^8_7^9*F#_1^2{-1}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*V_1^8{-9}*F_1_9{1}",
        1
    ).parse_expression();
    auto fields = v.get_all_fields_mut();
    ASSERT_EQ(fields.size(), 6U);
    fields[0]->set_qgraf_id(-1);
    fields[1]->set_qgraf_id(1);
    fields[2]->set_qgraf_id(1);
    fields[3]->set_qgraf_id(2);
    fields[4]->set_qgraf_id(2);
    fields[5]->set_qgraf_id(-3);

    dg::processor::DiagramBranch base;
    base.vertices.push_back(std::move(v));
    base.theory_indices.push_back(0U);

    dg::processor::Manipulator manipulator;
    const auto branches = manipulator.generate_permutations(base);

    // По теореме Вика из 4! = 24 перестановок слотов получается строго 3 спаривания с кратностью 8 каждое (3 * 8 = 24)
    ASSERT_EQ(branches.size(), 3U);
    std::int64_t sum_mult = 0;
    for (const auto& b : branches) {
        EXPECT_EQ(b.multiplicity, 8);
        sum_mult += b.multiplicity;
    }
    EXPECT_EQ(sum_mult, 24);
}

TEST(ProcessorItem4_3, PairingSignatureGroups3GluonParallelEdges36PermutationsInto6PairingsOfMultiplicity6) {
    // Топология d2: вершина F#*V^3*F соединена тремя параллельными глюонными линиями (1,2,3) с 3-глюонной вершиной V^3
    dg::core::Expression v1 = dg::io::ExpressionParser(
        "1/3*i*e^3*T^1_2^3*T^4_3^5*T^6_5^7*F#_1^2{-1}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*F_1_7{1}", 1
    ).parse_expression();
    auto f1 = v1.get_all_fields_mut();
    ASSERT_EQ(f1.size(), 5U);
    f1[0]->set_qgraf_id(-1);
    f1[1]->set_qgraf_id(1);
    f1[2]->set_qgraf_id(2);
    f1[3]->set_qgraf_id(3);
    f1[4]->set_qgraf_id(-3);

    dg::core::Expression v2 = dg::io::ExpressionParser(
        "-1/16*e*f^8^9^10*K2{6}*D#_2(D_2{^1}(V_2^8{6}))*V_2^9{-3}*D_2{_1}(V_2^10{-2})", 1
    ).parse_expression();
    auto f2 = v2.get_all_fields_mut();
    ASSERT_EQ(f2.size(), 3U);
    f2[0]->set_qgraf_id(1);
    f2[1]->set_qgraf_id(2);
    f2[2]->set_qgraf_id(3);

    dg::processor::DiagramBranch base;
    base.vertices.push_back(std::move(v1));
    base.vertices.push_back(std::move(v2));

    dg::processor::Manipulator manipulator;
    const auto branches = manipulator.generate_permutations(base);

    // 3! * 3! = 36 индексных перестановок -> ровно 6 биекций между 3 слотами V1 и 3 слотами V2, каждая с mult = 6!
    ASSERT_EQ(branches.size(), 6U);
    for (const auto& b : branches) {
        EXPECT_EQ(b.multiplicity, 6);
    }
}

// ============================================================================
// Пункт 4.4 / 4.5 (Уровень А): Синтетические аналитические микротесты ядра
//   - d1 (головастик |S|=1/8 -> 3 слагаемых по 1/6*i*e^4, а не 4/3);
//   - d2 (антикоммутирующие D-операторы -> 12 слагаемых +-1/48, +-1/384, без аннигиляции в 0!);
//   - d3 (неабелевы цветовые свертки T*T*T -> 3 раздельных слагаемых по -1/6*e^4, без склейки!);
//   - d6 (знак духовой петли при отрицательном S_qgraf = -1/2 -> берется |S_qgraf| = 1/2!) и d28 (4 вершины без 1/n!).
// ============================================================================

TEST(ProcessorItem4_4, AnalyticalMicrotestsForTadpoleAnticommutingOperatorsColorAndGhostLoops) {
    const auto ref = dg::test_support::load_sqcd_2loop_reference();
    const dg::core::Theory sqcd = dg::io::TheoryParser(ref.theory_input).parse();
    dg::processor::Manipulator manipulator;

    // 1. Диаграмма d1 (двойной головастик 1/8): 3 спаривания по 1/6*i*e^4
    const auto d1_qgraf = dg::io::QgrafParser(
        "*--#[ d1:\n1/8\n*vx(F(-3),F_c(-1),V(1),V(1),V(2),V(2))\n*--#] d1:\n# QGRAF_END\n"
    ).parse();
    const auto d1_res = manipulator.process(sqcd, d1_qgraf);
    ASSERT_EQ(d1_res.size(), 1U);
    ASSERT_EQ(d1_res[0].terms.size(), 3U);
    for (const auto& t : d1_res[0].terms) {
        const std::string s = dg::io::Serializer::to_string(t);
        EXPECT_EQ(s.find("1/6*i*e^4*"), 0U) << s;
    }

    // 2. Диаграмма d2 (3-глюонная вершина с антикоммутирующими операторами D):
    // раньше полностью аннигилировала в 0 слагаемых; теперь строго 12 слагаемых (+-1/48 x6 и +-1/384 x6)!
    const auto d2_qgraf = dg::io::QgrafParser(
        "*--#[ d2:\n1/6\n*vx(F(-3),F_c(-1),V(1),V(2),V(3))\n*vx(V(1),V(2),V(3))\n*--#] d2:\n# QGRAF_END\n"
    ).parse();
    const auto d2_res = manipulator.process(sqcd, d2_qgraf);
    ASSERT_EQ(d2_res.size(), 1U);
    ASSERT_EQ(d2_res[0].terms.size(), 12U);
    int count_48_pos = 0, count_48_neg = 0, count_384_pos = 0, count_384_neg = 0;
    for (const auto& t : d2_res[0].terms) {
        const auto* nc = static_cast<const dg::core::NumericConstant*>(t.get_components()[0].get());
        if (nc->get_denominator() == 48 && nc->get_numerator() == 1) ++count_48_pos;
        if (nc->get_denominator() == 48 && nc->get_numerator() == -1) ++count_48_neg;
        if (nc->get_denominator() == 384 && nc->get_numerator() == 1) ++count_384_pos;
        if (nc->get_denominator() == 384 && nc->get_numerator() == -1) ++count_384_neg;
    }
    EXPECT_EQ(count_48_pos, 3);
    EXPECT_EQ(count_48_neg, 3);
    EXPECT_EQ(count_384_pos, 3);
    EXPECT_EQ(count_384_neg, 3);

    // 3. Диаграмма d3 (три различные неабелевы цветовые свертки T^b T^a T^b vs T^b T^b T^a):
    // раньше ложно склеивались в 2 слагаемых (-1/3 и -2/3); теперь все 3 сохранены с весом -1/6!
    const auto d3_qgraf = dg::io::QgrafParser(
        "*--#[ d3:\n1/2\n*vx(F_c(-1),F(1),V(2))\n*vx(F(-3),F_c(1),V(2),V(3),V(3))\n*--#] d3:\n# QGRAF_END\n"
    ).parse();
    const auto d3_res = manipulator.process(sqcd, d3_qgraf);
    ASSERT_EQ(d3_res.size(), 1U);
    ASSERT_EQ(d3_res[0].terms.size(), 3U);
    for (const auto& t : d3_res[0].terms) {
        const std::string s = dg::io::Serializer::to_string(t);
        EXPECT_EQ(s.find("-1/6*e^4*"), 0U) << s;
    }

    // 4. Диаграмма d6 (духовая петля-головастик): специально подаем ОТРИЦАТЕЛЬНЫЙ S_qgraf = -1/2
    // (как из кастомного стиля с <minus>), проверяя что Manipulator берет |S_qgraf| = +1/2 -> +1/24*jc|#*jc!
    const auto d6_signed_qgraf = dg::io::QgrafParser(
        "*--#[ d6:\n-1/2\n*vx(F(-3),F_c(-1),V(1),V(2))\n*vx(C(3),C_b_c(3),V(1),V(2))\n*--#] d6:\n# QGRAF_END\n"
    ).parse();
    const auto d6_res = manipulator.process(sqcd, d6_signed_qgraf);
    ASSERT_EQ(d6_res.size(), 1U);
    ASSERT_EQ(d6_res[0].terms.size(), 2U);
    for (const auto& t : d6_res[0].terms) {
        const std::string s = dg::io::Serializer::to_string(t);
        EXPECT_EQ(s.find("1/24*e^4*"), 0U) << s;
        EXPECT_NE(s.find("*jc|#"), std::string::npos) << s;
    }

    // 5. Диаграмма d24 (4 одинаковые кварк-глюонные вершины F#*V*F):
    // раньше занижалась в 4! = 24 раза до 1/384 из-за лишнего 1/n!; теперь строго 1/16!
    const auto d24_qgraf = dg::io::QgrafParser(
        "*--#[ d24:\n1\n"
        "*vx(F_c(-1),F(1),V(2))\n"
        "*vx(F(-3),F_c(3),V(2))\n"
        "*vx(F(3),F_c(4),V(5))\n"
        "*vx(F(4),F_c(1),V(5))\n"
        "*--#] d24:\n# QGRAF_END\n"
    ).parse();
    const auto d24_res = manipulator.process(sqcd, d24_qgraf);
    ASSERT_EQ(d24_res.size(), 1U);
    ASSERT_EQ(d24_res[0].terms.size(), 1U);
    const std::string s_d24 = dg::io::Serializer::to_string(d24_res[0].terms[0]);
    EXPECT_EQ(s_d24.find("1/16*e^4*"), 0U) << s_d24;
}

} // namespace

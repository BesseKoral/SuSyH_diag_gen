#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include "core/dictionaries.h"
#include "core/entities.h"
#include "io/theory_parser.h"

namespace {

// ============================================================================
// Пункт 1.1: Нотация духов ("jc"), канонизация сопряжений ('|' перед '#')
//            и консистентность Field::number_ / Theory::raw_filter_*
// ============================================================================

TEST(CoreItem1_1, GhostSourceUsesLowercaseJcAcrossParticleTraits) {
    using dg::core::dict::ParticleTraits;

    // Строчный источник духов "jc" известен, грассманово-нечетен и является источником
    EXPECT_TRUE(ParticleTraits::is_known("jc"));
    EXPECT_TRUE(ParticleTraits::is_source("jc"));
    EXPECT_TRUE(ParticleTraits::is_grassmann_odd("jc"));

    // Старое ошибочное имя "Jc" больше не должно считаться валидным токеном
    EXPECT_FALSE(ParticleTraits::is_known("Jc"));
    EXPECT_FALSE(ParticleTraits::is_source("Jc"));
    EXPECT_THROW(static_cast<void>(ParticleTraits::is_grassmann_odd("Jc")), std::invalid_argument);

    // Отображения поле -> источник
    ASSERT_TRUE(ParticleTraits::get_source_equivalent("F").has_value());
    EXPECT_EQ(*ParticleTraits::get_source_equivalent("F"), "j");

    ASSERT_TRUE(ParticleTraits::get_source_equivalent("V").has_value());
    EXPECT_EQ(*ParticleTraits::get_source_equivalent("V"), "J");

    ASSERT_TRUE(ParticleTraits::get_source_equivalent("C").has_value());
    EXPECT_EQ(*ParticleTraits::get_source_equivalent("C"), "jc");

    // Источники повторно не конвертируются
    EXPECT_FALSE(ParticleTraits::get_source_equivalent("j").has_value());
    EXPECT_FALSE(ParticleTraits::get_source_equivalent("J").has_value());
    EXPECT_FALSE(ParticleTraits::get_source_equivalent("jc").has_value());
}

TEST(CoreItem1_1, GhostFieldConvertsToLowercaseJcSourcePreservingParityAndConjugations) {
    dg::core::Field ghost("C", 0, {'#', '|'}, 2, 6, 30);
    EXPECT_FALSE(ghost.is_source());
    EXPECT_TRUE(ghost.is_grassmann_odd());
    EXPECT_EQ((ghost.get_conjugations()), (std::vector<char>{'|', '#'}));

    ghost.convert_to_source();
    EXPECT_EQ(ghost.get_letter(), "jc");
    EXPECT_TRUE(ghost.is_source());
    EXPECT_TRUE(ghost.is_grassmann_odd());
    EXPECT_EQ((ghost.get_conjugations()), (std::vector<char>{'|', '#'}));
}

TEST(CoreItem1_1, ConjugationsCanonicalizeToBarBeforeHashAndDeduplicateEverywhere) {
    using namespace dg::core;

    // 1. Field: конструктор из перемешанного вектора с дубликатами vs пошаговый add_conjugation
    Field from_ctor("C", 0, {'#', '|', '#', '|'});
    Field from_adds("C");
    from_adds.add_conjugation('#');
    from_adds.add_conjugation('|');
    from_adds.add_conjugation('#');

    const std::vector<char> expected{'|', '#'};
    EXPECT_EQ(from_ctor.get_conjugations(), expected);
    EXPECT_EQ(from_adds.get_conjugations(), expected);
    EXPECT_TRUE(from_ctor.is_structurally_equal(from_adds));
    EXPECT_TRUE(from_ctor.is_topologically_equal(from_adds));

    // 2. Operator: конструктор с дубликатами vs add_conjugation
    Operator op_ctor("D", {'#', '|', '#'}, 1, std::nullopt, std::nullopt, std::make_unique<Field>("V"));
    Operator op_adds("D", {}, 1, std::nullopt, std::nullopt, std::make_unique<Field>("V"));
    op_adds.add_conjugation('#');
    op_adds.add_conjugation('|');
    EXPECT_EQ(op_ctor.get_conjugations(), expected);
    EXPECT_EQ(op_adds.get_conjugations(), expected);
    EXPECT_TRUE(op_ctor.is_structurally_equal(op_adds));

    // 3. Generator: конструктор с дубликатами vs add_conjugation
    Generator gen_ctor('y', {'#', '|', '#'}, {{1, true}, {2, false}, {3, true}});
    Generator gen_adds('y', {}, {{1, true}, {2, false}, {3, true}});
    gen_adds.add_conjugation('#');
    gen_adds.add_conjugation('|');
    EXPECT_EQ(gen_ctor.get_conjugations(), expected);
    EXPECT_EQ(gen_adds.get_conjugations(), expected);
    EXPECT_TRUE(gen_ctor.is_structurally_equal(gen_adds));
}

TEST(CoreItem1_1, FieldNumberValidationAndTopologicalEquality) {
    using dg::core::Field;

    EXPECT_THROW(Field("F", -1), std::invalid_argument);

    Field f1_a("F", 1, {'#'}, 1, 2, 6);
    Field f1_b("F", 1, {'#'}, 4, 9, -2);
    Field f2("F", 2, {'#'}, 1, 2, 6);

    EXPECT_TRUE(f1_a.is_topologically_equal(f1_b));
    EXPECT_FALSE(f1_a.is_topologically_equal(f2));
}

TEST(CoreItem1_1, TheoryHoldsRawFilterLines) {
    dg::core::Theory theory;
    EXPECT_FALSE(theory.raw_filter_s.has_value());
    EXPECT_FALSE(theory.raw_filter_h.has_value());

    theory.raw_filter_s = std::vector<std::string>{"F#_1^1{6}*V_6^1{-5}3"};
    ASSERT_TRUE(theory.raw_filter_s.has_value());
    ASSERT_EQ(theory.raw_filter_s->size(), 1U);
    EXPECT_EQ(theory.raw_filter_s->front(), "F#_1^1{6}*V_6^1{-5}3");
}

// ============================================================================
// Пункт 1.2: Сохранение вариантности калибровочного индекса (^ vs _) в Field
// ============================================================================

TEST(CoreItem1_2, FieldPreservesUpperAndLowerGaugeIndexVariance) {
    using dg::core::Field;

    Field upper("F", 0, {}, 1, 3, -2, std::nullopt, true);
    Field lower("F", 0, {}, 1, 3, -2, std::nullopt, false);

    EXPECT_TRUE(upper.is_gauge_up());
    EXPECT_FALSE(lower.is_gauge_up());
    EXPECT_FALSE(upper.is_structurally_equal(lower));
    // Для топологии QGRAF положение калибровочного индекса не играет роли
    EXPECT_TRUE(upper.is_topologically_equal(lower));

    // Сеттер корректно переключает вариантность и нормализует нулевой индекс к true
    lower.set_gauge_index(3U, true);
    EXPECT_TRUE(upper.is_structurally_equal(lower));

    Field no_gauge_a("V", 0, {}, 1, 0, 0, std::nullopt, true);
    Field no_gauge_b("V", 0, {}, 1, 0, 0, std::nullopt, false);
    EXPECT_TRUE(no_gauge_b.is_gauge_up());
    EXPECT_TRUE(no_gauge_a.is_structurally_equal(no_gauge_b));
}

TEST(CoreItem1_2, ExpressionParserPreservesLowerQuarkGaugeIndexFromSqcdVertex) {
    dg::io::ExpressionParser parser("F#_1^2{6}*V_1^1{-3}*F_1_3{-2}", 1);
    const dg::core::Expression expr = parser.parse_expression();
    ASSERT_EQ(expr.get_components().size(), 3U);

    const auto* f_conj = static_cast<const dg::core::Field*>(expr.get_components()[0].get());
    const auto* gluon = static_cast<const dg::core::Field*>(expr.get_components()[1].get());
    const auto* f_plain = static_cast<const dg::core::Field*>(expr.get_components()[2].get());

    EXPECT_EQ(f_conj->get_gauge_index(), 2U);
    EXPECT_TRUE(f_conj->is_gauge_up());

    EXPECT_EQ(gluon->get_gauge_index(), 1U);
    EXPECT_TRUE(gluon->is_gauge_up());

    EXPECT_EQ(f_plain->get_gauge_index(), 3U);
    EXPECT_FALSE(f_plain->is_gauge_up());
}

// ============================================================================
// Пункт 1.3: Сохранение степени power_ в ReservedConstant (K2^-1{1})
// ============================================================================

TEST(CoreItem1_3, ReservedConstantStoresAndComparesPower) {
    using dg::core::ReservedConstant;

    ReservedConstant k_default('K', 2, 6);
    ReservedConstant k_inv('K', 2, 6, -1);

    EXPECT_EQ(k_default.get_power(), 1);
    EXPECT_EQ(k_inv.get_power(), -1);
    EXPECT_FALSE(k_default.is_structurally_equal(k_inv));
    EXPECT_TRUE(k_default.is_topologically_equal(k_inv));

    k_inv.set_power(1);
    EXPECT_TRUE(k_default.is_structurally_equal(k_inv));
}

TEST(CoreItem1_3, ExpressionParserPreservesNegativePowerInGluonPropagatorK2) {
    dg::io::ExpressionParser parser("2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}", 1);
    const dg::core::Expression expr = parser.parse_expression();
    ASSERT_EQ(expr.get_components().size(), 6U);

    ASSERT_EQ(expr.get_components()[4]->get_type(), dg::core::ComponentType::ReservedConstant);
    const auto* rc = static_cast<const dg::core::ReservedConstant*>(expr.get_components()[4].get());
    EXPECT_EQ(rc->get_letter(), 'K');
    EXPECT_EQ(rc->get_number(), 2U);
    EXPECT_EQ(rc->get_momentum_value(), 1);
    EXPECT_EQ(rc->get_power(), -1);
}

// ============================================================================
// Пункт 1.4: Безопасный сдвиг индексов (point, gauge, spinor) и защита nullptr
// ============================================================================

TEST(CoreItem1_4, ZeroAbsentIndicesRemainZeroAfterShiftIndices) {
    using namespace dg::core;

    Field bare_field("F", 0, {}, 0, 0, -1);
    bare_field.shift_indices(4, 10, 3);
    EXPECT_EQ(bare_field.get_point(), 0U);
    EXPECT_EQ(bare_field.get_gauge_index(), 0U);
    EXPECT_EQ(bare_field.get_max_point(), 0);
    EXPECT_EQ(bare_field.get_max_gauge_index(), 0);

    Operator bare_op("D", {}, 0, std::nullopt, std::nullopt, std::make_unique<Field>("V", 0, std::vector<char>{}, 0, 2, 6));
    bare_op.shift_indices(3, 5, 2);
    EXPECT_EQ(bare_op.get_point(), 0U);
    EXPECT_FALSE(bare_op.get_spinor_down().has_value());
    EXPECT_FALSE(bare_op.get_spinor_up().has_value());
    const auto* inner_f = static_cast<const Field*>(bare_op.get_argument());
    ASSERT_NE(inner_f, nullptr);
    EXPECT_EQ(inner_f->get_point(), 0U);
    EXPECT_EQ(inner_f->get_gauge_index(), 7U);

    Generator gen('T', {}, {{0, true}, {2, false}});
    gen.shift_indices(1, 3, 2);
    EXPECT_EQ(gen.get_indices()[0].value, 0);
    EXPECT_EQ(gen.get_indices()[1].value, 5);

    DeltaFunction delta('d', 1, 0, 2);
    delta.shift_indices(3, 5, 1);
    EXPECT_EQ(delta.get_point1(), 0U);
    EXPECT_EQ(delta.get_point2(), 5U);
    EXPECT_EQ(delta.get_max_point(), 5);
}

TEST(CoreItem1_4, NestedSqcdOperatorsPropagateMaxAndShiftForPointGaugeAndSpinor) {
    // 3-глюонная вершина K1 со вложенностью 3 операторов:
    // 1/128*e*f^1^2^3*K1*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1(D#_1(D_1{_1}(V_1^3{-2})))
    dg::io::ExpressionParser parser(
        "1/128*e*f^1^2^3*K1*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1(D#_1(D_1{_1}(V_1^3{-2})))", 1
    );
    dg::core::Expression vertex = parser.parse_expression();

    EXPECT_EQ(vertex.get_max_point(), 1);
    EXPECT_EQ(vertex.get_max_gauge_index(), 3);
    EXPECT_EQ(vertex.get_max_spinor_index(), 1);

    // Сдвигаем как 3-ю вершину диаграммы d9/d26: point +2, gauge +6, spinor +1
    vertex.shift_indices(2, 6, 1);

    EXPECT_EQ(vertex.get_max_point(), 3);
    EXPECT_EQ(vertex.get_max_gauge_index(), 9);
    EXPECT_EQ(vertex.get_max_spinor_index(), 2);

    // Проверяем D#_3(D_3{^2}(V_3^7{6}))
    const auto* outer_d2 = static_cast<const dg::core::Operator*>(vertex.get_components()[4].get());
    EXPECT_EQ(outer_d2->get_point(), 3U);
    const auto* inner_d_up = static_cast<const dg::core::Operator*>(outer_d2->get_argument());
    ASSERT_NE(inner_d_up, nullptr);
    EXPECT_EQ(inner_d_up->get_point(), 3U);
    ASSERT_TRUE(inner_d_up->get_spinor_up().has_value());
    EXPECT_EQ(*inner_d_up->get_spinor_up(), 2);
    const auto* v1 = static_cast<const dg::core::Field*>(inner_d_up->get_argument());
    ASSERT_NE(v1, nullptr);
    EXPECT_EQ(v1->get_point(), 3U);
    EXPECT_EQ(v1->get_gauge_index(), 7U);

    // Проверяем 3-уровневый D_3(D#_3(D_3{_2}(V_3^9{-2})))
    const auto* d_lvl1 = static_cast<const dg::core::Operator*>(vertex.get_components()[6].get());
    EXPECT_EQ(d_lvl1->get_point(), 3U);
    const auto* d_lvl2 = static_cast<const dg::core::Operator*>(d_lvl1->get_argument());
    ASSERT_NE(d_lvl2, nullptr);
    EXPECT_EQ(d_lvl2->get_point(), 3U);
    const auto* d_lvl3 = static_cast<const dg::core::Operator*>(d_lvl2->get_argument());
    ASSERT_NE(d_lvl3, nullptr);
    EXPECT_EQ(d_lvl3->get_point(), 3U);
    ASSERT_TRUE(d_lvl3->get_spinor_down().has_value());
    EXPECT_EQ(*d_lvl3->get_spinor_down(), 2);
    const auto* v3 = static_cast<const dg::core::Field*>(d_lvl3->get_argument());
    ASSERT_NE(v3, nullptr);
    EXPECT_EQ(v3->get_point(), 3U);
    EXPECT_EQ(v3->get_gauge_index(), 9U);
}

TEST(CoreItem1_4, ComplexConstantForwardsShiftsAndNullOperatorDoesNotCrash) {
    using namespace dg::core;

    std::vector<MathToken> num;
    num.emplace_back(std::make_unique<Field>("F", 0, std::vector<char>{}, 1, 2, 6));
    std::vector<MathToken> den;
    den.emplace_back(std::make_unique<Operator>(
        "D", std::vector<char>{}, 2, 1, std::nullopt, std::make_unique<Field>("V", 0, std::vector<char>{}, 2, 4, -3)
    ));

    ComplexConstant cc(std::move(num), std::move(den));
    EXPECT_EQ(cc.get_max_point(), 2);
    EXPECT_EQ(cc.get_max_gauge_index(), 4);
    EXPECT_EQ(cc.get_max_spinor_index(), 1);

    cc.shift_indices(1, 5, 2);
    EXPECT_EQ(cc.get_max_point(), 3);
    EXPECT_EQ(cc.get_max_gauge_index(), 9);
    EXPECT_EQ(cc.get_max_spinor_index(), 3);

    // Проверка защиты от nullptr в Operator после extract_argument()
    auto empty_op = std::make_unique<Operator>("D", std::vector<char>{}, 1, std::nullopt, std::nullopt, std::make_unique<Field>("V"));
    auto extracted = empty_op->extract_argument();
    ASSERT_NE(extracted, nullptr);
    EXPECT_EQ(empty_op->get_argument(), nullptr);

    Expression expr_with_null_op;
    expr_with_null_op.add_component(std::move(empty_op));
    EXPECT_TRUE(expr_with_null_op.extract_bare_fields().get_components().empty());
    EXPECT_THROW(static_cast<void>(expr_with_null_op.clone_without_operators()), std::logic_error);

    // Проверка факторизации импульса в конструкторе Field
    Field heavy_vertex_field("F", 0, {'#'}, 1, 2, 1890);
    EXPECT_EQ((heavy_vertex_field.get_momentum_factors()), (std::vector<int>{2, 3, 3, 3, 5, 7}));
}

} // namespace

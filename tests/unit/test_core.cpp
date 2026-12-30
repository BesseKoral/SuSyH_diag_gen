#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include "core/dictionaries.h"
#include "core/entities.h"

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

} // namespace

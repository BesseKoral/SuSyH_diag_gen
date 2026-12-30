#include <gtest/gtest.h>

#include <filesystem>

#include "core/dictionaries.h"
#include "core/entities.h"
#include "io/qgraf_parser.h"
#include "io/theory_parser.h"
#include "support/sqcd_reference_loader.h"

namespace {

TEST(EnvironmentBaseline, TestDataFixturesExist) {
    const auto base = dg::test_support::test_data_dir();
    ASSERT_TRUE(std::filesystem::exists(base));
    EXPECT_TRUE(std::filesystem::exists(base / "Test_progon" / "2 петли SQCD (1).txt"));
    EXPECT_TRUE(std::filesystem::exists(base / "debug_qgraf_files" / "output.txt"));
}

TEST(EnvironmentBaseline, CoreDictionariesAndFractionSanity) {
    using namespace dg::core;
    EXPECT_TRUE(dict::ParticleTraits::is_known("F"));
    EXPECT_TRUE(dict::ParticleTraits::is_known("V"));
    EXPECT_TRUE(dict::ParticleTraits::is_known("C"));
    EXPECT_FALSE(dict::ParticleTraits::is_grassmann_odd("F"));
    EXPECT_FALSE(dict::ParticleTraits::is_grassmann_odd("V"));
    EXPECT_TRUE(dict::ParticleTraits::is_grassmann_odd("C"));

    NumericConstant frac(-4, 8);
    EXPECT_EQ(frac.get_numerator(), -1);
    EXPECT_EQ(frac.get_denominator(), 2);
}

TEST(EnvironmentBaseline, SqcdReferenceOracleHas306TermsAndExactChecksum) {
    const auto ref = dg::test_support::load_sqcd_2loop_reference();
    EXPECT_FALSE(ref.theory_input.empty());
    ASSERT_EQ(ref.reference_terms.size(), 306U);

    dg::test_support::Rational64 sum_abs;
    for (const auto& term : ref.reference_terms) {
        const auto [p, q] = dg::test_support::parse_leading_rational(term);
        EXPECT_NE(p, 0);
        EXPECT_GT(q, 0);
        sum_abs.add_abs_fraction(p, q);
    }

    // Контрольная сумма модулей коэффициентов всех 306 слагаемых эталона 2-петлевой SQCD:
    // sum |c| = 158795 / 32768
    EXPECT_EQ(sum_abs.num, 158795);
    EXPECT_EQ(sum_abs.den, 32768);
}

TEST(EnvironmentBaseline, TheoryParserParsesSqcdReferenceHeader) {
    const auto ref = dg::test_support::load_sqcd_2loop_reference();
    dg::io::TheoryParser parser(ref.theory_input);
    const dg::core::Theory theory = parser.parse();

    EXPECT_EQ(theory.loops, 2);
    EXPECT_EQ(theory.order, 4);
    EXPECT_EQ(theory.propagators.size(), 4U);
    EXPECT_EQ(theory.vertexes.size(), 14U);
}

TEST(EnvironmentBaseline, QgrafParserLoads31SqcdTopologiesFromFixture) {
    const auto qgraf_path = dg::test_support::test_data_dir() / "debug_qgraf_files" / "output.txt";
    const std::string raw_output = dg::test_support::read_file_utf8(qgraf_path);

    dg::io::QgrafParser parser(raw_output);
    const auto diagrams = parser.parse();

    ASSERT_EQ(diagrams.size(), 31U);
    EXPECT_EQ(diagrams.front().name, "d1");
    EXPECT_EQ(diagrams.back().name, "d31");

    // Топология d1: двойной головастик из 6-точечной вершины, S_qgraf = 1/8
    EXPECT_EQ(diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(diagrams[0].symmetry_factor.get_denominator(), 8);

    // Топология d6: духовая петля, в dg_style.sty без <minus> печатается чистый модуль |S_qgraf| = 1/2
    EXPECT_EQ(diagrams[5].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(diagrams[5].symmetry_factor.get_denominator(), 2);
}

} // namespace

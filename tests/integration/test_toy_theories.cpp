#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <diagram_generator/generator.h>

#include "support/sqcd_reference_loader.h"

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace {

class ScopedTempDir {
public:
    explicit ScopedTempDir(const std::string& prefix) {
        static std::atomic<unsigned long long> counter{0};
#if defined(__unix__) || defined(__APPLE__)
        const auto pid = static_cast<long long>(::getpid());
#else
        const long long pid = 0;
#endif
        path_ = std::filesystem::temp_directory_path() /
                (prefix + "_" + std::to_string(pid) + "_" + std::to_string(counter.fetch_add(1ULL)));
        std::filesystem::create_directories(path_);
    }

    ~ScopedTempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

bool is_exec_file(const std::filesystem::path& p) noexcept {
    std::error_code ec;
    if (p.empty() || !std::filesystem::is_regular_file(p, ec)) {
        return false;
    }
#if defined(__unix__) || defined(__APPLE__)
    return ::access(p.c_str(), X_OK) == 0;
#else
    return true;
#endif
}

std::optional<std::filesystem::path> resolve_live_qgraf() {
    if (const char* env_exe = std::getenv("DG_QGRAF_EXECUTABLE"); env_exe != nullptr && *env_exe != '\0') {
        const std::filesystem::path p(env_exe);
        return is_exec_file(p) ? std::optional<std::filesystem::path>(p) : std::nullopt;
    }
    if (const char* env_dir = std::getenv("DG_QGRAF_DIR"); env_dir != nullptr && *env_dir != '\0') {
        const std::filesystem::path d(env_dir);
        if (is_exec_file(d / "qgraf")) return d / "qgraf";
        if (is_exec_file(d / "a.out")) return d / "a.out";
    }
#ifdef DG_DEFAULT_QGRAF_EXECUTABLE
    if (std::string_view(DG_DEFAULT_QGRAF_EXECUTABLE).size() > 0U) {
        const std::filesystem::path p(DG_DEFAULT_QGRAF_EXECUTABLE);
        if (is_exec_file(p)) return p;
    }
#endif
    const std::filesystem::path local_dev("/home/korkal/programming/Science/qgraf-3.6.10/a.out");
    if (is_exec_file(local_dev)) {
        return local_dev;
    }
    return std::nullopt;
}

struct SignedSum64 {
    std::int64_t num{0};
    std::int64_t den{1};

    void add(std::int64_t p, std::int64_t q) {
        if (p == 0) return;
        if (q < 0) {
            p = -p;
            q = -q;
        }
        const std::int64_t g_pq = std::gcd(p < 0 ? -p : p, q);
        p /= g_pq;
        q /= g_pq;

        const std::int64_t g = std::gcd(den, q);
        const std::int64_t left_scale = q / g;
        const std::int64_t right_scale = den / g;
        num = num * left_scale + p * right_scale;
        den = den * left_scale;
        if (num == 0) {
            den = 1;
            return;
        }
        const std::int64_t g2 = std::gcd(num < 0 ? -num : num, den);
        if (g2 > 1) {
            num /= g2;
            den /= g2;
        }
    }
};

struct AmplitudeSums {
    SignedSum64 signed_sum;
    dg::test_support::Rational64 abs_sum;
};

AmplitudeSums compute_sums(const dg::GenerationResult& res) {
    AmplitudeSums out;
    for (const auto& d : res.diagrams) {
        for (const auto& term : d.terms) {
            const auto& nc = static_cast<const dg::core::NumericConstant&>(*term.get_components().at(0));
            out.signed_sum.add(nc.get_numerator(), nc.get_denominator());
            out.abs_sum.add_abs_fraction(nc.get_numerator(), nc.get_denominator());
        }
    }
    return out;
}

// Универсальная проверка каждого сгенерированного слагаемого на:
// 1) точный порядок и значения физических импульсов всех внешних полей (включая поля внутри D(...));
// 2) конвертацию всех внутренних полей в источники {j, J, jc} и попарное совпадение их qgraf_id > 0.
void verify_external_momenta_and_internal_pairs(
    const dg::GenerationResult& res,
    const std::vector<int>& expected_external_momenta
) {
    for (const auto& d : res.diagrams) {
        ASSERT_EQ(d.terms.size(), d.serialized_terms.size()) << d.name;
        for (std::size_t idx = 0; idx < d.terms.size(); ++idx) {
            EXPECT_EQ(dg::io::Serializer::to_string(d.terms[idx]), d.serialized_terms[idx]);
            dg::core::Expression copy = d.terms[idx];
            const auto fields = copy.get_all_fields_mut();
            ASSERT_GE(fields.size(), expected_external_momenta.size()) << d.serialized_terms[idx];

            for (std::size_t k = 0; k < expected_external_momenta.size(); ++k) {
                EXPECT_FALSE(fields[k]->is_source()) << d.serialized_terms[idx];
                EXPECT_EQ(fields[k]->get_momentum_value(), expected_external_momenta[k])
                    << "Неверный внешний импульс в слоте #" << k << ": " << d.serialized_terms[idx];
                ASSERT_TRUE(fields[k]->get_qgraf_id().has_value());
                EXPECT_LT(*fields[k]->get_qgraf_id(), 0);
            }

            const std::size_t rem = fields.size() - expected_external_momenta.size();
            ASSERT_EQ(rem % 2U, 0U) << d.serialized_terms[idx];
            for (std::size_t k = expected_external_momenta.size(); k < fields.size(); k += 2U) {
                EXPECT_TRUE(fields[k]->is_source()) << d.serialized_terms[idx];
                EXPECT_TRUE(fields[k + 1U]->is_source()) << d.serialized_terms[idx];
                ASSERT_TRUE(fields[k]->get_qgraf_id().has_value());
                ASSERT_TRUE(fields[k + 1U]->get_qgraf_id().has_value());
                EXPECT_GT(*fields[k]->get_qgraf_id(), 0);
                EXPECT_EQ(*fields[k]->get_qgraf_id(), *fields[k + 1U]->get_qgraf_id())
                    << d.serialized_terms[idx];
            }
        }
    }
}

dg::DiagramGenerator make_live_generator(const std::filesystem::path& exe, const std::filesystem::path& ws) {
    dg::GeneratorConfig cfg;
    cfg.qgraf_executable = exe;
    cfg.workspace_dir = ws;
    cfg.cleanup_workspace = true;
    return dg::DiagramGenerator(cfg);
}

// ============================================================================
// Уровень I: T-01, T-02, T-03 (Бесцветная комбинаторика и киральная направленность)
// ============================================================================

TEST(ToyTheoriesLevel1, T01_CubicRealSuperfieldTreeAndOneLoopBubble) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t01");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-01А: Древесная 3-точечная вершина (Loops: 0, Order: 1)
    const std::string t01a =
        "Type:\nV_1{-1}*V_1{-2}*V_1{3}\nOption:\nLoops:\n0\nOrder:\n1\n"
        "Propagators:\nV_1{1}*V_2{1}\n1*i*e^0*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/6*i*e*V_1{6}*V_1{-3}*V_1{-2}\n";
    const auto res_a = gen.generate_from_string(t01a);
    ASSERT_EQ(res_a.diagrams.size(), 1U);
    EXPECT_EQ(res_a.total_terms, 6U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, -2, 3});
    for (const auto& s : res_a.diagrams[0].serialized_terms) {
        EXPECT_EQ(s, "1/6*i*e*V_1{-1}*V_1{-2}*V_1{3}");
    }
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.signed_sum.num, 1);
    EXPECT_EQ(sums_a.signed_sum.den, 1);

    // T-01Б: Однопетлевой пузырь (Loops: 1, Order: 2)
    const std::string t01b =
        "Type:\nV_1{-1}*V_1{1}\nOption:\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nV_1{1}*V_2{1}\n1*i*e^0*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/6*i*e*V_1{6}*V_1{-3}*V_1{-2}\n";
    const auto res_b = gen.generate_from_string(t01b);
    ASSERT_EQ(res_b.diagrams.size(), 1U);
    EXPECT_EQ(res_b.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res_b.diagrams[0].symmetry_factor.get_denominator(), 2);
    EXPECT_EQ(res_b.total_terms, 18U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    for (const auto& s : res_b.diagrams[0].serialized_terms) {
        EXPECT_EQ(s.find("-1/36*e^2*V_1{-1}*V_2{1}*J_"), 0U) << s;
        EXPECT_EQ(s.substr(10).find('^'), std::string::npos) << "Ложный калибровочный индекс у бесцветного поля: " << s;
    }
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.signed_sum.num, -1);
    EXPECT_EQ(sums_b.signed_sum.den, 2);
}

TEST(ToyTheoriesLevel1, T02_QuarticTadpoleSnowmanAndSunset) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t02");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-02А: Однопетлевой головастик (Loops: 1, Order: 2)
    const std::string t02a =
        "Type:\nV_1{-1}*V_1{1}\nOption:\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nV_1{1}*V_2{1}\n1*i*e^0*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/24*i*e^2*V_1{30}*V_1{-2}*V_1{-3}*V_1{-5}\n";
    const auto res_a = gen.generate_from_string(t02a);
    ASSERT_EQ(res_a.diagrams.size(), 1U);
    EXPECT_EQ(res_a.total_terms, 12U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.signed_sum.num, 1);
    EXPECT_EQ(sums_a.signed_sum.den, 2);

    // T-02Б: 2 петли — ровно 2 топологии 1PI («Снеговик» |S|=1/4 и «Закат» |S|=1/6), 240 слагаемых, -5/12
    const std::string t02b =
        "Type:\nV_1{-1}*V_1{1}\nOption:\nLoops:\n2\nOrder:\n4\n"
        "Propagators:\nV_1{1}*V_2{1}\n1*i*e^0*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/24*i*e^2*V_1{30}*V_1{-2}*V_1{-3}*V_1{-5}\n";
    const auto res_b = gen.generate_from_string(t02b);
    ASSERT_EQ(res_b.diagrams.size(), 2U);
    EXPECT_EQ(res_b.total_terms, 240U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.signed_sum.num, -5);
    EXPECT_EQ(sums_b.signed_sum.den, 12);
    EXPECT_EQ(sums_b.abs_sum.num, 5);
    EXPECT_EQ(sums_b.abs_sum.den, 12);
}

TEST(ToyTheoriesLevel1, T03_MasslessChiralWessZuminoAndChiralitySelectionRule) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t03");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-03А: 1 петля
    const std::string t03a =
        "Type:\nF#_1{-1}*F_1{1}\nOption:\nWessZumino\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nF#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/6*i*e*F_1{6}*F_1{-3}*F_1{-2}\n1/6*i*e*F#_1{6}*F#_1{-3}*F#_1{-2}\n";
    const auto res_a = gen.generate_from_string(t03a);
    ASSERT_EQ(res_a.diagrams.size(), 1U);
    EXPECT_EQ(res_a.total_terms, 18U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.signed_sum.num, -1);
    EXPECT_EQ(sums_a.signed_sum.den, 2);

    // T-03Б: 2 петли — ровно 1 двудольная 1PI топология (треугольники запрещены киральностью!), 648 слагаемых, +1/2
    const std::string t03b =
        "Type:\nF#_1{-1}*F_1{1}\nOption:\nWessZumino\nLoops:\n2\nOrder:\n4\n"
        "Propagators:\nF#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/6*i*e*F_1{6}*F_1{-3}*F_1{-2}\n1/6*i*e*F#_1{6}*F#_1{-3}*F#_1{-2}\n";
    const auto res_b = gen.generate_from_string(t03b);
    ASSERT_EQ(res_b.diagrams.size(), 1U);
    EXPECT_EQ(res_b.total_terms, 648U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.signed_sum.num, 1);
    EXPECT_EQ(sums_b.signed_sum.den, 2);

    // T-03В: Кирально-запрещенный пропагатор <F F> при m=0 -> строго 0 топологий и 0 слагаемых
    const std::string t03c =
        "Type:\nF_1{-1}*F_1{1}\nOption:\nWessZumino\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nF#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/6*i*e*F_1{6}*F_1{-3}*F_1{-2}\n1/6*i*e*F#_1{6}*F#_1{-3}*F#_1{-2}\n";
    const auto res_c = gen.generate_from_string(t03c);
    EXPECT_TRUE(res_c.diagrams.empty());
    EXPECT_EQ(res_c.total_terms, 0U);
}

// ============================================================================
// Уровень II: T-04, T-05, T-06 (Тензоры Юкавы, абелева SQED, контрчлены Order:)
// ============================================================================

TEST(ToyTheoriesLevel2, T04_MultiFlavorTensorYukawaPreservesAll18Contractions) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t04");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t04 =
        "Type:\nF#_1_1{-1}*F_1^1{1}\nOption:\nYukawa\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nF#_1_1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/6*i*e*y_1_2_3*F_1^1{6}*F_1^2{-3}*F_1^3{-2}\n"
        "1/6*i*e*y#^1^2^3*F#_1_1{6}*F#_1_2{-3}*F#_1_3{-2}\n";
    const auto res = gen.generate_from_string(t04);
    ASSERT_EQ(res.diagrams.size(), 1U);
    ASSERT_EQ(res.total_terms, 18U);
    verify_external_momenta_and_internal_pairs(res, {-1, 1});

    // Все 18 тензорных сверток для несимметричного y_{abc} попарно различны (если стереть шаблонные внутренние импульсы)
    std::set<std::string> distinct_index_structures;
    for (const auto& term : res.diagrams[0].terms) {
        std::string sig;
        for (const auto& c : term.get_components()) {
            if (c->get_type() == dg::core::ComponentType::Field) {
                const auto& f = static_cast<const dg::core::Field&>(*c);
                sig += f.get_letter();
                for (char ch : f.get_conjugations()) sig += ch;
                sig += (f.is_gauge_up() ? '^' : '_') + std::to_string(f.get_gauge_index()) + ";";
            }
        }
        distinct_index_structures.insert(sig);
    }
    EXPECT_EQ(distinct_index_structures.size(), 18U);

    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.signed_sum.num, -1);
    EXPECT_EQ(sums.signed_sum.den, 2);
}

TEST(ToyTheoriesLevel2, T05_AbelianSqedElectronSelfEnergyAndPhotonPolarization) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t05");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-05А: Собственная энергия электрона (2 топологии, 2 слагаемых: +1/2*i*e^2 и -1*e^2)
    const std::string t05a =
        "Type:\nF#_1{-1}*F_1{1}\nOption:\nSQED\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1{1}*V_2{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*i*e*F#_1{6}*V_1{-3}*F_1{-2}\n"
        "1/2*i*e^2*F#_1{30}*V_1{-3}*V_1{-5}*F_1{-2}\n";
    const auto res_a = gen.generate_from_string(t05a);
    ASSERT_EQ(res_a.diagrams.size(), 2U);
    EXPECT_EQ(res_a.total_terms, 2U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.abs_sum.num, 3);
    EXPECT_EQ(sums_a.abs_sum.den, 2);

    // T-05Б: Поляризация вакуума фотона (2 топологии, обе |S|=1 из-за ориентированной киральной петли, 3 слагаемых)
    const std::string t05b =
        "Type:\nV_1{-1}*V_1{1}\nOption:\nSQED\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1{1}*V_2{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*i*e*F#_1{6}*V_1{-3}*F_1{-2}\n"
        "1/2*i*e^2*F#_1{30}*V_1{-3}*V_1{-5}*F_1{-2}\n";
    const auto res_b = gen.generate_from_string(t05b);
    ASSERT_EQ(res_b.diagrams.size(), 2U);
    EXPECT_EQ(res_b.total_terms, 3U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    for (const auto& d : res_b.diagrams) {
        EXPECT_EQ(d.symmetry_factor.get_numerator(), 1);
        EXPECT_EQ(d.symmetry_factor.get_denominator(), 1);
    }
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.abs_sum.num, 2);
    EXPECT_EQ(sums_b.abs_sum.den, 1);
}

TEST(ToyTheoriesLevel2, T06_TreePlusOneLoopCountertermOrderFiltering) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t06");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-06А: Order = 4 оставляет ровно 2 перекрестные вставки (e^1, e^3) и (e^3, e^1)
    const std::string t06a =
        "Type:\nF#_1^1{-1}*F_1_1{1}\nOption:\nCounterterms\nLoops:\n1\nOrder:\n4\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1^1{1}*F_2_1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
        "1/2*i*e^3*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    const auto res_a = gen.generate_from_string(t06a);
    ASSERT_EQ(res_a.diagrams.size(), 1U);
    ASSERT_EQ(res_a.total_terms, 2U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.signed_sum.num, -1);
    EXPECT_EQ(sums_a.signed_sum.den, 2);

    // T-06Б: Order = 5 -> 0 диаграмм
    const std::string t06b =
        "Type:\nF#_1^1{-1}*F_1_1{1}\nOption:\nCounterterms\nLoops:\n1\nOrder:\n5\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1^1{1}*F_2_1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
        "1/2*i*e^3*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    const auto res_b = gen.generate_from_string(t06b);
    EXPECT_TRUE(res_b.diagrams.empty());
    EXPECT_EQ(res_b.total_terms, 0U);
}

// ============================================================================
// Уровень III: T-07, T-08 (Антикоммутирующие духи Фаддеева–Попова C -> jc)
// ============================================================================

TEST(ToyTheoriesLevel3, T07_MinimalGhostLoopAndExternalGhostSelfEnergy) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t07");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-07А: Замкнутая духовая петля в поляризации глюона -> +1/16*e^2
    const std::string t07a =
        "Type:\nV_1^1{-1}*V_1^1{1}\nOption:\nMinimalGhost\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n";
    const auto res_a = gen.generate_from_string(t07a);
    ASSERT_EQ(res_a.diagrams.size(), 1U);
    ASSERT_EQ(res_a.total_terms, 1U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    EXPECT_EQ(
        res_a.diagrams[0].serialized_terms[0],
        "1/16*e^2*f^1^2^3*f^4^5^6*V_1^2{-1}*V_2^5{1}*jc#_1^3{-2}*jc|_2^4{6}*jc#_2^6{-2}*jc|_1^1{6}"
    );

    // T-07Б: Внешние антикоммутирующие духи Type: C#*C| -> +1/16*e^2
    const std::string t07b =
        "Type:\nC#_1^1{-1}*C|_1^1{1}\nOption:\nMinimalGhost\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n";
    const auto res_b = gen.generate_from_string(t07b);
    ASSERT_EQ(res_b.diagrams.size(), 1U);
    ASSERT_EQ(res_b.total_terms, 1U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    EXPECT_EQ(
        res_b.diagrams[0].serialized_terms[0],
        "1/16*e^2*f^1^2^3*f^4^5^6*C#_1^3{-1}*C|_2^4{1}*J_1^2{-3}*J_2^5{-3}*jc#_2^6{-2}*jc|_1^1{6}"
    );
}

TEST(ToyTheoriesLevel3, T08_FullBackgroundQuantumGhostQuartet) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t08");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t08 =
        "Type:\nV_1^1{-1}*V_1^1{1}\nOption:\nFullGhostSector\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "C|#_1^1{1}*C_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
        "1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C_1^3{-2}\n"
        "1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C_1^3{-2}\n"
        "1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}\n"
        "1/12*i*e^2*f^1^2^3*f^3^4^5*C|#_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}\n"
        "-1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C_1^5{-2}\n"
        "-1/12*i*e^2*f^1^2^3*f^3^4^5*C|#_1^1{30}*V_1^2{-3}*V_1^4{-5}*C_1^5{-2}\n";
    const auto res = gen.generate_from_string(t08);
    ASSERT_EQ(res.diagrams.size(), 6U);
    EXPECT_EQ(res.total_terms, 8U);
    verify_external_momenta_and_internal_pairs(res, {-1, 1});
    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.abs_sum.num, 7);
    EXPECT_EQ(sums.abs_sum.den, 12);
}

// ============================================================================
// Уровень IV: T-09, T-10, T-11 (Ковариантные производные D, чистый SYM, 1-loop SQCD)
// ============================================================================

TEST(ToyTheoriesLevel4, T09_IsolatedThreeGluonK2SupervertexOnOneLoop) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t09");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t09 =
        "Type:\nV_1^1{-1}*V_1^1{1}\nOption:\nThreeGluonK2\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "Vertexes:\n-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})\n";
    const auto res = gen.generate_from_string(t09);
    ASSERT_EQ(res.diagrams.size(), 1U);
    ASSERT_EQ(res.total_terms, 18U);
    verify_external_momenta_and_internal_pairs(res, {-1, 1});
    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.abs_sum.num, 9);
    EXPECT_EQ(sums.abs_sum.den, 128);

    // Проверяем отсутствие спинорных коллизий и сохранность операторных оберток внешних глюонов!
    int terms_with_wrapped_ext = 0;
    for (const auto& s : res.diagrams[0].serialized_terms) {
        EXPECT_NE(s.find("{^1}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_1}"), std::string::npos) << s;
        EXPECT_NE(s.find("{^2}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_2}"), std::string::npos) << s;
        if (s.find("(V_") != std::string::npos) {
            ++terms_with_wrapped_ext;
        }
    }
    // Из 18 спариваний ровно в 2 оба внешних глюона стоят на голых слотах V_1^2 и V_2^5 (2! спариваний
    // двух оставшихся операторных слотов), а в 18 - 2 = 16 хотя бы один внешний глюон обернут в D(...)!
    EXPECT_EQ(terms_with_wrapped_ext, 16);
}

TEST(ToyTheoriesLevel4, T10_PureN1SuperYangMillsOneLoop) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t10");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t10 =
        "Type:\nV_1^1{-1}*V_1^1{1}\nOption:\nPureSYM\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "C|#_1^1{1}*C_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n"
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
    const auto res = gen.generate_from_string(t10);
    ASSERT_EQ(res.diagrams.size(), 7U);
    EXPECT_EQ(res.total_terms, 80U);
    verify_external_momenta_and_internal_pairs(res, {-1, 1});
    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.abs_sum.num, 16523);
    EXPECT_EQ(sums.abs_sum.den, 24576);
}

TEST(ToyTheoriesLevel4, T11_OneLoopNonAbelianSqcdPropagatorAndThreePointVertex) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t11");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string common_body =
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "C|#_1^1{1}*C_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
        "1/2*i*e^2*T^1_2^3*T^4_3^5*F#_1^2{30}*V_1^1{-3}*V_1^4{-5}*F_1_5{-2}\n"
        "1/3*i*e^3*T^1_2^3*T^4_3^5*T^6_5^7*F#_1^2{210}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*F_1_7{-2}\n"
        "-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})\n"
        "1/128*e*f^1^2^3*K1*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1(D#_1(D_1{_1}(V_1^3{-2})))\n"
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
        "1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C_1^3{-2}\n"
        "1/4*i*e*f^1^2^3*C|#_1^1{6}*V_1^2{-3}*C_1^3{-2}\n";

    // T-11А: 1-петлевой пропагатор кварка -> 2 топологии, 2 слагаемых, сумма модулей 3/4
    const auto res_a = gen.generate_from_string(
        "Type:\nF#_1^1{-1}*F_1_1{1}\nOption:\nSQCD_1Loop\nLoops:\n1\nOrder:\n2\n" + common_body
    );
    ASSERT_EQ(res_a.diagrams.size(), 2U);
    EXPECT_EQ(res_a.total_terms, 2U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.abs_sum.num, 3);
    EXPECT_EQ(sums_a.abs_sum.den, 4);

    // T-11Б: 1-петлевая 3-точечная кварк-глюонная вершина -> 6 топологий, 32 слагаемых, сумма модулей 625/256
    const auto res_b = gen.generate_from_string(
        "Type:\nF#_1^1{-1}*V_1^1{-2}*F_1_1{3}\nOption:\nSQCD_1Loop\nLoops:\n1\nOrder:\n3\n" + common_body
    );
    ASSERT_EQ(res_b.diagrams.size(), 6U);
    EXPECT_EQ(res_b.total_terms, 32U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, -2, 3});
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.abs_sum.num, 625);
    EXPECT_EQ(sums_b.abs_sum.den, 256);
}

// ============================================================================
// Уровень V: T-12 (3 петли при degree=8, 4-хвостка 2->2, транзитный стресс-тест)
// ============================================================================

TEST(ToyTheoriesLevel5, T12_ThreeLoopValence8FourPointScatteringAndPassthrough) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t12");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-12А: 3-петлевой тройной головастик на пределе валентности QGRAF degree=8 (|S|=1/48, 15 спариваний по mult=48)
    const std::string t12a =
        "Type:\nF#_1{-1}*F_1{1}\nOption:\nThreeLoopMaxValence8\nLoops:\n3\nOrder:\n6\n"
        "Propagators:\n"
        "V_1{1}*V_2{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/720*i*e^6*F#_1{210}*V_1{-2}*V_1{-3}*V_1{-5}*V_1{-7}*V_1{-11}*V_1{-13}*F_1{1}\n";
    const auto res_a = gen.generate_from_string(t12a);
    ASSERT_EQ(res_a.diagrams.size(), 1U);
    EXPECT_EQ(res_a.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res_a.diagrams[0].symmetry_factor.get_denominator(), 48);
    EXPECT_EQ(res_a.total_terms, 15U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.signed_sum.num, 1);
    EXPECT_EQ(sums_a.signed_sum.den, 48);

    // T-12Б: 4-хвостка рассеяния 2 -> 2 (s-, t-, u-каналы: 3 топологии, 8 + 16 + 16 = 40 слагаемых, -5/2)
    const std::string t12b =
        "Type:\nF#_1{-1}*F#_1{-2}*F_1{1}*F_1{2}\nOption:\nFourPointScattering\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nF#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/4*i*e*F#_1{6}*F#_1{-3}*F_1{-2}*F_1{-5}\n";
    const auto res_b = gen.generate_from_string(t12b);
    ASSERT_EQ(res_b.diagrams.size(), 3U);
    EXPECT_EQ(res_b.total_terms, 40U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, -2, 1, 2});
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.signed_sum.num, -5);
    EXPECT_EQ(sums_b.signed_sum.den, 2);

    // T-12В: Транзитный стресс-тест заголовка хост-программы (FilterS, ComplexConstant, d_{1}{1,10})
    const std::string t12c =
        "Type:\nF#_1^1{-1}*F_1_1{1}\n"
        "FilterS:\nF#_1^1{-1}*D_1(V_6^1{-5})3\n"
        "Option:\nBackgroundField\nFeynmanGauge\n"
        "Loops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*<K1+I{1^2}>/<K2-I{1^2}>*I{1^-2}*K2^-1{1}*d_{1}{1,10}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    const auto res_c = gen.generate_from_string(t12c);
    ASSERT_EQ(res_c.diagrams.size(), 1U);
    ASSERT_EQ(res_c.total_terms, 1U);
    verify_external_momenta_and_internal_pairs(res_c, {-1, 1});
    EXPECT_EQ(res_c.to_host_passthrough_header(), t12c);
}

} // namespace

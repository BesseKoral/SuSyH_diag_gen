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
    SignedSum64 re_sum;
    SignedSum64 im_sum;
    dg::test_support::Rational64 abs_sum;
};

AmplitudeSums compute_sums(const dg::GenerationResult& res) {
    AmplitudeSums out;
    for (const auto& d : res.diagrams) {
        for (const auto& term : d.terms) {
            const auto& nc = static_cast<const dg::core::NumericConstant&>(*term.get_components().at(0));
            bool has_i = false;
            for (const auto& comp : term.get_components()) {
                if (comp->get_type() == dg::core::ComponentType::Constant) {
                    const auto& cc = static_cast<const dg::core::Constant&>(*comp);
                    if (cc.get_letter() == 'i') {
                        EXPECT_EQ(cc.get_power(), 1);
                        has_i = true;
                    }
                }
            }
            out.signed_sum.add(nc.get_numerator(), nc.get_denominator());
            if (has_i) {
                out.im_sum.add(nc.get_numerator(), nc.get_denominator());
            } else {
                out.re_sum.add(nc.get_numerator(), nc.get_denominator());
            }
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

// ============================================================================
// Уровень VI: T-13, T-14, T-15, T-16 (Нумерованные поля, Order: 0, FilterH:)
// ============================================================================

TEST(ToyTheoriesLevel6, T13_TwoFlavorSqedScalingAndFlavorConservation) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t13");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t13_common =
        "Option:\nTwoFlavorSQED\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1{1}*V_2{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F1#_1{1}*F1_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "F2#_1{1}*F2_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*i*e*F1#_1{6}*V_1{-3}*F1_1{-2}\n"
        "1/2*i*e^2*F1#_1{30}*V_1{-3}*V_1{-5}*F1_1{-2}\n"
        "2*i*e*F2#_1{6}*V_1{-3}*F2_1{-2}\n"
        "2*i*e^2*F2#_1{30}*V_1{-3}*V_1{-5}*F2_1{-2}\n";

    // T-13А: Поляризация фотона от двух ароматов (4 топологии, 6 слагаемых, -5 + 5i, масштабирование 4:1)
    const auto res_a = gen.generate_from_string("Type:\nV_1{-1}*V_1{1}\n" + t13_common);
    ASSERT_EQ(res_a.diagrams.size(), 4U);
    EXPECT_EQ(res_a.total_terms, 6U);
    for (const auto& d : res_a.diagrams) {
        EXPECT_EQ(d.symmetry_factor.get_numerator(), 1);
        EXPECT_EQ(d.symmetry_factor.get_denominator(), 1);
    }
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});

    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.re_sum.num, -5);
    EXPECT_EQ(sums_a.re_sum.den, 1);
    EXPECT_EQ(sums_a.im_sum.num, 5);
    EXPECT_EQ(sums_a.im_sum.den, 1);
    EXPECT_EQ(sums_a.signed_sum.num, 0);
    EXPECT_EQ(sums_a.signed_sum.den, 1);
    EXPECT_EQ(sums_a.abs_sum.num, 10);
    EXPECT_EQ(sums_a.abs_sum.den, 1);

    // Вклад диаграмм с j2 к вкладу диаграмм с j1 строго равен 4:1 (Q2^2 / Q1^2)
    SignedSum64 j1_re, j1_im, j2_re, j2_im;
    dg::test_support::Rational64 j1_abs, j2_abs;
    for (const auto& d : res_a.diagrams) {
        for (std::size_t i = 0; i < d.terms.size(); ++i) {
            const std::string& s = d.serialized_terms[i];
            const auto& nc = static_cast<const dg::core::NumericConstant&>(*d.terms[i].get_components().at(0));
            bool has_i = false;
            for (const auto& comp : d.terms[i].get_components()) {
                if (comp->get_type() == dg::core::ComponentType::Constant &&
                    static_cast<const dg::core::Constant&>(*comp).get_letter() == 'i') {
                    has_i = true;
                }
            }
            const bool has_j1 = (s.find("j1") != std::string::npos);
            const bool has_j2 = (s.find("j2") != std::string::npos);
            EXPECT_NE(has_j1, has_j2) << "Ожидается ровно один аромат в петле: " << s;
            if (has_j1) {
                (has_i ? j1_im : j1_re).add(nc.get_numerator(), nc.get_denominator());
                j1_abs.add_abs_fraction(nc.get_numerator(), nc.get_denominator());
            } else if (has_j2) {
                (has_i ? j2_im : j2_re).add(nc.get_numerator(), nc.get_denominator());
                j2_abs.add_abs_fraction(nc.get_numerator(), nc.get_denominator());
            }
        }
    }
    EXPECT_EQ(j1_re.num, -1);
    EXPECT_EQ(j1_re.den, 1);
    EXPECT_EQ(j1_im.num, 1);
    EXPECT_EQ(j1_im.den, 1);
    EXPECT_EQ(j1_abs.num, 2);
    EXPECT_EQ(j1_abs.den, 1);
    EXPECT_EQ(j2_re.num, 4 * j1_re.num);
    EXPECT_EQ(j2_re.den, j1_re.den);
    EXPECT_EQ(j2_im.num, 4 * j1_im.num);
    EXPECT_EQ(j2_im.den, j1_im.den);
    EXPECT_EQ(j2_abs.num, 4 * j1_abs.num);
    EXPECT_EQ(j2_abs.den, j1_abs.den);

    // T-13Б: Смешанный пропагатор <F1# F2> запрещен сохранением аромата -> 0 топологий
    const auto res_b = gen.generate_from_string("Type:\nF1#_1{-1}*F2_1{1}\n" + t13_common);
    EXPECT_TRUE(res_b.diagrams.empty());
    EXPECT_EQ(res_b.total_terms, 0U);
}

TEST(ToyTheoriesLevel6, T14_GaugeYukawaExplicitOrderZeroFiltering) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t14");
    const auto gen = make_live_generator(*exe, tmp.path());

    const auto make_t14 = [](int order) {
        return "Type:\nF#_1^1{-1}*F_1_1{1}\nOption:\nGaugeYukawa\nLoops:\n1\nOrder:\n" +
               std::to_string(order) +
               "\nPropagators:\n"
               "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
               "F#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
               "Vertexes:\n"
               "1/6*i*e^0*y^1^2^3*F_1_1{6}*F_1_2{-3}*F_1_3{-2}\n"
               "1/6*i*e^0*y#_1_2_3*F#_1^1{6}*F#_1^2{-3}*F#_1^3{-2}\n"
               "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
               "1/2*i*e^2*T^1_2^3*T^4_3^5*F#_1^2{30}*V_1^1{-3}*V_1^4{-5}*F_1_5{-2}\n";
    };

    // T-14А: Order: 0 -> ровно 1/3 топология (юкавский пузырь), 18 слагаемых, -1/2, без e^
    const auto res_a = gen.generate_from_string(make_t14(0));
    ASSERT_EQ(res_a.diagrams.size(), 1U);
    EXPECT_EQ(res_a.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res_a.diagrams[0].symmetry_factor.get_denominator(), 2);
    EXPECT_EQ(res_a.total_terms, 18U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    for (const auto& s : res_a.diagrams[0].serialized_terms) {
        EXPECT_EQ(s.find("e^"), std::string::npos) << s;
        EXPECT_NE(s.find("y#"), std::string::npos) << s;
        EXPECT_NE(s.find("y^"), std::string::npos) << s;
    }
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.re_sum.num, -1);
    EXPECT_EQ(sums_a.re_sum.den, 2);
    EXPECT_EQ(sums_a.im_sum.num, 0);
    EXPECT_EQ(sums_a.im_sum.den, 1);
    EXPECT_EQ(sums_a.signed_sum.num, -1);
    EXPECT_EQ(sums_a.signed_sum.den, 2);
    EXPECT_EQ(sums_a.abs_sum.num, 1);
    EXPECT_EQ(sums_a.abs_sum.den, 2);

    // T-14Б: Order: 2 -> ровно 2/3 калибровочные топологии, 2 слагаемых, -1/4 + 1/2i, с e^2
    const auto res_b = gen.generate_from_string(make_t14(2));
    ASSERT_EQ(res_b.diagrams.size(), 2U);
    EXPECT_EQ(res_b.total_terms, 2U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    for (const auto& d : res_b.diagrams) {
        for (const auto& s : d.serialized_terms) {
            EXPECT_NE(s.find("e^2"), std::string::npos) << s;
            EXPECT_EQ(s.find("y"), std::string::npos) << s;
        }
    }
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.re_sum.num, -1);
    EXPECT_EQ(sums_b.re_sum.den, 4);
    EXPECT_EQ(sums_b.im_sum.num, 1);
    EXPECT_EQ(sums_b.im_sum.den, 2);
    EXPECT_EQ(sums_b.signed_sum.num, 1);
    EXPECT_EQ(sums_b.signed_sum.den, 4);
    EXPECT_EQ(sums_b.abs_sum.num, 3);
    EXPECT_EQ(sums_b.abs_sum.den, 4);
}

TEST(ToyTheoriesLevel6, T15_N2HypermultipletThreeChiralFlavorsAndMixedGenerators) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t15");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t15 =
        "Type:\nF1#_1^1{-1}*F1_1_1{1}\nOption:\nN2Hypermultiplet\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F1#_1^1{1}*F1_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "F2#_1^1{1}*F2_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "F3#_1^1{1}*F3_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*i*e*T^1_2^3*F3_1^1{6}*F1_1_3{-3}*F2_1^2{-2}\n"
        "1*i*e*T^1_2^3*F3#_1^1{6}*F1#_1^2{-3}*F2#_1_3{-2}\n"
        "1/2*i*e*T^1_2^3*F1#_1^2{6}*V_1^1{-3}*F1_1_3{-2}\n"
        "1/2*i*e*T^1_2^3*F2#_1^2{6}*V_1^1{-3}*F2_1_3{-2}\n"
        "1/2*i*e*f^1^2^3*F3#_1^1{6}*V_1^2{-3}*F3_1^3{-2}\n";

    const auto res = gen.generate_from_string(t15);
    ASSERT_EQ(res.diagrams.size(), 2U);
    EXPECT_EQ(res.total_terms, 2U);
    for (const auto& d : res.diagrams) {
        EXPECT_EQ(d.symmetry_factor.get_numerator(), 1);
        EXPECT_EQ(d.symmetry_factor.get_denominator(), 1);
    }
    verify_external_momenta_and_internal_pairs(res, {-1, 1});

    bool saw_j1 = false;
    bool saw_j2_and_j3 = false;
    for (const auto& d : res.diagrams) {
        for (std::size_t idx = 0; idx < d.terms.size(); ++idx) {
            const std::string& s = d.serialized_terms[idx];
            if (s.find("j1") != std::string::npos) {
                saw_j1 = true;
            }
            if (s.find("j2") != std::string::npos && s.find("j3") != std::string::npos) {
                saw_j2_and_j3 = true;
            }
            // Проверка сохранения вариантности ^ / _ для внешних F1# (^), F1 (_) и внутренних источников j1/j2/j3
            const auto& comps = d.terms[idx].get_components();
            for (const auto& c : comps) {
                if (c->get_type() == dg::core::ComponentType::Field) {
                    const auto& f = static_cast<const dg::core::Field&>(*c);
                    if (f.get_letter() == "F" && f.get_number() == 1 && !f.is_source()) {
                        EXPECT_EQ(f.is_gauge_up(), f.has_conjugation('#')) << s;
                    }
                    if (f.is_source() && f.get_letter() == "j" && f.get_number() == 1) {
                        EXPECT_EQ(f.is_gauge_up(), f.has_conjugation('#')) << s;
                    }
                    if (f.is_source() && f.get_letter() == "j" && f.get_number() == 2) {
                        EXPECT_EQ(f.is_gauge_up(), !f.has_conjugation('#')) << s;
                    }
                    if (f.is_source() && f.get_letter() == "j" && f.get_number() == 3) {
                        EXPECT_TRUE(f.is_gauge_up()) << s;
                    }
                }
            }
        }
    }
    EXPECT_TRUE(saw_j1);
    EXPECT_TRUE(saw_j2_and_j3);

    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.re_sum.num, -5);
    EXPECT_EQ(sums.re_sum.den, 4);
    EXPECT_EQ(sums.im_sum.num, 0);
    EXPECT_EQ(sums.im_sum.den, 1);
    EXPECT_EQ(sums.signed_sum.num, -5);
    EXPECT_EQ(sums.signed_sum.den, 4);
    EXPECT_EQ(sums.abs_sum.num, 5);
    EXPECT_EQ(sums.abs_sum.den, 4);
}

TEST(ToyTheoriesLevel6, T16_FilterHK1PowerComplexVertexAndTwoPointDeltaPassthrough) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t16");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t16 =
        "Type:\nF#_1^1{-1}*F_1_1{1}\n"
        "FilterH:\nF#_1^1{-1}*D_1(V_6^1{-5})3\n"
        "Option:\nBackgroundField\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*<K1+I{1^2}>/<K2-I{1^2}>*I{1^-2}*K2^-1{1}*d_{1}{10,12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*K1^2*<K1+I{1^2}>/<K2{6}-I{1^2}>*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";

    const auto res = gen.generate_from_string(t16);
    ASSERT_EQ(res.diagrams.size(), 1U);
    EXPECT_EQ(res.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res.diagrams[0].symmetry_factor.get_denominator(), 1);
    ASSERT_EQ(res.total_terms, 1U);
    verify_external_momenta_and_internal_pairs(res, {-1, 1});

    const std::string header = res.to_host_passthrough_header();
    EXPECT_EQ(header, t16);
    EXPECT_NE(header.find("FilterH:"), std::string::npos);
    EXPECT_NE(header.find("d_{1}{10,12}"), std::string::npos);

    const std::string& term_str = res.diagrams[0].serialized_terms[0];
    EXPECT_NE(term_str.find("K1^2"), std::string::npos) << term_str;
    EXPECT_NE(term_str.find("<K1+I{1^2}>/<K2{6}-I{1^2}>"), std::string::npos) << term_str;

    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.re_sum.num, -1);
    EXPECT_EQ(sums.re_sum.den, 4);
    EXPECT_EQ(sums.im_sum.num, 0);
    EXPECT_EQ(sums.im_sum.den, 1);
    EXPECT_EQ(sums.signed_sum.num, -1);
    EXPECT_EQ(sums.signed_sum.den, 4);
    EXPECT_EQ(sums.abs_sum.num, 1);
    EXPECT_EQ(sums.abs_sum.den, 4);
}

// ============================================================================
// Уровень VII: T-17, T-18, T-19, T-20 (Биспиноры, духи под D, треугольники)
// ============================================================================

TEST(ToyTheoriesLevel7, T17_NestedSpinorsVsBispinorOperatorParity) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t17");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-17А: Вложенные одиночные D_1{_1}(D#_1{^1}(V_1^1{6}))
    const std::string t17a =
        "Type:\nV_1^1{-1}*V_1^1{1}\nOption:\nNestedSpinors\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "Vertexes:\n-1/16*e*f^1^2^3*D_1{_1}(D#_1{^1}(V_1^1{6}))*D_1{_2}(V_1^2{-3})*V_1^3{-2}\n";
    const auto res_a = gen.generate_from_string(t17a);
    ASSERT_EQ(res_a.diagrams.size(), 1U);
    EXPECT_EQ(res_a.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res_a.diagrams[0].symmetry_factor.get_denominator(), 2);
    ASSERT_EQ(res_a.total_terms, 18U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    for (const auto& s : res_a.diagrams[0].serialized_terms) {
        EXPECT_NE(s.find("{^1}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_1}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_2}"), std::string::npos) << s;
        EXPECT_NE(s.find("{^3}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_3}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_4}"), std::string::npos) << s;
        EXPECT_EQ(s.find("{^2}"), std::string::npos) << s;
    }
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.re_sum.num, 3);
    EXPECT_EQ(sums_a.re_sum.den, 128);
    EXPECT_EQ(sums_a.im_sum.num, 0);
    EXPECT_EQ(sums_a.im_sum.den, 1);
    EXPECT_EQ(sums_a.signed_sum.num, 3);
    EXPECT_EQ(sums_a.signed_sum.den, 128);
    EXPECT_EQ(sums_a.abs_sum.num, 9);
    EXPECT_EQ(sums_a.abs_sum.den, 128);

    // T-17Б: Эквивалентный по чётности биспинорный оператор D_1{_1^2}(V_1^1{6})
    const std::string t17b =
        "Type:\nV_1^1{-1}*V_1^1{1}\nOption:\nBispinorOperator\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "Vertexes:\n-1/16*e*f^1^2^3*D_1{_1^2}(V_1^1{6})*D_1{_3}(V_1^2{-3})*V_1^3{-2}\n";
    const auto res_b = gen.generate_from_string(t17b);
    ASSERT_EQ(res_b.diagrams.size(), 1U);
    EXPECT_EQ(res_b.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res_b.diagrams[0].symmetry_factor.get_denominator(), 2);
    ASSERT_EQ(res_b.total_terms, 18U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    for (const auto& s : res_b.diagrams[0].serialized_terms) {
        EXPECT_NE(s.find("{_1^2}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_3}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_4^5}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_6}"), std::string::npos) << s;
    }
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.re_sum.num, sums_a.re_sum.num);
    EXPECT_EQ(sums_b.re_sum.den, sums_a.re_sum.den);
    EXPECT_EQ(sums_b.im_sum.num, sums_a.im_sum.num);
    EXPECT_EQ(sums_b.im_sum.den, sums_a.im_sum.den);
    EXPECT_EQ(sums_b.signed_sum.num, sums_a.signed_sum.num);
    EXPECT_EQ(sums_b.signed_sum.den, sums_a.signed_sum.den);
    EXPECT_EQ(sums_b.abs_sum.num, sums_a.abs_sum.num);
    EXPECT_EQ(sums_b.abs_sum.den, sums_a.abs_sum.den);
}

TEST(ToyTheoriesLevel7, T18_ExternalAndInternalGhostsUnderCovariantDerivatives) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t18");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t18 =
        "Type:\nC#_1^1{-1}*C|_1^1{1}\nOption:\nGhostsUnderD\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/4*i*e*f^1^2^3*D_1{_1}(C|_1^1{6})*D_1{^1}(V_1^2{-3})*C#_1^3{-2}\n"
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*D#_1(C#_1^3{-2})\n";

    const auto res = gen.generate_from_string(t18);
    ASSERT_EQ(res.diagrams.size(), 1U);
    EXPECT_EQ(res.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res.diagrams[0].symmetry_factor.get_denominator(), 1);
    ASSERT_EQ(res.total_terms, 4U);
    verify_external_momenta_and_internal_pairs(res, {-1, 1});

    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.re_sum.num, 0);
    EXPECT_EQ(sums.re_sum.den, 1);
    EXPECT_EQ(sums.im_sum.num, 0);
    EXPECT_EQ(sums.im_sum.den, 1);
    EXPECT_EQ(sums.signed_sum.num, 0);
    EXPECT_EQ(sums.signed_sum.den, 1);
    EXPECT_EQ(sums.abs_sum.num, 1);
    EXPECT_EQ(sums.abs_sum.den, 4);

    // Точные 4 ветки: (V1,V1), (V1,V2), (V2,V1), (V2,V2)
    int count_v1_v1 = 0;
    int count_v1_v2 = 0;
    int count_v2_v1 = 0;
    int count_v2_v2 = 0;
    for (const auto& s : res.diagrams[0].serialized_terms) {
        if (s.find("1/16*e^2*") == 0U && s.find("D_2{_2}(C|_2^4{1})") != std::string::npos) {
            ++count_v1_v1;
        } else if (s.find("-1/16*e^2*") == 0U && s.find("D_1{_1}(jc|_1^1{6})") != std::string::npos &&
                   s.find("D#_2(jc#_2^6{-2})") != std::string::npos) {
            ++count_v1_v2;
        } else if (s.find("1/16*e^2*") == 0U && s.find("D_2{_1}(C|_2^4{1})") != std::string::npos) {
            ++count_v2_v1;
        } else if (s.find("-1/16*e^2*") == 0U && s.find("D#_2(jc#_2^6{-2})") != std::string::npos) {
            ++count_v2_v2;
        }
    }
    EXPECT_EQ(count_v1_v1, 1);
    EXPECT_EQ(count_v1_v2, 1);
    EXPECT_EQ(count_v2_v1, 1);
    EXPECT_EQ(count_v2_v2, 1);
}

TEST(ToyTheoriesLevel7, T19_PureSymOneLoopGhostGluonThreePointVertex) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t19");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t19 =
        "Type:\nC#_1^1{-1}*V_1^1{-2}*C|_1^1{3}\nOption:\nPureSYM_GhostVertex\nLoops:\n1\nOrder:\n3\n"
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

    const auto res = gen.generate_from_string(t19);
    ASSERT_EQ(res.diagrams.size(), 11U);
    EXPECT_EQ(res.total_terms, 48U);
    int s_one = 0;
    int s_half = 0;
    for (const auto& d : res.diagrams) {
        if (d.symmetry_factor.get_numerator() == 1 && d.symmetry_factor.get_denominator() == 1) {
            ++s_one;
        } else if (d.symmetry_factor.get_numerator() == 1 && d.symmetry_factor.get_denominator() == 2) {
            ++s_half;
        } else {
            ADD_FAILURE() << "Неожиданный symmetry_factor в T-19: "
                          << d.symmetry_factor.get_numerator() << "/" << d.symmetry_factor.get_denominator();
        }
    }
    EXPECT_EQ(s_one, 10);
    EXPECT_EQ(s_half, 1);

    verify_external_momenta_and_internal_pairs(res, {-1, -2, 3});
    for (const auto& d : res.diagrams) {
        for (const auto& term : d.terms) {
            dg::core::Expression copy = term;
            const auto fields = copy.get_all_fields_mut();
            ASSERT_GE(fields.size(), 3U);
            EXPECT_EQ(fields[0]->get_letter(), "C");
            EXPECT_TRUE(fields[0]->has_conjugation('#'));
            EXPECT_EQ(fields[0]->get_momentum_value(), -1);
            EXPECT_EQ(fields[1]->get_letter(), "V");
            EXPECT_EQ(fields[1]->get_momentum_value(), -2);
            EXPECT_EQ(fields[2]->get_letter(), "C");
            EXPECT_TRUE(fields[2]->has_conjugation('|'));
            EXPECT_EQ(fields[2]->get_momentum_value(), 3);
        }
    }

    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.re_sum.num, 1);
    EXPECT_EQ(sums.re_sum.den, 12);
    EXPECT_EQ(sums.im_sum.num, 7);
    EXPECT_EQ(sums.im_sum.den, 768);
    EXPECT_EQ(sums.signed_sum.num, 71);
    EXPECT_EQ(sums.signed_sum.den, 768);
    EXPECT_EQ(sums.abs_sum.num, 487);
    EXPECT_EQ(sums.abs_sum.den, 1536);
}

TEST(ToyTheoriesLevel7, T20_ThreeGluonK2TriangleAnticommutingPairs) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t20");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t20 =
        "Type:\nV_1^1{-1}*V_1^1{-2}*V_1^1{3}\nOption:\nThreeGluonVertex3Pt\nLoops:\n1\nOrder:\n3\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "Vertexes:\n-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})\n";

    const auto res = gen.generate_from_string(t20);
    ASSERT_EQ(res.diagrams.size(), 1U);
    EXPECT_EQ(res.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res.diagrams[0].symmetry_factor.get_denominator(), 1);
    ASSERT_EQ(res.total_terms, 216U);
    verify_external_momenta_and_internal_pairs(res, {-1, -2, 3});

    int pos_count = 0;
    int neg_count = 0;
    for (std::size_t idx = 0; idx < res.diagrams[0].terms.size(); ++idx) {
        const std::string& s = res.diagrams[0].serialized_terms[idx];
        EXPECT_NE(s.find("{^1}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_1}"), std::string::npos) << s;
        EXPECT_NE(s.find("{^2}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_2}"), std::string::npos) << s;
        EXPECT_NE(s.find("{^3}"), std::string::npos) << s;
        EXPECT_NE(s.find("{_3}"), std::string::npos) << s;

        const auto& nc = static_cast<const dg::core::NumericConstant&>(*res.diagrams[0].terms[idx].get_components().at(0));
        EXPECT_EQ(nc.get_denominator(), 4096);
        if (nc.get_numerator() == 1) {
            ++pos_count;
        } else if (nc.get_numerator() == -1) {
            ++neg_count;
        } else {
            ADD_FAILURE() << "Неожиданный числитель в T-20: " << nc.get_numerator();
        }
    }
    EXPECT_EQ(pos_count, 108);
    EXPECT_EQ(neg_count, 108);

    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.re_sum.num, 0);
    EXPECT_EQ(sums.re_sum.den, 1);
    EXPECT_EQ(sums.im_sum.num, 0);
    EXPECT_EQ(sums.im_sum.den, 1);
    EXPECT_EQ(sums.signed_sum.num, 0);
    EXPECT_EQ(sums.signed_sum.den, 1);
    EXPECT_EQ(sums.abs_sum.num, 27);
    EXPECT_EQ(sums.abs_sum.den, 512);
}

// ============================================================================
// Уровень VIII: T-21, T-22, T-23, T-24 (2 петли: непланарные, SQED, SYM, WZ)
// ============================================================================

TEST(ToyTheoriesLevel8, T21_TwoLoopNonPlanarAndCrossedTopologies) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t21");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-21А: 2-петлевая собственная энергия в кубической теории V^3
    const std::string t21a =
        "Type:\nV_1{-1}*V_1{1}\nOption:\nCubicTwoLoop\nLoops:\n2\nOrder:\n4\n"
        "Propagators:\nV_1{1}*V_2{1}\n1*i*e^0*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/6*i*e*V_1{6}*V_1{-3}*V_1{-2}\n";
    const auto res_a = gen.generate_from_string(t21a);
    ASSERT_EQ(res_a.diagrams.size(), 2U);
    EXPECT_EQ(res_a.total_terms, 1944U);
    std::vector<std::size_t> counts_a;
    for (const auto& d : res_a.diagrams) {
        EXPECT_EQ(d.symmetry_factor.get_numerator(), 1);
        EXPECT_EQ(d.symmetry_factor.get_denominator(), 2);
        counts_a.push_back(d.terms.size());
    }
    std::sort(counts_a.begin(), counts_a.end());
    EXPECT_EQ(counts_a, (std::vector<std::size_t>{648U, 1296U}));
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.re_sum.num, 1);
    EXPECT_EQ(sums_a.re_sum.den, 1);
    EXPECT_EQ(sums_a.im_sum.num, 0);
    EXPECT_EQ(sums_a.im_sum.den, 1);
    EXPECT_EQ(sums_a.signed_sum.num, 1);
    EXPECT_EQ(sums_a.signed_sum.den, 1);
    EXPECT_EQ(sums_a.abs_sum.num, 1);
    EXPECT_EQ(sums_a.abs_sum.den, 1);

    // T-21Б: 2-петлевая 3-точечная вершина со скрещенными K_{3,3} топологиями
    const std::string t21b =
        "Type:\nF#_1{-1}*V_1{-2}*F_1{3}\nOption:\nNonPlanarTwoLoop3Pt\nLoops:\n2\nOrder:\n5\n"
        "Propagators:\n"
        "V_1{1}*V_2{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*i*e*F#_1{6}*V_1{-3}*F_1{-2}\n"
        "1/6*i*e*V_1{6}*V_1{-3}*V_1{-2}\n";
    const auto res_b = gen.generate_from_string(t21b);
    ASSERT_EQ(res_b.diagrams.size(), 24U);
    EXPECT_EQ(res_b.total_terms, 615U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, -2, 3});
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.re_sum.num, 0);
    EXPECT_EQ(sums_b.re_sum.den, 1);
    EXPECT_EQ(sums_b.im_sum.num, 45);
    EXPECT_EQ(sums_b.im_sum.den, 2);
    EXPECT_EQ(sums_b.signed_sum.num, 45);
    EXPECT_EQ(sums_b.signed_sum.den, 2);
    EXPECT_EQ(sums_b.abs_sum.num, 45);
    EXPECT_EQ(sums_b.abs_sum.den, 2);
}

TEST(ToyTheoriesLevel8, T22_AbelianSqedTwoLoopPhotonVacuumPolarization) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t22");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t22 =
        "Type:\nV_1{-1}*V_1{1}\nOption:\nSQED_2Loop\nLoops:\n2\nOrder:\n4\n"
        "Propagators:\n"
        "V_1{1}*V_2{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*i*e*F#_1{6}*V_1{-3}*F_1{-2}\n"
        "1/2*i*e^2*F#_1{30}*V_1{-3}*V_1{-5}*F_1{-2}\n"
        "1/6*i*e^3*F#_1{210}*V_1{-3}*V_1{-5}*V_1{-7}*F_1{-2}\n"
        "1/24*i*e^4*F#_1{1890}*V_1{-3}*V_1{-5}*V_1{-7}*V_1{-9}*F_1{-2}\n";

    const auto res = gen.generate_from_string(t22);
    ASSERT_EQ(res.diagrams.size(), 16U);
    EXPECT_EQ(res.total_terms, 45U);
    verify_external_momenta_and_internal_pairs(res, {-1, 1});
    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.re_sum.num, -1);
    EXPECT_EQ(sums.re_sum.den, 2);
    EXPECT_EQ(sums.im_sum.num, -11);
    EXPECT_EQ(sums.im_sum.den, 2);
    EXPECT_EQ(sums.signed_sum.num, -6);
    EXPECT_EQ(sums.signed_sum.den, 1);
    EXPECT_EQ(sums.abs_sum.num, 13);
    EXPECT_EQ(sums.abs_sum.den, 1);
}

TEST(ToyTheoriesLevel8, T23_PureN1SymTwoLoopGluonPolarization) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t23");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string t23 =
        "Type:\nV_1^1{-1}*V_1^1{1}\nOption:\nPureSYM_2Loop\nLoops:\n2\nOrder:\n4\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n"
        "-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})\n"
        "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
        "1/12*i*e^2*f^1^2^3*f^3^4^5*C|_1^1{30}*V_1^2{-3}*V_1^4{-5}*C#_1^5{-2}\n";

    const auto res = gen.generate_from_string(t23);
    ASSERT_EQ(res.diagrams.size(), 22U);
    EXPECT_EQ(res.total_terms, 2121U);
    verify_external_momenta_and_internal_pairs(res, {-1, 1});
    const auto sums = compute_sums(res);
    EXPECT_EQ(sums.re_sum.num, 19);
    EXPECT_EQ(sums.re_sum.den, 768);
    EXPECT_EQ(sums.im_sum.num, 1);
    EXPECT_EQ(sums.im_sum.den, 16);
    EXPECT_EQ(sums.signed_sum.num, 67);
    EXPECT_EQ(sums.signed_sum.den, 768);
    EXPECT_EQ(sums.abs_sum.num, 2783);
    EXPECT_EQ(sums.abs_sum.den, 12288);
}

TEST(ToyTheoriesLevel8, T24_WessZuminoNonRenormalizationAndU1RSelection) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t24");
    const auto gen = make_live_generator(*exe, tmp.path());

    const std::string wz_body =
        "Option:\nWessZumino_NonRenorm\n"
        "Propagators:\nF#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/6*i*e*F_1{6}*F_1{-3}*F_1{-2}\n1/6*i*e*F#_1{6}*F#_1{-3}*F#_1{-2}\n";

    // T-24А1: <F*F*F> на 1 петле -> 0 1PI топологий
    const auto res_a1 = gen.generate_from_string(
        "Type:\nF_1{-1}*F_1{-2}*F_1{3}\nLoops:\n1\nOrder:\n3\n" + wz_body
    );
    EXPECT_TRUE(res_a1.diagrams.empty());
    EXPECT_EQ(res_a1.total_terms, 0U);

    // T-24А2: <F*F*F> на 2 петлях -> строго 1 двудольная K_{3,2} топология, 7776 слагаемых, +1/2 i
    const auto res_a2 = gen.generate_from_string(
        "Type:\nF_1{-1}*F_1{-2}*F_1{3}\nLoops:\n2\nOrder:\n5\n" + wz_body
    );
    ASSERT_EQ(res_a2.diagrams.size(), 1U);
    EXPECT_EQ(res_a2.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res_a2.diagrams[0].symmetry_factor.get_denominator(), 2);
    EXPECT_EQ(res_a2.total_terms, 7776U);
    verify_external_momenta_and_internal_pairs(res_a2, {-1, -2, 3});
    const auto sums_a2 = compute_sums(res_a2);
    EXPECT_EQ(sums_a2.re_sum.num, 0);
    EXPECT_EQ(sums_a2.re_sum.den, 1);
    EXPECT_EQ(sums_a2.im_sum.num, 1);
    EXPECT_EQ(sums_a2.im_sum.den, 2);
    EXPECT_EQ(sums_a2.signed_sum.num, 1);
    EXPECT_EQ(sums_a2.signed_sum.den, 2);
    EXPECT_EQ(sums_a2.abs_sum.num, 1);
    EXPECT_EQ(sums_a2.abs_sum.den, 2);

    // T-24Б: <F^4> запрещено U(1)_R на 2 петлях -> 0 топологий
    const auto res_b = gen.generate_from_string(
        "Type:\nF_1{-1}*F_1{-2}*F_1{-3}*F_1{4}\nLoops:\n2\nOrder:\n6\n" + wz_body
    );
    EXPECT_TRUE(res_b.diagrams.empty());
    EXPECT_EQ(res_b.total_terms, 0U);
}

// ============================================================================
// Уровень IX: T-25, T-26, T-27 (Высокие валентности, N=1/4, 3 петли, микст)
// ============================================================================

TEST(ToyTheoriesLevel9, T25_HighValenceFiveSixAndExtremeExternalLegs) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t25");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-25А: 4-хвостка F#*V*V*F с 6-валентной вершиной
    const std::string t25a =
        "Type:\nF#_1^1{-1}*V_1^1{-2}*V_1^1{3}*F_1_1{4}\nOption:\nSQCD_4Pt_Valence6\nLoops:\n1\nOrder:\n4\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
        "1/2*i*e^2*T^1_2^3*T^4_3^5*F#_1^2{30}*V_1^1{-3}*V_1^4{-5}*F_1_5{-2}\n"
        "1/3*i*e^3*T^1_2^3*T^4_3^5*T^6_5^7*F#_1^2{210}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*F_1_7{-2}\n"
        "1/6*i*e^4*T^1_2^3*T^4_3^5*T^6_5^7*T^8_7^9*F#_1^2{1890}*V_1^1{-3}*V_1^4{-5}*V_1^6{-7}*V_1^8{-9}*F_1_9{-2}\n";
    const auto res_a = gen.generate_from_string(t25a);
    ASSERT_EQ(res_a.diagrams.size(), 12U);
    EXPECT_EQ(res_a.total_terms, 44U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, -2, 3, 4});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.re_sum.num, -31);
    EXPECT_EQ(sums_a.re_sum.den, 8);
    EXPECT_EQ(sums_a.im_sum.num, 3);
    EXPECT_EQ(sums_a.im_sum.den, 4);
    EXPECT_EQ(sums_a.signed_sum.num, -25);
    EXPECT_EQ(sums_a.signed_sum.den, 8);
    EXPECT_EQ(sums_a.abs_sum.num, 59);
    EXPECT_EQ(sums_a.abs_sum.den, 8);

    // T-25Б: 1-точечный 2-петлевой головастик на 5-валентной вершине V^5 (|S|=1/8, 15 слагаемых)
    const std::string t25b =
        "Type:\nV_1{-1}\nOption:\nOnePointTwoLoopV5\nLoops:\n2\nOrder:\n3\n"
        "Propagators:\nV_1{1}*V_2{1}\n1*i*e^0*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/120*i*e^3*V_1{210}*V_1{-2}*V_1{-3}*V_1{-5}*V_1{-7}\n";
    const auto res_b = gen.generate_from_string(t25b);
    ASSERT_EQ(res_b.diagrams.size(), 1U);
    EXPECT_EQ(res_b.diagrams[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(res_b.diagrams[0].symmetry_factor.get_denominator(), 8);
    EXPECT_EQ(res_b.total_terms, 15U);
    verify_external_momenta_and_internal_pairs(res_b, {-1});
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.re_sum.num, 0);
    EXPECT_EQ(sums_b.re_sum.den, 1);
    EXPECT_EQ(sums_b.im_sum.num, 1);
    EXPECT_EQ(sums_b.im_sum.den, 8);
    EXPECT_EQ(sums_b.signed_sum.num, 1);
    EXPECT_EQ(sums_b.signed_sum.den, 8);
    EXPECT_EQ(sums_b.abs_sum.num, 1);
    EXPECT_EQ(sums_b.abs_sum.den, 8);
}

TEST(ToyTheoriesLevel9, T26_ThreeLoopMultiTopologyAndValenceFive) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t26");
    const auto gen = make_live_generator(*exe, tmp.path());

    // T-26А: 3 петли на 5-валентной вершине V^5 (3 топологии: |S|=1/12, 1/24, 1/8; 1200+600+1800=3600)
    const std::string t26a =
        "Type:\nV_1{-1}*V_1{1}\nOption:\nThreeLoopV5\nLoops:\n3\nOrder:\n6\n"
        "Propagators:\nV_1{1}*V_2{1}\n1*i*e^0*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/120*i*e^3*V_1{210}*V_1{-2}*V_1{-3}*V_1{-5}*V_1{-7}\n";
    const auto res_a = gen.generate_from_string(t26a);
    ASSERT_EQ(res_a.diagrams.size(), 3U);
    EXPECT_EQ(res_a.total_terms, 3600U);
    std::vector<std::pair<int, std::size_t>> topo_stats;
    for (const auto& d : res_a.diagrams) {
        EXPECT_EQ(d.symmetry_factor.get_numerator(), 1);
        topo_stats.emplace_back(static_cast<int>(d.symmetry_factor.get_denominator()), d.terms.size());
    }
    std::sort(topo_stats.begin(), topo_stats.end());
    EXPECT_EQ(topo_stats, (std::vector<std::pair<int, std::size_t>>{{8, 1800U}, {12, 1200U}, {24, 600U}}));
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.re_sum.num, -1);
    EXPECT_EQ(sums_a.re_sum.den, 4);
    EXPECT_EQ(sums_a.im_sum.num, 0);
    EXPECT_EQ(sums_a.im_sum.den, 1);
    EXPECT_EQ(sums_a.signed_sum.num, -1);
    EXPECT_EQ(sums_a.signed_sum.den, 4);
    EXPECT_EQ(sums_a.abs_sum.num, 1);
    EXPECT_EQ(sums_a.abs_sum.den, 4);

    // T-26Б: 3 петли с двумя типами полей V^4 + F#*V*F (31 топология, 524 слагаемых)
    const std::string t26b =
        "Type:\nF#_1{-1}*F_1{1}\nOption:\nThreeLoopMixed\nLoops:\n3\nOrder:\n6\n"
        "Propagators:\n"
        "V_1{1}*V_2{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1{1}*F_2{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*i*e*F#_1{6}*V_1{-3}*F_1{-2}\n"
        "1/24*i*e^2*V_1{30}*V_1{-2}*V_1{-3}*V_1{-5}\n";
    const auto res_b = gen.generate_from_string(t26b);
    ASSERT_EQ(res_b.diagrams.size(), 31U);
    EXPECT_EQ(res_b.total_terms, 524U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.re_sum.num, -58);
    EXPECT_EQ(sums_b.re_sum.den, 3);
    EXPECT_EQ(sums_b.im_sum.num, 9);
    EXPECT_EQ(sums_b.im_sum.den, 2);
    EXPECT_EQ(sums_b.signed_sum.num, -89);
    EXPECT_EQ(sums_b.signed_sum.den, 6);
    EXPECT_EQ(sums_b.abs_sum.num, 151);
    EXPECT_EQ(sums_b.abs_sum.den, 6);
}

TEST(ToyTheoriesLevel9, T27_TwoLoopSqcdYukawaGhostsThreeFlavorHybrid) {
    const auto exe = resolve_live_qgraf();
    if (!exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не найден.";
    }
    ScopedTempDir tmp("dg_toy_t27");
    const auto gen = make_live_generator(*exe, tmp.path());

    const auto make_t27 = [](int order) {
        return "Type:\nF1#_1^1{-1}*F1_1_1{1}\nOption:\nSQCD_Yukawa_2Loop\nLoops:\n2\nOrder:\n" +
               std::to_string(order) +
               "\nPropagators:\n"
               "V_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
               "F1#_1^1{1}*F1_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
               "F2#_1^1{1}*F2_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
               "F3#_1^1{1}*F3_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
               "C#_1^1{1}*C|_2^1{1}\n-1/4*i*e^0*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
               "Vertexes:\n"
               "1*i*e^0*y_1^2^3*F3_1^1{6}*F1_1_2{-3}*F2_1_3{-2}\n"
               "1*i*e^0*y#_1_2_3*F3#_1^1{6}*F1#_1^2{-3}*F2#_1^3{-2}\n"
               "1/2*i*e*T^1_2^3*F1#_1^2{6}*V_1^1{-3}*F1_1_3{-2}\n"
               "1/2*i*e*T^1_2^3*F2#_1^2{6}*V_1^1{-3}*F2_1_3{-2}\n"
               "1/2*i*e*f^1^2^3*F3#_1^1{6}*V_1^2{-3}*F3_1^3{-2}\n"
               "1/2*i*e^2*T^1_2^3*T^4_3^5*F1#_1^2{30}*V_1^1{-3}*V_1^4{-5}*F1_1_5{-2}\n"
               "-1/16*e*f^1^2^3*K2{6}*D#_1(D_1{^1}(V_1^1{6}))*V_1^2{-3}*D_1{_1}(V_1^3{-2})\n"
               "1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n";
    };

    // T-27А: Order: 2 -> 8/32 диаграмм (смешанный сектор O(y^2 e^2)), 8 слагаемых, sum = 2
    const auto res_a = gen.generate_from_string(make_t27(2));
    ASSERT_EQ(res_a.diagrams.size(), 8U);
    EXPECT_EQ(res_a.total_terms, 8U);
    verify_external_momenta_and_internal_pairs(res_a, {-1, 1});
    bool saw_j1 = false;
    bool saw_j2 = false;
    bool saw_j3 = false;
    bool saw_J = false;
    for (const auto& d : res_a.diagrams) {
        for (const auto& s : d.serialized_terms) {
            EXPECT_NE(s.find("y_"), std::string::npos) << s;
            EXPECT_NE(s.find("y#_"), std::string::npos) << s;
            EXPECT_NE(s.find("e^2"), std::string::npos) << s;
            EXPECT_NE(s.find("j2"), std::string::npos) << s;
            EXPECT_NE(s.find("j3"), std::string::npos) << s;
            if (s.find("j1") != std::string::npos) saw_j1 = true;
            if (s.find("j2") != std::string::npos) saw_j2 = true;
            if (s.find("j3") != std::string::npos) saw_j3 = true;
            if (s.find("*J_") != std::string::npos) saw_J = true;
        }
    }
    EXPECT_TRUE(saw_j1);
    EXPECT_TRUE(saw_j2);
    EXPECT_TRUE(saw_j3);
    EXPECT_TRUE(saw_J);
    const auto sums_a = compute_sums(res_a);
    EXPECT_EQ(sums_a.re_sum.num, 2);
    EXPECT_EQ(sums_a.re_sum.den, 1);
    EXPECT_EQ(sums_a.im_sum.num, 0);
    EXPECT_EQ(sums_a.im_sum.den, 1);
    EXPECT_EQ(sums_a.signed_sum.num, 2);
    EXPECT_EQ(sums_a.signed_sum.den, 1);
    EXPECT_EQ(sums_a.abs_sum.num, 2);
    EXPECT_EQ(sums_a.abs_sum.den, 1);

    // T-27Б: Order: 4 -> 22/32 диаграммы (чистый SQCD сектор O(e^4)), 99 слагаемых, -41/64 - 47/32 i
    const auto res_b = gen.generate_from_string(make_t27(4));
    ASSERT_EQ(res_b.diagrams.size(), 22U);
    EXPECT_EQ(res_b.total_terms, 99U);
    verify_external_momenta_and_internal_pairs(res_b, {-1, 1});
    const auto sums_b = compute_sums(res_b);
    EXPECT_EQ(sums_b.re_sum.num, -41);
    EXPECT_EQ(sums_b.re_sum.den, 64);
    EXPECT_EQ(sums_b.im_sum.num, -47);
    EXPECT_EQ(sums_b.im_sum.den, 32);
    EXPECT_EQ(sums_b.signed_sum.num, -135);
    EXPECT_EQ(sums_b.signed_sum.den, 64);
    EXPECT_EQ(sums_b.abs_sum.num, 1611);
    EXPECT_EQ(sums_b.abs_sum.den, 512);
}

} // namespace

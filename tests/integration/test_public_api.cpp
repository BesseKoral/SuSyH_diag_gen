#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <diagram_generator/generator.h>

#include "support/sqcd_reference_loader.h"

#if defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#include <unistd.h>
#endif

// ============================================================================
// Пункт 5.2: Доказательство полной изоляции приватных движков src/ на этапе
//            компиляции у внешнего потребителя DiagramGenerator::diagram_generator
// ============================================================================
#if !__has_include(<diagram_generator/generator.h>)
#error "Публичный заголовок generator.h обязан быть виден"
#endif
#if !__has_include(<diagram_generator/models.h>)
#error "Публичный заголовок models.h обязан быть виден"
#endif
#if !__has_include(<diagram_generator/entities.h>)
#error "Публичный заголовок entities.h обязан быть виден"
#endif
#if !__has_include(<diagram_generator/dictionaries.h>)
#error "Публичный заголовок dictionaries.h обязан быть виден"
#endif
#if !__has_include(<diagram_generator/serializer.h>)
#error "Публичный заголовок serializer.h обязан быть виден"
#endif

#if __has_include("io/lexer.h")
#error "Утечка приватного заголовка io/lexer.h в PUBLIC include!"
#endif
#if __has_include("io/theory_parser.h")
#error "Утечка приватного заголовка io/theory_parser.h в PUBLIC include!"
#endif
#if __has_include("io/qgraf_parser.h")
#error "Утечка приватного заголовка io/qgraf_parser.h в PUBLIC include!"
#endif
#if __has_include("adapter/qgraf_runner.h")
#error "Утечка приватного заголовка adapter/qgraf_runner.h в PUBLIC include!"
#endif
#if __has_include("processor/manipulator.h")
#error "Утечка приватного заголовка processor/manipulator.h в PUBLIC include!"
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

std::filesystem::path write_mock_qgraf(
    const std::filesystem::path& dir,
    const std::string& body
) {
    const auto p = dir / "qgraf";
    std::ofstream out(p);
    out << "#!/bin/sh\n" << body << '\n';
    out.close();
#if defined(__unix__) || defined(__APPLE__)
    ::chmod(p.c_str(), 0755);
#endif
    return p;
}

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

std::optional<std::filesystem::path> resolve_live_qgraf_blackbox() {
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

TEST(PublicApiBlackBox, DualHostContractWorksStrictlyThroughPublicHeaders) {
    ScopedTempDir tmp("dg_public_api_5_2");
    const auto mock_exe = write_mock_qgraf(
        tmp.path(),
        "echo 'qgraf-3.6.10'\n"
        "cat << 'EOF' > output.txt\n"
        "*--#[ d1:\n"
        "1/2\n"
        "*vx(F(-3), F_c(-1), V(1), V(1))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n"
        "EOF"
    );

    const std::string theory_text =
        "Type:\nF#_1^1{-1}*F_1^1{1}\n"
        "FilterH:\nD_1(F#_1^1{-1})*V_6^1{-5}3\n"
        "Option:\nhost_flag_alpha\n"
        "Loops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*<K1-I{6^1}>/<K2>*I{6^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e^2*T^1_2^3*T^4_3^5*F#_1^2{30}*V_1^1{-3}*V_1^4{-5}*F_1_5{-2}\n";

    dg::GeneratorConfig cfg;
    cfg.qgraf_executable = mock_exe;
    cfg.workspace_dir = tmp.path() / "ws";

    const dg::DiagramGenerator generator(cfg);
    const dg::GenerationResult result = generator.generate_from_string(theory_text);

    // 1. Строковый режим хост-программы
    ASSERT_EQ(result.diagrams.size(), 1U);
    EXPECT_EQ(result.total_terms, 1U);
    ASSERT_EQ(result.diagrams[0].serialized_terms.size(), 1U);
    // 1/2 (|S_qgraf|) * 2 (mult для 2! перестановок V(1),V(1)) * 1/2 (вершина) = 1/2
    EXPECT_EQ(
        result.diagrams[0].serialized_terms[0],
        "1/2*i*e^2*T^1_2^3*T^4_3^5*F#_1^2{-1}*F_1_5{1}*J_1^1{-3}*J_1^4{-5}"
    );
    EXPECT_NE(result.to_host_passthrough_header().find("FilterH:\nD_1(F#_1^1{-1})*V_6^1{-5}3\n"), std::string::npos);

    // 2. Прямой обход живого C++ AST внешней хост-программой без текстового репарсинга
    ASSERT_TRUE(result.theory.raw_filter_h.has_value());
    EXPECT_EQ(result.theory.raw_filter_h->at(0), "D_1(F#_1^1{-1})*V_6^1{-5}3");
    EXPECT_EQ(result.theory.options, (std::vector<std::string>{"host_flag_alpha"}));

    const dg::core::Expression& term_ast = result.diagrams[0].terms[0];
    EXPECT_EQ(dg::io::Serializer::to_string(term_ast), result.diagrams[0].serialized_terms[0]);

    int source_fields_count = 0;
    int external_fields_count = 0;
    for (const auto& comp : term_ast.get_components()) {
        if (comp->get_type() == dg::core::ComponentType::Field) {
            const auto& f = static_cast<const dg::core::Field&>(*comp);
            if (dg::core::dict::ParticleTraits::is_source(f.get_letter())) {
                ++source_fields_count;
                EXPECT_FALSE(f.get_momentum_factors().empty());
            } else {
                ++external_fields_count;
            }
        }
    }
    EXPECT_EQ(external_fields_count, 2);
    EXPECT_EQ(source_fields_count, 2);
}

TEST(PublicApiBlackBox, LiveSqcd2LoopEndToEndViaPublicGeneratorFacade) {
    const auto qgraf_exe = resolve_live_qgraf_blackbox();
    if (!qgraf_exe.has_value()) {
        GTEST_SKIP() << "Локальный QGRAF не обнаружен — black-box live-тест пропущен.";
    }

    ScopedTempDir tmp("dg_public_api_live_sqcd");
    const auto ref = dg::test_support::load_sqcd_2loop_reference();

    dg::GeneratorConfig cfg;
    cfg.qgraf_executable = *qgraf_exe;
    cfg.workspace_dir = tmp.path() / "ws";
    cfg.cleanup_workspace = true;

    const dg::DiagramGenerator generator(cfg);
    const dg::GenerationResult result = generator.generate_from_string(ref.theory_input);

    ASSERT_EQ(result.diagrams.size(), 31U);
    EXPECT_EQ(result.total_terms, 309U);

    dg::test_support::Rational64 sum_abs;
    for (const auto& d : result.diagrams) {
        ASSERT_EQ(d.terms.size(), d.serialized_terms.size());
        for (const auto& term : d.terms) {
            const auto& nc = static_cast<const dg::core::NumericConstant&>(*term.get_components().at(0));
            sum_abs.add_abs_fraction(nc.get_numerator(), nc.get_denominator());
        }
    }
    EXPECT_EQ(sum_abs.num, 158795);
    EXPECT_EQ(sum_abs.den, 32768);
}

} // namespace

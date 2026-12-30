#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include <sys/stat.h>
#include <unistd.h>

#include "adapter/qgraf_runner.h"
#include "io/theory_parser.h"
#include "support/sqcd_reference_loader.h"

namespace {

class ScopedTempDir {
public:
    explicit ScopedTempDir(const std::string& prefix) {
        static std::atomic<unsigned int> counter{0};
        const auto id = counter.fetch_add(1U);
        path_ = std::filesystem::temp_directory_path() /
                (prefix + "_" + std::to_string(::getpid()) + "_" + std::to_string(id));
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

std::filesystem::path write_executable_script(
    const std::filesystem::path& dir,
    const std::string& filename,
    const std::string& body
) {
    const auto script_path = dir / filename;
    {
        std::ofstream out(script_path);
        out << "#!/bin/sh\n" << body << "\n";
    }
    ::chmod(script_path.c_str(), 0755);
    return script_path;
}

// ============================================================================
// Пункт 3.1: Чистое кодирование внешних линий in = F_c[p1], F[p2] ; out = ;
//            без эвристики resolve_external_field_name
// ============================================================================

TEST(AdapterItem3_1, EncodesAllExternalFieldsInExactTypeOrderWithExplicitMomenta) {
    ScopedTempDir tmp("dg_adapter_3_1");
    const auto fake_qgraf = write_executable_script(
        tmp.path(),
        "fake_qgraf.sh",
        "printf '# QGRAF_END\\n' > output.txt"
    );
    const auto dummy_style = tmp.path() / "form.sty";
    {
        std::ofstream sty(dummy_style);
        sty << "<prologue>\n<diagram>\n<epilogue>\n<exit>\n";
    }

    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = fake_qgraf;
    cfg.style_file_path = dummy_style;
    cfg.workspace_dir = tmp.path() / "ws";
    cfg.cleanup_after_run = false;

    dg::adapter::QgrafRunner runner(cfg);

    // 1. Кварковый пропагатор F#{-1} * F{1} -> in = F_c[p1], F[p2] ; out = ;
    const auto quark_theory = dg::io::TheoryParser(
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
    ).parse();

    static_cast<void>(runner.generate_diagrams(quark_theory));
    const std::string qgraf_dat_quark = dg::test_support::read_file_utf8(cfg.workspace_dir / "qgraf.dat");
    EXPECT_NE(qgraf_dat_quark.find("in = F_c[p1], F[p2] ;"), std::string::npos) << qgraf_dat_quark;
    EXPECT_NE(qgraf_dat_quark.find("out = ;"), std::string::npos) << qgraf_dat_quark;

    // 2. Внешние духи C#{-1} * C|{1} -> сопряжения НЕ стираются: in = C_c[p1], C_b[p2] ; out = ;
    const auto ghost_theory = dg::io::TheoryParser(
        "Type:\nC#_1^1{-1}*C|_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "C#_1^1{1}*C|_2^1{1}\n-1/4*i*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
    ).parse();

    static_cast<void>(runner.generate_diagrams(ghost_theory));
    const std::string qgraf_dat_ghost = dg::test_support::read_file_utf8(cfg.workspace_dir / "qgraf.dat");
    EXPECT_NE(qgraf_dat_ghost.find("in = C_c[p1], C_b[p2] ;"), std::string::npos) << qgraf_dat_ghost;
    EXPECT_NE(qgraf_dat_ghost.find("out = ;"), std::string::npos) << qgraf_dat_ghost;
}

TEST(AdapterItem3_1, RejectsVacuumTypeAndZeroMomentumExternalFields) {
    ScopedTempDir tmp("dg_adapter_3_1_err");
    const auto fake_qgraf = write_executable_script(tmp.path(), "fake_qgraf.sh", "exit 0");
    const auto dummy_style = tmp.path() / "form.sty";
    { std::ofstream sty(dummy_style); sty << "<exit>\n"; }

    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = fake_qgraf;
    cfg.style_file_path = dummy_style;
    cfg.workspace_dir = tmp.path() / "ws";
    dg::adapter::QgrafRunner runner(cfg);

    // Нулевой импульс у внешнего поля -> std::invalid_argument
    const auto zero_mom_theory = dg::io::TheoryParser(
        "Type:\nF#_1^1{0}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nF#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
    ).parse();
    EXPECT_THROW(static_cast<void>(runner.generate_diagrams(zero_mom_theory)), std::invalid_argument);

    // Вакуумная диаграмма (пустой Type) -> std::invalid_argument
    dg::core::Theory vacuum_theory = zero_mom_theory;
    vacuum_theory.type = dg::core::Expression{};
    EXPECT_THROW(static_cast<void>(runner.generate_diagrams(vacuum_theory)), std::invalid_argument);
}

} // namespace

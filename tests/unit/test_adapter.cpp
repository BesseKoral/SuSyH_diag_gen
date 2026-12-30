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

    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = fake_qgraf;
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

    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = fake_qgraf;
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

// ============================================================================
// Пункт 3.2: Встроенный кросс-версионный шаблон dg_style.sty без внешнего form.sty
// ============================================================================

TEST(AdapterItem3_2, GeneratesCrossVersionDgStyleWithoutExternalFormSty) {
    ScopedTempDir tmp("dg_adapter_3_2");
    const auto bin_dir = tmp.path() / "qgraf_bin";
    std::filesystem::create_directories(bin_dir);
    static_cast<void>(write_executable_script(bin_dir, "a.out", "printf '# QGRAF_END\\n' > output.txt"));

    // В bin_dir НЕТ никакого form.sty — from_qgraf_dir обязан работать автономно!
    dg::adapter::QgrafConfig cfg = dg::adapter::QgrafConfig::from_qgraf_dir(
        bin_dir, tmp.path() / "ws", "a.out"
    );
    cfg.cleanup_after_run = false;

    dg::adapter::QgrafRunner runner(cfg);
    const auto theory = dg::io::TheoryParser(
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
    ).parse();

    static_cast<void>(runner.generate_diagrams(theory));

    const auto style_path = cfg.workspace_dir / "dg_style.sty";
    ASSERT_TRUE(std::filesystem::exists(style_path));
    const std::string style_text = dg::test_support::read_file_utf8(style_path);

    EXPECT_NE(style_text.find("<symmetry_factor>"), std::string::npos);
    EXPECT_NE(style_text.find("# QGRAF_END"), std::string::npos);
    EXPECT_NE(style_text.find("<exit>"), std::string::npos);
    // В стиле не должно быть тегов, удаленных в QGRAF 4.0 (<command_loop>), и не должно быть <minus>
    EXPECT_EQ(style_text.find("<command_loop>"), std::string::npos);
    EXPECT_EQ(style_text.find("<command_data>"), std::string::npos);
    EXPECT_EQ(style_text.find("<minus>"), std::string::npos);

    const std::string qgraf_dat = dg::test_support::read_file_utf8(cfg.workspace_dir / "qgraf.dat");
    EXPECT_NE(qgraf_dat.find("style = 'dg_style.sty' ;"), std::string::npos) << qgraf_dat;

    // Убеждаемся, что авторский form.sty удален из репозитория (соблюдение запрета редистрибуции QGRAF)
    EXPECT_FALSE(std::filesystem::exists(
        dg::test_support::test_data_dir() / "debug_qgraf_files" / "form.sty"
    ));
}

// ============================================================================
// Пункт 3.3: Предпусковая валидация модели, лимит 80 символов и dg_model.qgf
// ============================================================================

TEST(AdapterItem3_3, WritesCompactDgModelQgfWithin80CharsEvenFor8ValentGhostVertex) {
    ScopedTempDir tmp("dg_adapter_3_3_ok");
    const auto fake_qgraf = write_executable_script(
        tmp.path(), "fake_qgraf.sh", "printf '# QGRAF_END\\n' > output.txt"
    );

    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = fake_qgraf;
    cfg.workspace_dir = tmp.path() / "ws";
    cfg.qgraf_options = {"onepi", "notadpole"};
    cfg.cleanup_after_run = false;

    dg::adapter::QgrafRunner runner(cfg);

    // 8-валентная вершина C|# (худший случай по длине имен) + зеркальный дубликат пропагатора [F, F#]
    const auto theory = dg::io::TheoryParser(
        "Type:\nC|#_1^1{-1}*C_1^1{1}\nLoops:\n3\n"
        "Propagators:\n"
        "C|#_1^1{1}*C_2^1{1}\n-1/4*i*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "C_1^1{1}*C|#_2^1{1}\n-1/4*i*I{1^-2}*D#_2(D_1(d_{1}{12}))\n"
        "Vertexes:\n"
        "1*e^6*C|#_1^1{2}*C|#_1^2{3}*C|#_1^3{5}*C|#_1^4{7}*C|#_1^5{11}*C|#_1^6{13}*C|#_1^7{17}*C_1^8{-510510}\n"
    ).parse();

    static_cast<void>(runner.generate_diagrams(theory));

    const auto model_path = cfg.workspace_dir / "dg_model.qgf";
    ASSERT_TRUE(std::filesystem::exists(model_path));
    const std::string model_text = dg::test_support::read_file_utf8(model_path);
    EXPECT_NE(model_text.find("[C_b_c,C,-]"), std::string::npos) << model_text;
    EXPECT_NE(model_text.find("[C,C_b_c,C_b_c,C_b_c,C_b_c,C_b_c,C_b_c,C_b_c]"), std::string::npos) << model_text;

    // Каждая строка qgraf.dat и dg_model.qgf строго <= 80 символов
    std::istringstream mstream(model_text);
    for (std::string line; std::getline(mstream, line);) {
        EXPECT_LE(line.size(), 80U) << line;
    }

    const std::string qgraf_dat = dg::test_support::read_file_utf8(cfg.workspace_dir / "qgraf.dat");
    EXPECT_NE(qgraf_dat.find("model = 'dg_model.qgf' ;"), std::string::npos) << qgraf_dat;
    EXPECT_NE(qgraf_dat.find("options = onepi, notadpole ;"), std::string::npos) << qgraf_dat;
}

TEST(AdapterItem3_3, PreFlightValidationRejectsInvalidValenceMixingParityAndKinematics) {
    ScopedTempDir tmp("dg_adapter_3_3_err");
    const auto fake_qgraf = write_executable_script(tmp.path(), "fake_qgraf.sh", "exit 0");

    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = fake_qgraf;
    cfg.workspace_dir = tmp.path() / "ws";
    dg::adapter::QgrafRunner runner(cfg);

    // 1. legs + 2 * loops < 3 (2 внешние линии при 0 петлях)
    const auto tree_2pt = dg::io::TheoryParser(
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n0\n"
        "Propagators:\nF#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
    ).parse();
    EXPECT_THROW(static_cast<void>(runner.generate_diagrams(tree_2pt)), std::invalid_argument);

    // 2. Валентность вершины 2 (< 3)
    const auto valence_2 = dg::io::TheoryParser(
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nF#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1*e*F#_1^1{2}*F_1_1{-2}\n"
    ).parse();
    EXPECT_THROW(static_cast<void>(runner.generate_diagrams(valence_2)), std::invalid_argument);

    // 3. Валентность вершины 9 (> 8)
    const auto valence_9 = dg::io::TheoryParser(
        "Type:\nV_1^1{-1}*V_1^1{1}\nLoops:\n4\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1*e*V_1^1{2}*V_1^2{3}*V_1^3{5}*V_1^4{7}*V_1^5{11}*V_1^6{13}*V_1^7{17}*V_1^8{19}*V_1^9{-23}\n"
    ).parse();
    EXPECT_THROW(static_cast<void>(runner.generate_diagrams(valence_9)), std::invalid_argument);

    // 4. Явное смешивание пропагаторов ([V, F] и [V, V] делят одно поле V)
    const auto mixed_props = dg::io::TheoryParser(
        "Type:\nV_1^1{-1}*V_1^1{1}\nLoops:\n1\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "V_1^1{1}*F_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
    ).parse();
    EXPECT_THROW(static_cast<void>(runner.generate_diagrams(mixed_props)), std::invalid_argument);

    // 5. Разная грассманова четность концов пропагатора ([V, C])
    const auto mixed_parity_prop = dg::io::TheoryParser(
        "Type:\nV_1^1{-1}*V_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*C_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/4*i*e*f^1^2^3*C|_1^1{6}*V_1^2{-3}*C#_1^3{-2}\n"
    ).parse();
    EXPECT_THROW(static_cast<void>(runner.generate_diagrams(mixed_parity_prop)), std::invalid_argument);
}

} // namespace

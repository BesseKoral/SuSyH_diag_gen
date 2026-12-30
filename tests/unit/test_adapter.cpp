#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "adapter/qgraf_runner.h"
#include "io/qgraf_parser.h"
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

// ============================================================================
// Пункт 3.4: Потокобезопасный запуск без смены cwd, перехват exit-0 ошибок QGRAF
//            и фильтрация дефектных версий
// ============================================================================

TEST(AdapterItem3_4, TrapsFortranStopExitZeroErrorAndNeverReadsStaleOutputTxt) {
    ScopedTempDir tmp("dg_adapter_3_4_exit0");

    // Сценарий B-27 + B-30: в рабочей папке УЖЕ лежит старый валидный output.txt от прошлого запуска,
    // а QGRAF печатает "error: ..." в stdout и завершается с кодом 0 (Fortran stop), не меняя output.txt!
    const auto ws_dir = tmp.path() / "ws";
    std::filesystem::create_directories(ws_dir);
    {
        std::ofstream stale(ws_dir / "output.txt");
        stale << "*--#[ d1:\n1\n*vx(V(-1),V(1),V(1))\n*--#] d1:\n# QGRAF_END\n";
    }

    const auto mock_failing_exit0 = write_executable_script(
        tmp.path(),
        "qgraf_fail_exit0.sh",
        "if [ -f output.txt ]; then\n"
        "  echo '   error: output-file already exists'\n"
        "  exit 0\n"
        "fi\n"
        "echo '   error: simulated fatal model error'\n"
        "exit 0"
    );

    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = mock_failing_exit0;
    cfg.workspace_dir = ws_dir;
    cfg.cleanup_after_run = false;

    dg::adapter::QgrafRunner runner(cfg);
    const auto theory = dg::io::TheoryParser(
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
    ).parse();

    try {
        static_cast<void>(runner.generate_diagrams(theory));
        FAIL() << "Ожидалось исключение при ошибке QGRAF с exit code 0";
    } catch (const std::runtime_error& err) {
        const std::string msg = err.what();
        // Старый output.txt был удален ДО старта, а перехваченный stdout с ошибкой попал в исключение!
        EXPECT_NE(msg.find("simulated fatal model error"), std::string::npos) << msg;
    }
}

TEST(AdapterItem3_4, PreservesParentCwdAcrossParallelThreadsAndSpacesCyrillicPaths) {
    ScopedTempDir tmp("dg_adapter_3_4_ параллельный тест (1)");
    const auto original_cwd = std::filesystem::current_path();

    // Мок проверяет, что ему передан аргумент "qgraf.dat" (QGRAF 4.0 Rule 5), и пишет уникальный output.txt
    const auto mock_qgraf = write_executable_script(
        tmp.path(),
        "mock qgraf (bin).sh",
        "if [ \"$1\" != \"qgraf.dat\" ]; then\n"
        "  echo 'missing qgraf.dat argument'\n"
        "  exit 2\n"
        "fi\n"
        "echo 'qgraf-3.6.10'\n"
        "printf '*--#[ d1:\\n1/2\\n*vx(F_c(-1),V(1),F(2))\\n*--#] d1:\\n# QGRAF_END\\n' > output.txt"
    );

    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = mock_qgraf;
    cfg.workspace_dir = tmp.path() / "рабочая папка (песочница)";
    cfg.cleanup_after_run = true;

    const dg::adapter::QgrafRunner runner(cfg);
    const auto theory = dg::io::TheoryParser(
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n"
    ).parse();

    std::atomic<int> successes{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&]() {
            for (int iter = 0; iter < 3; ++iter) {
                if (std::filesystem::current_path() != original_cwd) {
                    return;
                }
                const std::string out = runner.generate_diagrams(theory);
                if (out.find("# QGRAF_END") != std::string::npos) {
                    successes.fetch_add(1);
                }
            }
        });
    }
    for (auto& th : threads) {
        th.join();
    }

    EXPECT_EQ(successes.load(), 12);
    EXPECT_EQ(std::filesystem::current_path(), original_cwd);
}

TEST(AdapterItem3_4, VersionCheckRejectsDefectiveQgrafReleasesAndAcceptsStable) {
    using dg::adapter::QgrafConfig;

    EXPECT_NO_THROW(QgrafConfig::check_version_supported("qgraf-3.6.10"));
    EXPECT_NO_THROW(QgrafConfig::check_version_supported("qgraf-3.6.11"));
    EXPECT_NO_THROW(QgrafConfig::check_version_supported("qgraf-4.0.6"));

    EXPECT_THROW(QgrafConfig::check_version_supported("qgraf-3.6.3"), std::runtime_error);
    EXPECT_THROW(QgrafConfig::check_version_supported("qgraf-3.6.0"), std::runtime_error);
    EXPECT_THROW(QgrafConfig::check_version_supported("qgraf-4.0.3"), std::runtime_error);
    EXPECT_THROW(QgrafConfig::check_version_supported("qgraf-4.0.4"), std::runtime_error);
    EXPECT_THROW(QgrafConfig::check_version_supported("qgraf-3.1.2"), std::runtime_error);
}

// ============================================================================
// Пункт 3.5: Живая интеграционная кросс-проверка с реальным QGRAF (или GTEST_SKIP)
// ============================================================================

std::optional<std::filesystem::path> find_live_qgraf_for_tests() {
    // Если пользователь явно задал DG_QGRAF_EXECUTABLE (например, /nonexistent для проверки CI без QGRAF),
    // уважаем этот выбор без локальных фолбэков.
    if (const char* env_exe = std::getenv("DG_QGRAF_EXECUTABLE"); env_exe != nullptr && *env_exe != '\0') {
        return dg::adapter::QgrafConfig::find_qgraf_executable(std::filesystem::path(env_exe));
    }
    if (auto found = dg::adapter::QgrafConfig::find_qgraf_executable(); found.has_value()) {
        return found;
    }
#ifdef DG_DEFAULT_QGRAF_EXECUTABLE
    if (std::string_view(DG_DEFAULT_QGRAF_EXECUTABLE).size() > 0U) {
        if (auto found = dg::adapter::QgrafConfig::find_qgraf_executable(DG_DEFAULT_QGRAF_EXECUTABLE);
            found.has_value()) {
            return found;
        }
    }
#endif
    const std::filesystem::path local_dev_qgraf("/home/korkal/programming/Science/qgraf-3.6.10/a.out");
    return dg::adapter::QgrafConfig::find_qgraf_executable(local_dev_qgraf);
}

TEST(AdapterItem3_5, LiveQgrafGenerates31SqcdTopologiesWithExactUnflippedExternalRays) {
    const auto qgraf_exe = find_live_qgraf_for_tests();
    if (!qgraf_exe.has_value()) {
        GTEST_SKIP() << "Локальный бинарник QGRAF не найден — живой тест QGRAF пропущен.";
    }

    ScopedTempDir tmp("dg_adapter_3_5_live");
    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = *qgraf_exe;
    cfg.workspace_dir = tmp.path() / "ws";
    cfg.cleanup_after_run = true;

    const dg::adapter::QgrafRunner runner(cfg);

    // 1. Запрос версии реального бинарника QGRAF проходит валидацию
    const std::string ver_out = runner.query_version();
    EXPECT_FALSE(ver_out.empty());

    // 2. Генерация 2-петлевой SQCD
    const auto ref = dg::test_support::load_sqcd_2loop_reference();
    const dg::core::Theory sqcd_theory = dg::io::TheoryParser(ref.theory_input).parse();
    const std::string live_raw = runner.generate_diagrams(sqcd_theory);
    const auto live_diags = dg::io::QgrafParser(live_raw).parse();

    const std::string fixture_raw = dg::test_support::read_file_utf8(
        dg::test_support::test_data_dir() / "debug_qgraf_files" / "output.txt"
    );
    const auto fixture_diags = dg::io::QgrafParser(fixture_raw).parse();

    ASSERT_EQ(live_diags.size(), 31U);
    ASSERT_EQ(fixture_diags.size(), 31U);

    for (size_t i = 0; i < live_diags.size(); ++i) {
        EXPECT_EQ(live_diags[i].name, fixture_diags[i].name);
        // Встроенный dg_style.sty печатает чистый положительный |S_qgraf| без <minus>
        EXPECT_TRUE(live_diags[i].symmetry_factor.is_structurally_equal(
            fixture_diags[i].symmetry_factor.abs()
        )) << "Расхождение |S_qgraf| в диаграмме " << live_diags[i].name;

        // Проверяем внешние лучи: строго -1 -> F# и -3 -> F без дуальной инверсии!
        int seen_minus1 = 0;
        int seen_minus3 = 0;
        for (const auto& vx : live_diags[i].vertices) {
            for (const auto& comp : vx.get_components()) {
                const auto* f = static_cast<const dg::core::Field*>(comp.get());
                ASSERT_TRUE(f->get_qgraf_id().has_value());
                const int id = *f->get_qgraf_id();
                if (id == -1) {
                    ++seen_minus1;
                    EXPECT_EQ(f->get_letter(), "F");
                    EXPECT_EQ((f->get_conjugations()), (std::vector<char>{'#'}));
                } else if (id == -3) {
                    ++seen_minus3;
                    EXPECT_EQ(f->get_letter(), "F");
                    EXPECT_TRUE(f->get_conjugations().empty());
                } else {
                    EXPECT_GT(id, 0) << "Неожиданный внешний индекс QGRAF " << id;
                }
            }
        }
        EXPECT_EQ(seen_minus1, 1) << live_diags[i].name;
        EXPECT_EQ(seen_minus3, 1) << live_diags[i].name;
    }

    // 3. Живая проверка внешних духовых хвостов Type: C#_1^1{-1}*C|_1^1{1} на 1 петле
    dg::core::Theory ghost_ext_theory = sqcd_theory;
    ghost_ext_theory.loops = 1;
    ghost_ext_theory.type = dg::io::ExpressionParser("C#_1^1{-1}*C|_1^1{1}", 1).parse_expression();
    const auto ghost_diags = dg::io::QgrafParser(runner.generate_diagrams(ghost_ext_theory)).parse();
    ASSERT_FALSE(ghost_diags.empty());
    for (const auto& d : ghost_diags) {
        int seen_c_hash = 0;
        int seen_c_bar = 0;
        for (const auto& vx : d.vertices) {
            for (const auto& comp : vx.get_components()) {
                const auto* f = static_cast<const dg::core::Field*>(comp.get());
                if (f->get_qgraf_id() == -1) {
                    ++seen_c_hash;
                    EXPECT_EQ(f->get_letter(), "C");
                    EXPECT_EQ((f->get_conjugations()), (std::vector<char>{'#'}));
                } else if (f->get_qgraf_id() == -3) {
                    ++seen_c_bar;
                    EXPECT_EQ(f->get_letter(), "C");
                    EXPECT_EQ((f->get_conjugations()), (std::vector<char>{'|'}));
                }
            }
        }
        EXPECT_EQ(seen_c_hash, 1);
        EXPECT_EQ(seen_c_bar, 1);
    }
}

} // namespace

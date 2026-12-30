#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include <diagram_generator/generator.h>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#include <sys/wait.h>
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

std::filesystem::path write_mock_script(
    const std::filesystem::path& dir,
    const std::string& name,
    const std::string& body
) {
    const auto p = dir / name;
    std::ofstream out(p);
    out << "#!/bin/sh\n" << body << '\n';
    out.close();
#if defined(__unix__) || defined(__APPLE__)
    ::chmod(p.c_str(), 0755);
#endif
    return p;
}

// ============================================================================
// Пункт 5.1: Публичный фасад dg::DiagramGenerator, иерархия исключений и
//            двойной контракт выдачи (строки + прямое C++ AST)
// ============================================================================

TEST(ApiItem5_1, ExceptionHierarchyClassifiesParseValidationAndQgrafErrors) {
    ScopedTempDir tmp("dg_api_5_1_exc");

    const auto mock_ok = write_mock_script(
        tmp.path(),
        "qgraf",
        "echo 'qgraf-3.6.10'\n"
        "printf '*--#[ d1:\\n1/2\\n*vx(F_c(-1),V(1),F(2))\\n*--#] d1:\\n# QGRAF_END\\n' > output.txt"
    );

    dg::GeneratorConfig cfg;
    cfg.qgraf_executable = mock_ok;
    cfg.workspace_dir = tmp.path() / "ws";

    const dg::DiagramGenerator gen(cfg);

    // 1. Синтаксическая ошибка во входной теории -> dg::ParseError (: dg::Error)
    EXPECT_THROW(static_cast<void>(gen.generate_from_string("Type:\nF#_1^1{-1} F_1^1{1}\n")), dg::ParseError);
    EXPECT_THROW(static_cast<void>(gen.generate_from_file(tmp.path() / "missing_theory.txt")), dg::ParseError);

    // 2. Физическая / предпусковая ошибка модели (валентность 2 < 3) -> dg::ValidationError (: dg::Error)
    const std::string invalid_valence_theory =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nF#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1*i*e*F#_1^1{6}*F_1_1{-2}\n";
    EXPECT_THROW(static_cast<void>(gen.generate_from_string(invalid_valence_theory)), dg::ValidationError);

    // 3. Отсутствующий или завершившийся ошибкой бинарник QGRAF -> dg::QgrafError (: dg::Error)
    dg::GeneratorConfig bad_exe_cfg = cfg;
    bad_exe_cfg.qgraf_executable = tmp.path() / "nonexistent_qgraf";
    const dg::DiagramGenerator bad_exe_gen(bad_exe_cfg);

    const std::string valid_1loop_theory =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    EXPECT_THROW(static_cast<void>(bad_exe_gen.generate_from_string(valid_1loop_theory)), dg::QgrafError);

    // Дефектная версия QGRAF 4.0.2 -> dg::QgrafError
    const auto mock_buggy_ver = write_mock_script(
        tmp.path(),
        "qgraf_402",
        "echo 'qgraf-4.0.2'\n"
        "printf '# QGRAF_END\\n' > output.txt"
    );
    dg::GeneratorConfig buggy_ver_cfg = cfg;
    buggy_ver_cfg.qgraf_executable = mock_buggy_ver;
    EXPECT_THROW(
        static_cast<void>(dg::DiagramGenerator(buggy_ver_cfg).generate_from_string(valid_1loop_theory)),
        dg::QgrafError
    );
}

TEST(ApiItem5_1, GenerateFromFileAndStringExposeBothSerializedStringsAndLiveAst) {
    ScopedTempDir tmp("dg_api_5_1_e2e");

    // Кладем мок под именем 'a.out' в отдельную директорию и передаем путь к ДИРЕКТОРИИ в qgraf_executable
    const auto qgraf_dir = tmp.path() / "qgraf_dir";
    std::filesystem::create_directories(qgraf_dir);
    static_cast<void>(write_mock_script(
        qgraf_dir,
        "a.out",
        "echo 'qgraf-3.6.10'\n"
        "cat << 'EOF' > output.txt\n"
        "*--#[ d1:\n"
        "1\n"
        "*vx(F_c(-1), V(1), F(2))\n"
        "*vx(F_c(2), V(1), F(-3))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n"
        "EOF"
    ));

    const std::string theory_with_filters =
        "Type:\nF#_1^1{-1}*F_1^1{1}\n"
        "FilterS:\nF#_1^1{-1}*V_6^1{-5}3\n"
        "Option:\nkeep_all\n"
        "Loops:\n1\nOrder:\n2\n"
        "Propagators:\n"
        "V_1^1{1}*V_2^1{1}\n2*i*e^0*<K1+I{6^1}>/<K2>*I{6^-2}*K2^-1{1}*d_{1}{12}\n"
        "F#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n"
        "1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";

    const auto theory_file = tmp.path() / "theory.txt";
    {
        std::ofstream out(theory_file);
        out << theory_with_filters;
    }

    dg::GeneratorConfig cfg;
    cfg.qgraf_executable = qgraf_dir;
    cfg.workspace_dir = tmp.path() / "ws";

    const dg::DiagramGenerator gen(cfg);
    const dg::GenerationResult res = gen.generate_from_file(theory_file);

    // 1. Сериализованные слагаемые и транзитный заголовок хост-программы
    ASSERT_EQ(res.diagrams.size(), 1U);
    EXPECT_EQ(res.diagrams[0].name, "d1");
    EXPECT_EQ(res.total_terms, 1U);
    ASSERT_EQ(res.diagrams[0].serialized_terms.size(), 1U);
    ASSERT_EQ(res.diagrams[0].terms.size(), 1U);
    EXPECT_GE(res.elapsed_ms, 0.0);

    EXPECT_EQ(
        res.diagrams[0].serialized_terms[0],
        "-1/4*e^2*T^1_2^3*T^4_5^6*F#_1^2{-1}*F_2_6{1}*J_1^1{-3}*J_2^4{-3}*j#_2^5{6}*j_1_3{-2}"
    );
    EXPECT_EQ(res.to_terms_string(), res.diagrams[0].serialized_terms[0] + "\n");

    const std::string header = res.to_host_passthrough_header();
    EXPECT_NE(header.find("FilterS:\nF#_1^1{-1}*V_6^1{-5}3\n"), std::string::npos) << header;
    EXPECT_NE(header.find("Option:\nkeep_all\n"), std::string::npos) << header;

    // 2. Прямой доступ C++ хост-программы к живому AST (get_momentum_factors(), ComplexConstant::get_numerator())
    ASSERT_EQ(res.theory.propagators.size(), 2U);
    const auto& gluon_prop_expr = res.theory.propagators[0].analytical_part;
    bool checked_complex = false;
    bool checked_momentum = false;
    for (const auto& comp : gluon_prop_expr.get_components()) {
        if (comp->get_type() == dg::core::ComponentType::ComplexConstant) {
            const auto& cc = static_cast<const dg::core::ComplexConstant&>(*comp);
            EXPECT_FALSE(cc.get_numerator().empty());
            EXPECT_TRUE(cc.has_denominator());
            checked_complex = true;
        } else if (comp->get_type() == dg::core::ComponentType::Momentum) {
            const auto& mom = static_cast<const dg::core::Momentum&>(*comp);
            EXPECT_EQ((mom.get_momentum_factors()), (std::vector<int>{2, 3}));
            checked_momentum = true;
        }
    }
    EXPECT_TRUE(checked_complex);
    EXPECT_TRUE(checked_momentum);
}

#if defined(__unix__) || defined(__APPLE__)
int run_shell_cmd_exit_code(const std::string& cmd) {
    const int status = std::system(cmd.c_str());
    if (status == -1 || !WIFEXITED(status)) {
        return -1;
    }
    return WEXITSTATUS(status);
}

TEST(ApiItem5_3, SetupQgrafScriptEnforcesCompilerLicenseAndOfflineBuild) {
    ScopedTempDir tmp("dg_api_5_3_script");
    const std::filesystem::path project_root = std::filesystem::path(DG_TEST_DATA_DIR).parent_path();
    const std::filesystem::path script = project_root / "scripts" / "setup_qgraf.sh";
    ASSERT_TRUE(std::filesystem::exists(script));

    // 1. --help завершается с кодом 0
    EXPECT_EQ(run_shell_cmd_exit_code("\"" + script.string() + "\" --help >/dev/null 2>&1"), 0);

    // 2. Ранняя проверка отсутствующего gfortran ДО сети (код != 0)
    EXPECT_NE(
        run_shell_cmd_exit_code(
            "\"" + script.string() + "\" --accept-qgraf-license --compiler /nonexistent/gfortran_missing >/dev/null 2>&1"
        ),
        0
    );

    // Создаем мок-компилятор Fortran и фиктивный исходник qgraf-3.6.10.f08
    const auto dummy_src = tmp.path() / "qgraf-3.6.10.f08";
    {
        std::ofstream out(dummy_src);
        out << "! dummy f08 placeholder for offline script test\n";
    }

    const auto mock_fc_ok = write_mock_script(
        tmp.path(),
        "mock_gfortran.sh",
        "OUT=''\n"
        "while [ $# -gt 0 ]; do\n"
        "  if [ \"$1\" = \"-o\" ]; then OUT=\"$2\"; shift 2; else shift; fi\n"
        "done\n"
        "printf '#!/bin/sh\\necho qgraf-3.6.11\\n' > \"$OUT\"\n"
        "chmod +x \"$OUT\""
    );

    // 3. Неинтерактивный запуск (< /dev/null) без --accept-qgraf-license отклоняется
    EXPECT_NE(
        run_shell_cmd_exit_code(
            "\"" + script.string() + "\" --compiler \"" + mock_fc_ok.string() +
            "\" --from-source \"" + dummy_src.string() + "\" < /dev/null >/dev/null 2>&1"
        ),
        0
    );

    // 4. Офлайн-сборка с --accept-qgraf-license и --from-source успешно устанавливает qgraf в prefix
    const auto install_prefix = tmp.path() / "bin";
    EXPECT_EQ(
        run_shell_cmd_exit_code(
            "\"" + script.string() + "\" --accept-qgraf-license --compiler \"" + mock_fc_ok.string() +
            "\" --from-source \"" + dummy_src.string() + "\" --prefix \"" + install_prefix.string() +
            "\" >/dev/null 2>&1"
        ),
        0
    );
    EXPECT_TRUE(std::filesystem::exists(install_prefix / "qgraf"));

    // 5. Дефектная версия (qgraf-4.0.2) блокируется на этапе пост-сборочной проверки
    const auto mock_fc_buggy = write_mock_script(
        tmp.path(),
        "mock_gfortran_buggy.sh",
        "OUT=''\n"
        "while [ $# -gt 0 ]; do\n"
        "  if [ \"$1\" = \"-o\" ]; then OUT=\"$2\"; shift 2; else shift; fi\n"
        "done\n"
        "printf '#!/bin/sh\\necho qgraf-4.0.2\\n' > \"$OUT\"\n"
        "chmod +x \"$OUT\""
    );
    const auto bad_prefix = tmp.path() / "bad_bin";
    EXPECT_NE(
        run_shell_cmd_exit_code(
            "\"" + script.string() + "\" --accept-qgraf-license --compiler \"" + mock_fc_buggy.string() +
            "\" --from-source \"" + dummy_src.string() + "\" --prefix \"" + bad_prefix.string() +
            "\" >/dev/null 2>&1"
        ),
        0
    );
    EXPECT_FALSE(std::filesystem::exists(bad_prefix / "qgraf"));
}
#endif

} // namespace

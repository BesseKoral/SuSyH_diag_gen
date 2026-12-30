#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../core/entities.h"

namespace dg::adapter {

// Конфигурация для запуска Qgraf
struct QgrafConfig {
    std::filesystem::path executable_path; 
    std::filesystem::path style_file_path;
    std::filesystem::path workspace_dir{std::filesystem::temp_directory_path() / "dg_qgraf_workspace"};
    std::vector<std::string> qgraf_options{"onepi"};
    
    bool cleanup_after_run{true};          
    bool verbose_debug{false};

    // Каскадный поиск исполняемого файла QGRAF:
    // 1) explicit_path (если задан);
    // 2) переменная окружения DG_QGRAF_EXECUTABLE;
    // 3) переменная окружения DG_QGRAF_DIR (ищет 'qgraf', затем 'a.out');
    // 4) бинарник 'qgraf' в системном PATH.
    [[nodiscard]] static std::optional<std::filesystem::path> find_qgraf_executable(
        const std::filesystem::path& explicit_path = {}
    );

    // Проверка баннера / строки версии QGRAF на известные дефектные релизы (3.6.0-3.6.3, 4.0.0-4.0.4)
    static void check_version_supported(std::string_view version_text);

    // Позволяет создать конфиг, указав папку с установленным Qgraf
    static QgrafConfig from_qgraf_dir(
        const std::filesystem::path& qgraf_dir,
        const std::filesystem::path& workspace = std::filesystem::temp_directory_path() / "dg_qgraf_workspace",
        const std::string& executable_name = "a.out"
    ) {
        QgrafConfig config;
        config.executable_path = std::filesystem::absolute(qgraf_dir) / executable_name;
        config.workspace_dir = std::filesystem::absolute(workspace);
        return config;
    }
};


class QgrafRunner {
public:
    explicit QgrafRunner(QgrafConfig config);

    // Главный метод: подготавливает файлы в изолированной папке запуска, вызывает QGRAF и возвращает текст output.txt
    [[nodiscard]] std::string generate_diagrams(const core::Theory& theory) const;

    // Запрашивает строку версии QGRAF (<exe> --version) и валидирует поддерживаемость релиза
    [[nodiscard]] std::string query_version() const;

private:
    QgrafConfig config_;

    // --- Файловые операции в изолированной папке запуска ---
    [[nodiscard]] std::filesystem::path prepare_run_dir() const;
    void write_style_file(const std::filesystem::path& run_dir) const;
    void write_qgraf_dat(const std::filesystem::path& run_dir, const core::Theory& theory) const;
    void write_model_file(const std::filesystem::path& run_dir, const core::Theory& theory) const;
    void validate_theory_for_qgraf(const core::Theory& theory) const;
    void cleanup_run_dir(const std::filesystem::path& run_dir) const noexcept;
    void print_debug_files(const std::filesystem::path& run_dir) const;

    // --- Вспомогательные методы для трансляции AST -> Qgraf ---
    [[nodiscard]] std::string get_qgraf_field_name(const core::Field& field) const;
    [[nodiscard]] std::vector<std::string> build_external_in_entries(const core::Theory& theory) const;

    // --- Потокобезопасное выполнение дочернего процесса без смены cwd родителя ---
    [[nodiscard]] std::string execute_process_in_dir(
        const std::filesystem::path& run_dir,
        const std::vector<std::string>& args
    ) const;
    [[nodiscard]] std::string read_verified_output(
        const std::filesystem::path& run_dir,
        std::string_view captured_stdout
    ) const;
};

} // namespace dg::adapter
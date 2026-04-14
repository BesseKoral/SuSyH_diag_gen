#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "../core/entities.h"

namespace dg::adapter {

// Конфигурация для запуска Qgraf
struct QgrafConfig {
    std::filesystem::path executable_path; 
    std::filesystem::path style_file_path;
    std::filesystem::path workspace_dir;   
    
    bool cleanup_after_run{true};          
    bool verbose_debug{false};

    // --- НОВЫЙ МЕТОД ДЛЯ УДОБСТВА ПОЛЬЗОВАТЕЛЕЙ API ---
    // Позволяет создать конфиг, указав только папку с Qgraf
    static QgrafConfig from_qgraf_dir(
        const std::filesystem::path& qgraf_dir,
        const std::filesystem::path& workspace = std::filesystem::current_path() / "qgraf_workspace",
        const std::string& executable_name = "a.out" // или "qgraf", если пользователь переименовал
    ) {
        QgrafConfig config;
        config.executable_path = std::filesystem::absolute(qgraf_dir) / executable_name;
        config.style_file_path = std::filesystem::absolute(qgraf_dir) / "form.sty";
        config.workspace_dir = std::filesystem::absolute(workspace);
        return config;
    }
};


class QgrafRunner {
public:
    explicit QgrafRunner(QgrafConfig config);

    // Главный метод: подготавливает файлы, запускает генератор и возвращает сырой текст вывода
    [[nodiscard]] std::string generate_diagrams(const core::Theory& theory) const;

private:
    QgrafConfig config_;

    // --- Файловые операции в песочнице ---
    void prepare_workspace() const;
    void write_qgraf_dat(const core::Theory& theory) const;
    void write_model_mod(const core::Theory& theory) const;
    void cleanup() const;
    void print_debug_files() const; // Вывод файлов в консоль

    // --- Вспомогательные методы для трансляции AST -> Qgraf ---
    [[nodiscard]] std::string get_qgraf_field_name(const core::Field& field) const;
    
    // Умное разрешение имени для in/out линий (учитывает F#*F# vs F#*F)
    [[nodiscard]] std::string resolve_external_field_name(const core::Theory& theory, const core::Field& field) const;
    
    [[nodiscard]] std::vector<std::string> get_incoming_fields(const core::Theory& theory) const;
    [[nodiscard]] std::vector<std::string> get_outgoing_fields(const core::Theory& theory) const;

    // --- Выполнение процесса ---
    void execute_qgraf() const;
    [[nodiscard]] std::string read_output() const;
};

} // namespace dg::adapter
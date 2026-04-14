#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "../core/entities.h"

namespace dg::adapter {

// Конфигурация для запуска Qgraf
struct QgrafConfig {
    // Путь к бинарнику Qgraf (предоставляется пользователем)
    std::filesystem::path executable_path; 
    
    // Путь к стандартному файлу form.sty (предоставляется пользователем)
    std::filesystem::path style_file_path;
    
    // Директория для временных файлов (qgraf.dat, model.mod, output.txt)
    std::filesystem::path workspace_dir;   
    
    // Удалять ли сгенерированные файлы после успешного запуска
    bool cleanup_after_run{true};          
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

    // --- Вспомогательные методы для трансляции AST -> Qgraf ---
    [[nodiscard]] std::string get_qgraf_field_name(const core::Field& field) const;
    [[nodiscard]] std::vector<std::string> get_incoming_fields(const core::Theory& theory) const;
    [[nodiscard]] std::vector<std::string> get_outgoing_fields(const core::Theory& theory) const;

    // --- Выполнение процесса ---
    void execute_qgraf() const;
    [[nodiscard]] std::string read_output() const;
};

} // namespace dg::adapter
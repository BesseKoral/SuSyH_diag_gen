#pragma once

#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "entities.h"
#include "serializer.h"

namespace dg {

// ============================================================================
// ИЕРАРХИЯ ИСКЛЮЧЕНИЙ ПУБЛИЧНОГО API
// ============================================================================

class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class ParseError : public Error {
public:
    using Error::Error;
};

class ValidationError : public Error {
public:
    using Error::Error;
};

class QgrafError : public Error {
public:
    using Error::Error;
};

// ============================================================================
// КОНФИГУРАЦИЯ И МОДЕЛИ ВЫХОДНЫХ ДАННЫХ ГЕНЕРАТОРА СУПЕРГРАФОВ
// ============================================================================

struct GeneratorConfig {
    // Явный путь к исполняемому файлу QGRAF или содержащей его директории.
    // Если пуст, выполняется автопоиск: DG_QGRAF_EXECUTABLE -> DG_QGRAF_DIR -> системный PATH.
    std::filesystem::path qgraf_executable{};

    // Базовая директория для изолированных временных запусков QGRAF
    std::filesystem::path workspace_dir{
        std::filesystem::temp_directory_path() / "dg_qgraf_workspace"
    };

    // Топологические фильтры QGRAF (по умолчанию 1PI-диаграммы: "onepi")
    std::vector<std::string> qgraf_options{"onepi"};

    // Удалять временную поддиректорию файлов QGRAF сразу после завершения вызова
    bool cleanup_workspace{true};

    // Опции строковой сериализации выходных слагаемых
    io::SerializeOptions serialize_options{};
};

struct GeneratedDiagram {
    std::string name;
    core::NumericConstant symmetry_factor{1, 1};
    std::vector<core::Expression> terms;
    std::vector<std::string> serialized_terms;
};

struct GenerationResult {
    // Полное AST входной теории, включая транзитные секции для хост-программы
    // (type, raw_filter_s, raw_filter_h, options, loops, order, propagators, vertexes)
    core::Theory theory;

    // Сгенерированные диаграммы с разложением по аналитическим слагаемым (AST + строки)
    std::vector<GeneratedDiagram> diagrams;

    // Общее число аналитических слагаемых по всем диаграммам
    std::size_t total_terms{0};

    // Чистое время выполнения конвейера генерации (мс)
    double elapsed_ms{0.0};

    // Возвращает все сериализованные слагаемые по одному на строку (готовый поток для хост-программы)
    [[nodiscard]] std::string to_terms_string() const;

    // Возвращает сериализованный заголовок Theory (включая сырые FilterS/FilterH и Propagators)
    [[nodiscard]] std::string to_host_passthrough_header() const;
};

} // namespace dg

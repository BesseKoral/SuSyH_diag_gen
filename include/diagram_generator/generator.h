#pragma once

#include <filesystem>
#include <string_view>

#include "models.h"

namespace dg {

class DiagramGenerator {
public:
    explicit DiagramGenerator(GeneratorConfig config = {});

    [[nodiscard]] const GeneratorConfig& config() const noexcept { return config_; }

    // Сквозная генерация суперграфов из строки описания теории формата хост-программы
    [[nodiscard]] GenerationResult generate_from_string(std::string_view theory_text) const;

    // Сквозная генерация суперграфов из текстового файла теории
    [[nodiscard]] GenerationResult generate_from_file(const std::filesystem::path& theory_path) const;

private:
    GeneratorConfig config_;
};

} // namespace dg

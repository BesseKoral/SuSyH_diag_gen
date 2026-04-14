#include "qgraf_runner.h"

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <iostream>
#include <cstdlib>

namespace dg::adapter {

QgrafRunner::QgrafRunner(QgrafConfig config) : config_(std::move(config)) {
    // Проверяем, существуют ли переданные бинарник и стилевой файл
    if (!std::filesystem::exists(config_.executable_path)) {
        throw std::invalid_argument("QgrafRunner: Executable not found at " + 
                                    config_.executable_path.string());
    }
    if (!std::filesystem::exists(config_.style_file_path)) {
        throw std::invalid_argument("QgrafRunner: Style file (form.sty) not found at " + 
                                    config_.style_file_path.string());
    }

    // Преобразуем пути в абсолютные, так как мы будем менять рабочую директорию
    config_.executable_path = std::filesystem::absolute(config_.executable_path);
    config_.style_file_path = std::filesystem::absolute(config_.style_file_path);
    config_.workspace_dir = std::filesystem::absolute(config_.workspace_dir);
}

std::string QgrafRunner::generate_diagrams(const core::Theory& theory) const {
    prepare_workspace();
    
    write_qgraf_dat(theory);
    write_model_mod(theory);

    execute_qgraf();

    std::string output = read_output();

    if (config_.cleanup_after_run) {
        cleanup();
    }

    return output;
}

void QgrafRunner::prepare_workspace() const {
    // Создаем директорию, если её нет
    if (!std::filesystem::exists(config_.workspace_dir)) {
        std::filesystem::create_directories(config_.workspace_dir);
    }

    // Копируем стилевой файл в песочницу
    std::filesystem::path dest_style = config_.workspace_dir / "form.sty";
    std::filesystem::copy_file(config_.style_file_path, dest_style, 
                               std::filesystem::copy_options::overwrite_existing);
}

void QgrafRunner::write_qgraf_dat(const core::Theory& theory) const {
    std::filesystem::path dat_path = config_.workspace_dir / "qgraf.dat";
    std::ofstream out(dat_path);
    if (!out) {
        throw std::runtime_error("QgrafRunner: Cannot create qgraf.dat");
    }

    out << "output = 'output.txt' ;\n";
    out << "style = 'form.sty' ;\n";
    out << "model = 'model.mod' ;\n";

    // Формируем списки входящих и выходящих линий
    auto in_fields = get_incoming_fields(theory);
    auto out_fields = get_outgoing_fields(theory);

    out << "in = ";
    for (size_t i = 0; i < in_fields.size(); ++i) {
        out << in_fields[i] << (i + 1 == in_fields.size() ? "" : ", ");
    }
    out << " ;\n";

    out << "out = ";
    for (size_t i = 0; i < out_fields.size(); ++i) {
        out << out_fields[i] << (i + 1 == out_fields.size() ? "" : ", ");
    }
    out << " ;\n";

    out << "loops = " << theory.loops << " ;\n";
    out << "loop_momentum = k ;\n";
    
    out << "options = ";
    for (size_t i = 0; i < theory.options.size(); ++i) {
        out << theory.options[i] << (i + 1 == theory.options.size() ? "" : ", ");
    }
    out << " ;\n";
}

void QgrafRunner::write_model_mod(const core::Theory& theory) const {
    std::filesystem::path mod_path = config_.workspace_dir / "model.mod";
    std::ofstream out(mod_path);
    if (!out) {
        throw std::runtime_error("QgrafRunner: Cannot create model.mod");
    }

    out << "% Propagators\n";
    for (const auto& prop : theory.propagators) {
        auto fields_expr = prop.fields.extract_bare_fields();
        const auto& comps = fields_expr.get_components();
        
        if (comps.size() != 2) continue; // Защита от мусора

        const auto* f1 = static_cast<const core::Field*>(comps[0].get());
        const auto* f2 = static_cast<const core::Field*>(comps[1].get());

        // В Qgraf знак пропагатора + для бозонов, - для фермионов (грассманово нечетных)
        char sign = f1->is_grassmann_odd() ? '-' : '+';

        out << "[" << get_qgraf_field_name(*f1) << ", " 
            << get_qgraf_field_name(*f2) << ", " << sign << " ;]\n";
    }

    out << "\n% Vertices\n";
    for (const auto& vertex : theory.vertexes) {
        auto fields_expr = vertex.content.extract_bare_fields();
        const auto& comps = fields_expr.get_components();
        
        if (comps.empty()) continue;

        out << "[";
        for (size_t i = 0; i < comps.size(); ++i) {
            const auto* f = static_cast<const core::Field*>(comps[i].get());
            out << get_qgraf_field_name(*f);
            if (i + 1 < comps.size()) out << ", ";
        }
        out << " ;]\n";
    }
}

std::string QgrafRunner::get_qgraf_field_name(const core::Field& field) const {
    // Преобразуем поля вида F# в F_conj. 
    // Qgraf принимает только буквенно-цифровые символы и подчеркивания.
    std::string name = field.get_letter();
    if (field.has_conjugation('#')) {
        name += "_conj";
    }
    return name;
}

std::vector<std::string> QgrafRunner::get_incoming_fields(const core::Theory& theory) const {
    std::vector<std::string> result;
    auto bare_fields = theory.type.extract_bare_fields();
    
    for (const auto& comp : bare_fields.get_components()) {
        const auto* f = static_cast<const core::Field*>(comp.get());
        if (f->get_momentum_value() < 0) {
            // Для внешних линий Qgraf требует базовое имя (без сопряжения), 
            // чтобы корректно отслеживать поток одной частицы сквозь диаграмму.
            result.push_back(f->get_letter()); 
        }
    }
    return result;
}

std::vector<std::string> QgrafRunner::get_outgoing_fields(const core::Theory& theory) const {
    std::vector<std::string> result;
    auto bare_fields = theory.type.extract_bare_fields();
    
    for (const auto& comp : bare_fields.get_components()) {
        const auto* f = static_cast<const core::Field*>(comp.get());
        if (f->get_momentum_value() > 0) {
            result.push_back(f->get_letter());
        }
    }
    return result;
}

void QgrafRunner::execute_qgraf() const {
    // Сохраняем текущую директорию программы
    auto original_path = std::filesystem::current_path();
    
    try {
        // Перемещаемся в песочницу
        std::filesystem::current_path(config_.workspace_dir);

        // Строим команду вызова бинарника (путь к нему мы сделали абсолютным)
        std::string command = config_.executable_path.string();
        
        // Выполняем. std::system заблокирует поток до завершения процесса Qgraf
        int ret_code = std::system(command.c_str());
        
        if (ret_code != 0) {
            // Если упало, возвращаемся в исходную папку перед выбросом исключения
            std::filesystem::current_path(original_path);
            throw std::runtime_error("QgrafRunner: Qgraf execution failed with return code " + 
                                     std::to_string(ret_code));
        }

        // Возвращаемся обратно
        std::filesystem::current_path(original_path);
    } catch (...) {
        // Гарантируем возврат в исходную директорию при любых непредвиденных ошибках
        std::filesystem::current_path(original_path);
        throw;
    }
}

std::string QgrafRunner::read_output() const {
    std::filesystem::path out_path = config_.workspace_dir / "output.txt";
    std::ifstream in(out_path);
    if (!in) {
        throw std::runtime_error("QgrafRunner: Failed to open output.txt");
    }

    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void QgrafRunner::cleanup() const {
    // Можно удалять директорию целиком (remove_all), но безопаснее удалить конкретные файлы,
    // чтобы случайно не снести пользовательскую папку, если он передал что-то не то
    std::filesystem::remove(config_.workspace_dir / "qgraf.dat");
    std::filesystem::remove(config_.workspace_dir / "model.mod");
    std::filesystem::remove(config_.workspace_dir / "form.sty");
    std::filesystem::remove(config_.workspace_dir / "output.txt");
}

} // namespace dg::adapter
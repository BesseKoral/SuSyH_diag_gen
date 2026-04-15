#include "qgraf_runner.h"

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <iostream>
#include <cstdlib>
#include <algorithm> // Для std::sort
#include <set>       // <--- ДОБАВЛЕНО ДЛЯ ФИЛЬТРАЦИИ ДУБЛИКАТОВ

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

    // Выводим файлы в консоль для дебага, если флаг включен
    if (config_.verbose_debug) {
        print_debug_files();
    }

    execute_qgraf();

    std::string output = read_output();

    if (config_.cleanup_after_run) {
        cleanup();
    }

    return output;
}

void QgrafRunner::prepare_workspace() const {
    if (!std::filesystem::exists(config_.workspace_dir)) {
        std::filesystem::create_directories(config_.workspace_dir);
    }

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
    
    // Жестко задаем onepi для Qgraf, игнорируя theory.options программы
    out << "options = onepi ;\n";
}

void QgrafRunner::write_model_mod(const core::Theory& theory) const {
    std::filesystem::path mod_path = config_.workspace_dir / "model.mod";
    std::ofstream out(mod_path);
    if (!out) {
        throw std::runtime_error("QgrafRunner: Cannot create model.mod");
    }

    out << "% Propagators\n";
    std::set<std::string> seen_props;
    
    for (const auto& prop : theory.propagators) {
        auto fields_expr = prop.fields.extract_bare_fields();
        const auto& comps = fields_expr.get_components();
        
        if (comps.size() != 2) continue;

        const auto* f1 = static_cast<const core::Field*>(comps[0].get());
        const auto* f2 = static_cast<const core::Field*>(comps[1].get());

        char sign = f1->is_grassmann_odd() ? '-' : '+';

        // Собираем строку пропагатора
        std::string prop_str = "[" + get_qgraf_field_name(*f1) + ", " 
                             + get_qgraf_field_name(*f2) + ", " + sign + "]";
                             
        // Записываем только если такой строки еще не было
        if (seen_props.insert(prop_str).second) {
            out << prop_str << "\n";
        }
    }

    out << "\n% Vertices\n";
    std::set<std::string> seen_verts;
    
    for (const auto& vertex : theory.vertexes) {
        auto fields_expr = vertex.content.extract_bare_fields();
        const auto& comps = fields_expr.get_components();
        
        if (comps.empty()) continue;

        std::vector<std::string> v_fields;
        for (size_t i = 0; i < comps.size(); ++i) {
            const auto* f = static_cast<const core::Field*>(comps[i].get());
            v_fields.push_back(get_qgraf_field_name(*f));
        }
        
        // Сортируем поля по алфавиту! 
        // Теперь [V, F_conj, F] и [F_conj, V, F] будут идентичны для сета.
        std::sort(v_fields.begin(), v_fields.end());

        std::string vert_str = "[";
        for (size_t i = 0; i < v_fields.size(); ++i) {
            vert_str += v_fields[i];
            if (i + 1 < v_fields.size()) vert_str += ", ";
        }
        vert_str += "]";

        // Записываем только уникальные топологии
        if (seen_verts.insert(vert_str).second) {
            out << vert_str << "\n";
        }
    }
}

std::string QgrafRunner::get_qgraf_field_name(const core::Field& field) const {
    std::string name = field.get_letter();
    auto conjs = field.get_conjugations();

    // Сортируем сопряжения, чтобы конфигурации |# и #| всегда 
    // приводили к одинаковому порядку символов и суффиксов
    std::sort(conjs.begin(), conjs.end());

    for (char c : conjs) {
        if (c == '#') {
            name += "_conj";
        } else if (c == '|') {
            name += "_bar";
        } else {
            // Фолбэк для гипотетических новых символов сопряжения
            name += "_c" + std::to_string(static_cast<int>(c)); 
        }
    }
    return name;
}

std::string QgrafRunner::resolve_external_field_name(const core::Theory& theory, const core::Field& field) const {
    auto bare_fields = theory.type.extract_bare_fields();
    bool all_identical = true;

    // Сравниваем сопряжения нашего поля со всеми полями такой же буквы в блоке Type
    auto target_conjs = field.get_conjugations();
    std::sort(target_conjs.begin(), target_conjs.end());

    for (const auto& comp : bare_fields.get_components()) {
        const auto* f = static_cast<const core::Field*>(comp.get());
        if (f->get_letter() == field.get_letter()) {
            auto current_conjs = f->get_conjugations();
            std::sort(current_conjs.begin(), current_conjs.end());
            
            if (current_conjs != target_conjs) {
                all_identical = false;
                break;
            }
        }
    }

    // Если все поля этой буквы в Type имеют одинаковые сопряжения (например F# * F#),
    // сохраняем их. Если есть разница (например F# * F), отбрасываем сопряжения.
    if (all_identical) {
        return get_qgraf_field_name(field);
    } else {
        return field.get_letter();
    }
}

std::vector<std::string> QgrafRunner::get_incoming_fields(const core::Theory& theory) const {
    std::vector<std::string> result;
    auto bare_fields = theory.type.extract_bare_fields();
    
    for (const auto& comp : bare_fields.get_components()) {
        const auto* f = static_cast<const core::Field*>(comp.get());
        if (f->get_momentum_value() < 0) {
            result.push_back(resolve_external_field_name(theory, *f)); 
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
            result.push_back(resolve_external_field_name(theory, *f));
        }
    }
    return result;
}

void QgrafRunner::print_debug_files() const {
    auto print_file = [](const std::filesystem::path& path) {
        std::cout << "\n========================================\n";
        std::cout << "FILE: " << path.filename().string() << "\n";
        std::cout << "----------------------------------------\n";
        std::ifstream in(path);
        if (in) {
            std::cout << in.rdbuf();
        } else {
            std::cout << "[ERROR: File not found or empty]\n";
        }
        std::cout << "========================================\n";
    };

    std::cout << "\n[QgrafRunner DEBUG MODE ENABLED]\n";
    std::cout << "Workspace:  " << config_.workspace_dir.string() << "\n";
    std::cout << "Executable: " << config_.executable_path.string() << "\n";
    
    print_file(config_.workspace_dir / "qgraf.dat");
    print_file(config_.workspace_dir / "model.mod");
}

void QgrafRunner::execute_qgraf() const {
    auto original_path = std::filesystem::current_path();
    
    try {
        // Меняем рабочую директорию программы на песочницу
        std::filesystem::current_path(config_.workspace_dir);

        // Бинарник (например a.out) запускается по абсолютному пути, но так как 
        // мы в workspace_dir, он будет искать и создавать файлы именно здесь
        std::string command = config_.executable_path.string();
        
        int ret_code = std::system(command.c_str());
        
        if (ret_code != 0) {
            std::filesystem::current_path(original_path);
            throw std::runtime_error("QgrafRunner: Qgraf execution failed with return code " + std::to_string(ret_code));
        }

        std::filesystem::current_path(original_path);
    } catch (...) {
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
    std::filesystem::remove(config_.workspace_dir / "qgraf.dat");
    std::filesystem::remove(config_.workspace_dir / "model.mod");
    std::filesystem::remove(config_.workspace_dir / "form.sty");
    std::filesystem::remove(config_.workspace_dir / "output.txt");
}

} // namespace dg::adapter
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
    if (!std::filesystem::exists(config_.executable_path)) {
        throw std::invalid_argument("QgrafRunner: Executable not found at " + 
                                    config_.executable_path.string());
    }
    if (!config_.style_file_path.empty() && !std::filesystem::exists(config_.style_file_path)) {
        throw std::invalid_argument("QgrafRunner: Custom style file not found at " + 
                                    config_.style_file_path.string());
    }

    config_.executable_path = std::filesystem::absolute(config_.executable_path);
    if (!config_.style_file_path.empty()) {
        config_.style_file_path = std::filesystem::absolute(config_.style_file_path);
    }
    config_.workspace_dir = std::filesystem::absolute(config_.workspace_dir);
}

std::string QgrafRunner::generate_diagrams(const core::Theory& theory) const {
    prepare_workspace();
    write_style_file();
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
}

void QgrafRunner::write_style_file() const {
    const std::filesystem::path dest_style = config_.workspace_dir / "dg_style.sty";
    if (!config_.style_file_path.empty()) {
        std::filesystem::copy_file(
            config_.style_file_path,
            dest_style,
            std::filesystem::copy_options::overwrite_existing
        );
        return;
    }

    // Собственный кросс-версионный стилевой шаблон (совместим с QGRAF 3.6.x и 4.0.x):
    // без удаленных в 4.0 тегов <command_loop>, без <minus> и с маркером эпилога # QGRAF_END.
    std::ofstream out(dest_style);
    if (!out) {
        throw std::runtime_error("QgrafRunner: Cannot create dg_style.sty");
    }
    out << "<prologue>\n"
        << "<diagram>\n"
        << "*--#[[ d<diagram_index>:\n"
        << "<symmetry_factor>\n"
        << "<vertex_loop>*vx(<ray_loop><field>(<propagator_index>),<end><back>)\n"
        << "<end><back>\n"
        << "*--#]] d<diagram_index>:\n"
        << "<epilogue>\n"
        << "# QGRAF_END\n"
        << "<exit>\n";
}

void QgrafRunner::write_qgraf_dat(const core::Theory& theory) const {
    std::filesystem::path dat_path = config_.workspace_dir / "qgraf.dat";
    std::ofstream out(dat_path);
    if (!out) {
        throw std::runtime_error("QgrafRunner: Cannot create qgraf.dat");
    }

    out << "output = 'output.txt' ;\n";
    out << "style = 'dg_style.sty' ;\n";
    out << "model = 'model.mod' ;\n";

    const auto in_fields = build_external_in_entries(theory);

    out << "in = ";
    for (size_t i = 0; i < in_fields.size(); ++i) {
        out << in_fields[i] << (i + 1 == in_fields.size() ? "" : ", ");
    }
    out << " ;\n";
    out << "out = ;\n";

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
    if (field.get_number() != 0) {
        name += std::to_string(field.get_number());
    }

    // Сопряжения уже нормализованы в Field к каноническому порядку '|' перед '#'
    for (char c : field.get_conjugations()) {
        if (c == '|') {
            name += "_b";
        } else if (c == '#') {
            name += "_c";
        } else {
            throw std::invalid_argument(
                std::string("QgrafRunner: Unsupported conjugation symbol '") + c + "'"
            );
        }
    }
    return name;
}

std::vector<std::string> QgrafRunner::build_external_in_entries(const core::Theory& theory) const {
    const auto bare_fields = theory.type.extract_bare_fields();
    const auto& comps = bare_fields.get_components();

    if (comps.empty()) {
        throw std::invalid_argument("QgrafRunner: Section Type: must contain at least one external field");
    }

    std::vector<std::string> entries;
    entries.reserve(comps.size());

    for (size_t k = 0; k < comps.size(); ++k) {
        const auto* f = static_cast<const core::Field*>(comps[k].get());
        if (f->get_momentum_value() == 0) {
            throw std::invalid_argument(
                "QgrafRunner: External field '" + f->get_letter() +
                "' in Type: must have non-zero physical momentum"
            );
        }
        entries.push_back(get_qgraf_field_name(*f) + "[p" + std::to_string(k + 1) + "]");
    }

    return entries;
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
    std::filesystem::remove(config_.workspace_dir / "dg_style.sty");
    std::filesystem::remove(config_.workspace_dir / "output.txt");
}

} // namespace dg::adapter
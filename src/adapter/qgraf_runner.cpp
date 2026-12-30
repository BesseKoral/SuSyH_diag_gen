#include "qgraf_runner.h"

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <iostream>
#include <cstdlib>
#include <algorithm>
#include <set>
#include <utility>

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
    validate_theory_for_qgraf(theory);
    prepare_workspace();
    write_style_file();
    write_qgraf_dat(theory);
    write_model_file(theory);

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

namespace {

void check_qgraf_line_length(std::string_view line, const char* file_label) {
    if (line.size() > 80U) {
        throw std::invalid_argument(
            std::string("QgrafRunner: Line in ") + file_label +
            " exceeds QGRAF 80-character limit (" + std::to_string(line.size()) + " chars): " +
            std::string(line)
        );
    }
}

void write_checked_line(std::ofstream& out, const std::string& line, const char* file_label) {
    check_qgraf_line_length(line, file_label);
    out << line << '\n';
}

} // namespace

void QgrafRunner::validate_theory_for_qgraf(const core::Theory& theory) const {
    const auto in_entries = build_external_in_entries(theory);
    if (theory.loops < 0) {
        throw std::invalid_argument("QgrafRunner: Number of loops cannot be negative");
    }

    const size_t legs = in_entries.size();
    if (legs + 2U * static_cast<size_t>(theory.loops) < 3U) {
        throw std::invalid_argument(
            "QgrafRunner: QGRAF requires legs + 2 * loops >= 3 (got legs=" +
            std::to_string(legs) + ", loops=" + std::to_string(theory.loops) + ")"
        );
    }

    if (theory.propagators.empty()) {
        throw std::invalid_argument("QgrafRunner: Theory must contain at least one propagator");
    }
    if (theory.vertexes.empty()) {
        throw std::invalid_argument("QgrafRunner: Theory must contain at least one vertex");
    }

    std::set<std::pair<std::string, std::string>> seen_prop_pairs;
    std::set<std::string> claimed_prop_fields;

    for (const auto& prop : theory.propagators) {
        const auto fields_expr = prop.fields.extract_bare_fields();
        const auto& comps = fields_expr.get_components();
        if (comps.size() != 2U) {
            throw std::invalid_argument(
                "QgrafRunner: Each propagator must contain exactly 2 bare fields, got " +
                std::to_string(comps.size())
            );
        }

        const auto* f1 = static_cast<const core::Field*>(comps[0].get());
        const auto* f2 = static_cast<const core::Field*>(comps[1].get());
        if (f1->is_grassmann_odd() != f2->is_grassmann_odd()) {
            throw std::invalid_argument(
                "QgrafRunner: Propagator cannot connect fields of different Grassmann parity ('" +
                get_qgraf_field_name(*f1) + "' and '" + get_qgraf_field_name(*f2) + "')"
            );
        }

        const std::string n1 = get_qgraf_field_name(*f1);
        const std::string n2 = get_qgraf_field_name(*f2);
        const auto canonical_pair = (n1 <= n2) ? std::make_pair(n1, n2) : std::make_pair(n2, n1);

        if (!seen_prop_pairs.insert(canonical_pair).second) {
            continue; // Точный дубликат [A,B] или [B,A] просто дедуплицируется
        }

        if (claimed_prop_fields.count(n1) > 0U || claimed_prop_fields.count(n2) > 0U) {
            throw std::invalid_argument(
                "QgrafRunner: Explicit propagator mixing is forbidden in QGRAF ('" + n1 + "', '" + n2 + "')"
            );
        }
        claimed_prop_fields.insert(n1);
        claimed_prop_fields.insert(n2);
    }

    for (const auto& vertex : theory.vertexes) {
        const auto fields_expr = vertex.content.extract_bare_fields();
        const size_t degree = fields_expr.get_components().size();
        if (degree < 3U || degree > 8U) {
            throw std::invalid_argument(
                "QgrafRunner: Vertex valence must be between 3 and 8 for QGRAF, got " +
                std::to_string(degree)
            );
        }
    }
}

void QgrafRunner::write_qgraf_dat(const core::Theory& theory) const {
    const std::filesystem::path dat_path = config_.workspace_dir / "qgraf.dat";
    std::ofstream out(dat_path);
    if (!out) {
        throw std::runtime_error("QgrafRunner: Cannot create qgraf.dat");
    }

    write_checked_line(out, "output = 'output.txt' ;", "qgraf.dat");
    write_checked_line(out, "style = 'dg_style.sty' ;", "qgraf.dat");
    write_checked_line(out, "model = 'dg_model.qgf' ;", "qgraf.dat");

    const auto in_fields = build_external_in_entries(theory);
    std::string in_line = "in = ";
    for (size_t i = 0; i < in_fields.size(); ++i) {
        in_line += in_fields[i];
        if (i + 1U < in_fields.size()) {
            in_line += ", ";
        }
    }
    in_line += " ;";
    // Если с пробелами после запятых строка длиннее 80 символов, ужимаем разделитель до ','
    if (in_line.size() > 80U) {
        in_line = "in = ";
        for (size_t i = 0; i < in_fields.size(); ++i) {
            in_line += in_fields[i];
            if (i + 1U < in_fields.size()) {
                in_line += ',';
            }
        }
        in_line += " ;";
    }
    write_checked_line(out, in_line, "qgraf.dat");
    write_checked_line(out, "out = ;", "qgraf.dat");
    write_checked_line(out, "loops = " + std::to_string(theory.loops) + " ;", "qgraf.dat");
    write_checked_line(out, "loop_momentum = k ;", "qgraf.dat");

    std::string opt_line = "options = ";
    for (size_t i = 0; i < config_.qgraf_options.size(); ++i) {
        opt_line += config_.qgraf_options[i];
        if (i + 1U < config_.qgraf_options.size()) {
            opt_line += ", ";
        }
    }
    opt_line += (config_.qgraf_options.empty() ? ";" : " ;");
    write_checked_line(out, opt_line, "qgraf.dat");
}

void QgrafRunner::write_model_file(const core::Theory& theory) const {
    const std::filesystem::path mod_path = config_.workspace_dir / "dg_model.qgf";
    std::ofstream out(mod_path);
    if (!out) {
        throw std::runtime_error("QgrafRunner: Cannot create dg_model.qgf");
    }

    write_checked_line(out, "% Propagators", "dg_model.qgf");
    std::set<std::pair<std::string, std::string>> seen_props;

    for (const auto& prop : theory.propagators) {
        const auto fields_expr = prop.fields.extract_bare_fields();
        const auto& comps = fields_expr.get_components();

        const auto* f1 = static_cast<const core::Field*>(comps[0].get());
        const auto* f2 = static_cast<const core::Field*>(comps[1].get());

        const std::string n1 = get_qgraf_field_name(*f1);
        const std::string n2 = get_qgraf_field_name(*f2);
        const auto canonical_pair = (n1 <= n2) ? std::make_pair(n1, n2) : std::make_pair(n2, n1);

        if (seen_props.insert(canonical_pair).second) {
            const char sign = f1->is_grassmann_odd() ? '-' : '+';
            const std::string prop_str = "[" + n1 + "," + n2 + "," + sign + "]";
            write_checked_line(out, prop_str, "dg_model.qgf");
        }
    }

    out << '\n';
    write_checked_line(out, "% Vertices", "dg_model.qgf");
    std::set<std::string> seen_verts;

    for (const auto& vertex : theory.vertexes) {
        const auto fields_expr = vertex.content.extract_bare_fields();
        const auto& comps = fields_expr.get_components();

        std::vector<std::string> v_fields;
        v_fields.reserve(comps.size());
        for (const auto& comp : comps) {
            const auto* f = static_cast<const core::Field*>(comp.get());
            v_fields.push_back(get_qgraf_field_name(*f));
        }

        std::sort(v_fields.begin(), v_fields.end());

        std::string vert_str = "[";
        for (size_t i = 0; i < v_fields.size(); ++i) {
            vert_str += v_fields[i];
            if (i + 1U < v_fields.size()) {
                vert_str += ',';
            }
        }
        vert_str += ']';

        if (seen_verts.insert(vert_str).second) {
            write_checked_line(out, vert_str, "dg_model.qgf");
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
    print_file(config_.workspace_dir / "dg_model.qgf");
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
    std::filesystem::remove(config_.workspace_dir / "dg_model.qgf");
    std::filesystem::remove(config_.workspace_dir / "dg_style.sty");
    std::filesystem::remove(config_.workspace_dir / "output.txt");
}

} // namespace dg::adapter
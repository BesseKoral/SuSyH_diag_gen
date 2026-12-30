#include "qgraf_runner.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace dg::adapter {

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

bool is_executable_file(const std::filesystem::path& p) noexcept {
    std::error_code ec;
    if (p.empty() || !std::filesystem::is_regular_file(p, ec)) {
        return false;
    }
#if defined(__unix__) || defined(__APPLE__)
    return ::access(p.c_str(), X_OK) == 0;
#else
    return true;
#endif
}

} // namespace

std::optional<std::filesystem::path> QgrafConfig::find_qgraf_executable(
    const std::filesystem::path& explicit_path
) {
    if (!explicit_path.empty()) {
        if (is_executable_file(explicit_path)) {
            return std::filesystem::absolute(explicit_path);
        }
        std::error_code ec;
        if (std::filesystem::is_directory(explicit_path, ec)) {
            if (is_executable_file(explicit_path / "qgraf")) {
                return std::filesystem::absolute(explicit_path / "qgraf");
            }
            if (is_executable_file(explicit_path / "a.out")) {
                return std::filesystem::absolute(explicit_path / "a.out");
            }
        }
        return std::nullopt;
    }

    if (const char* env_exe = std::getenv("DG_QGRAF_EXECUTABLE"); env_exe != nullptr && *env_exe != '\0') {
        const std::filesystem::path p(env_exe);
        if (is_executable_file(p)) {
            return std::filesystem::absolute(p);
        }
        return std::nullopt;
    }

    if (const char* env_dir = std::getenv("DG_QGRAF_DIR"); env_dir != nullptr && *env_dir != '\0') {
        const std::filesystem::path dir(env_dir);
        if (is_executable_file(dir / "qgraf")) {
            return std::filesystem::absolute(dir / "qgraf");
        }
        if (is_executable_file(dir / "a.out")) {
            return std::filesystem::absolute(dir / "a.out");
        }
    }

    if (const char* env_path = std::getenv("PATH"); env_path != nullptr) {
        std::string_view path_sv(env_path);
        size_t pos = 0;
        while (pos <= path_sv.size()) {
            const size_t colon = path_sv.find(':', pos);
            const std::string_view entry = (colon == std::string_view::npos)
                                           ? path_sv.substr(pos)
                                           : path_sv.substr(pos, colon - pos);
            if (!entry.empty()) {
                const std::filesystem::path candidate = std::filesystem::path(entry) / "qgraf";
                if (is_executable_file(candidate)) {
                    return std::filesystem::absolute(candidate);
                }
            }
            if (colon == std::string_view::npos) break;
            pos = colon + 1U;
        }
    }

    return std::nullopt;
}

void QgrafConfig::check_version_supported(std::string_view version_text) {
    // Ищем подстроку вида "qgraf-X.Y.Z" (без учета регистра)
    std::string lower;
    lower.reserve(version_text.size());
    for (char ch : version_text) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }

    size_t pos = lower.find("qgraf-");
    if (pos == std::string::npos) {
        return;
    }
    pos += 6U;

    auto read_num = [&](size_t& idx) -> std::optional<int> {
        if (idx >= lower.size() || !std::isdigit(static_cast<unsigned char>(lower[idx]))) {
            return std::nullopt;
        }
        int val = 0;
        while (idx < lower.size() && std::isdigit(static_cast<unsigned char>(lower[idx]))) {
            val = val * 10 + (lower[idx] - '0');
            ++idx;
        }
        return val;
    };

    const auto major = read_num(pos);
    if (!major.has_value() || pos >= lower.size() || lower[pos] != '.') return;
    ++pos;
    const auto minor = read_num(pos);
    if (!minor.has_value()) return;
    int patch = 0;
    if (pos < lower.size() && lower[pos] == '.') {
        ++pos;
        patch = read_num(pos).value_or(0);
    }

    const std::string ver_str =
        std::to_string(*major) + "." + std::to_string(*minor) + "." + std::to_string(patch);

    if (*major < 3 || (*major == 3 && *minor < 4)) {
        throw std::runtime_error(
            "QgrafRunner: Unsupported legacy QGRAF version " + ver_str +
            " (please install stable QGRAF >= 3.6.4, e.g. 3.6.10/3.6.11)"
        );
    }
    if (*major == 3 && *minor == 6 && patch <= 3) {
        throw std::runtime_error(
            "QgrafRunner: Defective QGRAF release " + ver_str +
            " detected (3.6.0-3.6.3 contain known topology bugs; upgrade to >= 3.6.4)"
        );
    }
    if (*major == 4 && *minor == 0 && patch <= 4) {
        throw std::runtime_error(
            "QgrafRunner: Defective QGRAF release candidate " + ver_str +
            " detected (4.0.0-4.0.4 contain known bugs; use stable 3.6.10+ or >= 4.0.6)"
        );
    }
}

QgrafRunner::QgrafRunner(QgrafConfig config) : config_(std::move(config)) {
    if (config_.executable_path.empty()) {
        auto discovered = QgrafConfig::find_qgraf_executable();
        if (!discovered.has_value()) {
            throw std::invalid_argument(
                "QgrafRunner: QGRAF executable was not specified and could not be found via "
                "DG_QGRAF_EXECUTABLE, DG_QGRAF_DIR, or system PATH"
            );
        }
        config_.executable_path = std::move(*discovered);
    } else if (!std::filesystem::exists(config_.executable_path)) {
        throw std::invalid_argument(
            "QgrafRunner: Executable not found at " + config_.executable_path.string()
        );
    }

    if (!config_.style_file_path.empty() && !std::filesystem::exists(config_.style_file_path)) {
        throw std::invalid_argument(
            "QgrafRunner: Custom style file not found at " + config_.style_file_path.string()
        );
    }

    if (config_.workspace_dir.empty()) {
        config_.workspace_dir = std::filesystem::temp_directory_path() / "dg_qgraf_workspace";
    }

    config_.executable_path = std::filesystem::absolute(config_.executable_path);
    if (!config_.style_file_path.empty()) {
        config_.style_file_path = std::filesystem::absolute(config_.style_file_path);
    }
    config_.workspace_dir = std::filesystem::absolute(config_.workspace_dir);
}

std::string QgrafRunner::query_version() const {
    const std::filesystem::path run_dir = prepare_run_dir();
    struct ScopedRunCleanup {
        const QgrafRunner* self;
        std::filesystem::path dir;
        ~ScopedRunCleanup() {
            if (self->config_.cleanup_after_run) {
                self->cleanup_run_dir(dir);
            }
        }
    } guard{this, run_dir};

    const std::string output = execute_process_in_dir(run_dir, {"--version"});
    QgrafConfig::check_version_supported(output);
    return output;
}

std::string QgrafRunner::generate_diagrams(const core::Theory& theory) const {
    validate_theory_for_qgraf(theory);

    const std::filesystem::path run_dir = prepare_run_dir();
    struct ScopedRunCleanup {
        const QgrafRunner* self;
        std::filesystem::path dir;
        ~ScopedRunCleanup() {
            if (self->config_.cleanup_after_run) {
                self->cleanup_run_dir(dir);
            }
        }
    } guard{this, run_dir};

    write_style_file(run_dir);
    write_qgraf_dat(run_dir, theory);
    write_model_file(run_dir, theory);

    if (config_.verbose_debug) {
        print_debug_files(run_dir);
    }

    // Явная передача аргумента "qgraf.dat" одновременно работает в QGRAF 3.6.x и обязательна в QGRAF 4.0.x (Rule 5)
    const std::string captured_stdout = execute_process_in_dir(run_dir, {"qgraf.dat"});
    QgrafConfig::check_version_supported(captured_stdout);

    return read_verified_output(run_dir, captured_stdout);
}

std::filesystem::path QgrafRunner::prepare_run_dir() const {
    std::filesystem::create_directories(config_.workspace_dir);

    if (config_.cleanup_after_run) {
        static std::atomic<unsigned long long> run_seq{0};
#if defined(__unix__) || defined(__APPLE__)
        const auto pid = static_cast<long long>(::getpid());
#else
        const long long pid = 0;
#endif
        const std::filesystem::path unique_dir =
            config_.workspace_dir /
            ("run_" + std::to_string(pid) + "_" + std::to_string(run_seq.fetch_add(1ULL)));
        std::filesystem::create_directories(unique_dir);
        return unique_dir;
    }

    // В отладочном режиме (cleanup_after_run == false) пишем прямо в workspace_dir,
    // но ОБЯЗАТЕЛЬНО удаляем старый output.txt перед стартом (закрытие критического бага B-27!).
    std::error_code ec;
    std::filesystem::remove(config_.workspace_dir / "output.txt", ec);
    return config_.workspace_dir;
}

void QgrafRunner::write_style_file(const std::filesystem::path& run_dir) const {
    const std::filesystem::path dest_style = run_dir / "dg_style.sty";
    if (!config_.style_file_path.empty()) {
        std::filesystem::copy_file(
            config_.style_file_path,
            dest_style,
            std::filesystem::copy_options::overwrite_existing
        );
        return;
    }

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
            continue;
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

void QgrafRunner::write_qgraf_dat(const std::filesystem::path& run_dir, const core::Theory& theory) const {
    const std::filesystem::path dat_path = run_dir / "qgraf.dat";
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

void QgrafRunner::write_model_file(const std::filesystem::path& run_dir, const core::Theory& theory) const {
    const std::filesystem::path mod_path = run_dir / "dg_model.qgf";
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
        entries.push_back(get_qgraf_field_name(*f) + "[p" + std::to_string(k + 1U) + "]");
    }

    return entries;
}

void QgrafRunner::print_debug_files(const std::filesystem::path& run_dir) const {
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
    std::cout << "Run dir:    " << run_dir.string() << "\n";
    std::cout << "Executable: " << config_.executable_path.string() << "\n";

    print_file(run_dir / "qgraf.dat");
    print_file(run_dir / "dg_model.qgf");
}

std::string QgrafRunner::execute_process_in_dir(
    const std::filesystem::path& run_dir,
    const std::vector<std::string>& args
) const {
#if defined(__unix__) || defined(__APPLE__)
    int pipe_fds[2]{-1, -1};
    if (::pipe(pipe_fds) != 0) {
        throw std::runtime_error("QgrafRunner: Failed to create stdout/stderr pipe for QGRAF process");
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipe_fds[0]);
        ::close(pipe_fds[1]);
        throw std::runtime_error("QgrafRunner: fork() failed when launching QGRAF");
    }

    if (pid == 0) {
        ::close(pipe_fds[0]);
        (void)::dup2(pipe_fds[1], STDOUT_FILENO);
        (void)::dup2(pipe_fds[1], STDERR_FILENO);
        ::close(pipe_fds[1]);

        if (::chdir(run_dir.c_str()) != 0) {
            const char msg[] = "QgrafRunner child: chdir failed\n";
            (void)::write(STDERR_FILENO, msg, sizeof(msg) - 1U);
            ::_exit(126);
        }

        std::string exe_str = config_.executable_path.string();
        std::vector<std::string> owned_args;
        owned_args.reserve(args.size() + 1U);
        owned_args.push_back(exe_str);
        for (const auto& a : args) {
            owned_args.push_back(a);
        }

        std::vector<char*> argv;
        argv.reserve(owned_args.size() + 1U);
        for (auto& s : owned_args) {
            argv.push_back(s.data());
        }
        argv.push_back(nullptr);

        ::execvp(exe_str.c_str(), argv.data());
        const char msg[] = "QgrafRunner child: execvp failed\n";
        (void)::write(STDERR_FILENO, msg, sizeof(msg) - 1U);
        ::_exit(127);
    }

    ::close(pipe_fds[1]);
    std::string captured;
    char buffer[4096];
    while (true) {
        const ssize_t n = ::read(pipe_fds[0], buffer, sizeof(buffer));
        if (n > 0) {
            captured.append(buffer, static_cast<size_t>(n));
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    ::close(pipe_fds[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            throw std::runtime_error("QgrafRunner: waitpid() failed for QGRAF process");
        }
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        throw std::runtime_error(
            "QgrafRunner: QGRAF process terminated abnormally (code " + std::to_string(code) +
            "). Captured output:\n" + captured
        );
    }

    return captured;
#else
    (void)run_dir;
    (void)args;
    throw std::runtime_error("QgrafRunner: POSIX process execution is required on this platform");
#endif
}

std::string QgrafRunner::read_verified_output(
    const std::filesystem::path& run_dir,
    std::string_view captured_stdout
) const {
    const std::filesystem::path out_path = run_dir / "output.txt";
    if (!std::filesystem::exists(out_path)) {
        throw std::runtime_error(
            "QgrafRunner: QGRAF exited with status 0 without creating output.txt "
            "(Fortran stop error). Captured QGRAF console output:\n" +
            std::string(captured_stdout)
        );
    }

    std::ifstream in(out_path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("QgrafRunner: Failed to open output.txt");
    }

    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string output = buffer.str();

    // При использовании встроенного dg_style.sty в конце output.txt обязан присутствовать # QGRAF_END.
    // Если его нет — QGRAF аварийно оборвал генерацию посередине через Fortran stop (exit code 0)!
    if (config_.style_file_path.empty() && output.find("# QGRAF_END") == std::string::npos) {
        throw std::runtime_error(
            "QgrafRunner: Incomplete output.txt (missing # QGRAF_END epilogue marker). "
            "Captured QGRAF console output:\n" +
            std::string(captured_stdout)
        );
    }

    return output;
}

void QgrafRunner::cleanup_run_dir(const std::filesystem::path& run_dir) const noexcept {
    std::error_code ec;
    if (run_dir != config_.workspace_dir) {
        std::filesystem::remove_all(run_dir, ec);
    } else {
        std::filesystem::remove(run_dir / "qgraf.dat", ec);
        std::filesystem::remove(run_dir / "dg_model.qgf", ec);
        std::filesystem::remove(run_dir / "dg_style.sty", ec);
        std::filesystem::remove(run_dir / "output.txt", ec);
    }
}

} // namespace dg::adapter

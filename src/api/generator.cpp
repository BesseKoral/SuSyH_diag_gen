#include <diagram_generator/generator.h>

#include <chrono>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../adapter/qgraf_runner.h"
#include "../io/qgraf_parser.h"
#include "../io/theory_parser.h"
#include "../processor/manipulator.h"

namespace dg {

std::string GenerationResult::to_terms_string() const {
    std::string out;
    for (const auto& diag : diagrams) {
        for (const auto& line : diag.serialized_terms) {
            out += line;
            out += '\n';
        }
    }
    return out;
}

std::string GenerationResult::to_host_passthrough_header() const {
    return io::Serializer::to_string(theory);
}

DiagramGenerator::DiagramGenerator(GeneratorConfig config)
    : config_(std::move(config)) {}

GenerationResult DiagramGenerator::generate_from_string(std::string_view theory_text) const {
    const auto start_time = std::chrono::steady_clock::now();

    core::Theory parsed_theory;
    try {
        io::TheoryParser parser(theory_text);
        parsed_theory = parser.parse();
    } catch (const Error&) {
        throw;
    } catch (const std::exception& e) {
        throw ParseError(std::string("Theory parse error: ") + e.what());
    }

    adapter::QgrafConfig q_cfg;
    if (!config_.qgraf_executable.empty()) {
        auto resolved = adapter::QgrafConfig::find_qgraf_executable(config_.qgraf_executable);
        if (!resolved.has_value()) {
            throw QgrafError(
                "QGRAF executable not found or not executable at: " +
                config_.qgraf_executable.string()
            );
        }
        q_cfg.executable_path = std::move(*resolved);
    }
    q_cfg.workspace_dir = config_.workspace_dir;
    q_cfg.qgraf_options = config_.qgraf_options;
    q_cfg.cleanup_after_run = config_.cleanup_workspace;

    std::optional<adapter::QgrafRunner> runner;
    try {
        runner.emplace(std::move(q_cfg));
    } catch (const Error&) {
        throw;
    } catch (const std::exception& e) {
        throw QgrafError(std::string("QGRAF initialization error: ") + e.what());
    }

    std::string raw_qgraf_output;
    try {
        raw_qgraf_output = runner->generate_diagrams(parsed_theory);
    } catch (const Error&) {
        throw;
    } catch (const std::invalid_argument& e) {
        throw ValidationError(std::string("Theory validation error: ") + e.what());
    } catch (const std::exception& e) {
        throw QgrafError(std::string("QGRAF execution error: ") + e.what());
    }

    std::vector<io::QgrafVoidDiagram> void_diagrams;
    try {
        io::QgrafParser q_parser(raw_qgraf_output);
        void_diagrams = q_parser.parse();
    } catch (const Error&) {
        throw;
    } catch (const std::exception& e) {
        throw QgrafError(std::string("QGRAF output parse error: ") + e.what());
    }

    std::vector<processor::MatchedDiagram> matched;
    try {
        processor::Manipulator manipulator;
        matched = manipulator.process(parsed_theory, void_diagrams);
    } catch (const Error&) {
        throw;
    } catch (const std::invalid_argument& e) {
        throw ValidationError(std::string("Processor validation error: ") + e.what());
    } catch (const std::exception& e) {
        throw Error(std::string("Processor error: ") + e.what());
    }

    GenerationResult result;
    result.theory = std::move(parsed_theory);
    result.diagrams.reserve(matched.size());

    for (auto& md : matched) {
        GeneratedDiagram gd;
        gd.name = std::move(md.name);
        gd.symmetry_factor = md.symmetry_factor;
        gd.serialized_terms.reserve(md.terms.size());
        for (const auto& term : md.terms) {
            gd.serialized_terms.push_back(io::Serializer::to_string(term, config_.serialize_options));
        }
        result.total_terms += md.terms.size();
        gd.terms = std::move(md.terms);
        result.diagrams.push_back(std::move(gd));
    }

    const auto end_time = std::chrono::steady_clock::now();
    result.elapsed_ms = std::chrono::duration<double, std::milli>(end_time - start_time).count();
    return result;
}

GenerationResult DiagramGenerator::generate_from_file(const std::filesystem::path& theory_path) const {
    std::error_code ec;
    if (theory_path.empty() || !std::filesystem::is_regular_file(theory_path, ec)) {
        throw ParseError("Cannot open theory file: " + theory_path.string());
    }
    std::ifstream in(theory_path, std::ios::binary);
    if (!in) {
        throw ParseError("Cannot read theory file: " + theory_path.string());
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return generate_from_string(ss.str());
}

} // namespace dg

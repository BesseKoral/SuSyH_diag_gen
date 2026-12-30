#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dg::test_support {

struct SqcdReferenceData {
    std::string theory_input;
    std::vector<std::string> reference_terms;
};

inline std::string trim_ascii(std::string_view sv) {
    std::size_t first = 0;
    while (first < sv.size() && (sv[first] == ' ' || sv[first] == '\t' || sv[first] == '\r' || sv[first] == '\n')) {
        ++first;
    }
    std::size_t last = sv.size();
    while (last > first && (sv[last - 1] == ' ' || sv[last - 1] == '\t' || sv[last - 1] == '\r' || sv[last - 1] == '\n')) {
        --last;
    }
    return std::string(sv.substr(first, last - first));
}

inline std::filesystem::path test_data_dir() {
#ifdef DG_TEST_DATA_DIR
    return std::filesystem::path(DG_TEST_DATA_DIR);
#else
    return std::filesystem::current_path() / "tests";
#endif
}

inline std::string read_file_utf8(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot open test fixture file: " + path.string());
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Разбирает эталонный файл 'tests/Test_progon/2 петли SQCD (1).txt' на:
// 1) входное описание теории (до строки 'Файл считан корректно');
// 2) массив из 306 эталонных аналитических слагаемых (после строки 'Диаграммы созданы...').
inline SqcdReferenceData load_sqcd_2loop_reference() {
    const auto path = test_data_dir() / "Test_progon" / "2 петли SQCD (1).txt";
    const std::string content = read_file_utf8(path);

    std::istringstream stream(content);
    std::string raw_line;

    SqcdReferenceData data;
    enum class Section { TheoryHeader, Banner, Terms };
    Section section = Section::TheoryHeader;

    while (std::getline(stream, raw_line)) {
        const std::string line = trim_ascii(raw_line);
        if (line.empty()) {
            continue;
        }
        if (section == Section::TheoryHeader) {
            if (line.find("Файл считан корректно") != std::string::npos) {
                section = Section::Banner;
                continue;
            }
            data.theory_input += line;
            data.theory_input += '\n';
        } else if (section == Section::Banner) {
            if (line.find("Диаграммы созданы") != std::string::npos) {
                section = Section::Terms;
            }
        } else {
            data.reference_terms.push_back(line);
        }
    }

    return data;
}

// Точное сложение рациональных дробей int64_t с предварительным сокращением на НОД
struct Rational64 {
    std::int64_t num{0};
    std::int64_t den{1};

    void normalize() {
        if (den == 0) {
            throw std::invalid_argument("Zero denominator in Rational64");
        }
        if (den < 0) {
            num = -num;
            den = -den;
        }
        const std::int64_t g = std::gcd(num < 0 ? -num : num, den);
        if (g > 1) {
            num /= g;
            den /= g;
        }
    }

    void add_abs_fraction(std::int64_t p, std::int64_t q) {
        if (p < 0) p = -p;
        if (q < 0) q = -q;
        const std::int64_t g_pq = std::gcd(p, q);
        p /= g_pq;
        q /= g_pq;

        const std::int64_t g = std::gcd(den, q);
        const std::int64_t left_scale = q / g;
        const std::int64_t right_scale = den / g;
        num = num * left_scale + p * right_scale;
        den = den * left_scale;
        normalize();
    }
};

// Извлекает ведущий рациональный коэффициент из строки эталона вида '-1/48*i*e^4*...'
inline std::pair<std::int64_t, std::int64_t> parse_leading_rational(std::string_view term) {
    const std::size_t star = term.find('*');
    const std::string_view token = (star == std::string_view::npos) ? term : term.substr(0, star);
    const std::size_t slash = token.find('/');
    if (slash == std::string_view::npos) {
        return {std::stoll(std::string(token)), 1};
    }
    const std::int64_t p = std::stoll(std::string(token.substr(0, slash)));
    const std::int64_t q = std::stoll(std::string(token.substr(slash + 1)));
    return {p, q};
}

} // namespace dg::test_support

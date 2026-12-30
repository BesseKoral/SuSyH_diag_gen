#pragma once

#include <optional>
#include <string_view>

namespace dg::core::dict {

// ============================================================================
// PARTICLE TRAITS (Суперполя и токи: F, V, C, j, J, jc)
// ============================================================================
struct ParticleTraits {
    [[nodiscard]] static bool is_known(std::string_view letter) noexcept;

    // Физические свойства
    [[nodiscard]] static bool is_grassmann_odd(std::string_view letter); // Бросает исключение при неизвестной букве
    [[nodiscard]] static bool is_source(std::string_view letter) noexcept;

    // Конвертация поля в источник (например, F -> j)
    // Возвращает nullopt, если у поля нет аналога-источника, или оно уже источник
    [[nodiscard]] static std::optional<std::string_view> get_source_equivalent(std::string_view letter) noexcept;
};

// ============================================================================
// OPERATOR TRAITS (Операторы ковариантных производных: D)
// ============================================================================
struct OperatorTraits {
    [[nodiscard]] static bool is_known(char letter) noexcept;
    [[nodiscard]] static bool is_known(std::string_view letter) noexcept;

    // Специфичные свойства (например, D имеет спинорные индексы, а другие гипотетические операторы могут их не иметь)
    [[nodiscard]] static bool supports_spinor_indices(char letter) noexcept;
};

// ============================================================================
// GENERATOR TRAITS (Генераторы групп: y, T, f)
// ============================================================================
struct GeneratorTraits {
    [[nodiscard]] static bool is_known(char letter) noexcept;
    [[nodiscard]] static bool is_known(std::string_view letter) noexcept;
};

// ============================================================================
// CONSTANT TRAITS (Классические: i, e и Зарезервированные: K)
// ============================================================================
struct ConstantTraits {
    [[nodiscard]] static bool is_classic(char letter) noexcept;
    [[nodiscard]] static bool is_classic(std::string_view letter) noexcept;

    [[nodiscard]] static bool is_reserved(char letter) noexcept;
    [[nodiscard]] static bool is_reserved(std::string_view letter) noexcept;
};

// ============================================================================
// KINEMATIC TRAITS (Импульсы: I и Дельта-функции: d)
// ============================================================================
struct KinematicTraits {
    [[nodiscard]] static bool is_momentum(char letter) noexcept;
    [[nodiscard]] static bool is_momentum(std::string_view letter) noexcept;

    [[nodiscard]] static bool is_delta_function(char letter) noexcept;
    [[nodiscard]] static bool is_delta_function(std::string_view letter) noexcept;
};

// ============================================================================
// MATH & SYNTAX TRAITS (Синтаксические категории символов грамматики)
// ============================================================================
struct SyntaxTraits {
    [[nodiscard]] static constexpr bool is_math_operator(char c) noexcept {
        return c == '*' || c == '/' || c == '+' || c == '-';
    }

    [[nodiscard]] static constexpr bool is_bracket(char c) noexcept {
        return c == '(' || c == ')' || c == '{' || c == '}' || c == '<' || c == '>';
    }

    [[nodiscard]] static constexpr bool is_conjugation_mark(char c) noexcept {
        return c == '#' || c == '|';
    }
};

} // namespace dg::core::dict

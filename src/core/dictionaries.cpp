#include "dictionaries.h"
#include <stdexcept>

namespace dg::core::dict {

// ============================================================================
// PARTICLE TRAITS
// ============================================================================
bool ParticleTraits::is_known(std::string_view letter) noexcept {
    return letter == "F" || letter == "V" || letter == "C" ||
           letter == "j" || letter == "J" || letter == "jc";
}

bool ParticleTraits::is_grassmann_odd(std::string_view letter) {
    if (letter == "C" || letter == "jc") return true;
    if (letter == "F" || letter == "V" || letter == "j" || letter == "J") return false;
    
    // Бросаем исключение с выделением памяти только в случае реальной ошибки
    throw std::invalid_argument("ParticleTraits::is_grassmann_odd: Unknown particle letter: " + std::string(letter));
}

bool ParticleTraits::is_source(std::string_view letter) noexcept {
    return letter == "j" || letter == "J" || letter == "jc";
}

std::optional<std::string_view> ParticleTraits::get_source_equivalent(std::string_view letter) noexcept {
    if (letter == "F") return "j";
    if (letter == "V") return "J";
    if (letter == "C") return "jc";
    
    return std::nullopt; // Возвращаем пустоту, если это уже источник или неизвестная буква
}

// ============================================================================
// OPERATOR TRAITS
// ============================================================================
bool OperatorTraits::is_known(char letter) noexcept {
    return letter == 'D';
}

bool OperatorTraits::is_known(std::string_view letter) noexcept {
    return letter.length() == 1 && is_known(letter[0]);
}

bool OperatorTraits::supports_spinor_indices(char letter) noexcept {
    return letter == 'D'; // Задел на будущее, если появятся операторы без индексов
}

// ============================================================================
// GENERATOR TRAITS
// ============================================================================
bool GeneratorTraits::is_known(char letter) noexcept {
    return letter == 'y' || letter == 'T' || letter == 'f';
}

bool GeneratorTraits::is_known(std::string_view letter) noexcept {
    return letter.length() == 1 && is_known(letter[0]);
}

// ============================================================================
// CONSTANT TRAITS
// ============================================================================
bool ConstantTraits::is_classic(char letter) noexcept {
    return letter == 'i' || letter == 'e';
}

bool ConstantTraits::is_classic(std::string_view letter) noexcept {
    return letter.length() == 1 && is_classic(letter[0]);
}

bool ConstantTraits::is_reserved(char letter) noexcept {
    return letter == 'K';
}

bool ConstantTraits::is_reserved(std::string_view letter) noexcept {
    return letter.length() == 1 && is_reserved(letter[0]);
}

// ============================================================================
// KINEMATIC TRAITS
// ============================================================================
bool KinematicTraits::is_momentum(char letter) noexcept {
    return letter == 'I';
}

bool KinematicTraits::is_momentum(std::string_view letter) noexcept {
    return letter.length() == 1 && is_momentum(letter[0]);
}

bool KinematicTraits::is_delta_function(char letter) noexcept {
    return letter == 'd';
}

bool KinematicTraits::is_delta_function(std::string_view letter) noexcept {
    return letter.length() == 1 && is_delta_function(letter[0]);
}

} // namespace dg::core::dict
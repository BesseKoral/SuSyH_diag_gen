#include <iostream>
#include <cassert>
#include <memory>
#include <vector>
#include <optional>
#include "entities.h" 

using namespace dg::core;

// 1. Тест Грассмановой нечетности
void test_grassmann_parity() {
    // Используем ДВОЙНЫЕ кавычки для строк ("F", "V", "C")
    Field fermion("F", 1, {}, 1, 1, "p", true);
    Field boson("V", 2, {}, 1, 1, "p", false);
    Field ghost("C", 3, {}, 1, 1, "p", true); 

    assert(fermion.is_grassmann_odd() == true && "Ошибка: Фермион должен быть нечетным!");
    assert(boson.is_grassmann_odd() == false && "Ошибка: Бозон должен быть четным!");
    assert(ghost.is_grassmann_odd() == true && "Ошибка: Дух Фаддеева-Попова должен быть нечетным!");
    
    std::cout << "[OK] Grassmann parity tests passed.\n";
}

// 2. Тест конвертации в источники
void test_source_conversion() {
    Field f("F", 1, {}, 1, 1, "p", true); 
    f.convert_to_source();
    
    assert(f.get_letter() == "j" && "Ошибка: Буква источника для F должна быть j");
    assert(f.is_source() == true && "Ошибка: Флаг is_source не установлен");
    assert(f.is_grassmann_odd() == true && "Ошибка: Источник фермиона должен остаться нечетным");

    Field v("V", 2, {}, 1, 1, "k", false);
    v.convert_to_source();
    assert(v.get_letter() == "J" && "Ошибка: Буква источника для V должна быть J");
    
    std::cout << "[OK] Source conversion tests passed.\n";
}

// 3. Тест структурного сравнения независимо от порядка
void test_structural_equality() {
    Expression expr1;
    // Одинарные кавычки заменены на двойные ("F", "V")
    expr1.add_component(std::make_unique<Field>("F", 1, std::vector<char>{}, 1, 1, "p", true));
    expr1.add_component(std::make_unique<Field>("V", 2, std::vector<char>{}, 2, 2, "k", false));
    
    Expression expr2;
    expr2.add_component(std::make_unique<Field>("V", 2, std::vector<char>{}, 2, 2, "k", false));
    expr2.add_component(std::make_unique<Field>("F", 1, std::vector<char>{}, 1, 1, "p", true));
    
    assert(expr1.is_structurally_equal(expr2) == true && "Ошибка: Выражения должны быть структурно равны независимо от порядка");
    
    std::cout << "[OK] Structural equality tests passed.\n";
}

// 4. Тест глубокого копирования сложных операторов
void test_deep_copy_operators() {
    Expression original;
    
    // Внутреннее поле: двойные кавычки ("V")
    auto inner_v = std::make_unique<Field>("V", 1, std::vector<char>{}, 1, 1, "p", false);
    
    // Оператор мы пока НЕ меняли на std::string, поэтому у него остается char (одинарные кавычки 'D')
    auto op = std::make_unique<Operator>('D', std::vector<char>{}, 1, std::nullopt, std::nullopt, std::move(inner_v));
    original.add_component(std::move(op));

    Expression copy = original;

    assert(original.is_structurally_equal(copy) == true && "Ошибка: Копия должна быть структурно равна оригиналу");
    
    // Новое поле: двойные кавычки ("F")
    original.add_component(std::make_unique<Field>("F", 2, std::vector<char>{}, 2, 2, "k", true));
    
    assert(original.is_structurally_equal(copy) == false && "Ошибка: Изменение оригинала затронуло копию (поверхностное копирование!)");
    
    std::cout << "[OK] Deep copy tests passed.\n";
}

int main() {
    std::cout << "Running entities tests...\n";
    std::cout << "-------------------------\n";
    
    test_grassmann_parity();
    test_source_conversion();
    test_structural_equality();
    test_deep_copy_operators();
    
    std::cout << "-------------------------\n";
    std::cout << "ALL TESTS PASSED SUCCESSFULLY!\n";
    
    return 0;
}

#pragma once

#include <memory>
#include <vector>
#include <string>
#include <optional>
#include <algorithm>

namespace dg::core {

enum class ComponentType {
    Field,
    Operator,
    Constant,
    Generator,
    ReservedConstant,
    Momentum,
    DeltaFunction,
    ComplexConstant,
    NumericConstant 
};

// ============================================================================
// БАЗОВЫЙ ИНТЕРФЕЙС УЗЛА AST
// ============================================================================
class Component {
public:
    virtual ~Component() = default;

    [[nodiscard]] virtual ComponentType get_type() const noexcept = 0;
    [[nodiscard]] virtual std::unique_ptr<Component> clone() const = 0;
    [[nodiscard]] virtual bool is_grassmann_odd() const noexcept = 0;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const = 0;
    void set_qgraf_id(int id) noexcept;
    [[nodiscard]] std::optional<int> get_qgraf_id() const noexcept;

protected:
    Component() = default;
    Component(const Component& other) = default;
    Component& operator=(const Component& other) = default;

private:
    std::optional<int> qgraf_id_ = std::nullopt;
};

// ============================================================================
// КОНТЕЙНЕР ВЫРАЖЕНИЯ
// ============================================================================
class Expression {
public:
    Expression() = default;
    
    // Правило пяти: конструкторы копирования и перемещения
    Expression(const Expression& other);
    Expression& operator=(const Expression& other);
    Expression(Expression&&) noexcept = default;
    Expression& operator=(Expression&&) noexcept = default;

    void add_component(std::unique_ptr<Component> comp);

    [[nodiscard]] const std::vector<std::unique_ptr<Component>>& get_components() const noexcept;
    std::vector<std::unique_ptr<Component>>& get_components_mut() noexcept;

private:
    std::vector<std::unique_ptr<Component>> components_;
};


// 1. Поля (F, V, C, j, J)
class Field : public Component {
public:
    // Конструктор теперь принимает вектор символов сопряжения
    Field(char letter, int number, std::vector<char> conjugations, int point, 
          int gauge_index, std::string momentum);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
    [[nodiscard]] char get_letter() const noexcept;
    
    // --- НОВЫЙ ИНТЕРФЕЙС СОПРЯЖЕНИЙ ---
    
    // Проверить наличие конкретного сопряжения (например, has_conjugation('#'))
    [[nodiscard]] bool has_conjugation(char type) const noexcept;
    
    // Получить весь список сопряжений (для вывода или сложного анализа)
    [[nodiscard]] const std::vector<char>& get_conjugations() const noexcept;
    
    // Добавить сопряжение (могут дополняться)
    void add_conjugation(char type);
    
    // Удалить конкретное сопряжение (удалит первое вхождение)
    void remove_conjugation(char type) noexcept;
    
    // Полностью очистить все сопряжения (удобно для вашего алгоритма)
    void clear_conjugations() noexcept;

    // ------------------------------------

    void convert_to_source() noexcept;

private:
    char letter_;
    int number_;
    std::vector<char> conjugations_; // <-- Заменили bool
    int point_;
    int gauge_index_;
    std::string momentum_;
    bool is_source_;
};

// 2. Операторы (D)
class Operator : public Component {
public:
    Operator(char letter, std::vector<char> conjugations, int point,
             std::optional<int> spinor_index_down, std::optional<int> spinor_index_up,
             std::unique_ptr<Component> argument);

    Operator(const Operator& other);
    Operator& operator=(const Operator& other);
    Operator(Operator&&) noexcept = default;
    Operator& operator=(Operator&&) noexcept = default;

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
    [[nodiscard]] Component* get_argument() const noexcept;

    // --- НОВЫЙ ИНТЕРФЕЙС СОПРЯЖЕНИЙ ---
    [[nodiscard]] bool has_conjugation(char type) const noexcept;
    [[nodiscard]] const std::vector<char>& get_conjugations() const noexcept;
    void add_conjugation(char type);
    void remove_conjugation(char type) noexcept;
    void clear_conjugations() noexcept;

private:
    char letter_;
    std::vector<char> conjugations_; // <-- Заменили bool
    int point_;
    std::optional<int> spinor_index_down_;
    std::optional<int> spinor_index_up_;
    std::unique_ptr<Component> argument_;
};

// 3. Константы (i, e)
class Constant : public Component {
public:
    explicit Constant(char letter, int power = 1);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
private:
    char letter_;
    int power_;
};

// 4. Генераторы (y, T, f)
class Generator : public Component {
public:
    Generator(char letter, std::vector<int> up_indices, std::vector<int> down_indices);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
private:
    char letter_;
    std::vector<int> up_indices_;
    std::vector<int> down_indices_;
};

// 5. Зарезервированные константы (K)
class ReservedConstant : public Component {
public:
    ReservedConstant(char letter, int number, std::string momentum);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
private:
    char letter_;
    int number_;
    std::string momentum_;
};

// 6. Импульсы (I)
class Momentum : public Component {
public:
    Momentum(char letter, std::string momentum_val, int power);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
private:
    char letter_;
    std::string momentum_val_;
    int power_;
};

// 7. Дельта-функции (d)
class DeltaFunction : public Component {
public:
    DeltaFunction(char letter, std::string momentum, int point1, int point2);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
private:
    char letter_;
    std::string momentum_;
    int point1_;
    int point2_;
};

// 8. Сложные константы (<K1>/<K2>)
class ComplexConstant : public Component {
public:
    ComplexConstant(std::string numerator, std::optional<std::string> denominator);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
private:
    std::string numerator_;
    std::optional<std::string> denominator_;
};

// 9. Числовые константы и дроби (например, 1/128, 1/2, -1)
class NumericConstant : public Component {
public:
    // По умолчанию знаменатель равен 1 (для целых чисел вроде -1 или 2)
    explicit NumericConstant(int numerator, int denominator = 1);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const override;
    void multiply_by(const NumericConstant& other) noexcept;
    // Возможно, стоит добавить статический метод для сокращения дробей (НОД)
    [[nodiscard]] int get_numerator() const noexcept;
    [[nodiscard]] int get_denominator() const noexcept;
    
    // Метод для изменения знака при перестановке грассмановых полей
    void multiply_by(int multiplier) noexcept; 

private:
    int numerator_;
    int denominator_;
};

// ============================================================================
// ВЫСШИЕ СТРУКТУРЫ
// ============================================================================

struct Propagator {
    Expression fields;
    Expression analytical_part;
};

struct Vertex {
    Expression content;
};

class Theory {
public:
    Expression type;
    std::optional<Expression> filter_s;
    std::optional<Expression> filter_h;
    std::vector<std::string> options;
    int loops{0};
    int order{0};
    std::vector<Propagator> propagators;
    std::vector<Vertex> vertexes;
};

} // namespace dg::core
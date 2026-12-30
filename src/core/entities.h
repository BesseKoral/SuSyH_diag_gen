#pragma once

#include <cstdint>
#include <memory>
#include <vector>
#include <string>
#include <optional>
#include <algorithm>
#include <stdexcept>
#include "dictionaries.h"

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

// Base AST-node
class Component {
public:
    virtual ~Component() = default;

    [[nodiscard]] virtual ComponentType get_type() const noexcept = 0; 
    [[nodiscard]] virtual std::unique_ptr<Component> clone() const = 0;
    [[nodiscard]] virtual bool is_grassmann_odd() const noexcept = 0;
    [[nodiscard]] virtual bool is_structurally_equal(const Component& other) const = 0;
    [[nodiscard]] virtual bool is_topologically_equal(const Component& other) const = 0;
    virtual void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept = 0;
    [[nodiscard]] virtual int get_max_point() const noexcept { return 0; }
    [[nodiscard]] virtual int get_max_gauge_index() const noexcept = 0;
    [[nodiscard]] virtual int get_max_spinor_index() const noexcept { return 0; }

protected:
    Component() = default;
    Component(const Component& other) = default;
    Component(Component&& other) noexcept = default;
    Component& operator=(const Component& other) = default;
    Component& operator=(Component&& other) noexcept = default;
};

class Field; // <--- ДОБАВИТЬ ЭТУ СТРОКУ!

// Container that contains components of all kinds
class Expression {
public:
    Expression() = default;
    Expression(const Expression& other); // Должен делать глубокую копию (deep copy)
    Expression& operator=(Expression other) noexcept; 
    Expression(Expression&&) noexcept = default;

    void add_component(std::unique_ptr<Component> comp);

    // Базовый доступ
    [[nodiscard]] const std::vector<std::unique_ptr<Component>>& get_components() const noexcept;
    std::vector<std::unique_ptr<Component>>& get_components_mut() noexcept;
    [[nodiscard]] bool is_structurally_equal(const Expression& other) const;
    [[nodiscard]] bool has_type(ComponentType type) const noexcept;
    [[nodiscard]] bool has_operators() const noexcept { return has_type(ComponentType::Operator); }

    [[nodiscard]] Expression clone_without_operators() const;
    [[nodiscard]] Expression extract_bare_fields() const;

    [[nodiscard]] std::vector<const Component*> get_components_of_type(ComponentType type) const;
    void get_components_of_type(ComponentType type, std::vector<const Component*>& out_components) const;
    [[nodiscard]] bool is_topologically_equal(const Expression& other) const;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept;
    [[nodiscard]] int get_max_point() const noexcept;
    [[nodiscard]] int get_max_gauge_index() const noexcept;
    [[nodiscard]] int get_max_spinor_index() const noexcept;
    // Возвращает плоский массив указателей на все поля (включая те, что внутри операторов)
    [[nodiscard]] std::vector<Field*> get_all_fields_mut() noexcept;

private:
    std::vector<std::unique_ptr<Component>> components_;
};

class Field : public Component {
public:
    // letter — обязательный аргумент, остальное опционально
    explicit Field(std::string letter, 
                   int number = 0, 
                   std::vector<char> conjugations = {}, 
                   int point = 0, // Принимаем int для защиты от неявного каста
                   int gauge_index = 0, 
                   int momentum_val = 0,
                   std::optional<int> qgraf_id = std::nullopt,
                   bool is_gauge_up = true);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    [[nodiscard]] const std::string& get_letter() const noexcept;
    
    void set_qgraf_id(int id) noexcept;
    [[nodiscard]] std::optional<int> get_qgraf_id() const noexcept;

    [[nodiscard]] bool has_conjugation(char type) const noexcept;
    [[nodiscard]] const std::vector<char>& get_conjugations() const noexcept;
    void add_conjugation(char type);
    void remove_conjugation(char type) noexcept;
    void clear_conjugations() noexcept;

    void convert_to_source() noexcept;
    [[nodiscard]] bool is_source() const noexcept;

    // Новые интерфейсы для работы с физическим импульсом
    [[nodiscard]] int get_momentum_value() const noexcept;
    [[nodiscard]] const std::vector<int>& get_momentum_factors() const noexcept;
    [[nodiscard]] bool is_momentum_incoming() const noexcept;

    [[nodiscard]] int get_number() const noexcept { return number_; }
    [[nodiscard]] unsigned int get_point() const noexcept { return point_; }
    [[nodiscard]] unsigned int get_gauge_index() const noexcept { return gauge_index_; }
    [[nodiscard]] bool is_gauge_up() const noexcept { return is_gauge_up_; }
    void set_point(unsigned int p) noexcept { point_ = p; }
    void set_gauge_index(unsigned int gi, bool is_up = true) noexcept {
        gauge_index_ = gi;
        is_gauge_up_ = (gi == 0U) ? true : is_up;
    }
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_point() const noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;
    // В секцию public класса Field:
    void set_momentum_value(int val) noexcept;

private:
    std::string letter_;
    int number_;
    std::vector<char> conjugations_;
    
    unsigned int point_;
    unsigned int gauge_index_;
    bool is_gauge_up_{true};
    
    int momentum_val_;
    std::vector<int> momentum_factors_;
    
    bool is_source_;
    bool is_grassmann_odd_; 
    
    std::optional<int> qgraf_id_; 
};

// 2. Operators, that act on Fields (D)
class Operator : public Component {
public:
    Operator(std::string letter, std::vector<char> conjugations, int point,
             std::optional<int> spinor_index_down, std::optional<int> spinor_index_up,
             std::unique_ptr<Component> argument);

    Operator(const Operator& other);
    Operator& operator=(const Operator& other);
    Operator(Operator&&) noexcept = default;
    Operator& operator=(Operator&&) noexcept = default;

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    // Базовый доступ
    [[nodiscard]] const Component* get_argument() const noexcept;
    [[nodiscard]] Component* get_argument_mut() noexcept;

    // --- Интерфейс для Processor (манипуляции с AST) ---
    // Установить новый аргумент (старый, если был, удалится автоматически)
    void set_argument(std::unique_ptr<Component> new_arg) noexcept;
    // Забрать аргумент себе (внутри оператора останется nullptr)
    [[nodiscard]] std::unique_ptr<Component> extract_argument() noexcept;

    // conjugation interface
    [[nodiscard]] bool has_conjugation(char type) const noexcept;
    [[nodiscard]] const std::vector<char>& get_conjugations() const noexcept;
    void add_conjugation(char type);
    void remove_conjugation(char type) noexcept;
    void clear_conjugations() noexcept;
    [[nodiscard]] const std::string& get_letter() const noexcept { return letter_; }
    [[nodiscard]] unsigned int get_point() const noexcept { return point_; }
    void set_point(unsigned int p) noexcept { point_ = p; }
    [[nodiscard]] std::optional<int> get_spinor_down() const noexcept { return spinor_index_down_; }
    [[nodiscard]] std::optional<int> get_spinor_up() const noexcept { return spinor_index_up_; }
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_point() const noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;
    [[nodiscard]] int get_max_spinor_index() const noexcept override;

private:
    std::string letter_;
    std::vector<char> conjugations_;
    unsigned int point_; // Защита от отрицательных индексов
    std::optional<int> spinor_index_down_;
    std::optional<int> spinor_index_up_;
    std::unique_ptr<Component> argument_;
};

// 3. Classic constants (i, e)
class Constant : public Component {
public:
    explicit Constant(char letter, int power = 1);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    [[nodiscard]] char get_letter() const noexcept { return letter_; }
    [[nodiscard]] int get_power() const noexcept { return power_; }
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;

private:
    char letter_;
    int power_;
};

struct GeneratorIndex {
    int value;
    bool is_up; // true для '^', false для '_'

    // Оператор сравнения понадобится для is_structurally_equal
    bool operator==(const GeneratorIndex& other) const {
        return value == other.value && is_up == other.is_up;
    }
};

// 4. Generators (y, T, f)
class Generator : public Component {
public:
    // Теперь принимаем единый вектор индексов
    Generator(char letter, std::vector<char> conjugations, std::vector<GeneratorIndex> indices);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    [[nodiscard]] char get_letter() const noexcept { return letter_; }
    [[nodiscard]] bool has_conjugation(char type) const noexcept;
    [[nodiscard]] const std::vector<char>& get_conjugations() const noexcept { return conjugations_; }
    void add_conjugation(char type);
    void remove_conjugation(char type) noexcept;
    void clear_conjugations() noexcept;
    
    // Новый геттер
    [[nodiscard]] const std::vector<GeneratorIndex>& get_indices() const noexcept { return indices_; }
    std::vector<GeneratorIndex>& get_indices_mut() noexcept { return indices_; }
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;

private:
    char letter_;
    std::vector<char> conjugations_;
    std::vector<GeneratorIndex> indices_; // <- Единый массив вместо двух
};

// 5. Зарезервированные константы (K)
class ReservedConstant : public Component {
public:
    explicit ReservedConstant(char letter, int number = 0, int momentum_val = 0, int power = 1);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    [[nodiscard]] int get_momentum_value() const noexcept;
    [[nodiscard]] const std::vector<int>& get_momentum_factors() const noexcept;

    [[nodiscard]] char get_letter() const noexcept { return letter_; }
    [[nodiscard]] unsigned int get_number() const noexcept { return number_; }
    [[nodiscard]] int get_power() const noexcept { return power_; }
    void set_power(int power) noexcept { power_ = power; }
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;

private:
    char letter_;
    unsigned int number_; // Защита от отрицательных номеров
    int momentum_val_;
    std::vector<int> momentum_factors_;
    int power_{1};
};

// 6. Momentums (I)
class Momentum : public Component {
public:
    Momentum(char letter, int momentum_val, int power);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    [[nodiscard]] int get_momentum_value() const noexcept;
    [[nodiscard]] const std::vector<int>& get_momentum_factors() const noexcept;
    [[nodiscard]] int get_power() const noexcept;

    [[nodiscard]] char get_letter() const noexcept { return letter_; }
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;

private:
    char letter_;
    int momentum_val_;
    std::vector<int> momentum_factors_;
    int power_;
};

// 7. Delta-functions (d)
class DeltaFunction : public Component {
public:
    DeltaFunction(char letter, int momentum_val, int point1, int point2);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    [[nodiscard]] int get_momentum_value() const noexcept;
    [[nodiscard]] const std::vector<int>& get_momentum_factors() const noexcept;

    [[nodiscard]] char get_letter() const noexcept { return letter_; }
    [[nodiscard]] unsigned int get_point1() const noexcept { return point1_; }
    [[nodiscard]] unsigned int get_point2() const noexcept { return point2_; }
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_point() const noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;

private:
    char letter_;
    int momentum_val_;
    std::vector<int> momentum_factors_;
    unsigned int point1_; // Защита от отрицательных точек
    unsigned int point2_;
};


enum class MathTokenType {
    Operator,  // Для +, -, *, /, (, )
    Component  // Для Momentum, Constant и т.д.
};

struct MathToken {
    MathTokenType type;
    char op_symbol{'\0'};
    std::unique_ptr<Component> component{nullptr};

    explicit MathToken(char op) : type(MathTokenType::Operator), op_symbol(op) {}

    explicit MathToken(std::unique_ptr<Component> comp) 
        : type(MathTokenType::Component), component(std::move(comp)) {}

    MathToken(const MathToken& other) : type(other.type), op_symbol(other.op_symbol) {
        if (other.component) {
            component = other.component->clone();
        }
    }
    
    // ДОБАВЛЕНО: Оператор копирующего присваивания
    MathToken& operator=(const MathToken& other) {
        if (this != &other) {
            type = other.type;
            op_symbol = other.op_symbol;
            component = other.component ? other.component->clone() : nullptr;
        }
        return *this;
    }
    
    MathToken(MathToken&&) noexcept = default;
    MathToken& operator=(MathToken&&) noexcept = default;
};


// 8. Constants that contain other constants and Momentums (<K1+I1-K2>/<K2>)
class ComplexConstant : public Component {
public:
    // Используем плоские списки токенов
    ComplexConstant(std::vector<MathToken> numerator, 
                    std::optional<std::vector<MathToken>> denominator = std::nullopt);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    // --- Интерфейс для экспорта данных ---
    [[nodiscard]] const std::vector<MathToken>& get_numerator() const noexcept;
    
    [[nodiscard]] bool has_denominator() const noexcept;
    [[nodiscard]] const std::vector<MathToken>& get_denominator() const; 
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_point() const noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;
    [[nodiscard]] int get_max_spinor_index() const noexcept override;

private:
    std::vector<MathToken> numerator_;
    std::optional<std::vector<MathToken>> denominator_;
};



// 9. Числовые константы и дроби (например, 1/128, 1/2, -1)
class NumericConstant : public Component {
public:
    explicit NumericConstant(std::int64_t numerator, std::int64_t denominator = 1);

    [[nodiscard]] ComponentType get_type() const noexcept override;
    [[nodiscard]] std::unique_ptr<Component> clone() const override;
    [[nodiscard]] bool is_grassmann_odd() const noexcept override;
    [[nodiscard]] bool is_structurally_equal(const Component& other) const override;

    void multiply_by(const NumericConstant& other) noexcept;
    void multiply_by(std::int64_t multiplier) noexcept;
    void add(const NumericConstant& other) noexcept;
    [[nodiscard]] NumericConstant abs() const noexcept;
    
    [[nodiscard]] std::int64_t get_numerator() const noexcept;
    [[nodiscard]] std::int64_t get_denominator() const noexcept;
    [[nodiscard]] bool is_topologically_equal(const Component& other) const override;
    void shift_indices(int point_shift, int gauge_shift, int spinor_shift = 0) noexcept override;
    [[nodiscard]] int get_max_gauge_index() const noexcept override;

private:
    std::int64_t numerator_;
    std::int64_t denominator_;
};


// Higher Structures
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
    std::optional<std::vector<std::string>> raw_filter_s;
    std::optional<std::vector<std::string>> raw_filter_h;
    std::vector<std::string> options;
    int loops{0};
    int order{0};
    std::vector<Propagator> propagators;
    std::vector<Vertex> vertexes;
};

} // namespace dg::core
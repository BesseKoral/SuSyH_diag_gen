#include "entities.h"
#include <numeric>   // Для std::gcd
#include <stdexcept>
#include <tuple>     // Для удобного сравнения полей
#include <algorithm> // Для std::find

namespace dg::core {

// Вспомогательная функция для глубокого сравнения потока токенов MathToken.
// Прячем её в анонимном пространстве имен, чтобы она не "светилась" вне этого файла.
namespace {
    bool are_tokens_equal(const std::vector<MathToken>& a, const std::vector<MathToken>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (a[i].type != b[i].type) return false;
            
            if (a[i].type == MathTokenType::Operator) {
                if (a[i].op_symbol != b[i].op_symbol) return false;
            } else {
                // Если это компоненты, рекурсивно вызываем их структурное сравнение
                if (!a[i].component || !b[i].component) return false; // Защита от nullptr
                if (!a[i].component->is_structurally_equal(*b[i].component)) return false;
            }
        }
        return true;
    }
}

// ============================================================================
// EXPRESSION
// ============================================================================
Expression::Expression(const Expression& other) {
    components_.reserve(other.components_.size());
    for (const auto& comp : other.components_) {
        components_.push_back(comp->clone());
    }
}

// Использование идиомы Copy-and-Swap. Гарантирует строгую безопасность исключений.
Expression& Expression::operator=(Expression other) noexcept {
    components_.swap(other.components_);
    return *this;
}

void Expression::add_component(std::unique_ptr<Component> comp) {
    if (comp) {
        components_.push_back(std::move(comp));
    }
}

const std::vector<std::unique_ptr<Component>>& Expression::get_components() const noexcept {
    return components_;
}

std::vector<std::unique_ptr<Component>>& Expression::get_components_mut() noexcept {
    return components_;
}

bool Expression::has_type(ComponentType type) const noexcept {
    for (const auto& comp : components_) {
        if (comp->get_type() == type) return true;
    }
    return false;
}

Expression Expression::clone_without_operators() const {
    Expression result;
    for (const auto& comp : components_) {
        if (comp->get_type() == ComponentType::Operator) {
            // "Снимаем" оператор и клонируем только его аргумент (поле)
            const auto* op = static_cast<const Operator*>(comp.get());
            result.add_component(op->get_argument()->clone());
        } else {
            result.add_component(comp->clone());
        }
    }
    return result;
}

std::vector<const Component*> Expression::get_components_of_type(ComponentType type) const {
    std::vector<const Component*> result;
    for (const auto& comp : components_) {
        if (comp->get_type() == type) {
            result.push_back(comp.get());
        }
    }
    return result;
}

void Expression::get_components_of_type(ComponentType type, std::vector<const Component*>& out_components) const {
    out_components.clear();
    // Резервируем память, чтобы избежать реаллокаций. В худшем случае элементов столько же, сколько в выражении.
    out_components.reserve(components_.size()); 
    for (const auto& comp : components_) {
        if (comp->get_type() == type) {
            out_components.push_back(comp.get());
        }
    }
}

bool Expression::is_structurally_equal(const Expression& other) const {
    if (components_.size() != other.components_.size()) return false;
    
    // Независимое от порядка сравнение
    std::vector<bool> matched(other.components_.size(), false);
    for (const auto& comp1 : components_) {
        bool found = false;
        for (size_t i = 0; i < other.components_.size(); ++i) {
            if (!matched[i] && comp1->is_structurally_equal(*other.components_[i])) {
                matched[i] = true;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

// ============================================================================
// 1. FIELD
// ============================================================================
Field::Field(std::string letter, int number, std::vector<char> conjugations, int point, 
             int gauge_index, std::string momentum, bool is_fermionic)
    : letter_(letter), number_(number), conjugations_(std::move(conjugations)),
      point_(point), gauge_index_(gauge_index), momentum_(std::move(momentum)),
      is_source_(false), is_fermionic_(is_fermionic), qgraf_id_(std::nullopt) {}

ComponentType Field::get_type() const noexcept { return ComponentType::Field; }

std::unique_ptr<Component> Field::clone() const {
    return std::make_unique<Field>(*this);
}

bool Field::is_grassmann_odd() const noexcept {
    return is_fermionic_; // Теперь логика чистая, опирается на флаг из конструктора
}

const std::string& Field::get_letter() const noexcept { return letter_; }

void Field::set_qgraf_id(int id) noexcept { qgraf_id_ = id; }

std::optional<int> Field::get_qgraf_id() const noexcept { return qgraf_id_; }

bool Field::has_conjugation(char type) const noexcept {
    return std::find(conjugations_.begin(), conjugations_.end(), type) != conjugations_.end();
}

const std::vector<char>& Field::get_conjugations() const noexcept {
    return conjugations_;
}

void Field::add_conjugation(char type) {
    if (!has_conjugation(type)) {
        conjugations_.push_back(type);
    }
}

void Field::remove_conjugation(char type) noexcept {
    auto it = std::find(conjugations_.begin(), conjugations_.end(), type);
    if (it != conjugations_.end()) {
        conjugations_.erase(it);
    }
}

void Field::clear_conjugations() noexcept {
    conjugations_.clear();
}

void Field::convert_to_source() noexcept {
    if (letter_ == "F") letter_ = "j";
    else if (letter_ == "V") letter_ = "J";
    else if (letter_ == "C") letter_ = "Jc"; // ДОБАВЛЕНО: духи Фаддеева-Попова
    // Можно добавить 'U' -> 'u' и т.д., в зависимости от спецификации
    is_source_ = true;
}

bool Field::is_source() const noexcept { return is_source_; }

bool Field::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Field) return false;
    const auto& o = static_cast<const Field&>(other);
    // Добавили сравнение qgraf_id_
    return letter_ == o.letter_ && number_ == o.number_ &&
           conjugations_ == o.conjugations_ && point_ == o.point_ &&
           gauge_index_ == o.gauge_index_ && momentum_ == o.momentum_ &&
           is_source_ == o.is_source_ && qgraf_id_ == o.qgraf_id_ &&
           is_fermionic_ == o.is_fermionic_;
}



// ============================================================================
// 2. OPERATOR
// ============================================================================
Operator::Operator(char letter, std::vector<char> conjugations, int point,
                   std::optional<int> spinor_index_down, std::optional<int> spinor_index_up,
                   std::unique_ptr<Component> argument)
    : letter_(letter), conjugations_(std::move(conjugations)), point_(point),
      spinor_index_down_(spinor_index_down), spinor_index_up_(spinor_index_up),
      argument_(std::move(argument)) {}

Operator::Operator(const Operator& other)
    : Component(other), letter_(other.letter_), conjugations_(other.conjugations_),
      point_(other.point_), spinor_index_down_(other.spinor_index_down_),
      spinor_index_up_(other.spinor_index_up_),
      argument_(other.argument_ ? other.argument_->clone() : nullptr) {}

Operator& Operator::operator=(const Operator& other) {
    if (this != &other) {
        Component::operator=(other);
        letter_ = other.letter_;
        conjugations_ = other.conjugations_;
        point_ = other.point_;
        spinor_index_down_ = other.spinor_index_down_;
        spinor_index_up_ = other.spinor_index_up_;
        argument_ = other.argument_ ? other.argument_->clone() : nullptr;
    }
    return *this;
}

ComponentType Operator::get_type() const noexcept { return ComponentType::Operator; }

std::unique_ptr<Component> Operator::clone() const {
    return std::make_unique<Operator>(*this);
}

bool Operator::is_grassmann_odd() const noexcept {
    return argument_ ? argument_->is_grassmann_odd() : false;
}

const Component* Operator::get_argument() const noexcept {
    return argument_.get();
}

Component* Operator::get_argument() noexcept {
    return argument_.get();
}

bool Operator::has_conjugation(char type) const noexcept {
    return std::find(conjugations_.begin(), conjugations_.end(), type) != conjugations_.end();
}

const std::vector<char>& Operator::get_conjugations() const noexcept { return conjugations_; }

void Operator::add_conjugation(char type) {
    if (!has_conjugation(type)) conjugations_.push_back(type);
}

void Operator::remove_conjugation(char type) noexcept {
    auto it = std::find(conjugations_.begin(), conjugations_.end(), type);
    if (it != conjugations_.end()) conjugations_.erase(it);
}

void Operator::clear_conjugations() noexcept { conjugations_.clear(); }

bool Operator::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Operator) return false;
    const auto& o = static_cast<const Operator&>(other);
    
    bool args_equal = false;
    if (argument_ && o.argument_) {
        args_equal = argument_->is_structurally_equal(*o.argument_);
    } else if (!argument_ && !o.argument_) {
        args_equal = true;
    }

    return letter_ == o.letter_ && conjugations_ == o.conjugations_ &&
           point_ == o.point_ && spinor_index_down_ == o.spinor_index_down_ &&
           spinor_index_up_ == o.spinor_index_up_ && args_equal;
}

// ============================================================================
// 3. CONSTANT
// ============================================================================
Constant::Constant(char letter, int power) : letter_(letter), power_(power) {}

ComponentType Constant::get_type() const noexcept { return ComponentType::Constant; }

std::unique_ptr<Component> Constant::clone() const {
    return std::make_unique<Constant>(*this);
}

bool Constant::is_grassmann_odd() const noexcept { return false; }

bool Constant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Constant) return false;
    const auto& o = static_cast<const Constant&>(other);
    return letter_ == o.letter_ && power_ == o.power_;
}

// ============================================================================
// 4. GENERATOR
// ============================================================================
Generator::Generator(char letter, std::vector<int> up_indices, std::vector<int> down_indices)
    : letter_(letter), up_indices_(std::move(up_indices)), down_indices_(std::move(down_indices)) {}

ComponentType Generator::get_type() const noexcept { return ComponentType::Generator; }

std::unique_ptr<Component> Generator::clone() const {
    return std::make_unique<Generator>(*this);
}

bool Generator::is_grassmann_odd() const noexcept { return false; }

bool Generator::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Generator) return false;
    const auto& o = static_cast<const Generator&>(other);
    return letter_ == o.letter_ && up_indices_ == o.up_indices_ && down_indices_ == o.down_indices_;
}

// ============================================================================
// 5. RESERVED CONSTANT
// ============================================================================
ReservedConstant::ReservedConstant(char letter, int number, std::string momentum)
    : letter_(letter), number_(number), momentum_(std::move(momentum)) {}

ComponentType ReservedConstant::get_type() const noexcept { return ComponentType::ReservedConstant; }

std::unique_ptr<Component> ReservedConstant::clone() const {
    return std::make_unique<ReservedConstant>(*this);
}

bool ReservedConstant::is_grassmann_odd() const noexcept { return false; }

bool ReservedConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::ReservedConstant) return false;
    const auto& o = static_cast<const ReservedConstant&>(other);
    return letter_ == o.letter_ && number_ == o.number_ && momentum_ == o.momentum_;
}

// ============================================================================
// 6. MOMENTUM
// ============================================================================
Momentum::Momentum(char letter, std::string momentum_val, int power)
    : letter_(letter), momentum_val_(std::move(momentum_val)), power_(power) {}

ComponentType Momentum::get_type() const noexcept { return ComponentType::Momentum; }

std::unique_ptr<Component> Momentum::clone() const {
    return std::make_unique<Momentum>(*this);
}

bool Momentum::is_grassmann_odd() const noexcept { return false; }

bool Momentum::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Momentum) return false;
    const auto& o = static_cast<const Momentum&>(other);
    return letter_ == o.letter_ && momentum_val_ == o.momentum_val_ && power_ == o.power_;
}

// ============================================================================
// 7. DELTA FUNCTION
// ============================================================================
DeltaFunction::DeltaFunction(char letter, std::string momentum, int point1, int point2)
    : letter_(letter), momentum_(std::move(momentum)), point1_(point1), point2_(point2) {}

ComponentType DeltaFunction::get_type() const noexcept { return ComponentType::DeltaFunction; }

std::unique_ptr<Component> DeltaFunction::clone() const {
    return std::make_unique<DeltaFunction>(*this);
}

bool DeltaFunction::is_grassmann_odd() const noexcept { return false; }

bool DeltaFunction::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::DeltaFunction) return false;
    const auto& o = static_cast<const DeltaFunction&>(other);
    return letter_ == o.letter_ && momentum_ == o.momentum_ && point1_ == o.point1_ && point2_ == o.point2_;
}

// ============================================================================
// 8. COMPLEX CONSTANT
// ============================================================================
ComplexConstant::ComplexConstant(std::vector<MathToken> numerator, 
                                 std::optional<std::vector<MathToken>> denominator)
    : numerator_(std::move(numerator)), denominator_(std::move(denominator)) {}

ComponentType ComplexConstant::get_type() const noexcept { return ComponentType::ComplexConstant; }

std::unique_ptr<Component> ComplexConstant::clone() const {
    return std::make_unique<ComplexConstant>(*this);
}

bool ComplexConstant::is_grassmann_odd() const noexcept { return false; }

const std::vector<MathToken>& ComplexConstant::get_numerator() const noexcept {
    return numerator_;
}

bool ComplexConstant::has_denominator() const noexcept {
    return denominator_.has_value();
}

const std::vector<MathToken>& ComplexConstant::get_denominator() const {
    return denominator_.value();
}

bool ComplexConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::ComplexConstant) return false;
    const auto& o = static_cast<const ComplexConstant&>(other);
    
    // Сравниваем числители через нашу новую мощную функцию
    if (!are_tokens_equal(numerator_, o.numerator_)) return false;
    
    // Сравниваем знаменатели
    if (denominator_.has_value() != o.denominator_.has_value()) return false;
    if (denominator_.has_value()) {
        if (!are_tokens_equal(*denominator_, *o.denominator_)) return false;
    }
    
    return true;
}

// ============================================================================
// 9. NUMERIC CONSTANT
// ============================================================================
NumericConstant::NumericConstant(int numerator, int denominator) 
    : numerator_(numerator), denominator_(denominator) {
    if (denominator_ == 0) throw std::invalid_argument("Denominator cannot be zero");
    
    int g = std::gcd(numerator_, denominator_);
    numerator_ /= g;
    denominator_ /= g;
    
    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }
}

ComponentType NumericConstant::get_type() const noexcept { return ComponentType::NumericConstant; }

std::unique_ptr<Component> NumericConstant::clone() const {
    return std::make_unique<NumericConstant>(*this);
}

bool NumericConstant::is_grassmann_odd() const noexcept { return false; }

int NumericConstant::get_numerator() const noexcept { return numerator_; }
int NumericConstant::get_denominator() const noexcept { return denominator_; }

void NumericConstant::multiply_by(const NumericConstant& other) noexcept {
    numerator_ *= other.numerator_;
    denominator_ *= other.denominator_;
    
    int g = std::gcd(numerator_, denominator_);
    numerator_ /= g;
    denominator_ /= g;
    
    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }
}

void NumericConstant::multiply_by(int multiplier) noexcept {
    numerator_ *= multiplier;
    
    int g = std::gcd(numerator_, denominator_);
    numerator_ /= g;
    denominator_ /= g;
    
    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }
}

bool NumericConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::NumericConstant) return false;
    const auto& o = static_cast<const NumericConstant&>(other);
    return numerator_ == o.numerator_ && denominator_ == o.denominator_;
}

} // namespace dg::core